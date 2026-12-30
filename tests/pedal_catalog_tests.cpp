/**
 * @file    pedal_catalog_tests.cpp
 * @brief   Tests for the guitar-pedal op-amp, BJT, JFET, and diode catalog models added for analog chorus/delay runs.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/bjt.h"
#include "circuit/components/current_source.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/jfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/resistor.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "schematic/bom.h"
#include "schematic/element_factory.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;

constexpr auto PEDAL_OP_AMPS = std::to_array<std::string_view>({"OPA2134", "JRC4558", "TL062", "TL022"});
constexpr auto PEDAL_BJTS =
    std::to_array<std::string_view>({"2N5088", "2N5089", "BC549C", "2SC732", "2SC945", "2SC2240", "2SC1815"});
constexpr auto PEDAL_PNP_BJTS = std::to_array<std::string_view>({"2N5087", "2SA733", "2SA1015"});
constexpr double NOMINAL_TEMPERATURE_CELSIUS = 27.0;

double CurrentOf(const Core::OperatingPoint &point, const std::string_view name) {
    const auto found = std::ranges::find(point.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != point.Currents.end());
    return found->Current;
}

double
MeasureDiodeForwardVoltage(Core::SimulationBackend &backend, const Core::DiodeModel &model, const double current_amps) {
    Core::CurrentSource source;
    source.SetName("I1");
    source.SetValue(current_amps);
    Core::Diode diode(model.Type);
    diode.SetName("D1");
    diode.SetModel(model);
    Core::Ground ground;

    Core::Circuit circuit;
    // Current flows from node 0 to node 1 inside the source, pushing current into the diode anode at node 1
    circuit.Add(source, {0, 1});
    circuit.Add(diode, {1, 0});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, NOMINAL_TEMPERATURE_CELSIUS, false);
    REQUIRE(run.Result.has_value());
    const double voltage = run.Result->NodeVoltages[1];
    REQUIRE(std::isfinite(voltage));
    return voltage;
}

double MeasureDiodeReverseCurrent(Core::SimulationBackend &backend,
                                  const Core::DiodeModel &model,
                                  const double reverse_volts) {
    Core::VoltageSource source;
    source.SetName("Vrev");
    source.SetValue(-reverse_volts);
    Core::Diode diode(model.Type);
    diode.SetName("D1");
    diode.SetModel(model);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(diode, {1, 0});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, NOMINAL_TEMPERATURE_CELSIUS, false);
    REQUIRE(run.Result.has_value());
    const double current = CurrentOf(*run.Result, "D1");
    REQUIRE(std::isfinite(current));
    return current;
}

double MeasureDiodeReverseVoltage(Core::SimulationBackend &backend,
                                  const Core::DiodeModel &model,
                                  const double reverse_current_amps) {
    Core::CurrentSource source;
    source.SetName("Irev");
    source.SetValue(reverse_current_amps);
    Core::Diode diode(model.Type);
    diode.SetName("D1");
    diode.SetModel(model);
    Core::Ground ground;

    Core::Circuit circuit;
    // Anode at ground, cathode at node 1 so positive source current reverse-biases the diode
    circuit.Add(source, {0, 1});
    circuit.Add(diode, {0, 1});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, NOMINAL_TEMPERATURE_CELSIUS, false);
    REQUIRE(run.Result.has_value());
    const double voltage = run.Result->NodeVoltages[1];
    REQUIRE(std::isfinite(voltage));
    return voltage;
}

/**
 * @struct  ZenerBiasReading
 * @brief   Cathode voltage and reverse current measured across a series-resistor-biased Zener diode.
 */
struct ZenerBiasReading {
    double CathodeVoltage = 0.0;
    double ReverseCurrent = 0.0;
};

ZenerBiasReading MeasureZenerWithSeriesResistor(Core::SimulationBackend &backend,
                                                const Core::DiodeModel &model,
                                                const double supply_volts,
                                                const double series_ohms) {
    Core::VoltageSource supply;
    supply.SetName("Vsup");
    supply.SetValue(supply_volts);
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(series_ohms);
    Core::Diode zener(model.Type);
    zener.SetName("DZ1");
    zener.SetModel(model);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(resistor, {1, 2});
    circuit.Add(zener, {0, 2});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, NOMINAL_TEMPERATURE_CELSIUS, false);
    REQUIRE(run.Result.has_value());
    const double voltage = run.Result->NodeVoltages[2];
    const double current = -CurrentOf(*run.Result, "DZ1");
    REQUIRE(std::isfinite(voltage));
    REQUIRE(std::isfinite(current));
    return {.CathodeVoltage = voltage, .ReverseCurrent = current};
}

double MeasureZenerDynamicImpedance(Core::SimulationBackend &backend,
                                    const Core::DiodeModel &model,
                                    const double center_current_amps,
                                    const double delta_current_amps) {
    const double v_high = MeasureDiodeReverseVoltage(backend, model, center_current_amps + delta_current_amps);
    const double v_low = MeasureDiodeReverseVoltage(backend, model, center_current_amps - delta_current_amps);
    return (v_high - v_low) / (2.0 * delta_current_amps);
}

void CheckForwardSweepAgreement(Core::SimulationBackend &nodalys,
                                Core::SimulationBackend &ngspice,
                                const Core::DiodeModel &model) {
    const std::array<double, 3> currents = {1e-3, 10e-3, 100e-3};
    double previous_voltage = 0.0;
    for (const double current : currents) {
        const double vf_nodalys = MeasureDiodeForwardVoltage(nodalys, model, current);
        const double vf_ngspice = MeasureDiodeForwardVoltage(ngspice, model, current);
        CAPTURE(model.Name, current, vf_nodalys, vf_ngspice);
        CHECK(vf_nodalys > 0.50);
        CHECK(vf_nodalys < 1.05);
        CHECK(vf_nodalys > previous_voltage);
        CHECK_THAT(vf_nodalys, WithinAbs(vf_ngspice, 1e-3));
        previous_voltage = vf_nodalys;
    }
}

void AddDiodeElement(GUI::Schematic &schematic,
                     const std::string_view name,
                     const Core::DiodeModel &model,
                     const int grid_x) {
    std::unique_ptr<GUI::UIElement> element = GUI::CreateElement(model.Type, {grid_x, 0}, GUI::Rotation::R0);
    element->GetComponent().SetName(std::string(name));
    static_cast<Core::Diode &>(element->GetComponent()).SetModel(model);
    schematic.AddElement(std::move(element));
}

void CheckDiodeNetlistModel(const Core::DiodeModel &model, const std::string_view expected_card) {
    Core::Circuit circuit;
    Core::Diode diode(model.Type);
    diode.SetName("D1");
    diode.SetModel(model);
    Core::Ground ground;
    circuit.Add(diode, {1, 0});
    circuit.Add(ground, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CAPTURE(model.Name, expected_card);
    CHECK(netlist.find(expected_card) != std::string::npos);
}

double MeasureClipperOutput(Core::SimulationBackend &backend, const Core::DiodeModel &model, const double input_volts) {
    Core::VoltageSource source;
    source.SetName("Vin1");
    source.SetValue(input_volts);
    Core::Resistor series_resistor;
    series_resistor.SetName("R1");
    series_resistor.SetValue(1e3);
    Core::Resistor load_resistor;
    load_resistor.SetName("Rload");
    load_resistor.SetValue(100e3);
    Core::Diode d_pos(model.Type);
    d_pos.SetName("D1");
    d_pos.SetModel(model);
    Core::Diode d_neg(model.Type);
    d_neg.SetName("D2");
    d_neg.SetModel(model);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(series_resistor, {1, 2});
    circuit.Add(load_resistor, {2, 0});
    circuit.Add(d_pos, {2, 0});
    circuit.Add(d_neg, {0, 2});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, NOMINAL_TEMPERATURE_CELSIUS, false);
    REQUIRE(run.Result.has_value());
    const double output_volts = run.Result->NodeVoltages[2];
    REQUIRE(std::isfinite(output_volts));
    return output_volts;
}

