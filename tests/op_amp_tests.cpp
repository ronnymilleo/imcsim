/**
 * @file    op_amp_tests.cpp
 * @brief   Tests for the op-amps and the library models of the Nodalys simulation backend.
 * @details The op-amp expectations mirror the ngspice-backed simulator tests (tests/simulator_tests.cpp): the ideal
 *          amplifier computes -R2/R1 with the finite open-loop gain, saturates a diode drop from its supplies, and
 *          the uA741 Boyle macromodel swings 1 V short of its supplies and slews at its datasheet rate. The library
 *          model cases parse a vendor ".model" line and check the same circuit against the theory the model
 *          encodes (Shockley for the diode, the level-1 MOSFET equations).
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/bjt.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/resistor.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "circuit/library_model.h"
#include "schematic/element_factory.h"
#include "schematic/schematic_file.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <iterator>
#include <memory>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

double CurrentOf(const Core::OperatingPoint &point, const std::string &name) {
    const auto found = std::ranges::find(point.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != point.Currents.end());
    return found->Current;
}

/**
 * @struct  InvertingAmplifier
 * @brief   A Nodalys inverting amplifier: 1k input and 10k feedback resistors around an op-amp on ±15 V supplies.
 * @details Theory: v(out) = -R2/R1 · v(in) · A/(A + 11) with the open-loop gain A (Sedra & Smith, ch. 2), which the
 *          1e5 of the ideal op-amp limits to 10 ppm of error.
 */
struct InvertingAmplifier {
    Core::VoltageSource Input;
    Core::Resistor In;
    Core::Resistor Feedback;
    Core::OpAmp Amplifier;
    Core::VCC Positive;
    Core::VCC Negative;
    Core::Ground Reference;
    Core::Circuit Circuit;

    explicit InvertingAmplifier(const double input) {
        Input.SetName("Vin1");
        Input.SetValue(input);
        In.SetName("R1");
        Feedback.SetName("R2");
        Feedback.SetValue(10e3);
        Amplifier.SetName("U1");
        Positive.SetName("V1");
        Positive.SetValue(15.0);
        Negative.SetName("V2");
        Negative.SetValue(-15.0);
        Circuit.Add(Input, {1, 0});
        Circuit.Add(In, {1, 2});
        Circuit.Add(Feedback, {2, 3});
        Circuit.Add(Amplifier, {3, 0, 2, 4, 5});
        Circuit.Add(Positive, {4});
        Circuit.Add(Negative, {5});
        Circuit.Add(Reference, {0});
    }
};

/**
 * @struct  TriangleLfo
 * @brief   Single-supply 9 V Schmitt-trigger and integrator triangle LFO biased at a 4.5 V divider reference.
 * @details Nodes: 1 = VCC (9 V), 2 = VREF (4.5 V), 3 = square output, 4 = Schmitt+, 5 = triangle output,
 *          6 = integrator-.
 */
struct TriangleLfo {
    Core::VCC Supply;
    Core::Resistor RefTop;
    Core::Resistor RefBottom;
    Core::OpAmp Schmitt;
    Core::Resistor FbPos;
    Core::Resistor FbHys;
    Core::OpAmp Integrator;
    Core::Resistor IntegrateR;
    Core::Capacitor IntegrateC;
    Core::Resistor Bleed;
    Core::Ground Reference;
    Core::Circuit Circuit;

    explicit TriangleLfo(const Core::OpAmpModel &model) {
        Supply.SetName("V1");
        Supply.SetValue(9.0);
        RefTop.SetName("Rref1");
        RefTop.SetValue(47e3);
        RefBottom.SetName("Rref2");
        RefBottom.SetValue(47e3);
        Schmitt.SetName("U1");
        Schmitt.SetModel(model);
        FbPos.SetName("Rfb1");
        FbPos.SetValue(33e3);
        FbHys.SetName("Rfb2");
        FbHys.SetValue(47e3);
        Integrator.SetName("U2");
        Integrator.SetModel(model);
        IntegrateR.SetName("Rint");
        IntegrateR.SetValue(100e3);
        IntegrateC.SetName("Cint");
        IntegrateC.SetValue(100e-9);
        Bleed.SetName("Rbleed");
        Bleed.SetValue(10e6);
        Circuit.Add(Supply, {1});
        Circuit.Add(RefTop, {1, 2});
        Circuit.Add(RefBottom, {2, 0});
        Circuit.Add(Schmitt, {3, 4, 2, 1, 0});
        Circuit.Add(FbPos, {5, 4});
        Circuit.Add(FbHys, {3, 4});
        Circuit.Add(Integrator, {5, 2, 6, 1, 0});
        Circuit.Add(IntegrateR, {3, 6});
        Circuit.Add(IntegrateC, {6, 5});
        Circuit.Add(Bleed, {6, 5});
        Circuit.Add(Reference, {0});
    }
};

} // namespace