void Check1N270ForwardAndReverseSweep(Core::SimulationBackend &backend, const Core::DiodeModel &model) {
    const std::array<double, 5> currents = {10e-6, 100e-6, 1e-3, 10e-3, 0.2};
    std::array<double, 5> voltages{};
    for (std::size_t i = 0; i < currents.size(); ++i) {
        voltages[i] = MeasureDiodeForwardVoltage(backend, model, currents[i]);
    }
    CAPTURE(backend.GetName(), voltages[0], voltages[1], voltages[2], voltages[3], voltages[4]);
    CHECK(voltages[0] > 0.10);
    CHECK(voltages[0] < 0.20);
    CHECK(voltages[1] > 0.20);
    CHECK(voltages[1] < 0.28);
    CHECK(voltages[2] > 0.28);
    CHECK(voltages[2] < 0.36);
    CHECK(voltages[3] > 0.40);
    CHECK(voltages[3] < 0.50);
    CHECK(voltages[4] <= 1.0);
    for (std::size_t i = 1; i < voltages.size(); ++i) {
        CHECK(voltages[i] > voltages[i - 1]);
    }

    const double ir_50v = MeasureDiodeReverseCurrent(backend, model, 50.0);
    CAPTURE(backend.GetName(), ir_50v);
    CHECK(ir_50v < 0.0);
    CHECK(std::abs(ir_50v) <= 100e-6);
}

/**
 * @struct  BJTOperatingPointReading
 * @brief   Collector current, base-emitter voltage, collector-emitter voltage, and DC gain measured at one bias point.
 */
struct BJTOperatingPointReading {
    double CollectorCurrent = 0.0;
    double BaseEmitterVoltage = 0.0;
    double CollectorEmitterVoltage = 0.0;
    double ForwardGain = 0.0;
};

/**
 * @struct  SplitLoadReading
 * @brief   Collector, emitter, and base node voltages measured in a split-load phase splitter.
 */
struct SplitLoadReading {
    double CollectorVoltage = 0.0;
    double EmitterVoltage = 0.0;
    double BaseVoltage = 0.0;
};

BJTOperatingPointReading MeasureNPNBiasPoint(Core::SimulationBackend &backend,
                                             const Core::BJTModel &model,
                                             const double vce_volts,
                                             const double ib_amps) {
    Core::VoltageSource vce;
    vce.SetName("Vce");
    vce.SetValue(vce_volts);
    Core::CurrentSource ib;
    ib.SetName("Ib");
    ib.SetValue(ib_amps);
    Core::BJT q1(Core::ComponentType::NPN);
    q1.SetName("Q1");
    q1.SetModel(model);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(vce, {1, 0});
    // Current flows from node 0 to node 2 inside the source, feeding base current into Q1
    circuit.Add(ib, {0, 2});
    circuit.Add(q1, {1, 2, 0});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, NOMINAL_TEMPERATURE_CELSIUS, false);
    REQUIRE(run.Result.has_value());
    const double ic = CurrentOf(*run.Result, "Q1.C");
    const double vbe = run.Result->NodeVoltages[2];
    const double vce_measured = run.Result->NodeVoltages[1];
    REQUIRE(std::isfinite(ic));
    REQUIRE(std::isfinite(vbe));
    REQUIRE(std::isfinite(vce_measured));
    return {.CollectorCurrent = ic,
            .BaseEmitterVoltage = vbe,
            .CollectorEmitterVoltage = vce_measured,
            .ForwardGain = ic / ib_amps};
}

double MeasureNPNSaturationVoltage(Core::SimulationBackend &backend,
                                   const Core::BJTModel &model,
                                   const double ic_amps,
                                   const double ib_amps) {
    Core::CurrentSource ic_source;
    ic_source.SetName("Ic");
    ic_source.SetValue(ic_amps);
    Core::CurrentSource ib_source;
    ib_source.SetName("Ib");
    ib_source.SetValue(ib_amps);
    Core::BJT q1(Core::ComponentType::NPN);
    q1.SetName("Q1");
    q1.SetModel(model);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(ic_source, {0, 1});
    circuit.Add(ib_source, {0, 2});
    circuit.Add(q1, {1, 2, 0});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, NOMINAL_TEMPERATURE_CELSIUS, false);
    REQUIRE(run.Result.has_value());
    const double vce_sat = run.Result->NodeVoltages[1];
    REQUIRE(std::isfinite(vce_sat));
    return vce_sat;
}

double MeasureNPNEmitterFollowerOutput(Core::SimulationBackend &backend,
                                       const Core::BJTModel &model,
                                       const double base_volts) {
    Core::VCC supply;
    supply.SetName("Vcc");
    supply.SetValue(9.0);
    Core::VoltageSource base_bias;
    base_bias.SetName("Vb");
    base_bias.SetValue(base_volts);
    Core::BJT transistor(Core::ComponentType::NPN);
    transistor.SetName("Q1");
    transistor.SetModel(model);
    Core::Resistor emitter_load;
    emitter_load.SetName("Re");
    emitter_load.SetValue(10e3);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(base_bias, {2, 0});
    circuit.Add(transistor, {1, 2, 3});
    circuit.Add(emitter_load, {3, 0});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, NOMINAL_TEMPERATURE_CELSIUS, false);
    REQUIRE(run.Result.has_value());
    const double emitter_volts = run.Result->NodeVoltages[3];
    REQUIRE(std::isfinite(emitter_volts));
    return emitter_volts;
}

SplitLoadReading
MeasureNPNPhaseSplitter(Core::SimulationBackend &backend, const Core::BJTModel &model, const double base_volts) {
    Core::VCC supply;
    supply.SetName("Vcc");
    supply.SetValue(9.0);
    Core::VoltageSource base_bias;
    base_bias.SetName("Vb");
    base_bias.SetValue(base_volts);
    Core::Resistor collector_load;
    collector_load.SetName("Rc");
    collector_load.SetValue(4.7e3);
    Core::Resistor emitter_load;
    emitter_load.SetName("Re");
    emitter_load.SetValue(4.7e3);
    Core::BJT transistor(Core::ComponentType::NPN);
    transistor.SetName("Q1");
    transistor.SetModel(model);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(base_bias, {2, 0});
    circuit.Add(collector_load, {1, 3});
    circuit.Add(transistor, {3, 2, 4});
    circuit.Add(emitter_load, {4, 0});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, NOMINAL_TEMPERATURE_CELSIUS, false);
    REQUIRE(run.Result.has_value());
    const double vc = run.Result->NodeVoltages[3];
    const double ve = run.Result->NodeVoltages[4];
    const double vb = run.Result->NodeVoltages[2];
    REQUIRE(std::isfinite(vc));
    REQUIRE(std::isfinite(ve));
    REQUIRE(std::isfinite(vb));
    return {.CollectorVoltage = vc, .EmitterVoltage = ve, .BaseVoltage = vb};
}

} // namespace

TEST_CASE("Pedal op-amp models are present, valid, and solve a unity follower in Nodalys", "[pedal_catalog]") {
    Core::NodalysBackend backend;
    for (const std::string_view name : PEDAL_OP_AMPS) {
        const Core::OpAmpModel *model = Core::FindOpAmpModel(Core::ComponentType::OP_AMP, name);
        REQUIRE(model != nullptr);
        CHECK(Core::OpAmp::IsValidParameters(model->Parameters));

        Core::VoltageSource input;
        input.SetName("Vin1");
        input.SetValue(0.5);
        Core::OpAmp amplifier;
        amplifier.SetName("U1");
        amplifier.SetModel(*model);
        Core::VCC positive;
        positive.SetName("Vpos");
        positive.SetValue(9.0);
        Core::VCC negative;
        negative.SetName("Vneg");
        negative.SetValue(-9.0);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(input, {1, 0});
        // OpAmp terminal order: out, in+, in-, V+, V-
        circuit.Add(amplifier, {2, 1, 2, 3, 4});
        circuit.Add(positive, {3});
        circuit.Add(negative, {4});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        CHECK_THAT(run.Result->NodeVoltages[2], WithinAbs(0.5, 0.05));
    }
}

TEST_CASE("Pedal NPN BJT models are present, valid, and conduct as emitter followers in Nodalys", "[pedal_catalog]") {
    Core::NodalysBackend backend;
    for (const std::string_view name : PEDAL_BJTS) {
        const Core::BJTModel *model = Core::FindBJTModel(Core::ComponentType::NPN, name);
        REQUIRE(model != nullptr);
        CHECK(Core::BJT::IsValidParameters(model->Parameters));

        Core::VCC supply;
        supply.SetName("Vcc");
        supply.SetValue(9.0);
        Core::VoltageSource base_bias;
        base_bias.SetName("Vb");
        base_bias.SetValue(4.5);
        Core::BJT transistor(Core::ComponentType::NPN);
        transistor.SetName("Q1");
        transistor.SetModel(*model);
        Core::Resistor emitter_load;
        emitter_load.SetName("Re");
        emitter_load.SetValue(10e3);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(supply, {1});
        circuit.Add(base_bias, {2, 0});
        circuit.Add(transistor, {1, 2, 3});
        circuit.Add(emitter_load, {3, 0});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        // Emitter sits roughly one Vbe below the 4.5 V base bias
        CHECK(run.Result->NodeVoltages[3] > 3.5);
        CHECK(run.Result->NodeVoltages[3] < 4.2);
    }
}

TEST_CASE("Pedal PNP BJT models are present, valid, refuse cross-type lookup, and conduct as emitter followers in "
          "Nodalys",
          "[pedal_catalog]") {
    Core::NodalysBackend backend;
    CHECK(Core::FindBJTModel(Core::ComponentType::PNP, "2SC2240") == nullptr);
    CHECK(Core::FindBJTModel(Core::ComponentType::PNP, "2SC1815") == nullptr);
    for (const std::string_view name : PEDAL_PNP_BJTS) {
        CAPTURE(name);
        CHECK(Core::FindBJTModel(Core::ComponentType::NPN, name) == nullptr);
        const Core::BJTModel *model = Core::FindBJTModel(Core::ComponentType::PNP, name);
        REQUIRE(model != nullptr);
        CHECK(Core::BJT::IsValidParameters(model->Parameters));

        Core::VCC supply;
        supply.SetName("Vcc");
        supply.SetValue(9.0);
        Core::VoltageSource base_bias;
        base_bias.SetName("Vb");
        base_bias.SetValue(4.5);
        Core::BJT transistor(Core::ComponentType::PNP);
        transistor.SetName("Q1");
        transistor.SetModel(*model);
        Core::Resistor emitter_load;
        emitter_load.SetName("Re");
        emitter_load.SetValue(10e3);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(supply, {1});
        circuit.Add(base_bias, {2, 0});
        circuit.Add(emitter_load, {1, 3});
        // BJT terminal order: collector, base, emitter
        circuit.Add(transistor, {0, 2, 3});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        // Emitter sits roughly one Vbe above the 4.5 V base bias
        CHECK(run.Result->NodeVoltages[3] > 4.8);
        CHECK(run.Result->NodeVoltages[3] < 5.5);
    }
}

TEST_CASE("The 2SK30A JFET and 1N5817 Schottky models are present, valid, and simulate in Nodalys", "[pedal_catalog]") {
    const Core::JFETModel *jfet_model = Core::FindJFETModel(Core::ComponentType::NJF, "2SK30A");
    REQUIRE(jfet_model != nullptr);
    CHECK(Core::JFET::IsValidParameters(jfet_model->Parameters));

    const Core::DiodeModel *diode_model = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N5817");
    REQUIRE(diode_model != nullptr);
    CHECK(Core::Diode::IsValidParameters(diode_model->Parameters));

    Core::NodalysBackend backend;
    // Reverse-polarity protection style series 1N5817 on a 9 V supply feeding a 1 kOhm load
    Core::VoltageSource supply;
    supply.SetName("Vbat");
    supply.SetValue(9.0);
    Core::Diode protection(Core::ComponentType::DIODE);
    protection.SetName("D1");
    protection.SetModel(*diode_model);
    Core::Resistor load;
    load.SetName("Rload");
    load.SetValue(1e3);
    Core::Ground ground;

    Core::Circuit diode_circuit;
    diode_circuit.Add(supply, {1, 0});
    diode_circuit.Add(protection, {1, 2});
    diode_circuit.Add(load, {2, 0});
    diode_circuit.Add(ground, {0});

    const Core::OperatingPointRun diode_run = backend.RunOperatingPoint(diode_circuit, std::nullopt, false);
    REQUIRE(diode_run.Result.has_value());
    CHECK(diode_run.Result->NodeVoltages[2] > 8.5);
    CHECK(diode_run.Result->NodeVoltages[2] < 8.9);

    // Self-biased 2SK30A stage on 9 V
    Core::VCC vcc;
    vcc.SetName("Vcc");
    vcc.SetValue(9.0);
    Core::JFET jfet(Core::ComponentType::NJF);
    jfet.SetName("Q1");
    jfet.SetModel(*jfet_model);
    Core::Resistor drain_res;
    drain_res.SetName("Rd");
    drain_res.SetValue(2.2e3);
    Core::Resistor source_res;
    source_res.SetName("Rs");
    source_res.SetValue(1e3);
    Core::Resistor gate_res;
    gate_res.SetName("Rg");
    gate_res.SetValue(1e6);

    Core::Circuit jfet_circuit;
    jfet_circuit.Add(vcc, {1});
    jfet_circuit.Add(drain_res, {1, 2});
    jfet_circuit.Add(jfet, {2, 3, 4});
    jfet_circuit.Add(source_res, {4, 0});
    jfet_circuit.Add(gate_res, {3, 0});
    jfet_circuit.Add(ground, {0});

    const Core::OperatingPointRun jfet_run = backend.RunOperatingPoint(jfet_circuit, std::nullopt, false);
    REQUIRE(jfet_run.Result.has_value());
    CHECK(jfet_run.Result->NodeVoltages[2] > jfet_run.Result->NodeVoltages[4]);
    CHECK(jfet_run.Result->NodeVoltages[4] > 0.2);
}