TEST_CASE("The ideal op-amp amplifies inverting by the resistor ratio") {
    const InvertingAmplifier amplifier(0.5);
    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(amplifier.Circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    const double gain = 1e5;
    const double expected = -5.0 * gain / (gain + 11.0);
    REQUIRE_THAT(run.Result->NodeVoltages[3], WithinAbs(expected, 1e-3));
}

TEST_CASE("The ideal op-amp output stops at its supply pins") {
    const InvertingAmplifier amplifier(2.0); // -20 V wanted, beyond both 15 V rails
    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(amplifier.Circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    // The clamp diodes with N=0.01 stop the gain stage within about 10 mV of the rail: at the milliampere the
    // feedback network draws, their drop is n·Vt·ln(I/IS) ≈ 7 mV (Shockley)
    REQUIRE_THAT(run.Result->NodeVoltages[3], WithinAbs(-15.0, 1e-2));
}

TEST_CASE("A uA741 macromodel amplifies like the ideal op-amp but swings 1 V short of its supplies") {
    const double input = GENERATE(0.5, 2.0, -2.0);
    CAPTURE(input);
    InvertingAmplifier amplifier(input);
    amplifier.Amplifier.SetModel(*Core::FindOpAmpModel(Core::ComponentType::OP_AMP, "uA741"));
    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(amplifier.Circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    // The limits stop the output about 1 V from each 15 V supply, as the datasheet swing
    const double expected = input == 0.5 ? -5.0 : (input > 0.0 ? -14.0 : 14.0);
    REQUIRE_THAT(run.Result->NodeVoltages[3], WithinAbs(expected, 0.1));
}

TEST_CASE("A uA741 macromodel slews at its datasheet rate") {
    // A unity-gain follower driven by a 10 V step, so the output can only follow at the slew rate
    Core::VoltageSource input;
    input.SetName("Vin1");
    input.SetSourceType(Core::VoltageSource::SourceType::PULSE);
    input.SetPulse(
        {.Low = -5.0, .High = 5.0, .Delay = 1e-6, .RiseTime = 1e-9, .FallTime = 1e-9, .Width = 1.0, .Period = 2.0});
    Core::OpAmp follower;
    follower.SetName("U1");
    follower.SetModel(*Core::FindOpAmpModel(Core::ComponentType::OP_AMP, "uA741"));
    Core::VCC positive;
    positive.SetName("V1");
    positive.SetValue(15.0);
    Core::VCC negative;
    negative.SetName("V2");
    negative.SetValue(-15.0);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(10e3);
    const Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(input, {1, 0});
    circuit.Add(follower, {2, 1, 2, 3, 4});
    circuit.Add(positive, {3});
    circuit.Add(negative, {4});
    circuit.Add(load, {2, 0});
    circuit.Add(reference, {0});

    Core::NodalysBackend backend;
    const Core::TransientRun run =
        backend.RunTransient(circuit, {.StopTime = 40e-6, .TimeStep = 10e-9}, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    REQUIRE(run.Result->IsComplete);
    // Time from -3 V to +3 V on the way up
    const std::vector<double> &times = run.Result->Times;
    const std::vector<double> &output = run.Result->NodeVoltages[2];
    const auto crossing = [&](const double level) {
        const auto index = std::ranges::find_if(output, [level](const double value) { return value >= level; });
        REQUIRE(index != output.end());
        return times[static_cast<std::size_t>(index - output.begin())];
    };
    const double slew_rate = 6.0 / (crossing(3.0) - crossing(-3.0));
    REQUIRE_THAT(slew_rate, WithinRel(0.5e6, 0.05));
}

TEST_CASE("A diode with a library model conducts at its model saturation current") {
    // Theory (Shockley, as SPICE evaluates it): a forward current I sets the junction voltage to n·Vt·ln(I/IS).
    // With the 1N4148 model IS=2.52 nA and N=1.752, 1 mA sits at about 0.62 V
    Core::LibraryModel model;
    model.Name = "1N4148";
    model.Kind = Core::ComponentType::DIODE;
    model.Text = ".model 1N4148 D(IS=2.52n N=1.752 RS=0.568 BV=100 IBV=100u CJO=4p VJ=0.75 M=0.4 TT=20n)\n";
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(4.4e3); // (5 V − 0.62 V) / 1 mA
    Core::Diode diode(Core::ComponentType::DIODE);
    diode.SetName("D1");
    diode.SetLibraryModel("1N4148");
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.AddLibraryModel(model);
    circuit.Add(supply, {1});
    circuit.Add(series, {1, 2});
    circuit.Add(diode, {2, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    const double thermal = 8.617087399994e-5 * 300.15;
    const double expected = 1.752 * thermal * std::log(1e-3 / 2.52e-9) + 1e-3 * 0.568;
    REQUIRE_THAT(run.Result->NodeVoltages[2], WithinAbs(expected, 0.02));
}

TEST_CASE("A transistor with a library model amplifies with its model beta") {
    // Theory: a common-emitter stage biased into its active region gives IC = BF·IB (Sedra & Smith, ch. 6), here a
    // model with BF=416 alone, so the relation holds without the low-current leakage a full model adds
    Core::LibraryModel model;
    model.Name = "2N3904";
    model.Kind = Core::ComponentType::NPN;
    model.Text = ".model 2N3904 NPN(IS=1e-14 BF=416 RB=10 RC=1)\n";
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(10.0);
    Core::Resistor collector;
    collector.SetName("RC");
    collector.SetValue(1e3);
    Core::Resistor base;
    base.SetName("RB");
    base.SetValue(1e6);
    Core::BJT transistor(Core::ComponentType::NPN);
    transistor.SetName("Q1");
    transistor.SetLibraryModel("2N3904");
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.AddLibraryModel(model);
    circuit.Add(supply, {1});
    circuit.Add(collector, {1, 2});
    circuit.Add(base, {1, 3});
    circuit.Add(transistor, {2, 3, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    // IB ≈ (10 V − 0.65 V)/1 MOhm, IC = BF·IB ≈ 3.9 mA, v(2) = 10 V − IC·1k
    const double base_current = (10.0 - 0.65) / 1e6;
    const double collector_current = 416.0 * base_current;
    REQUIRE_THAT(run.Result->NodeVoltages[2], WithinAbs(10.0 - collector_current * 1e3, 0.3));
}

TEST_CASE("A BSIM MOSFET library model is unsupported, with a message saying so") {
    Core::LibraryModel model;
    model.Name = "BSIM4_N";
    model.Kind = Core::ComponentType::NMOS;
    model.Text = ".model BSIM4_N NMOS(LEVEL=54 VTH0=0.7)\n";
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::MOSFET transistor(Core::ComponentType::NMOS);
    transistor.SetName("M1");
    transistor.SetLibraryModel("BSIM4_N");
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.AddLibraryModel(model);
    circuit.Add(supply, {1});
    circuit.Add(transistor, {1, 1, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(!run.Result.has_value());
    REQUIRE(run.Result.error().find("level 1") != std::string::npos);
}

TEST_CASE("A part naming a library model the circuit lacks reports it") {
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Diode diode(Core::ComponentType::DIODE);
    diode.SetName("D1");
    diode.SetLibraryModel("missing");
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(load, {1, 2});
    circuit.Add(diode, {2, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(!run.Result.has_value());
    REQUIRE(run.Result.error().find("does not have") != std::string::npos);
}

TEST_CASE("A Boyle macromodel carries its supply current in the netlist even when the input pair draws more",
          "[op_amp]") {
    Core::OpAmp op;
    op.SetName("U1");
    const Core::OpAmpModel *model = Core::FindOpAmpModel(Core::ComponentType::OP_AMP, "uA741");
    REQUIRE(model != nullptr);
    op.SetModel(*model);
    Core::OpAmpParameters parameters = op.GetParameters();
    // Below the tail current the IP source clamps to zero, so the raw figure is carried as a comment instead
    parameters.SupplyCurrent = 1.234e-6;
    op.SetCustomParameters(parameters);
    Core::Circuit circuit;
    circuit.Add(op, {1, 2, 3, 4, 5});
    CHECK(circuit.ToSpiceNetlist().contains("* SupplyCurrent=1.234e-06"));
}

TEST_CASE("Single-supply Boyle op-amp triangle LFOs converge in DC and oscillate in transient", "[op_amp]") {
    const std::string_view model_name = GENERATE("TL062", "TL072", "OPA2134", "LM358", "LM324");
    CAPTURE(model_name);
    const Core::OpAmpModel *model = Core::FindOpAmpModel(Core::ComponentType::OP_AMP, model_name);
    REQUIRE(model != nullptr);

    const TriangleLfo lfo(*model);
    Core::NodalysBackend backend;
    const Core::OperatingPointRun op_run = backend.RunOperatingPoint(lfo.Circuit, std::nullopt, false);
    REQUIRE(op_run.Result.has_value());
    // Unique DC equilibrium sits near mid-supply (VREF = 4.5 V), offset slightly by VOS
    CHECK_THAT(op_run.Result->NodeVoltages[2], WithinAbs(4.5, 0.05));
    CHECK_THAT(op_run.Result->NodeVoltages[3], WithinAbs(4.5, 0.05));
    CHECK_THAT(op_run.Result->NodeVoltages[5], WithinAbs(4.5, 0.05));

    const Core::TransientRun tran_run =
        backend.RunTransient(lfo.Circuit, {.StopTime = 0.25, .TimeStep = 5e-4}, std::nullopt, {});
    REQUIRE(tran_run.Result.has_value());
    REQUIRE(tran_run.Result->IsComplete);
    const auto [sq_min, sq_max] = std::ranges::minmax(tran_run.Result->NodeVoltages[3]);
    const auto [tri_min, tri_max] = std::ranges::minmax(tran_run.Result->NodeVoltages[5]);
    // Both square and triangle outputs must break away from the equilibrium and swing rail-to-threshold
    CHECK(sq_max - sq_min > 5.0);
    CHECK(tri_max - tri_min > 3.0);
}

TEST_CASE("LM324 catalog preset matches datasheet ratings, round-trips in JSON, and buffers near ground",
          "[op_amp][schematic_file]") {
    const std::span<const Core::OpAmpModel> models = Core::GetOpAmpModels(Core::ComponentType::OP_AMP);
    REQUIRE(models.size() >= 4);
    CHECK(std::string_view(models[0].Name) == "Ideal");
    const auto lm358_it = std::ranges::find(models, std::string_view("LM358"), &Core::OpAmpModel::Name);
    REQUIRE(lm358_it != models.end());
    REQUIRE(std::next(lm358_it) != models.end());
    CHECK(std::string_view(std::next(lm358_it)->Name) == "LM324");

    const Core::OpAmpModel *lm324 = Core::FindOpAmpModel(Core::ComponentType::OP_AMP, "LM324");
    REQUIRE(lm324 != nullptr);
    CHECK(std::string_view(lm324->SpiceName) == "imcsim_LM324");
    const Core::OpAmpParameters &p = lm324->Parameters;
    CHECK(p.InputStage == Core::OpAmpInputStage::PNP);
    CHECK_THAT(p.OpenLoopGainDecibels, WithinAbs(100.0, 1e-12));
    CHECK_THAT(p.GainBandwidth, WithinAbs(1.0e6, 1e-12));
    CHECK_THAT(p.SlewRate, WithinAbs(0.5, 1e-12));
    CHECK_THAT(p.InputBiasCurrent, WithinAbs(20e-9, 1e-15));
    CHECK_THAT(p.CommonModeRejectionDecibels, WithinAbs(80.0, 1e-12));
    CHECK_THAT(p.ShortCircuitCurrent, WithinAbs(40e-3, 1e-12));
    CHECK_THAT(p.PositiveHeadroom, WithinAbs(1.5, 1e-12));
    CHECK_THAT(p.NegativeHeadroom, WithinAbs(5e-3, 1e-12));
    CHECK_THAT(p.SupplyCurrent, WithinAbs(350e-6, 1e-12));
    CHECK_THAT(p.InputOffsetVoltage, WithinAbs(3e-3, 1e-12));

    // JSON round-trip
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::OP_AMP, {4, 4}, GUI::Rotation::R0));
    auto &saved_op = static_cast<Core::OpAmp &>(elements.back()->GetComponent());
    saved_op.SetName("U1");
    saved_op.SetModel(*lm324);
    const auto loaded = GUI::LoadSchematic(GUI::SaveSchematic(elements, {}, {}, {}));
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->Elements.size() == 1);
    const auto &loaded_op = static_cast<const Core::OpAmp &>(loaded->Elements[0]->GetComponent());
    CHECK(std::string_view(loaded_op.GetModelName()) == "LM324");
    CHECK(loaded_op.GetModel() == lm324);

    // Single-supply 5 V / 0 V ground-sensing follower at 0.2 V input on Nodalys and ngspice
    Core::VoltageSource input;
    input.SetName("Vin1");
    input.SetValue(0.2);
    Core::OpAmp follower;
    follower.SetName("U1");
    follower.SetModel(*lm324);
    Core::VCC positive;
    positive.SetName("V1");
    positive.SetValue(5.0);
    Core::VCC negative;
    negative.SetName("V2");
    negative.SetValue(0.0);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(input, {1, 0});
    circuit.Add(follower, {2, 1, 2, 3, 4});
    circuit.Add(positive, {3});
    circuit.Add(negative, {4});
    circuit.Add(load, {2, 0});
    circuit.Add(reference, {0});

    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;
    const Core::OperatingPointRun nodalys_run = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
    const Core::OperatingPointRun ngspice_run = ngspice.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(nodalys_run.Result.has_value());
    REQUIRE(ngspice_run.Result.has_value());
    const double expected = 0.2 + p.InputOffsetVoltage;
    CHECK_THAT(nodalys_run.Result->NodeVoltages[2], WithinAbs(expected, 1e-3));
    CHECK_THAT(ngspice_run.Result->NodeVoltages[2], WithinAbs(expected, 1e-3));
    CHECK_THAT(nodalys_run.Result->NodeVoltages[2], WithinAbs(ngspice_run.Result->NodeVoltages[2], 1e-4));
}