TEST_CASE("Pedal diode, Zener, BJT, and JFET models preserve catalog ratings and JSON round-trip", "[pedal_catalog]") {
    const Core::DiodeModel *d1n34a = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N34A");
    const Core::DiodeModel *bat41 = Core::FindDiodeModel(Core::ComponentType::DIODE, "BAT41");
    const Core::DiodeModel *z18v = Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "18V");
    const Core::BJTModel *q2n5089 = Core::FindBJTModel(Core::ComponentType::NPN, "2N5089");
    const Core::BJTModel *q2n5087 = Core::FindBJTModel(Core::ComponentType::PNP, "2N5087");
    const Core::JFETModel *j2n5952 = Core::FindJFETModel(Core::ComponentType::NJF, "2N5952");
    REQUIRE(d1n34a != nullptr);
    REQUIRE(bat41 != nullptr);
    REQUIRE(z18v != nullptr);
    REQUIRE(q2n5089 != nullptr);
    REQUIRE(q2n5087 != nullptr);
    REQUIRE(j2n5952 != nullptr);

    // Cross-type lookup rejects mismatched parts
    CHECK(Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "1N34A") == nullptr);
    CHECK(Core::FindDiodeModel(Core::ComponentType::DIODE, "18V") == nullptr);
    CHECK(Core::FindBJTModel(Core::ComponentType::PNP, "2N5089") == nullptr);
    CHECK(Core::FindBJTModel(Core::ComponentType::NPN, "2N5087") == nullptr);
    CHECK(Core::FindJFETModel(Core::ComponentType::PJF, "2N5952") == nullptr);

    // Datasheet validity and ratings
    CHECK(Core::Diode::IsValidParameters(d1n34a->Parameters));
    CHECK(d1n34a->Parameters.BreakdownVoltage == 60.0);
    CHECK(d1n34a->Parameters.MaxForwardCurrent == 0.05);
    CHECK(d1n34a->Parameters.MaxPower == 0.08);
    CHECK(Core::Diode::IsValidParameters(bat41->Parameters));
    CHECK(bat41->Parameters.BreakdownVoltage == 100.0);
    CHECK(bat41->Parameters.MaxForwardCurrent == 0.1);
    CHECK(bat41->Parameters.MaxPower == 0.4);
    CHECK(Core::Diode::IsValidParameters(z18v->Parameters));
    CHECK(z18v->Parameters.BreakdownVoltage == 18.0);
    CHECK(z18v->Parameters.MaxPower == 1.0);
    CHECK(Core::BJT::IsValidParameters(q2n5089->Parameters));
    CHECK(q2n5089->Parameters.MaxCollectorEmitterVoltage == 25.0);
    CHECK(q2n5089->Parameters.MaxCollectorCurrent == 0.05);
    CHECK(q2n5089->Parameters.MaxPower == 0.625);
    CHECK(Core::BJT::IsValidParameters(q2n5087->Parameters));
    CHECK(q2n5087->Parameters.MaxCollectorEmitterVoltage == 50.0);
    CHECK(q2n5087->Parameters.MaxCollectorCurrent == 0.05);
    CHECK(q2n5087->Parameters.MaxPower == 0.625);
    CHECK(Core::JFET::IsValidParameters(j2n5952->Parameters));
    CHECK(j2n5952->Parameters.MaxDrainSourceVoltage == 25.0);
    CHECK(j2n5952->Parameters.MaxPower == 0.31);

    // Schematic JSON round-trip preserves all six model selections
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::DIODE, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("D1");
    static_cast<Core::Diode &>(elements.back()->GetComponent()).SetModel(*d1n34a);
    elements.push_back(GUI::CreateElement(Core::ComponentType::DIODE, {4, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("D2");
    static_cast<Core::Diode &>(elements.back()->GetComponent()).SetModel(*bat41);
    elements.push_back(GUI::CreateElement(Core::ComponentType::ZENER_DIODE, {8, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("DZ1");
    static_cast<Core::Diode &>(elements.back()->GetComponent()).SetModel(*z18v);
    elements.push_back(GUI::CreateElement(Core::ComponentType::NPN, {12, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("Q1");
    static_cast<Core::BJT &>(elements.back()->GetComponent()).SetModel(*q2n5089);
    elements.push_back(GUI::CreateElement(Core::ComponentType::PNP, {16, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("Q2");
    static_cast<Core::BJT &>(elements.back()->GetComponent()).SetModel(*q2n5087);
    elements.push_back(GUI::CreateElement(Core::ComponentType::NJF, {20, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("J1");
    static_cast<Core::JFET &>(elements.back()->GetComponent()).SetModel(*j2n5952);

    const std::string json = GUI::SaveSchematic(elements, {}, {}, {});
    const auto loaded = GUI::LoadSchematic(json);
    REQUIRE(loaded.has_value());
    CAPTURE(loaded->Warnings);
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 6);
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[0]->GetComponent()).GetModelName())
          == "1N34A");
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[1]->GetComponent()).GetModelName())
          == "BAT41");
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[2]->GetComponent()).GetModelName())
          == "18V");
    CHECK(std::string_view(static_cast<const Core::BJT &>(loaded->Elements[3]->GetComponent()).GetModelName())
          == "2N5089");
    CHECK(std::string_view(static_cast<const Core::BJT &>(loaded->Elements[4]->GetComponent()).GetModelName())
          == "2N5087");
    CHECK(std::string_view(static_cast<const Core::JFET &>(loaded->Elements[5]->GetComponent()).GetModelName())
          == "2N5952");
}

TEST_CASE("1N34A, BAT41, and 18V Zener match datasheet forward drops and breakdown voltage in Nodalys",
          "[pedal_catalog]") {
    Core::NodalysBackend backend;
    const Core::DiodeModel *d1n4148 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4148");
    const Core::DiodeModel *d1n34a = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N34A");
    const Core::DiodeModel *bat41 = Core::FindDiodeModel(Core::ComponentType::DIODE, "BAT41");
    const Core::DiodeModel *z18v = Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "18V");
    REQUIRE(d1n4148 != nullptr);
    REQUIRE(d1n34a != nullptr);
    REQUIRE(bat41 != nullptr);
    REQUIRE(z18v != nullptr);

    const double vf_1n4148_1ma = MeasureDiodeForwardVoltage(backend, *d1n4148, 1e-3);
    const double vf_1n34a_1ma = MeasureDiodeForwardVoltage(backend, *d1n34a, 1e-3);
    const double vf_1n34a_5ma = MeasureDiodeForwardVoltage(backend, *d1n34a, 5e-3);
    const double vf_bat41_1ma = MeasureDiodeForwardVoltage(backend, *bat41, 1e-3);
    const double vf_bat41_200ma = MeasureDiodeForwardVoltage(backend, *bat41, 0.2);

    CAPTURE(vf_1n4148_1ma, vf_1n34a_1ma, vf_1n34a_5ma, vf_bat41_1ma, vf_bat41_200ma);
    CHECK(vf_1n34a_1ma > 0.25);
    CHECK(vf_1n34a_1ma < 0.38);
    CHECK(vf_1n34a_1ma < vf_1n4148_1ma);
    CHECK(vf_1n34a_5ma > 0.50);
    CHECK(vf_1n34a_5ma < 0.70);

    CHECK(vf_bat41_1ma > 0.25);
    CHECK(vf_bat41_1ma < 0.45);
    CHECK(vf_bat41_1ma < vf_1n4148_1ma);
    CHECK(vf_bat41_200ma < 1.0);

    // 18V Zener driven in reverse breakdown at 5 mA regulates cleanly around 18 V
    Core::CurrentSource iz_source;
    iz_source.SetName("Iz");
    iz_source.SetValue(5e-3);
    Core::Diode zener(Core::ComponentType::ZENER_DIODE);
    zener.SetName("DZ1");
    zener.SetModel(*z18v);
    Core::Ground ground;

    Core::Circuit zener_circuit;
    zener_circuit.Add(iz_source, {0, 1});
    // Anode at ground, cathode at node 1 so positive source current reverse-biases the Zener
    zener_circuit.Add(zener, {0, 1});
    zener_circuit.Add(ground, {0});

    const Core::OperatingPointRun zener_run = backend.RunOperatingPoint(zener_circuit, std::nullopt, false);
    REQUIRE(zener_run.Result.has_value());
    const double vz_5ma = zener_run.Result->NodeVoltages[1];
    CAPTURE(vz_5ma);
    CHECK_THAT(vz_5ma, WithinAbs(18.0, 0.25));
}

TEST_CASE("2N5089, 2N5087, and 2N5952 match datasheet gain, IDSS, and pinch-off in Nodalys", "[pedal_catalog]") {
    Core::NodalysBackend backend;
    const Core::BJTModel *q2n5089 = Core::FindBJTModel(Core::ComponentType::NPN, "2N5089");
    const Core::BJTModel *q2n5087 = Core::FindBJTModel(Core::ComponentType::PNP, "2N5087");
    const Core::JFETModel *j2n5952 = Core::FindJFETModel(Core::ComponentType::NJF, "2N5952");
    REQUIRE(q2n5089 != nullptr);
    REQUIRE(q2n5087 != nullptr);
    REQUIRE(j2n5952 != nullptr);

    // 2N5089 NPN at IC ~ 1 mA, VCE = 5 V via a 1.35 uA base current source
    {
        Core::VoltageSource vce;
        vce.SetName("Vce");
        vce.SetValue(5.0);
        Core::CurrentSource ib;
        ib.SetName("Ib");
        ib.SetValue(1.35e-6);
        Core::BJT q1(Core::ComponentType::NPN);
        q1.SetName("Q1");
        q1.SetModel(*q2n5089);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(vce, {1, 0});
        circuit.Add(ib, {0, 2});
        circuit.Add(q1, {1, 2, 0});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        const double ic = CurrentOf(*run.Result, "Q1.C");
        const double hfe = ic / 1.35e-6;
        CAPTURE(ic, hfe);
        CHECK(ic > 0.5e-3);
        CHECK(ic < 2.0e-3);
        CHECK(hfe >= 450.0);
        CHECK(hfe <= 1800.0);
    }

    // 2N5087 PNP at IC ~ 1 mA, VCE = -5 V via a 2.2 uA base current drawn out of the base
    {
        Core::VoltageSource vce;
        vce.SetName("Vce");
        vce.SetValue(5.0);
        Core::CurrentSource ib;
        ib.SetName("Ib");
        ib.SetValue(2.2e-6);
        Core::BJT q1(Core::ComponentType::PNP);
        q1.SetName("Q1");
        q1.SetModel(*q2n5087);
        Core::Ground ground;

        Core::Circuit circuit;
        // Emitter at +5 V (node 1), collector at ground (node 0), current pulled from base (node 2) to ground
        circuit.Add(vce, {1, 0});
        circuit.Add(ib, {2, 0});
        circuit.Add(q1, {0, 2, 1});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        const double ic = -CurrentOf(*run.Result, "Q1.C");
        const double hfe = ic / 2.2e-6;
        CAPTURE(ic, hfe);
        CHECK(ic > 0.5e-3);
        CHECK(ic < 2.0e-3);
        CHECK(hfe >= 250.0);
        CHECK(hfe <= 800.0);
    }

    // 2N5952 IDSS at VGS = 0 V, VDS = 10 V and pinch-off at VGS = -3.0 V < VTO (-2.3 V)
    {
        Core::VoltageSource vdd;
        vdd.SetName("Vdd");
        vdd.SetValue(10.0);
        Core::JFET jfet(Core::ComponentType::NJF);
        jfet.SetName("J1");
        jfet.SetModel(*j2n5952);
        Core::Ground ground;

        Core::Circuit idss_circuit;
        idss_circuit.Add(vdd, {1, 0});
        idss_circuit.Add(jfet, {1, 0, 0});
        idss_circuit.Add(ground, {0});

        const Core::OperatingPointRun idss_run = backend.RunOperatingPoint(idss_circuit, std::nullopt, false);
        REQUIRE(idss_run.Result.has_value());
        const double idss = CurrentOf(*idss_run.Result, "J1.D");
        CAPTURE(idss);
        CHECK(idss > 4.0e-3);
        CHECK(idss < 8.0e-3);

        Core::VoltageSource vgs;
        vgs.SetName("Vgs");
        vgs.SetValue(-3.0);
        Core::Circuit pinchoff_circuit;
        pinchoff_circuit.Add(vdd, {1, 0});
        pinchoff_circuit.Add(vgs, {2, 0});
        pinchoff_circuit.Add(jfet, {1, 2, 0});
        pinchoff_circuit.Add(ground, {0});

        const Core::OperatingPointRun pinchoff_run = backend.RunOperatingPoint(pinchoff_circuit, std::nullopt, false);
        REQUIRE(pinchoff_run.Result.has_value());
        const double id_off = CurrentOf(*pinchoff_run.Result, "J1.D");
        CAPTURE(id_off);
        CHECK(std::abs(id_off) < 1e-9);
    }
}

TEST_CASE("1N270 germanium model preserves catalog ratings, defaults, JSON round-trip, BOM, and netlist export",
          "[pedal_catalog]") {
    const Core::DiodeModel *d1n270 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N270");
    const Core::DiodeModel *d1n4148 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4148");
    const Core::DiodeModel *d1n34a = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N34A");
    const Core::DiodeModel *bat41 = Core::FindDiodeModel(Core::ComponentType::DIODE, "BAT41");
    REQUIRE(d1n270 != nullptr);
    REQUIRE(d1n4148 != nullptr);
    REQUIRE(d1n34a != nullptr);
    REQUIRE(bat41 != nullptr);

    // Default diode and existing germanium/Schottky presets remain unchanged
    CHECK(std::string_view(Core::GetDiodeModels(Core::ComponentType::DIODE).front().Name) == "1N4148");
    CHECK(d1n34a->Parameters.SaturationCurrent == 2.6e-6);
    CHECK(d1n34a->Parameters.SeriesResistance == 65.0);
    CHECK(bat41->Parameters.SaturationCurrent == 1e-8);
    CHECK(bat41->Parameters.SeriesResistance == 2.5);

    // Cross-type lookups reject mismatched diode kinds
    CHECK(Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "1N270") == nullptr);
    CHECK(Core::FindDiodeModel(Core::ComponentType::LED, "1N270") == nullptr);

    // Catalog identity and datasheet ratings
    CHECK(std::string_view(d1n270->SpiceName) == "D1N270");
    CHECK(d1n270->Type == Core::ComponentType::DIODE);
    CHECK(d1n270->Color == Core::LEDColor::NONE);
    CHECK(Core::Diode::IsValidParameters(d1n270->Parameters));
    CHECK(d1n270->Parameters.BreakdownVoltage == 100.0);
    CHECK(d1n270->Parameters.BreakdownCurrent == 1e-3);
    CHECK(d1n270->Parameters.JunctionCapacitance == 0.8e-12);
    CHECK(d1n270->Parameters.JunctionPotential == 0.3);
    CHECK(d1n270->Parameters.MaxForwardCurrent == 0.04);
    CHECK(d1n270->Parameters.MaxPower == 0.08);

    // Editor element creation, JSON round-trip, and BOM identity
    GUI::Schematic schematic;
    std::unique_ptr<GUI::UIElement> element = GUI::CreateElement(Core::ComponentType::DIODE, {0, 0}, GUI::Rotation::R0);
    element->GetComponent().SetName("D1");
    static_cast<Core::Diode &>(element->GetComponent()).SetModel(*d1n270);
    schematic.AddElement(std::move(element));

    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Quantity == 1);
    CHECK(rows[0].ValueOrModel == "1N270");

    const std::string json = GUI::SaveSchematic(schematic.GetElements(), {}, {}, {});
    const auto loaded = GUI::LoadSchematic(json);
    REQUIRE(loaded.has_value());
    CAPTURE(loaded->Warnings);
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 1);
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[0]->GetComponent()).GetModelName())
          == "1N270");

    // SPICE netlist export emits the D1N270 model card
    Core::Circuit circuit;
    Core::Diode diode(Core::ComponentType::DIODE);
    diode.SetName("D1");
    diode.SetModel(*d1n270);
    Core::Ground ground;
    circuit.Add(diode, {1, 0});
    circuit.Add(ground, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".model D1N270 D(") != std::string::npos);
}

TEST_CASE("1N270 matches low-current I-V curve, datasheet bounds, and antiparallel clipping in Nodalys and ngspice",
          "[pedal_catalog]") {
    const Core::DiodeModel *d1n270 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N270");
    const Core::DiodeModel *d1n34a = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N34A");
    const Core::DiodeModel *d1n4148 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4148");
    REQUIRE(d1n270 != nullptr);
    REQUIRE(d1n34a != nullptr);
    REQUIRE(d1n4148 != nullptr);

    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;

    Check1N270ForwardAndReverseSweep(nodalys, *d1n270);
    Check1N270ForwardAndReverseSweep(ngspice, *d1n270);

    for (const double current : {10e-6, 100e-6, 1e-3, 10e-3, 0.2}) {
        const double vf_nodalys = MeasureDiodeForwardVoltage(nodalys, *d1n270, current);
        const double vf_ngspice = MeasureDiodeForwardVoltage(ngspice, *d1n270, current);
        CAPTURE(current, vf_nodalys, vf_ngspice);
        CHECK_THAT(vf_nodalys, WithinAbs(vf_ngspice, 1e-3));
    }

    const double ir_nodalys = MeasureDiodeReverseCurrent(nodalys, *d1n270, 50.0);
    const double ir_ngspice = MeasureDiodeReverseCurrent(ngspice, *d1n270, 50.0);
    CAPTURE(ir_nodalys, ir_ngspice);
    CHECK_THAT(ir_nodalys, WithinAbs(ir_ngspice, 1e-7));

    // Antiparallel clipper driven through 1 kOhm into a 100 kOhm load
    const std::array<double, 4> magnitudes = {0.2, 0.5, 1.0, 3.0};
    for (const double vin : magnitudes) {
        const double vpos_nodalys = MeasureClipperOutput(nodalys, *d1n270, vin);
        const double vneg_nodalys = MeasureClipperOutput(nodalys, *d1n270, -vin);
        const double vpos_ngspice = MeasureClipperOutput(ngspice, *d1n270, vin);
        const double vneg_ngspice = MeasureClipperOutput(ngspice, *d1n270, -vin);
        const double vpos_1n34a = MeasureClipperOutput(nodalys, *d1n34a, vin);
        const double vpos_1n4148 = MeasureClipperOutput(nodalys, *d1n4148, vin);
        CAPTURE(vin, vpos_nodalys, vneg_nodalys, vpos_ngspice, vneg_ngspice, vpos_1n34a, vpos_1n4148);

        CHECK(vpos_nodalys > 0.0);
        CHECK(vneg_nodalys < 0.0);
        CHECK(vpos_nodalys < vin);
        CHECK_THAT(vpos_nodalys + vneg_nodalys, WithinAbs(0.0, 1e-5));
        CHECK_THAT(vpos_nodalys, WithinAbs(vpos_ngspice, 1e-3));
        CHECK_THAT(vneg_nodalys, WithinAbs(vneg_ngspice, 1e-3));
        CHECK(vpos_nodalys < vpos_1n4148);
        if (vin <= 1.0) {
            // Lower IS than 1N34A gives a slightly higher knee at light drive
            CHECK(vpos_nodalys > vpos_1n34a);
        } else {
            // Gold-bonded RS (2 Ohm) stays well below point-contact 1N34A (65 Ohm) at hard drive
            CHECK(vpos_nodalys < vpos_1n34a);
        }
    }
    CHECK_THAT(MeasureClipperOutput(nodalys, *d1n270, 0.0), WithinAbs(0.0, 1e-6));
    CHECK_THAT(MeasureClipperOutput(ngspice, *d1n270, 0.0), WithinAbs(0.0, 1e-6));
}

TEST_CASE("2SC1849 NPN audio model preserves catalog ratings, defaults, JSON round-trip, BOM, and netlist export",
          "[pedal_catalog]") {
    const Core::BJTModel *q2sc1849 = Core::FindBJTModel(Core::ComponentType::NPN, "2SC1849");
    const Core::BJTModel *q2n3904 = Core::FindBJTModel(Core::ComponentType::NPN, "2N3904");
    const Core::BJTModel *q2sc1815 = Core::FindBJTModel(Core::ComponentType::NPN, "2SC1815");
    REQUIRE(q2sc1849 != nullptr);
    REQUIRE(q2n3904 != nullptr);
    REQUIRE(q2sc1815 != nullptr);

    // Default NPN model and existing audio NPN preset remain unchanged
    CHECK(std::string_view(Core::GetBJTModels(Core::ComponentType::NPN).front().Name) == "2N3904");
    CHECK(q2n3904->Parameters.ForwardBeta == 416.4);
    CHECK(q2sc1815->Parameters.ForwardBeta == 260.0);

    // Cross-type lookup rejects PNP lookup for an NPN part
    CHECK(Core::FindBJTModel(Core::ComponentType::PNP, "2SC1849") == nullptr);

    // Catalog identity and datasheet ratings
    CHECK(std::string_view(q2sc1849->SpiceName) == "Q2SC1849");
    CHECK(q2sc1849->Type == Core::ComponentType::NPN);
    CHECK(Core::BJT::IsValidParameters(q2sc1849->Parameters));
    CHECK(q2sc1849->Parameters.MaxCollectorEmitterVoltage == 25.0);
    CHECK(q2sc1849->Parameters.MaxCollectorCurrent == 0.1);
    CHECK(q2sc1849->Parameters.MaxPower == 0.35);

    // Editor element creation, JSON round-trip, and BOM identity
    GUI::Schematic schematic;
    std::unique_ptr<GUI::UIElement> element = GUI::CreateElement(Core::ComponentType::NPN, {0, 0}, GUI::Rotation::R0);
    element->GetComponent().SetName("Q1");
    static_cast<Core::BJT &>(element->GetComponent()).SetModel(*q2sc1849);
    schematic.AddElement(std::move(element));

    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Quantity == 1);
    CHECK(rows[0].ValueOrModel == "2SC1849");

    const std::string json = GUI::SaveSchematic(schematic.GetElements(), {}, {}, {});
    const auto loaded = GUI::LoadSchematic(json);
    REQUIRE(loaded.has_value());
    CAPTURE(loaded->Warnings);
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 1);
    CHECK(std::string_view(static_cast<const Core::BJT &>(loaded->Elements[0]->GetComponent()).GetModelName())
          == "2SC1849");

    // SPICE netlist export emits the Q2SC1849 model card
    Core::Circuit circuit;
    Core::BJT transistor(Core::ComponentType::NPN);
    transistor.SetName("Q1");
    transistor.SetModel(*q2sc1849);
    Core::Ground ground;
    circuit.Add(transistor, {1, 2, 0});
    circuit.Add(ground, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".model Q2SC1849 NPN(") != std::string::npos);
}

TEST_CASE("2SC1849 matches R-rank operating point, saturation, follower, and phase-splitter behavior in Nodalys and "
          "ngspice",
          "[pedal_catalog]") {
    const Core::BJTModel *q2sc1849 = Core::FindBJTModel(Core::ComponentType::NPN, "2SC1849");
    REQUIRE(q2sc1849 != nullptr);

    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;

    // R-rank datasheet test point: VCE = 6 V, IC ~ 2 mA driven by IB = 6.65 uA
    constexpr double TEST_VCE = 6.0;
    constexpr double TEST_IB = 6.65e-6;
    const BJTOperatingPointReading op_nodalys = MeasureNPNBiasPoint(nodalys, *q2sc1849, TEST_VCE, TEST_IB);
    const BJTOperatingPointReading op_ngspice = MeasureNPNBiasPoint(ngspice, *q2sc1849, TEST_VCE, TEST_IB);
    CAPTURE(op_nodalys.CollectorCurrent,
            op_nodalys.ForwardGain,
            op_nodalys.BaseEmitterVoltage,
            op_ngspice.CollectorCurrent,
            op_ngspice.ForwardGain,
            op_ngspice.BaseEmitterVoltage);

    for (const BJTOperatingPointReading &op : {op_nodalys, op_ngspice}) {
        CHECK(op.CollectorCurrent > 1.8e-3);
        CHECK(op.CollectorCurrent < 2.2e-3);
        CHECK(op.ForwardGain >= 210.0);
        CHECK(op.ForwardGain <= 420.0);
        CHECK(op.BaseEmitterVoltage > 0.60);
        CHECK(op.BaseEmitterVoltage < 0.72);
    }
    CHECK_THAT(op_nodalys.CollectorCurrent, WithinAbs(op_ngspice.CollectorCurrent, 1e-5));
    CHECK_THAT(op_nodalys.ForwardGain, WithinAbs(op_ngspice.ForwardGain, 1.5));
    CHECK_THAT(op_nodalys.BaseEmitterVoltage, WithinAbs(op_ngspice.BaseEmitterVoltage, 1e-3));

    // Saturation check: datasheet VCE(sat) <= 0.3 V at IC = 100 mA, IB = 10 mA
    const double vce_sat_nodalys = MeasureNPNSaturationVoltage(nodalys, *q2sc1849, 0.1, 0.01);
    const double vce_sat_ngspice = MeasureNPNSaturationVoltage(ngspice, *q2sc1849, 0.1, 0.01);
    CAPTURE(vce_sat_nodalys, vce_sat_ngspice);
    CHECK(vce_sat_nodalys > 0.0);
    CHECK(vce_sat_nodalys <= 0.3);
    CHECK(vce_sat_ngspice > 0.0);
    CHECK(vce_sat_ngspice <= 0.3);
    CHECK_THAT(vce_sat_nodalys, WithinAbs(vce_sat_ngspice, 2e-3));

    // Emitter follower transfer across 9 V rail
    const double ef_low_nodalys = MeasureNPNEmitterFollowerOutput(nodalys, *q2sc1849, 4.0);
    const double ef_mid_nodalys = MeasureNPNEmitterFollowerOutput(nodalys, *q2sc1849, 4.5);
    const double ef_high_nodalys = MeasureNPNEmitterFollowerOutput(nodalys, *q2sc1849, 5.0);
    const double ef_low_ngspice = MeasureNPNEmitterFollowerOutput(ngspice, *q2sc1849, 4.0);
    const double ef_mid_ngspice = MeasureNPNEmitterFollowerOutput(ngspice, *q2sc1849, 4.5);
    const double ef_high_ngspice = MeasureNPNEmitterFollowerOutput(ngspice, *q2sc1849, 5.0);
    CAPTURE(ef_low_nodalys, ef_mid_nodalys, ef_high_nodalys, ef_low_ngspice, ef_mid_ngspice, ef_high_ngspice);

    CHECK(ef_mid_nodalys > 3.7);
    CHECK(ef_mid_nodalys < 4.0);
    CHECK_THAT(ef_low_nodalys, WithinAbs(ef_low_ngspice, 1e-3));
    CHECK_THAT(ef_mid_nodalys, WithinAbs(ef_mid_ngspice, 1e-3));
    CHECK_THAT(ef_high_nodalys, WithinAbs(ef_high_ngspice, 1e-3));
    const double ef_gain_nodalys = (ef_high_nodalys - ef_low_nodalys) / 1.0;
    const double ef_gain_ngspice = (ef_high_ngspice - ef_low_ngspice) / 1.0;
    CAPTURE(ef_gain_nodalys, ef_gain_ngspice);
    CHECK(ef_gain_nodalys > 0.98);
    CHECK(ef_gain_nodalys < 1.0);
    CHECK_THAT(ef_gain_nodalys, WithinAbs(ef_gain_ngspice, 1e-3));

    // Split-load phase splitter (equal 4.7 kOhm collector and emitter loads on 9 V)
    const SplitLoadReading ps_low_nodalys = MeasureNPNPhaseSplitter(nodalys, *q2sc1849, 2.6);
    const SplitLoadReading ps_high_nodalys = MeasureNPNPhaseSplitter(nodalys, *q2sc1849, 3.0);
    const SplitLoadReading ps_low_ngspice = MeasureNPNPhaseSplitter(ngspice, *q2sc1849, 2.6);
    const SplitLoadReading ps_high_ngspice = MeasureNPNPhaseSplitter(ngspice, *q2sc1849, 3.0);
    const double c_gain_nodalys = (ps_high_nodalys.CollectorVoltage - ps_low_nodalys.CollectorVoltage) / 0.4;
    const double e_gain_nodalys = (ps_high_nodalys.EmitterVoltage - ps_low_nodalys.EmitterVoltage) / 0.4;
    const double c_gain_ngspice = (ps_high_ngspice.CollectorVoltage - ps_low_ngspice.CollectorVoltage) / 0.4;
    const double e_gain_ngspice = (ps_high_ngspice.EmitterVoltage - ps_low_ngspice.EmitterVoltage) / 0.4;
    CAPTURE(ps_low_nodalys.CollectorVoltage,
            ps_low_nodalys.EmitterVoltage,
            ps_high_nodalys.CollectorVoltage,
            ps_high_nodalys.EmitterVoltage,
            c_gain_nodalys,
            e_gain_nodalys,
            c_gain_ngspice,
            e_gain_ngspice);

    CHECK(ps_low_nodalys.CollectorVoltage > ps_low_nodalys.EmitterVoltage);
    CHECK(c_gain_nodalys < -0.95);
    CHECK(c_gain_nodalys > -1.0);
    CHECK(e_gain_nodalys > 0.95);
    CHECK(e_gain_nodalys < 1.0);
    CHECK_THAT(c_gain_nodalys + e_gain_nodalys, WithinAbs(0.0, 0.02));
    CHECK_THAT(ps_low_nodalys.CollectorVoltage, WithinAbs(ps_low_ngspice.CollectorVoltage, 1e-3));
    CHECK_THAT(ps_low_nodalys.EmitterVoltage, WithinAbs(ps_low_ngspice.EmitterVoltage, 1e-3));
    CHECK_THAT(ps_high_nodalys.CollectorVoltage, WithinAbs(ps_high_ngspice.CollectorVoltage, 1e-3));
    CHECK_THAT(ps_high_nodalys.EmitterVoltage, WithinAbs(ps_high_ngspice.EmitterVoltage, 1e-3));
}

TEST_CASE("1N914, 1N4001, 1N4002, and 1N4742A preserve catalog ratings, defaults, JSON round-trip, BOM, and netlist "
          "export",
          "[pedal_catalog]") {
    const Core::DiodeModel *d1n914 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N914");
    const Core::DiodeModel *d1n4001 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4001");
    const Core::DiodeModel *d1n4002 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4002");
    const Core::DiodeModel *d1n4007 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4007");
    const Core::DiodeModel *d1n4742a = Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "1N4742A");
    const Core::DiodeModel *z12v = Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "12V");
    REQUIRE(d1n914 != nullptr);
    REQUIRE(d1n4001 != nullptr);
    REQUIRE(d1n4002 != nullptr);
    REQUIRE(d1n4007 != nullptr);
    REQUIRE(d1n4742a != nullptr);
    REQUIRE(z12v != nullptr);

    // Defaults and existing 1N4007 and 12V presets remain unchanged
    CHECK(std::string_view(Core::GetDiodeModels(Core::ComponentType::DIODE).front().Name) == "1N4148");
    CHECK(std::string_view(Core::GetDiodeModels(Core::ComponentType::ZENER_DIODE).front().Name) == "5V1");
    CHECK(d1n4007->Parameters.BreakdownVoltage == 1000.0);
    CHECK(d1n4007->Parameters.BreakdownCurrent == 5e-6);
    CHECK(d1n4007->Parameters.MaxForwardCurrent == 1.0);
    CHECK(d1n4007->Parameters.MaxPower == 1.25);
    CHECK(z12v->Parameters.BreakdownVoltage == 12.0);
    CHECK(z12v->Parameters.BreakdownCurrent == 5e-3);
    CHECK(z12v->Parameters.MaxPower == 0.5);

    // Cross-type lookups reject mismatched diode kinds
    for (const Core::DiodeModel *rectifier : {d1n914, d1n4001, d1n4002}) {
        CHECK(Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, rectifier->Name) == nullptr);
        CHECK(Core::FindDiodeModel(Core::ComponentType::LED, rectifier->Name) == nullptr);
    }
    CHECK(Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4742A") == nullptr);
    CHECK(Core::FindDiodeModel(Core::ComponentType::LED, "1N4742A") == nullptr);

    // Catalog identity and datasheet ratings
    CHECK(std::string_view(d1n914->SpiceName) == "D1N914");
    CHECK(d1n914->Type == Core::ComponentType::DIODE);
    CHECK(d1n914->Color == Core::LEDColor::NONE);
    CHECK(Core::Diode::IsValidParameters(d1n914->Parameters));
    CHECK(d1n914->Parameters.BreakdownVoltage == 100.0);
    CHECK(d1n914->Parameters.BreakdownCurrent == 100e-6);
    CHECK(d1n914->Parameters.MaxForwardCurrent == 0.2);
    CHECK(d1n914->Parameters.MaxPower == 0.5);

    CHECK(std::string_view(d1n4001->SpiceName) == "D1N4001");
    CHECK(Core::Diode::IsValidParameters(d1n4001->Parameters));
    CHECK(d1n4001->Parameters.BreakdownVoltage == 50.0);
    CHECK(d1n4001->Parameters.BreakdownCurrent == 5e-6);
    CHECK(d1n4001->Parameters.MaxForwardCurrent == 1.0);
    CHECK(d1n4001->Parameters.MaxPower == 1.25);

    CHECK(std::string_view(d1n4002->SpiceName) == "D1N4002");
    CHECK(Core::Diode::IsValidParameters(d1n4002->Parameters));
    CHECK(d1n4002->Parameters.BreakdownVoltage == 100.0);
    CHECK(d1n4002->Parameters.BreakdownCurrent == 5e-6);
    CHECK(d1n4002->Parameters.MaxForwardCurrent == 1.0);
    CHECK(d1n4002->Parameters.MaxPower == 1.25);

    CHECK(std::string_view(d1n4742a->SpiceName) == "D1N4742A");
    CHECK(d1n4742a->Type == Core::ComponentType::ZENER_DIODE);
    CHECK(d1n4742a->Color == Core::LEDColor::NONE);
    CHECK(Core::Diode::IsValidParameters(d1n4742a->Parameters));
    CHECK(d1n4742a->Parameters.BreakdownVoltage == 12.0);
    CHECK(d1n4742a->Parameters.BreakdownCurrent == 21e-3);
    CHECK(d1n4742a->Parameters.MaxForwardCurrent == 0.2);
    CHECK(d1n4742a->Parameters.MaxPower == 1.0);

    // Editor element creation, BOM identity, and JSON round-trip with zero warnings
    GUI::Schematic schematic;
    AddDiodeElement(schematic, "D1", *d1n914, 0);
    AddDiodeElement(schematic, "D2", *d1n4001, 4);
    AddDiodeElement(schematic, "D3", *d1n4002, 8);
    AddDiodeElement(schematic, "DZ1", *d1n4742a, 12);

    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 4);
    for (const std::string_view expected : {"1N914", "1N4001", "1N4002", "1N4742A"}) {
        const auto row = std::ranges::find(rows, expected, &GUI::BomRow::ValueOrModel);
        CAPTURE(expected);
        REQUIRE(row != rows.end());
        CHECK(row->Quantity == 1);
    }

    const std::string json = GUI::SaveSchematic(schematic.GetElements(), {}, {}, {});
    const auto loaded = GUI::LoadSchematic(json);
    REQUIRE(loaded.has_value());
    CAPTURE(loaded->Warnings);
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 4);
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[0]->GetComponent()).GetModelName())
          == "1N914");
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[1]->GetComponent()).GetModelName())
          == "1N4001");
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[2]->GetComponent()).GetModelName())
          == "1N4002");
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[3]->GetComponent()).GetModelName())
          == "1N4742A");

    // SPICE netlist export emits the distinct .model cards
    CheckDiodeNetlistModel(*d1n914, ".model D1N914 D(");
    CheckDiodeNetlistModel(*d1n4001, ".model D1N4001 D(");
    CheckDiodeNetlistModel(*d1n4002, ".model D1N4002 D(");
    CheckDiodeNetlistModel(*d1n4742a, ".model D1N4742A D(");
}

TEST_CASE("1N914, 1N4001, and 1N4002 match silicon forward drops and distinct reverse breakdown in Nodalys and ngspice",
          "[pedal_catalog]") {
    const Core::DiodeModel *d1n4148 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4148");
    const Core::DiodeModel *d1n914 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N914");
    const Core::DiodeModel *d1n4001 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4001");
    const Core::DiodeModel *d1n4002 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4002");
    const Core::DiodeModel *d1n4007 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4007");
    REQUIRE(d1n4148 != nullptr);
    REQUIRE(d1n914 != nullptr);
    REQUIRE(d1n4001 != nullptr);
    REQUIRE(d1n4002 != nullptr);
    REQUIRE(d1n4007 != nullptr);

    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;

    CheckForwardSweepAgreement(nodalys, ngspice, *d1n914);
    CheckForwardSweepAgreement(nodalys, ngspice, *d1n4001);
    CheckForwardSweepAgreement(nodalys, ngspice, *d1n4002);

    // 1N914 shares the 1N4148 electrical parameter set and meets the 75 V continuous leakage spec (<= 5 uA)
    for (const double current : {1e-3, 10e-3, 100e-3}) {
        const double vf_914 = MeasureDiodeForwardVoltage(nodalys, *d1n914, current);
        const double vf_4148 = MeasureDiodeForwardVoltage(nodalys, *d1n4148, current);
        CAPTURE(current, vf_914, vf_4148);
        CHECK_THAT(vf_914, WithinAbs(vf_4148, 1e-6));
    }
    const double ir_914_nodalys = MeasureDiodeReverseCurrent(nodalys, *d1n914, 75.0);
    const double ir_914_ngspice = MeasureDiodeReverseCurrent(ngspice, *d1n914, 75.0);
    CAPTURE(ir_914_nodalys, ir_914_ngspice);
    CHECK(std::abs(ir_914_nodalys) <= 5e-6);
    CHECK(std::abs(ir_914_ngspice) <= 5e-6);
    CHECK_THAT(ir_914_nodalys, WithinAbs(ir_914_ngspice, 1e-8));

    // Distinct reverse breakdown voltage for 1N4001 (50 V), 1N4002 (100 V), and 1N4007 (1000 V)
    const std::array<std::pair<const Core::DiodeModel *, double>, 3> rectifiers = {{
        {d1n4001, 50.0},
        {d1n4002, 100.0},
        {d1n4007, 1000.0},
    }};
    for (const auto &[model, expected_bv] : rectifiers) {
        const double vbr_nodalys = MeasureDiodeReverseVoltage(nodalys, *model, 1e-3);
        const double vbr_ngspice = MeasureDiodeReverseVoltage(ngspice, *model, 1e-3);
        const double ir_nodalys = MeasureDiodeReverseCurrent(nodalys, *model, 0.8 * expected_bv);
        const double ir_ngspice = MeasureDiodeReverseCurrent(ngspice, *model, 0.8 * expected_bv);
        CAPTURE(model->Name, expected_bv, vbr_nodalys, vbr_ngspice, ir_nodalys, ir_ngspice);
        CHECK_THAT(vbr_nodalys, WithinAbs(expected_bv, 0.5));
        // ngspice skips the IBV offset for the 5 uA 1N400x knee (~0.31 V) and its default reltol widens 1000 V by ~0.4
        // V
        CHECK_THAT(vbr_ngspice, WithinAbs(expected_bv, 1.2));
        CHECK_THAT(vbr_nodalys, WithinAbs(vbr_ngspice, 1.0));
        CHECK(std::abs(ir_nodalys) <= 5e-6);
        CHECK(std::abs(ir_ngspice) <= 5e-6);
    }
}

TEST_CASE("1N4742A regulates at 12 V with datasheet dynamic impedance in Nodalys and ngspice", "[pedal_catalog]") {
    const Core::DiodeModel *d1n4742a = Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "1N4742A");
    const Core::DiodeModel *z12v = Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "12V");
    REQUIRE(d1n4742a != nullptr);
    REQUIRE(z12v != nullptr);

    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;

    // Current-limited regulation from a 24 V supply through 560 Ohm (~21.4 mA, near IZT = 21 mA)
    const ZenerBiasReading reg_nodalys = MeasureZenerWithSeriesResistor(nodalys, *d1n4742a, 24.0, 560.0);
    const ZenerBiasReading reg_ngspice = MeasureZenerWithSeriesResistor(ngspice, *d1n4742a, 24.0, 560.0);
    CAPTURE(reg_nodalys.CathodeVoltage,
            reg_nodalys.ReverseCurrent,
            reg_ngspice.CathodeVoltage,
            reg_ngspice.ReverseCurrent);
    for (const ZenerBiasReading &reading : {reg_nodalys, reg_ngspice}) {
        CHECK(reading.CathodeVoltage >= 11.4);
        CHECK(reading.CathodeVoltage <= 12.6);
        CHECK_THAT(reading.CathodeVoltage, WithinAbs(12.02, 0.05));
        CHECK_THAT(reading.ReverseCurrent, WithinAbs(21.4e-3, 1e-3));
    }
    // Default 1e-3 Newton reltol across the 2.85 Ohm Zener slope allows ~1.7 mV difference with a series resistor
    CHECK_THAT(reg_nodalys.CathodeVoltage, WithinAbs(reg_ngspice.CathodeVoltage, 5e-3));

    // Direct IZT = 21 mA bias and finite-difference dynamic impedance ZZT <= 9 Ohm
    constexpr double IZT_AMPS = 21e-3;
    constexpr double DELTA_AMPS = 0.5e-3;
    const double vz_izt_nodalys = MeasureDiodeReverseVoltage(nodalys, *d1n4742a, IZT_AMPS);
    const double vz_izt_ngspice = MeasureDiodeReverseVoltage(ngspice, *d1n4742a, IZT_AMPS);
    const double zzt_nodalys = MeasureZenerDynamicImpedance(nodalys, *d1n4742a, IZT_AMPS, DELTA_AMPS);
    const double zzt_ngspice = MeasureZenerDynamicImpedance(ngspice, *d1n4742a, IZT_AMPS, DELTA_AMPS);
    CAPTURE(vz_izt_nodalys, vz_izt_ngspice, zzt_nodalys, zzt_ngspice);
    CHECK(vz_izt_nodalys >= 11.4);
    CHECK(vz_izt_nodalys <= 12.6);
    CHECK_THAT(vz_izt_nodalys, WithinAbs(12.021, 0.01));
    CHECK_THAT(vz_izt_nodalys, WithinAbs(vz_izt_ngspice, 1e-3));
    CHECK(zzt_nodalys > 0.0);
    CHECK(zzt_nodalys <= 9.0);
    CHECK(zzt_ngspice > 0.0);
    CHECK(zzt_ngspice <= 9.0);
    CHECK_THAT(zzt_nodalys, WithinAbs(zzt_ngspice, 0.05));

    // Datasheet forward drop (<= 1.2 V at 200 mA) and reverse leakage (<= 5 uA at 9.1 V)
    const double vf_200ma_nodalys = MeasureDiodeForwardVoltage(nodalys, *d1n4742a, 0.2);
    const double vf_200ma_ngspice = MeasureDiodeForwardVoltage(ngspice, *d1n4742a, 0.2);
    const double ir_9v1_nodalys = MeasureDiodeReverseCurrent(nodalys, *d1n4742a, 9.1);
    const double ir_9v1_ngspice = MeasureDiodeReverseCurrent(ngspice, *d1n4742a, 9.1);
    CAPTURE(vf_200ma_nodalys, vf_200ma_ngspice, ir_9v1_nodalys, ir_9v1_ngspice);
    CHECK(vf_200ma_nodalys <= 1.2);
    CHECK(vf_200ma_ngspice <= 1.2);
    CHECK_THAT(vf_200ma_nodalys, WithinAbs(vf_200ma_ngspice, 1e-3));
    CHECK(std::abs(ir_9v1_nodalys) <= 5e-6);
    CHECK(std::abs(ir_9v1_ngspice) <= 5e-6);

    // Distinct from generic 12V BZX55 (IBV = 5 mA): lower VZ at 5 mA and at 21 mA
    const double vz_4742_5ma = MeasureDiodeReverseVoltage(nodalys, *d1n4742a, 5e-3);
    const double vz_bzx_5ma = MeasureDiodeReverseVoltage(nodalys, *z12v, 5e-3);
    const double vz_bzx_21ma = MeasureDiodeReverseVoltage(nodalys, *z12v, IZT_AMPS);
    CAPTURE(vz_4742_5ma, vz_bzx_5ma, vz_izt_nodalys, vz_bzx_21ma);
    CHECK(vz_4742_5ma < vz_bzx_5ma - 0.03);
    CHECK(vz_izt_nodalys < vz_bzx_21ma - 0.03);
}
