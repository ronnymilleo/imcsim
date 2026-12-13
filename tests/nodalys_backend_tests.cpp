/**
 * @file    nodalys_backend_tests.cpp
 * @brief   Tests for the Nodalys simulation backend: its capabilities, the sign conventions of its results and the
 *          operating point, DC sweep and transient against hand-checked theory.
 * @details The reference values are analytic: the divider rule, the RC/RL exponential responses and the sign
 *          conventions documented in simulation_results.h. Each case cites the computation it checks.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/components/behavioral_source.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/clock.h"
#include "circuit/components/current_source.h"
#include "circuit/components/diode.h"
#include "circuit/components/fuse.h"
#include "circuit/components/ground.h"
#include "circuit/components/inductor.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/resistor.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/switch.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "circuit/subcircuit.h"
#include "nodalys_in_use.h"
#include "simulation/live_change.h"
#include "simulation/run_control.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <memory>
#include <numbers>
#include <set>
#include <string>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

/**
 * @struct  Divider
 * @brief   A 10 V supply on node 1 feeding 1k and 3k resistors in series to ground, with the middle on node 2.
 * @details Theory (Vlach & Singhal, ch. 2): v(2) = 10 V · 3k / (1k + 3k) = 7.5 V, and the loop current is
 *          10 V / 4k = 2.5 mA everywhere.
 */
struct Divider {
    Core::VCC Supply;
    Core::Resistor Top;
    Core::Resistor Bottom;
    Core::Ground Reference;
    Core::Circuit Circuit;

    Divider() {
        Supply.SetName("V1");
        Supply.SetValue(10.0);
        Top.SetName("R1");
        Bottom.SetName("R2");
        Bottom.SetValue(3e3);
        Circuit.Add(Supply, {1});
        Circuit.Add(Top, {1, 2});
        Circuit.Add(Bottom, {2, 0});
        Circuit.Add(Reference, {0});
    }
};

double CurrentOf(const Core::OperatingPoint &point, const std::string &name) {
    const auto found = std::ranges::find(point.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != point.Currents.end());
    return found->Current;
}

/**
 * @struct  BehavioralStage
 * @brief   A source of 2 V on net IN with 1k to ground, and a behavioral source from net OUT to ground loaded by 1k.
 * @details Nodes: IN 1 and OUT 2. The expression is the argument.
 */
struct BehavioralStage {
    Core::VCC Supply;
    Core::Resistor Sense;
    Core::BehavioralSource Source;
    Core::Resistor Load;
    Core::Ground Reference;
    Core::Circuit Circuit;

    explicit BehavioralStage(const std::string &expression,
                             const Core::ComponentType type = Core::ComponentType::BEHAVIORAL_VOLTAGE)
        : Source(type) {
        Supply.SetName("V1");
        Supply.SetValue(2.0);
        Sense.SetName("R1");
        Source.SetName("B1");
        Source.SetExpression(expression);
        Load.SetName("R2");
        Circuit.Add(Supply, {1});
        Circuit.Add(Sense, {1, 0});
        Circuit.Add(Source, {2, 0});
        Circuit.Add(Load, {2, 0});
        Circuit.Add(Reference, {0});
        Circuit.NameNet("IN", 1);
        Circuit.NameNet("OUT", 2);
    }
};

/**
 * @struct  SpiceBlockCircuit
 * @brief   A 10 V supply on node 1 feeding two instances of a block kept as SPICE text in series to node 3, loaded by
 *          4k to ground; the nodes between and inside the instances are the block's own.
 * @details The block is a divider written as text: a series resistor RTOP, a parameter with the default 1k, and a
 *          shunt of 3 times that. Each instance is X1 and X2, with the ports IN and OUT on nodes 1 and 2, then 2 and 3.
 */
struct SpiceBlockCircuit {
    Core::VCC Supply;
    Core::Resistor Load;
    Core::Ground Reference;
    Core::SubcircuitInstance First{"SERIES", {"IN", "OUT"}};
    Core::SubcircuitInstance Second{"SERIES", {"IN", "OUT"}};
    Core::Circuit Circuit;

    explicit SpiceBlockCircuit(const std::string &text) {
        Supply.SetName("V1");
        Supply.SetValue(10.0);
        Load.SetName("RL");
        Load.SetValue(4e3);
        First.SetName("X1");
        Second.SetName("X2");
        auto definition = std::make_shared<Core::SubcircuitDefinition>();
        definition->Name = "SERIES";
        definition->Pins = {{"IN", 0}, {"OUT", 0}};
        definition->Parameters = {{"RTOP", 1e3}};
        definition->Spice = Core::SubcircuitText{.Ports = {"IN", "OUT"}, .Text = text};
        Circuit.AddSubcircuit(definition);
        Circuit.Add(Supply, {1});
        Circuit.Add(First, {1, 2});
        Circuit.Add(Second, {2, 3});
        Circuit.Add(Load, {3, 0});
        Circuit.Add(Reference, {0});
    }
};

Core::Transient RunTransient(Core::SimulationBackend &backend, const Core::Circuit &circuit, double stop, double step) {
    Core::TransientRun run = backend.RunTransient(circuit, {.StopTime = stop, .TimeStep = step}, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    return std::move(*run.Result);
}

} // namespace

TEST_CASE("Nodalys names itself and lists what it runs") {
    const Core::NodalysBackend backend;
    REQUIRE(backend.GetName() == "Nodalys");
    const Core::BackendCapabilities &capabilities = backend.GetCapabilities();
    REQUIRE(capabilities.Analyses.contains(Core::AnalysisKind::OPERATING_POINT));
    REQUIRE(capabilities.Analyses.contains(Core::AnalysisKind::TRANSIENT));
    REQUIRE(capabilities.Analyses.contains(Core::AnalysisKind::DC_SWEEP));
    REQUIRE(capabilities.Analyses.contains(Core::AnalysisKind::AC_SWEEP));
    REQUIRE(capabilities.Analyses.contains(Core::AnalysisKind::NOISE));
    REQUIRE(capabilities.Analyses.contains(Core::AnalysisKind::TRANSFER_FUNCTION));
    REQUIRE(capabilities.Analyses.contains(Core::AnalysisKind::HARMONIC_BALANCE));
}

TEST_CASE("Nodalys runs at a stepped temperature and its capabilities allow it") {
    // Restores the default backend even when a check throws
    struct NodalysInUse {
        NodalysInUse() { Core::SetBackend(std::make_unique<Core::NodalysBackend>()); }

        ~NodalysInUse() { Core::SetBackend(nullptr); }

        NodalysInUse(const NodalysInUse &) = delete;
        NodalysInUse &operator=(const NodalysInUse &) = delete;
    };

    const NodalysInUse in_use;
    REQUIRE_FALSE(Core::GetBackend().GetCapabilities().TemperatureUnsupported.has_value());

    const Divider divider;
    const Core::OperatingPointRun at_default = Core::RunOperatingPoint(divider.Circuit, std::nullopt);
    REQUIRE(at_default.Result.has_value());

    const Core::OperatingPointRun heated =
        Core::RunOperatingPoint(divider.Circuit, Core::ParameterValue{.Part = "", .Value = 85.0});
    REQUIRE(heated.Result.has_value());
    CHECK_THAT(heated.Result->NodeVoltages[2], WithinRel(at_default.Result->NodeVoltages[2], 1e-9));

    // A diode forward drop decreases when heated (~2 mV/K)
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetValue(5.0);
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(1e3);
    Core::Diode diode(Core::ComponentType::DIODE);
    diode.SetName("D1");
    Core::Ground ground;
    Core::Circuit diode_circuit;
    diode_circuit.Add(source, {1, 0});
    diode_circuit.Add(resistor, {1, 2});
    diode_circuit.Add(diode, {2, 0});
    diode_circuit.Add(ground, {0});

    const Core::OperatingPointRun cold_diode = Core::RunOperatingPoint(diode_circuit, std::nullopt);
    const Core::OperatingPointRun hot_diode =
        Core::RunOperatingPoint(diode_circuit, Core::ParameterValue{.Part = "", .Value = 85.0});
    REQUIRE(cold_diode.Result.has_value());
    REQUIRE(hot_diode.Result.has_value());
    CHECK(hot_diode.Result->NodeVoltages[2] < cold_diode.Result->NodeVoltages[2] - 0.05);
}

TEST_CASE("A Nodalys transient runs noise and random sources and repeats when given a seed") {
    for (const Core::Source::SourceType waveform :
         {Core::Source::SourceType::NOISE, Core::Source::SourceType::RANDOM}) {
        Core::VoltageSource source;
        source.SetName("V1");
        source.SetSourceType(waveform);
        if (waveform == Core::Source::SourceType::NOISE) {
            source.SetNoise({.Offset = 1.5, .WhiteAmplitude = 0.5, .TimeStep = 1e-5});
        } else {
            source.SetRandom({.Distribution = Core::RandomDistribution::GAUSSIAN,
                              .TimeStep = 1e-5,
                              .Delay = 0.0,
                              .First = 0.5,
                              .Second = 1.5});
        }
        Core::Resistor load;
        load.SetName("R1");
        Core::Ground ground;
        Core::Circuit circuit;
        circuit.Add(source, {1, 0});
        circuit.Add(load, {1, 0});
        circuit.Add(ground, {0});

        Core::NodalysBackend backend;
        const Core::TransientSettings seeded{.StopTime = 1e-4, .TimeStep = 1e-5, .Seed = 42};
        const Core::TransientRun first = backend.RunTransient(circuit, seeded, std::nullopt, {});
        const Core::TransientRun second = backend.RunTransient(circuit, seeded, std::nullopt, {});

        INFO(Core::GetSourceTypeName(waveform));
        REQUIRE(first.Result.has_value());
        REQUIRE(second.Result.has_value());
        REQUIRE(first.Result->Times.size() > 2);
        CHECK(first.Result->Times == second.Result->Times);
        CHECK(first.Result->NodeVoltages == second.Result->NodeVoltages);

        // The operating point holds the source at its DC level (1.5 V)
        const Core::OperatingPointRun point = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(point.Result.has_value());
        CHECK_THAT(point.Result->NodeVoltages[1], WithinAbs(1.5, 1e-9));
    }
}

TEST_CASE("The Nodalys backend reports logic parts and analog parts as supported") {
    const Core::NodalysBackend backend;
    const std::optional<std::string> gate =
        Core::FindUnsupported(backend,
                              std::set<Core::ComponentType>{Core::ComponentType::AND},
                              Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(!gate.has_value());
    const std::optional<std::string> flip_flop =
        Core::FindUnsupported(backend,
                              std::set<Core::ComponentType>{Core::ComponentType::JK_FLIP_FLOP},
                              Core::AnalysisKind::TRANSIENT);
    REQUIRE(!flip_flop.has_value());
    // Resistors, sources and the other analog parts raise no objection
    const std::optional<std::string> analog =
        Core::FindUnsupported(backend,
                              std::set<Core::ComponentType>{Core::ComponentType::RESISTOR,
                                                            Core::ComponentType::CAPACITOR,
                                                            Core::ComponentType::VOLTAGE_SOURCE,
                                                            Core::ComponentType::DIODE,
                                                            Core::ComponentType::NPN,
                                                            Core::ComponentType::NMOS,
                                                            Core::ComponentType::OP_AMP,
                                                            Core::ComponentType::TRANSFORMER},
                              Core::AnalysisKind::DC_SWEEP);
    REQUIRE(!analog.has_value());
}

TEST_CASE("The operating point of a divider follows the divider rule") {
    const Divider divider;
    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(divider.Circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    REQUIRE_THAT(run.Result->NodeVoltages[2], WithinRel(7.5, 1e-5));
    // The currents follow the results convention: positive from the first terminal to the second, so the supply
    // delivering power shows a negative current
    REQUIRE_THAT(CurrentOf(*run.Result, "R1"), WithinRel(2.5e-3, 1e-5));
    REQUIRE_THAT(CurrentOf(*run.Result, "R2"), WithinRel(2.5e-3, 1e-5));
    REQUIRE_THAT(CurrentOf(*run.Result, "V1"), WithinRel(-2.5e-3, 1e-5));
}

TEST_CASE("A capacitor is open and an inductor is a short at the operating point") {
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(10.0);
    Core::Resistor series;
    series.SetName("R1");
    Core::Capacitor shunt;
    shunt.SetName("C1");
    shunt.SetValue(1e-6);
    Core::Inductor inductor;
    inductor.SetName("L1");
    inductor.SetValue(1e-3);
    Core::Ground ground;
    Core::Circuit circuit;
    // Supply on 1, R from 1 to 2, C from 2 to ground, and L from 2 to the output node 3
    circuit.Add(supply, {1});
    circuit.Add(series, {1, 2});
    circuit.Add(shunt, {2, 0});
    circuit.Add(inductor, {2, 3});
    circuit.Add(ground, {0});
    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    // With the capacitor open no current flows, so the inductor drops no voltage
    REQUIRE_THAT(run.Result->NodeVoltages[3], WithinRel(10.0, 1e-5));
    REQUIRE_THAT(CurrentOf(*run.Result, "C1"), WithinAbs(0.0, 1e-12));
}

TEST_CASE("The DC sweep of a divider scales the operating point") {
    const Divider divider;
    Core::NodalysBackend backend;
    const Core::DCSweepRun run = backend.RunDCSweep(divider.Circuit,
                                                    {.Swept = {.Source = "V1", .Start = 0.0, .Stop = 5.0, .Step = 1.0}},
                                                    std::nullopt,
                                                    {},
                                                    false);
    REQUIRE(run.Result.has_value());
    REQUIRE(run.Result->SweptValues == std::vector<double>{0.0, 1.0, 2.0, 3.0, 4.0, 5.0});
    REQUIRE(run.Result->SweptUnit == "V");
    REQUIRE(run.Result->Curves.size() == 1);
    for (std::size_t index = 0; index < run.Result->SweptValues.size(); ++index) {
        INFO(std::format("sweep point {}", index));
        REQUIRE_THAT(run.Result->Curves[0].NodeVoltages[2][index],
                     WithinRel(0.75 * run.Result->SweptValues[index], 1e-5));
    }
}

TEST_CASE("The transient of an RC circuit follows the exponential charge curve") {
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetSourceType(Core::VoltageSource::SourceType::PULSE);
    Core::PulseParameters pulse;
    pulse.Low = 0.0;
    pulse.High = 5.0;
    pulse.Delay = 0.0;
    pulse.RiseTime = 1e-9;
    pulse.FallTime = 1e-9;
    pulse.Width = 1.0;
    pulse.Period = 2.0;
    source.SetPulse(pulse);
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(1e3);
    Core::Capacitor capacitor;
    capacitor.SetName("C1");
    capacitor.SetValue(1e-6);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(resistor, {1, 2});
    circuit.Add(capacitor, {2, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::Transient result = RunTransient(backend, circuit, /*stop=*/5e-3, /*step=*/5e-6);
    REQUIRE(result.IsComplete);
    // Theory: v(t) = 5 V (1 − e^(−t/RC)) with RC = 1 ms
    const double tau = 1e-3;
    // The 1001 points of the grid, plus the end of the 1 ns rise, where the step lands so the edge is kept
    REQUIRE(result.Times.size() == 1002);
    REQUIRE_THAT(result.Times[1], WithinAbs(1e-9, 1e-15));
    for (std::size_t index = 2; index < result.Times.size(); index += 97) {
        INFO(std::format("t = {}", result.Times[index]));
        const double expected = 5.0 * (1.0 - std::exp(-result.Times[index] / tau));
        REQUIRE_THAT(result.NodeVoltages[2][index], WithinRel(expected, 5e-3));
    }
    // The capacitor current is the operating-point current (0, the capacitor is open) at t = 0, as ngspice reports,
    // and at the first point of the grid sits near 5 mA, as in ngspice; both decay with the time constant
    const auto current = std::ranges::find(result.Currents, "C1", &Core::ComponentTrace::Name);
    REQUIRE(current != result.Currents.end());
    REQUIRE_THAT(current->Values[0], WithinAbs(0.0, 1e-12));
    REQUIRE_THAT(current->Values[2], WithinRel(5e-3, 1e-2));
    REQUIRE_THAT(current->Values.back(), WithinRel(5e-3 * std::exp(-5.0), 2e-2));
}

TEST_CASE("The transient of an RL circuit follows the exponential current curve") {
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetSourceType(Core::VoltageSource::SourceType::PULSE);
    Core::PulseParameters pulse;
    pulse.Low = 0.0;
    pulse.High = 5.0;
    pulse.Delay = 0.0;
    pulse.RiseTime = 1e-9;
    pulse.FallTime = 1e-9;
    pulse.Width = 1.0;
    pulse.Period = 2.0;
    source.SetPulse(pulse);
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(100.0);
    Core::Inductor inductor;
    inductor.SetName("L1");
    inductor.SetValue(10e-3);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(resistor, {1, 2});
    circuit.Add(inductor, {2, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::Transient result = RunTransient(backend, circuit, /*stop=*/1e-3, /*step=*/1e-6);
    REQUIRE(result.IsComplete);
    // Theory: i(t) = V/R (1 − e^(−tR/L)) with L/R = 100 us. The first integration step starts with backward Euler
    // (Vladimirescu, "The SPICE Book"), whose error at t = h decays with e^(−t/τ), so the comparison starts once
    // that transient of the integrator has faded
    const double tau = 100e-6;
    const auto current = std::ranges::find(result.Currents, "L1", &Core::ComponentTrace::Name);
    REQUIRE(current != result.Currents.end());
    for (std::size_t index = 300; index < result.Times.size(); index += 89) {
        INFO(std::format("t = {}", result.Times[index]));
        const double expected = 5.0 / 100.0 * (1.0 - std::exp(-result.Times[index] / tau));
        REQUIRE_THAT(current->Values[index], WithinRel(expected, 5e-3));
    }
}

TEST_CASE("A sine source gives the sine amplitude in a transient") {
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetSourceType(Core::VoltageSource::SourceType::AC);
    Core::ACParameters ac;
    ac.Amplitude = 2.0;
    ac.Frequency = 1e3;
    ac.Offset = 1.0;
    source.SetAC(ac);
    Core::Resistor resistor;
    resistor.SetName("R1");
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(resistor, {1, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::Transient result = RunTransient(backend, circuit, /*stop=*/2e-3, /*step=*/5e-6);
    REQUIRE(result.IsComplete);
    // Steady state on the resistor: v(t) = offset + amplitude sin(2π f t)
    for (std::size_t index = 200; index < result.Times.size(); index += 173) {
        INFO(std::format("t = {}", result.Times[index]));
        const double expected = 1.0 + 2.0 * std::sin(2.0 * std::numbers::pi * 1e3 * result.Times[index]);
        REQUIRE_THAT(result.NodeVoltages[1][index], WithinRel(expected, 1e-3));
    }
}

TEST_CASE("A transient with initial conditions starts from them (uic)") {
    Core::Capacitor capacitor;
    capacitor.SetName("C1");
    capacitor.SetValue(1e-6);
    capacitor.SetInitialCondition(5.0);
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(1e3);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(capacitor, {1, 0});
    circuit.Add(resistor, {1, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::TransientRun run =
        backend.RunTransient(circuit, {.StopTime = 5e-3, .TimeStep = 5e-6}, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    // The charged capacitor discharges through the resistor: v(t) = 5 V e^(−t/RC)
    REQUIRE_THAT(run.Result->NodeVoltages[1].front(), WithinRel(5.0, 1e-4));
    const double tau = 1e-3;
    for (std::size_t index = 1; index < run.Result->Times.size(); index += 97) {
        INFO(std::format("t = {}", run.Result->Times[index]));
        const double expected = 5.0 * std::exp(-run.Result->Times[index] / tau);
        REQUIRE_THAT(run.Result->NodeVoltages[1][index], WithinRel(expected, 5e-3));
    }
    REQUIRE(!run.Result->Warnings.empty());
}

TEST_CASE("A stopped transient returns what it made, incomplete") {
    const Divider divider;
    Core::NodalysBackend backend;
    Core::RunControl control;
    std::size_t chunks = 0;
    const Core::RunMonitor monitor{
        .Control = &control,
        .OnChunk =
            [&](Core::Transient) {
                ++chunks;
                control.Cancel();
            },
    };
    // A long, fine transient the run cannot finish before the cancel of the first chunk
    Core::TransientRun run =
        backend.RunTransient(divider.Circuit, {.StopTime = 10.0, .TimeStep = 1e-6}, std::nullopt, monitor);
    REQUIRE(run.Result.has_value());
    REQUIRE(!run.Result->IsComplete);
    REQUIRE(chunks >= 1);
    REQUIRE(run.Result->Times.size() < 10'000'000);
}

TEST_CASE("A potentiometer reads its three terminal currents") {
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(10.0);
    Core::Potentiometer pot;
    pot.SetName("RV1");
    pot.SetValue(4e3);
    pot.SetWiper(0.25);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(pot, {1, 0, 2});
    circuit.Add(load, {2, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    // The track splits into 1k (end A to wiper) and 3k (wiper to end B); the wiper loaded by 1k to ground sits
    // at 10 V · (3k || 1k) / (1k + 3k || 1k) = 10 · 750 / 1750
    REQUIRE_THAT(run.Result->NodeVoltages[2], WithinRel(10.0 * 750.0 / 1750.0, 1e-5));
    // Kirchhoff over the whole part: the sum of the currents into all three terminals is zero
    const double into_a = CurrentOf(*run.Result, "RV1.A");
    const double into_b = CurrentOf(*run.Result, "RV1.B");
    const double into_w = CurrentOf(*run.Result, "RV1.W");
    REQUIRE_THAT(into_w, WithinRel(-(into_a + into_b), 1e-5));
}

TEST_CASE("A subcircuit instance flattens with its parameters") {
    // A parameterized divider: value parameter scales the bottom resistor
    Core::SubcircuitDefinition definition;
    definition.Name = "Divider";
    Core::SubcircuitPin in;
    in.Name = "in";
    in.Node = 1;
    Core::SubcircuitPin out;
    out.Name = "out";
    out.Node = 2;
    definition.Pins = {in, out};
    definition.Parameters.push_back({"RATIO", 1.0});
    Core::Resistor top;
    top.SetName("R1");
    Core::Resistor bottom;
    bottom.SetName("R2");
    bottom.SetValueExpression("{RATIO}");
    definition.Body.Add(top, {1, 2});
    definition.Body.Add(bottom, {2, 0});

    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(12.0);
    Core::SubcircuitInstance instance("Divider");
    instance.SetName("X1");
    instance.SetParameter("RATIO", 3e3);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.AddSubcircuit(std::make_shared<Core::SubcircuitDefinition>(definition));
    circuit.Add(supply, {1});
    circuit.Add(instance, {1, 2});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    // 12 V over 1k (default top) and 3k (parameter): the output sits at 9 V
    REQUIRE_THAT(run.Result->NodeVoltages[2], WithinRel(9.0, 1e-5));
}

TEST_CASE("A circuit with a digital part simulates its operating point on Nodalys") {
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::LogicPart gate(Core::ComponentType::AND);
    gate.SetName("U1");
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(gate, {1, 1, 2});
    circuit.Add(ground, {0});
    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    REQUIRE(run.Result->NodeVoltages.size() >= 3);
    CHECK(run.Result->NodeVoltages[2] > 4.8);
}

TEST_CASE("The AC sweep of an RC low-pass filter hits -3 dB and -45 deg at the corner frequency") {
    // f_c = 1 / (2*pi*R*C) with R = 1 kOhm, C = 1 / (2*pi * 1e6) F -> f_c = 1 kHz exactly
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetSourceType(Core::Source::SourceType::AC);
    source.SetAC({.Amplitude = 1.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(1e3);
    Core::Capacitor capacitor;
    capacitor.SetName("C1");
    capacitor.SetValue(1.0 / (2.0 * std::numbers::pi * 1e6));
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(resistor, {1, 2});
    circuit.Add(capacitor, {2, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::ACSweepRun run =
        backend.RunACSweep(circuit,
                           {.StartFrequency = 10.0, .StopFrequency = 100e3, .PointsPerDecade = 10},
                           std::nullopt,
                           {},
                           false);
    REQUIRE(run.Result.has_value());
    const Core::ACSweep &ac = *run.Result;
    // Index 20 is 10 * 10^(20/10) = 1000 Hz
    REQUIRE(ac.Frequencies.size() == 41);
    REQUIRE_THAT(ac.Frequencies[20], WithinRel(1e3, 1e-12));
    REQUIRE_THAT(ac.NodeMagnitudesDecibels[2][20], WithinAbs(-10.0 * std::log10(2.0), 1e-6));
    REQUIRE_THAT(ac.NodePhasesDegrees[2][20], WithinAbs(-45.0, 1e-5));
}

TEST_CASE("The transfer function of a divider matches its closed-form gain and impedances") {
    const Divider divider;
    Core::NodalysBackend backend;
    const Core::TransferFunctionRun run =
        backend.RunTransferFunction(divider.Circuit, {.OutputNode = 2, .InputSource = "V1"});
    REQUIRE(run.Result.has_value());
    REQUIRE(run.Result->InputUnit == "V");
    // 1k and 3k divider: Gain = 3k / 4k = 0.75, Zin = 1k + 3k = 4k, Zout = 1k || 3k = 750 Ohm
    REQUIRE_THAT(run.Result->Gain, WithinRel(0.75, 1e-6));
    REQUIRE_THAT(run.Result->InputImpedance, WithinRel(4e3, 1e-6));
    REQUIRE_THAT(run.Result->OutputImpedance, WithinRel(750.0, 1e-6));
}

TEST_CASE("The noise analysis of an RC low-pass filter matches the Johnson-Nyquist kT/C integral") {
    // R = 1 kOhm, C = 1 uF -> f_c = 1 / (2*pi*1e-3) ≈ 159.155 Hz
    // Low-frequency thermal noise density of 1 kOhm at 300.15 K: sqrt(4 * k * T * R) ≈ 4.07152 nV/sqrt(Hz)
    // Total integrated RMS noise from 0.1 Hz to 10 MHz approaches sqrt(k * T / C) ≈ 64.375 uV RMS
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetSourceType(Core::Source::SourceType::AC);
    source.SetAC({.Amplitude = 1.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(1e3);
    Core::Capacitor capacitor;
    capacitor.SetName("C1");
    capacitor.SetValue(1e-6);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(resistor, {1, 2});
    circuit.Add(capacitor, {2, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::NoiseRun run = backend.RunNoise(
        circuit,
        {.OutputNode = 2, .InputSource = "V1", .StartFrequency = 0.1, .StopFrequency = 10e6, .PointsPerDecade = 20});
    REQUIRE(run.Result.has_value());
    const Core::Noise &noise = *run.Result;
    REQUIRE(noise.InputUnit == "V");
    constexpr double K_T = 1.380649e-23 * 300.15;
    const double expected_low_freq_density = std::sqrt(4.0 * K_T * 1e3);
    REQUIRE_THAT(noise.OutputDensities.front(), WithinRel(expected_low_freq_density, 1e-5));
    REQUIRE_THAT(noise.InputDensities.front(), WithinRel(expected_low_freq_density, 1e-5));
    const double expected_kt_over_c = std::sqrt(K_T / 1e-6);
    REQUIRE_THAT(noise.OutputTotal, WithinRel(expected_kt_over_c, 1e-3));
    REQUIRE(noise.Contributions.size() == 1);
    REQUIRE(noise.Contributions[0].Name == "R1");
    REQUIRE_THAT(noise.Contributions[0].OutputTotal, WithinRel(noise.OutputTotal, 1e-9));
}

TEST_CASE("A D flip-flop with QN fed back runs on Nodalys", "[nodalys]") {
    Core::LogicPart dff(Core::ComponentType::D_FLIP_FLOP);
    dff.SetName("U1");
    Core::Clock clk;
    clk.SetName("V1");
    Core::Ground gnd;
    Core::Circuit circuit;
    circuit.Add(clk, {2, 0});
    circuit.Add(dff, {1, 2, 3, 4, 5, 1});
    circuit.Add(gnd, {0});
    Core::NodalysBackend backend;
    auto op = backend.RunOperatingPoint(circuit, std::nullopt, false);
    const std::string msg = op.Result.has_value() ? std::string("OK") : op.Result.error();
    INFO(msg);
    CHECK(op.Result.has_value());
}

TEST_CASE("The Nodalys backend computes digital truth tables directly", "[nodalys][digital]") {
    struct BackendRestorer {
        ~BackendRestorer() { Core::SetBackend(nullptr); }
    } restorer;

    Core::SetBackend(std::make_unique<Core::NodalysBackend>());
    REQUIRE(Core::GetBackend().GetName() == "Nodalys");

    Core::LogicInput input_a;
    input_a.SetName("V1");
    input_a.SetHigh(true);
    Core::LogicInput input_b;
    input_b.SetName("V2");
    input_b.SetHigh(false);

    Core::LogicPart xor_gate(Core::ComponentType::XOR);
    xor_gate.SetName("U1");
    Core::LogicPart and_gate(Core::ComponentType::AND);
    and_gate.SetName("U2");

    // Half adder: inputs on 1, 2; XOR sum on 3; AND carry on 4; ground on 0
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(input_a, {1});
    circuit.Add(input_b, {2});
    circuit.Add(xor_gate, {1, 2, 3});
    circuit.Add(and_gate, {1, 2, 4});
    circuit.Add(ground, {0});

    const Core::TruthTableRun run = Core::RunTruthTable(circuit, {.Inputs = {"V1", "V2"}, .OutputNodes = {3, 4}});
    REQUIRE(run.Result.has_value());
    const Core::TruthTable &table = *run.Result;
    REQUIRE(table.Rows.size() == 4);

    // Row 0: 00 -> Sum = 0, Carry = 0
    CHECK(table.Rows[0].OutputVoltages[0] < 0.5);
    CHECK(table.Rows[0].OutputVoltages[1] < 0.5);

    // Row 1: 01 -> Sum = 1, Carry = 0
    CHECK(table.Rows[1].OutputVoltages[0] > 4.5);
    CHECK(table.Rows[1].OutputVoltages[1] < 0.5);

    // Row 2: 10 -> Sum = 1, Carry = 0
    CHECK(table.Rows[2].OutputVoltages[0] > 4.5);
    CHECK(table.Rows[2].OutputVoltages[1] < 0.5);

    // Row 3: 11 -> Sum = 0, Carry = 1
    CHECK(table.Rows[3].OutputVoltages[0] < 0.5);
    CHECK(table.Rows[3].OutputVoltages[1] > 4.5);

    // Event-driven gates hold exact 0 V low outputs and zero small-signal DC transfer gain
    const Core::OperatingPointRun op = Core::RunOperatingPoint(circuit);
    REQUIRE(op.Result.has_value());
    CHECK_THAT(op.Result->NodeVoltages[4], WithinAbs(0.0, 1e-12));

    const Core::TransferFunctionRun tf = Core::RunTransferFunction(circuit, {.OutputNode = 4, .InputSource = "V1"});
    REQUIRE(tf.Result.has_value());
    CHECK_THAT(tf.Result->Gain, WithinAbs(0.0, 1e-12));
}

TEST_CASE("NodalysBackend supports harmonic balance and blocks hysteretic switches", "[nodalys][hb]") {
    const Core::NodalysBackend backend;
    CHECK_FALSE(
        Core::FindUnsupported(backend, {Core::ComponentType::DIODE}, Core::AnalysisKind::HARMONIC_BALANCE).has_value());
    CHECK_FALSE(Core::FindUnsupported(backend, {Core::ComponentType::SWITCH}, Core::AnalysisKind::HARMONIC_BALANCE)
                    .has_value());
    CHECK(Core::FindUnsupported(backend, {Core::ComponentType::V_SWITCH}, Core::AnalysisKind::HARMONIC_BALANCE)
              .value_or("")
              .contains("switch"));
    CHECK(Core::FindUnsupported(backend, {Core::ComponentType::RELAY}, Core::AnalysisKind::HARMONIC_BALANCE)
              .value_or("")
              .contains("relay"));
}

TEST_CASE("Core::RunHarmonicBalancePowerSweep runs on Nodalys and is refused on ngspice",
          "[nodalys][hb][power_sweep]") {
    struct BackendRestorer {
        ~BackendRestorer() { Core::SetBackend(nullptr); }
    } restorer;

    // A 50 Ohm series resistor between two 50 Ohm ports: V2 = Vs / 3, so S21 = 2/3 at every power
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(50.0);
    Core::Resistor bleed;
    bleed.SetName("R2");
    bleed.SetValue(1e9);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(series, {1, 2});
    circuit.Add(bleed, {2, 0});
    circuit.Add(ground, {0});
    circuit.AddPort({.Number = 1, .Node = 1, .ReferenceOhms = 50.0});
    circuit.AddPort({.Number = 2, .Node = 2, .ReferenceOhms = 50.0});
    const Core::HarmonicBalanceSettings settings{
        .FundamentalFrequency = 1e6,
        .Harmonics = 3,
        .Samples = 0,
        .PowerSweep = {.IsEnabled = true, .StartPowerDbm = -10.0, .StopPowerDbm = 0.0, .StepPowerDbm = 2.0}};

    // The default ngspice backend has no harmonic balance, so the capability check refuses the sweep before it runs
    const Core::PowerSweepRun refused = Core::RunHarmonicBalancePowerSweep(circuit, settings);
    REQUIRE_FALSE(refused.Result.has_value());
    CHECK(refused.Result.error().contains("does not run the harmonic balance"));

    Core::SetBackend(std::make_unique<Core::NodalysBackend>());
    std::size_t streamed = 0;
    const Core::PowerSweepRun run = Core::RunHarmonicBalancePowerSweep(
        circuit,
        settings,
        {.Control = nullptr, .OnPoint = [&streamed](const Core::PowerSweepPoint &) { ++streamed; }});
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::PowerSweep &sweep = *run.Result;
    REQUIRE(sweep.Points.size() == 6);
    CHECK(streamed == 6);
    CHECK(sweep.IsComplete);
    CHECK(sweep.InputReferenceOhms == 50.0);
    CHECK_THAT(sweep.FundamentalFrequency, WithinRel(1e6, 1e-12));
    for (const Core::PowerSweepPoint &point : sweep.Points) {
        CHECK_THAT(point.GainDecibels, WithinAbs(20.0 * std::log10(2.0 / 3.0), 1e-6));
        // No supply, so no efficiency
        CHECK_FALSE(point.PowerAddedEfficiencyPercent.has_value());
    }
    // A linear circuit never compresses
    CHECK_FALSE(sweep.OneDecibelCompression.has_value());
    CHECK_FALSE(sweep.Warnings.empty());
}

TEST_CASE("Core::RunHarmonicBalanceLoadPull runs on Nodalys and is refused on ngspice", "[nodalys][hb][load_pull]") {
    struct BackendRestorer {
        ~BackendRestorer() { Core::SetBackend(nullptr); }
    } restorer;

    // A 50 Ohm series resistor between two 50 Ohm ports: port 2 sees a 100 Ohm source, whose power peaks at a 100 Ohm
    // load, Gamma = 1/3
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(50.0);
    Core::Resistor bleed;
    bleed.SetName("R2");
    bleed.SetValue(1e9);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(series, {1, 2});
    circuit.Add(bleed, {2, 0});
    circuit.Add(ground, {0});
    circuit.AddPort({.Number = 1, .Node = 1, .ReferenceOhms = 50.0});
    circuit.AddPort({.Number = 2, .Node = 2, .ReferenceOhms = 50.0});
    const Core::HarmonicBalanceSettings settings{
        .FundamentalFrequency = 1e6,
        .Harmonics = 3,
        .Samples = 0,
        .PowerSweep = {},
        .LoadPull = {.IsEnabled = true, .InputPowerDbm = 0.0, .GridRadius = 0.6, .PointsPerSide = 7}};

    // The default ngspice backend has no harmonic balance, so the capability check refuses the load-pull before it runs
    const Core::LoadPullRun refused = Core::RunHarmonicBalanceLoadPull(circuit, settings);
    REQUIRE_FALSE(refused.Result.has_value());
    CHECK(refused.Result.error().contains("does not run the harmonic balance"));

    Core::SetBackend(std::make_unique<Core::NodalysBackend>());
    std::size_t streamed = 0;
    const Core::LoadPullRun run = Core::RunHarmonicBalanceLoadPull(
        circuit,
        settings,
        {.Control = nullptr, .OnPoint = [&streamed](const Core::LoadPullPoint &) { ++streamed; }});
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::LoadPull &load_pull = *run.Result;
    REQUIRE_FALSE(load_pull.Points.empty());
    CHECK(load_pull.Points.size() == static_cast<std::size_t>(load_pull.LoadCount));
    CHECK(streamed == load_pull.Points.size());
    CHECK(load_pull.IsComplete);
    CHECK(load_pull.PointsPerSide == 7);
    CHECK_THAT(load_pull.GridRadius, WithinRel(0.6, 1e-12));
    CHECK_THAT(load_pull.FundamentalFrequency, WithinRel(1e6, 1e-12));
    for (const Core::LoadPullPoint &point : load_pull.Points) {
        const std::complex<double> load = point.LoadImpedance;
        // Pout / Pin = 4 Z0 Re(ZL) / |Zs + ZL|^2 for the 100 Ohm source
        CHECK_THAT(point.GainDecibels,
                   WithinAbs(10.0 * std::log10(200.0 * load.real() / std::norm(100.0 + load)), 1e-6));
        CHECK_FALSE(point.PowerAddedEfficiencyPercent.has_value());
    }
}

TEST_CASE("Core::RunHarmonicBalance solves linear RC filter and nonlinear rectifier on Nodalys", "[nodalys][hb]") {
    struct BackendRestorer {
        ~BackendRestorer() { Core::SetBackend(nullptr); }
    } restorer;

    Core::SetBackend(std::make_unique<Core::NodalysBackend>());

    SECTION("linear RC low-pass matches phasor theory") {
        constexpr double FREQ = 1e3;
        constexpr double RESISTANCE = 1e3;
        constexpr double CAPACITANCE = 100e-9;
        Core::VoltageSource source;
        source.SetName("V1");
        source.SetSourceType(Core::Source::SourceType::AC);
        source.SetAC({.Amplitude = 4.0, .Frequency = FREQ, .Offset = 1.5});
        Core::Resistor r1;
        r1.SetName("R1");
        r1.SetValue(RESISTANCE);
        Core::Capacitor c1;
        c1.SetName("C1");
        c1.SetValue(CAPACITANCE);
        Core::Ground gnd;

        Core::Circuit circuit;
        circuit.Add(source, {1, 0});
        circuit.Add(r1, {1, 2});
        circuit.Add(c1, {2, 0});
        circuit.Add(gnd, {0});

        const Core::HarmonicBalanceRun run =
            Core::RunHarmonicBalance(circuit, {.FundamentalFrequency = FREQ, .Harmonics = 5, .Samples = 32});
        REQUIRE(run.Result.has_value());
        const Core::HarmonicBalance &hb = *run.Result;
        REQUIRE(hb.Frequencies.size() == 6);
        REQUIRE(hb.NodePhasors.size() == 3);
        CHECK(hb.Strategy == "linear");

        // At DC, capacitor is open so v(2) == 1.5 V
        CHECK_THAT(hb.NodePhasors[2][0].real(), WithinAbs(1.5, 1e-6));
        CHECK_THAT(hb.NodePhasors[2][0].imag(), WithinAbs(0.0, 1e-9));

        // At 1 kHz, V1 peak phasor for Amplitude * sin(w*t) = Re(-j * Amplitude * e^{jwt}) = -j * 4.0
        const double omega = 2.0 * std::numbers::pi * FREQ;
        const std::complex<double> vin(0.0, -4.0);
        const std::complex<double> expected_vout =
            vin / (1.0 + std::complex<double>(0.0, omega * RESISTANCE * CAPACITANCE));
        CHECK_THAT(hb.NodePhasors[2][1].real(), WithinAbs(expected_vout.real(), 1e-5));
        CHECK_THAT(hb.NodePhasors[2][1].imag(), WithinAbs(expected_vout.imag(), 1e-5));
        CHECK_THAT(Core::ComputeHarmonicBalanceThd(hb.NodePhasors[2]), WithinAbs(0.0, 1e-8));
    }

    SECTION("diode half-wave rectifier matches steady-state transient Fourier coefficients") {
        constexpr double FREQ = 1e3;
        constexpr double PERIOD = 1.0 / FREQ;
        Core::VoltageSource source;
        source.SetName("V1");
        source.SetSourceType(Core::Source::SourceType::AC);
        source.SetAC({.Amplitude = 5.0, .Frequency = FREQ});
        Core::Diode diode(Core::ComponentType::DIODE);
        diode.SetName("D1");
        Core::Resistor load;
        load.SetName("R1");
        load.SetValue(1e3);
        Core::Capacitor filter;
        filter.SetName("C1");
        filter.SetValue(1e-6);
        Core::Ground gnd;

        Core::Circuit circuit;
        circuit.Add(source, {1, 0});
        circuit.Add(diode, {1, 2});
        circuit.Add(load, {2, 0});
        circuit.Add(filter, {2, 0});
        circuit.Add(gnd, {0});

        const Core::HarmonicBalanceRun hb_run =
            Core::RunHarmonicBalance(circuit, {.FundamentalFrequency = FREQ, .Harmonics = 8, .Samples = 128});
        REQUIRE(hb_run.Result.has_value());
        const Core::HarmonicBalance &hb = *hb_run.Result;
        REQUIRE(hb.NodePhasors[2].size() == 9);
        CHECK(hb.NodePhasors[2][0].real() > 2.5);
        CHECK(Core::ComputeHarmonicBalanceThd(hb.NodePhasors[2]) > 0.05);

        // Compare against steady state of a 40-cycle transient run using trapezoidal integration over the final cycle
        const Core::TransientRun tran_run =
            Core::RunTransient(circuit, {.StopTime = 40.0 * PERIOD, .TimeStep = PERIOD / 256.0}, std::nullopt, {});
        REQUIRE(tran_run.Result.has_value());
        const Core::Transient &tr = *tran_run.Result;
        const double t_start = 39.0 * PERIOD;
        double sum_dc = 0.0;
        std::complex<double> sum_h1(0.0, 0.0);
        for (std::size_t i = 1; i < tr.Times.size(); ++i) {
            if (tr.Times[i] <= t_start) {
                continue;
            }
            const double t0 = std::max(tr.Times[i - 1], t_start);
            const double t1 = tr.Times[i];
            const double dt = t1 - t0;
            const double v0 = tr.NodeVoltages[2][i - 1];
            const double v1 = tr.NodeVoltages[2][i];
            const double t_mid = 0.5 * (t0 + t1);
            const double v_mid = 0.5 * (v0 + v1);
            sum_dc += v_mid * dt;
            const double angle = 2.0 * std::numbers::pi * FREQ * t_mid;
            sum_h1 += v_mid * std::complex<double>(std::cos(angle), -std::sin(angle)) * dt;
        }
        const double tran_dc = sum_dc / PERIOD;
        const std::complex<double> tran_h1 = 2.0 * sum_h1 / PERIOD;

        CHECK_THAT(hb.NodePhasors[2][0].real(), WithinAbs(tran_dc, 2e-2));
        CHECK_THAT(std::abs(hb.NodePhasors[2][1]), WithinAbs(std::abs(tran_h1), 2e-2));
    }

    SECTION("two-tone nonlinear cubic stage returns mixing products and second-tone metadata") {
        Core::VoltageSource v1;
        v1.SetName("V1");
        v1.SetSourceType(Core::Source::SourceType::AC);
        v1.SetAC({.Amplitude = 0.5, .Frequency = 1e3});
        Core::VoltageSource v2;
        v2.SetName("V2");
        v2.SetSourceType(Core::Source::SourceType::AC);
        v2.SetAC({.Amplitude = 0.5, .Frequency = 1.1e3});
        Core::BehavioralSource nonlinear(Core::ComponentType::BEHAVIORAL_CURRENT);
        nonlinear.SetName("B1");
        nonlinear.SetExpression("0.01*V(OUT)^3");
        Core::Resistor r1;
        r1.SetName("R1");
        r1.SetValue(100.0);
        Core::Resistor r2;
        r2.SetName("R2");
        r2.SetValue(100.0);
        Core::Resistor load;
        load.SetName("RL");
        load.SetValue(100.0);
        Core::Ground gnd;

        Core::Circuit circuit;
        circuit.Add(v1, {1, 0});
        circuit.Add(v2, {3, 0});
        circuit.Add(r1, {1, 2});
        circuit.Add(r2, {3, 2});
        circuit.Add(load, {2, 0});
        circuit.Add(nonlinear, {2, 0});
        circuit.Add(gnd, {0});
        circuit.NameNet("OUT", 2);

        const Core::HarmonicBalanceRun hb_run = Core::RunHarmonicBalance(
            circuit,
            {.FundamentalFrequency = 1e3,
             .Harmonics = 3,
             .Samples = 0,
             .SecondTone = {.IsEnabled = true, .Frequency = 1.1e3, .Truncation = Core::MixingTruncation::DIAMOND}});
        REQUIRE(hb_run.Result.has_value());
        const Core::HarmonicBalance &hb = *hb_run.Result;
        REQUIRE(hb.SecondToneFrequency.has_value());
        CHECK_THAT(*hb.SecondToneFrequency, WithinAbs(1.1e3, 1e-9));
        // Diamond of order 3 keeps DC + 12 positive products = 13 bins
        REQUIRE(hb.Products.size() == 13);
        REQUIRE(hb.Frequencies.size() == 13);
        const auto im3_lower = std::ranges::find(hb.Products, Core::MixingProduct{.Tone1Order = 2, .Tone2Order = -1});
        REQUIRE(im3_lower != hb.Products.end());
        const auto im3_idx = static_cast<std::size_t>(im3_lower - hb.Products.begin());
        CHECK_THAT(hb.Frequencies[im3_idx], WithinAbs(900.0, 1e-6));
        CHECK(std::abs(hb.NodePhasors[2][im3_idx]) > 1e-4);
    }
}

TEST_CASE("Nodalys simulates behavioral sources and does not list them among what it cannot", "[nodalys][behavioral]") {
    const Core::NodalysBackend backend;
    const Core::BackendCapabilities &capabilities = backend.GetCapabilities();
    CHECK_FALSE(capabilities.UnsupportedParts.contains(Core::ComponentType::BEHAVIORAL_VOLTAGE));
    CHECK_FALSE(capabilities.UnsupportedParts.contains(Core::ComponentType::BEHAVIORAL_CURRENT));
    for (const Core::AnalysisKind kind : {Core::AnalysisKind::OPERATING_POINT,
                                          Core::AnalysisKind::TRANSIENT,
                                          Core::AnalysisKind::AC_SWEEP,
                                          Core::AnalysisKind::DC_SWEEP,
                                          Core::AnalysisKind::NOISE,
                                          Core::AnalysisKind::TRANSFER_FUNCTION,
                                          Core::AnalysisKind::SENSITIVITY,
                                          Core::AnalysisKind::POLE_ZERO,
                                          Core::AnalysisKind::HARMONIC_BALANCE}) {
        const BehavioralStage stage("1m*tanh(V(IN)/26m) + V(IN)^2");
        INFO(Core::GetAnalysisKindName(kind));
        CHECK_FALSE(Core::FindUnsupported(backend, stage.Circuit, kind).has_value());
    }
}

TEST_CASE("Nodalys refuses, before the run and by name, an expression it cannot read", "[nodalys][behavioral]") {
    const Core::NodalysBackend backend;
    const auto reason = [&backend](const std::string &expression, const Core::AnalysisKind kind) {
        const BehavioralStage stage(expression);
        return Core::FindUnsupported(backend, stage.Circuit, kind).value_or("");
    };
    // limit() is a Monte Carlo function in ngspice, so a clamp written with it would mean something else there
    CHECK(reason("limit(V(IN), -1, 1)", Core::AnalysisKind::OPERATING_POINT).contains("Monte Carlo"));
    CHECK(reason("limit(V(IN), -1, 1)", Core::AnalysisKind::OPERATING_POINT).contains("B1"));
    CHECK(reason("atan2(V(IN), 2)", Core::AnalysisKind::TRANSIENT).contains("atan2"));
    CHECK(reason("V(IN) * hertz", Core::AnalysisKind::AC_SWEEP).contains("hertz"));
    CHECK(reason("gauss(1, 2)", Core::AnalysisKind::OPERATING_POINT).contains("random numbers"));
    CHECK(reason("V(IN) % 2", Core::AnalysisKind::OPERATING_POINT).contains("\"%\""));
    // The harmonic balance has no instant to give `time`, so a time-dependent expression is refused there only
    CHECK(reason("V(IN) * time", Core::AnalysisKind::HARMONIC_BALANCE).contains("reads time"));
    CHECK(reason("V(IN) * time", Core::AnalysisKind::TRANSIENT).empty());
    CHECK(reason("V(IN) * time", Core::AnalysisKind::OPERATING_POINT).empty());
}

TEST_CASE("A run on Nodalys stops with that reason before it reaches the engine", "[nodalys][behavioral]") {
    const TestSupport::NodalysInUse in_use;
    const BehavioralStage stage("limit(V(IN), -1, 1)");
    const Core::OperatingPointRun run = Core::RunOperatingPoint(stage.Circuit);
    REQUIRE_FALSE(run.Result.has_value());
    CHECK(run.Result.error()
          == Core::FindUnsupported(Core::GetBackend(), stage.Circuit, Core::AnalysisKind::OPERATING_POINT).value());
}

TEST_CASE("A behavioral source whose expression has no value says which one and why", "[nodalys][behavioral]") {
    Core::NodalysBackend backend;
    // The square root of 2 V - 5 V, with the supply the only thing that sets the node
    const BehavioralStage stage("sqrt(V(IN) - 5)");
    const Core::OperatingPointRun run = backend.RunOperatingPoint(stage.Circuit, std::nullopt, false);
    REQUIRE_FALSE(run.Result.has_value());
    CHECK(run.Result.error().contains("B1"));
    CHECK(run.Result.error().contains("sqrt("));
}

TEST_CASE("The results of Nodalys hold the nodes of the circuit, though a current that a source reads adds a probe",
          "[nodalys][behavioral]") {
    Core::NodalysBackend backend;
    const BehavioralStage stage("1k*I(R1)");
    const int node_count = stage.Circuit.GetNodeCount();

    const Core::OperatingPointRun point = backend.RunOperatingPoint(stage.Circuit, std::nullopt, false);
    REQUIRE(point.Result.has_value());
    CHECK(point.Result->NodeVoltages.size() == static_cast<std::size_t>(node_count));
    // 2 V across 1k is 2 mA, read through the probe of R1, times 1k
    CHECK_THAT(point.Result->NodeVoltages[2], WithinAbs(2.0, 1e-6));

    const Core::TransientRun transient =
        backend.RunTransient(stage.Circuit, {.StopTime = 1e-4, .TimeStep = 1e-5}, std::nullopt, {});
    REQUIRE(transient.Result.has_value());
    CHECK(transient.Result->NodeVoltages.size() == static_cast<std::size_t>(node_count));

    const Core::DCSweepRun sweep =
        backend.RunDCSweep(stage.Circuit,
                           {.Swept = {.Source = "V1", .Start = 0.0, .Stop = 2.0, .Step = 1.0}},
                           std::nullopt,
                           {},
                           false);
    REQUIRE(sweep.Result.has_value());
    CHECK(sweep.Result->Curves.front().NodeVoltages.size() == static_cast<std::size_t>(node_count));

    const Core::ACSweepRun ac = backend.RunACSweep(stage.Circuit,
                                                   {.StartFrequency = 1e3, .StopFrequency = 1e4, .PointsPerDecade = 1},
                                                   std::nullopt,
                                                   {},
                                                   false);
    REQUIRE(ac.Result.has_value());
    CHECK(ac.Result->NodeMagnitudesDecibels.size() == static_cast<std::size_t>(node_count));
    CHECK(ac.Result->NodePhasesDegrees.size() == static_cast<std::size_t>(node_count));
}

TEST_CASE("A behavioral current source and voltage source report their current like their kind",
          "[nodalys][behavioral]") {
    Core::NodalysBackend backend;
    const BehavioralStage voltage("V(IN)*3");
    const Core::OperatingPointRun voltage_run = backend.RunOperatingPoint(voltage.Circuit, std::nullopt, false);
    REQUIRE(voltage_run.Result.has_value());
    // 6 V into 1k: the source delivers 6 mA, so it reports -6 mA into its + terminal
    CHECK_THAT(CurrentOf(*voltage_run.Result, "B1"), WithinAbs(-6e-3, 1e-9));

    const BehavioralStage current("V(IN)*1m", Core::ComponentType::BEHAVIORAL_CURRENT);
    const Core::OperatingPointRun current_run = backend.RunOperatingPoint(current.Circuit, std::nullopt, false);
    REQUIRE(current_run.Result.has_value());
    // 2 mA from + to - through the source, which pulls OUT to -2 V
    CHECK_THAT(CurrentOf(*current_run.Result, "B1"), WithinAbs(2e-3, 1e-9));
    CHECK_THAT(current_run.Result->NodeVoltages[2], WithinAbs(-2.0, 1e-6));
}

TEST_CASE("Nodalys results carry rating warnings for overloaded parts and blown fuses", "[nodalys][ratings]") {
    Core::NodalysBackend backend;

    SECTION("an overloaded diode earns a rating warning in the operating point") {
        Core::VoltageSource source;
        source.SetName("V1");
        source.SetValue(10.0);
        Core::Diode diode(Core::ComponentType::DIODE);
        diode.SetName("D1");
        Core::Resistor resistor;
        resistor.SetName("R1");
        resistor.SetValue(10.0);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(source, {1, 0});
        circuit.Add(diode, {1, 2});
        circuit.Add(resistor, {2, 0});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        REQUIRE_FALSE(run.Result->Warnings.empty());
        CHECK(run.Result->Warnings.front().contains("D1"));
    }

    SECTION("a blown fuse earns a blow-time warning in the transient") {
        Core::VoltageSource source;
        source.SetName("V1");
        source.SetValue(10.0);
        Core::Fuse fuse;
        fuse.SetName("FU1");
        fuse.SetParameters({.RatedCurrent = 1.0, .MeltingI2t = 1e-3, .ColdResistance = 0.1, .BlownResistance = 1e9});
        Core::Resistor load;
        load.SetName("R1");
        load.SetValue(1.0);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(source, {1, 0});
        circuit.Add(fuse, {1, 2});
        circuit.Add(load, {2, 0});
        circuit.Add(ground, {0});

        const Core::TransientRun run =
            backend.RunTransient(circuit, {.StopTime = 1e-3, .TimeStep = 1e-5}, std::nullopt, {});
        REQUIRE(run.Result.has_value());
        REQUIRE_FALSE(run.Result->Warnings.empty());
        CHECK(std::ranges::any_of(run.Result->Warnings,
                                  [](const std::string &warning) { return warning.contains("FU1 blew at"); }));
    }
}

TEST_CASE("Nodalys names switch and push-button currents after the part", "[nodalys][switch]") {
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetValue(5.0);
    Core::Switch sw(Core::ComponentType::SWITCH);
    sw.SetName("SW1");
    sw.SetClosed(true);
    Core::Switch pb(Core::ComponentType::PUSH_BUTTON);
    pb.SetName("PB1");
    pb.SetClosed(true);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(sw, {1, 2});
    circuit.Add(pb, {2, 3});
    circuit.Add(load, {3, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    CHECK_THAT(CurrentOf(*run.Result, "SW1"), WithinRel(5e-3, 1e-4));
    CHECK_THAT(CurrentOf(*run.Result, "PB1"), WithinRel(5e-3, 1e-4));
}

TEST_CASE("A live run on Nodalys follows a switch that opens and a potentiometer that turns", "[nodalys][live]") {
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetValue(10.0);
    Core::Potentiometer pot;
    pot.SetName("RV1");
    pot.SetValue(4e3);
    pot.SetWiper(0.25);
    Core::Switch contact(Core::ComponentType::SWITCH);
    contact.SetName("SW1");
    contact.SetClosed(true);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(pot, {1, 0, 2});
    circuit.Add(contact, {1, 3});
    circuit.Add(load, {3, 0});
    circuit.Add(ground, {0});

    // The changes wait in the mailbox, as the editor leaves them, and the run takes them after its first chunk
    Core::Potentiometer turned = pot;
    turned.SetWiper(0.75);
    Core::Switch opened = contact;
    opened.SetClosed(false);
    Core::RunControl control;
    control.SendChanges(Core::DescribeLiveChange(turned));
    control.SendChanges(Core::DescribeLiveChange(opened));

    // A chunk covers 30 ms of the clock, so this pace cuts the millisecond into a few chunks
    Core::NodalysBackend backend;
    const Core::RunMonitor monitor{.Control = &control, .OnChunk = {}, .LivePace = 1e-2};
    const Core::TransientRun run =
        backend.RunTransient(circuit, {.StopTime = 1e-3, .TimeStep = 1e-5}, std::nullopt, monitor);
    REQUIRE(run.Result.has_value());

    // The wiper divides 10 V: 3k of 4k below it at first, then 1k of 4k
    const std::vector<double> &wiper = run.Result->NodeVoltages[2];
    CHECK_THAT(wiper.front(), WithinRel(7.5, 1e-6));
    CHECK_THAT(wiper.back(), WithinRel(2.5, 1e-6));
    // The closed switch puts the supply on the load, and the open one leaves it at ground
    const std::vector<double> &loaded = run.Result->NodeVoltages[3];
    CHECK_THAT(loaded.front(), WithinRel(10.0, 1e-3));
    CHECK_THAT(loaded.back(), WithinAbs(0.0, 1e-3));
}

TEST_CASE("Nodalys sensitivity includes block instances by their dominant inner element", "[nodalys][sensitivity]") {
    Core::Resistor top;
    top.SetName("R1");
    top.SetValue(1e3);
    Core::Resistor bottom;
    bottom.SetName("R2");
    bottom.SetValue(3e3);
    auto definition = std::make_shared<Core::SubcircuitDefinition>();
    definition->Name = "divider";
    definition->Pins = {{"IN", 1}, {"OUT", 2}};
    definition->Body.Add(top, {1, 2});
    definition->Body.Add(bottom, {2, 0});

    Core::SubcircuitInstance instance("divider", {"IN", "OUT"});
    instance.SetName("X1");
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetValue(4.0);
    const Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(instance, {1, 2});
    circuit.Add(ground, {0});
    circuit.AddSubcircuit(definition);

    Core::NodalysBackend backend;
    const Core::SensitivityRun run = backend.RunSensitivity(circuit, {.OutputNode = 2});
    REQUIRE(run.Result.has_value());
    const auto found = std::ranges::find(run.Result->Parts, "X1", &Core::PartSensitivity::Name);
    REQUIRE(found != run.Result->Parts.end());
    CHECK(found->Unit == "Ohm");
    CHECK_THAT(std::abs(found->Normalized), WithinRel(0.75, 1e-4));
}

TEST_CASE("Nodalys simulates a block kept as SPICE text, each instance with its own nodes and parameters",
          "[nodalys][spice_text]") {
    // A series resistor from a parameter, and a node MID of the block's own that two instances must not share
    const SpiceBlockCircuit blocks("R1 IN MID {RTOP}\nR2 MID OUT {RTOP}\n");
    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(blocks.Circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    // Each instance is 2k with the default; 10 V over 2k + 2k + 4k puts node 2 at 7.5 V and node 3 at 5 V
    CHECK_THAT(run.Result->NodeVoltages[2], WithinRel(7.5, 1e-6));
    CHECK_THAT(run.Result->NodeVoltages[3], WithinRel(5.0, 1e-6));
    // The results hold the nodes of the circuit only, not the two MID nodes
    CHECK(run.Result->NodeVoltages.size() == 4);
    CHECK_THAT(CurrentOf(*run.Result, "X1.R1"), WithinRel(CurrentOf(*run.Result, "X1.R2"), 1e-6));
    CHECK_THAT(CurrentOf(*run.Result, "X1.R1"), WithinRel(10.0 / 8e3, 1e-6));

    // An instance value replaces the default of its own instance only
    SpiceBlockCircuit overridden("R1 IN MID {RTOP}\nR2 MID OUT {RTOP}\n");
    overridden.Second.SetParameter("RTOP", 3e3);
    const Core::OperatingPointRun changed = backend.RunOperatingPoint(overridden.Circuit, std::nullopt, false);
    REQUIRE(changed.Result.has_value());
    // 2k, then 6k, then 4k: node 3 is 10 V * 4k / 12k
    CHECK_THAT(changed.Result->NodeVoltages[3], WithinRel(10.0 * 4e3 / 12e3, 1e-6));
}

TEST_CASE("A block kept as SPICE text runs a transient and an AC sweep on Nodalys", "[nodalys][spice_text]") {
    // Each instance is a 1k resistor and a 100 nF capacitor from an expression, so the circuit is two RC sections
    SpiceBlockCircuit blocks("R1 IN OUT {RTOP}\nC1 OUT 0 {100n}\n");
    Core::NodalysBackend backend;
    const Core::Transient transient = RunTransient(backend, blocks.Circuit, 2e-3, 1e-6);
    CHECK(transient.NodeVoltages[2].back() > 0.0);
    const Core::ACSweepRun sweep =
        backend.RunACSweep(blocks.Circuit,
                           {.StartFrequency = 10.0, .StopFrequency = 1e5, .PointsPerDecade = 5},
                           std::nullopt,
                           {},
                           false);
    CHECK(sweep.Result.has_value());
}

TEST_CASE("Nodalys tells before the run that a block kept as SPICE text holds what it cannot simulate",
          "[nodalys][spice_text]") {
    const Core::NodalysBackend backend;
    const SpiceBlockCircuit fine("R1 IN OUT {RTOP}\n");
    CHECK_FALSE(Core::FindUnsupported(backend, fine.Circuit, Core::AnalysisKind::OPERATING_POINT).has_value());

    const SpiceBlockCircuit cswitch("W1 OUT IN 0 V1 WMOD\nR1 IN OUT 1k\n");
    const std::optional<std::string> reason =
        Core::FindUnsupported(backend, cswitch.Circuit, Core::AnalysisKind::TRANSIENT);
    REQUIRE(reason.has_value());
    CHECK(reason->contains("SERIES"));
    CHECK(reason->contains("W1 OUT IN 0 V1 WMOD"));
    CHECK(reason->contains("current-controlled switch"));

    // The run says the same, since the editor disabled it before
    const TestSupport::NodalysInUse in_use;
    const Core::OperatingPointRun run = Core::RunOperatingPoint(cswitch.Circuit);
    REQUIRE_FALSE(run.Result.has_value());
    CHECK(run.Result.error() == *reason);
}

TEST_CASE("A model parameter of a block kept as SPICE text that Nodalys does not read comes back as a message",
          "[nodalys][spice_text]") {
    const SpiceBlockCircuit blocks("D1 IN OUT DMOD\n.model DMOD D(IS=1e-14 CJS=2p)\n");
    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(blocks.Circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    REQUIRE_FALSE(run.Messages.empty());
    CHECK(run.Messages.front().Text.contains("CJS"));
    CHECK_FALSE(run.Messages.front().FromErrorStream);
}

TEST_CASE("An open-drain logic gate releases to an external 12 V pull-up on high and sinks current on low",
          "[nodalys]") {
    Core::LogicInput input;
    input.SetName("IN1");
    input.SetHigh(false); // 0 V -> NOT gate output is logical HIGH -> HIGH_Z
    Core::VCC supply12;
    supply12.SetName("V12");
    supply12.SetValue(12.0);
    Core::Resistor pullup;
    pullup.SetName("R1");
    pullup.SetValue(1000.0);
    Core::LogicPart gate(Core::ComponentType::NOT);
    gate.SetName("U1");
    gate.SetParameters({.LogicLevel = 5.0, .PropagationDelay = 10e-9, .OutputMode = Core::LogicOutputMode::OPEN_DRAIN});
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(input, {1});
    circuit.Add(supply12, {2});
    circuit.Add(pullup, {2, 3});
    circuit.Add(gate, {1, 3});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun released = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(released.Result.has_value());
    CHECK_THAT(released.Result->NodeVoltages[3], WithinRel(12.0, 1e-4));

    // Set input HIGH -> NOT gate output is LOW -> sinks the 12 V pull-up through its 50 Ohm pull-down
    Core::Circuit sinking_circuit;
    input.SetHigh(true);
    sinking_circuit.Add(input, {1});
    sinking_circuit.Add(supply12, {2});
    sinking_circuit.Add(pullup, {2, 3});
    sinking_circuit.Add(gate, {1, 3});
    sinking_circuit.Add(ground, {0});
    const Core::OperatingPointRun sinking = backend.RunOperatingPoint(sinking_circuit, std::nullopt, false);
    REQUIRE(sinking.Result.has_value());
    CHECK_THAT(sinking.Result->NodeVoltages[3], WithinRel(12.0 * 50.0 / 1050.0, 1e-4));
}

TEST_CASE("Logic-level and power VDMOS presets conduct with low RDS(on) and block below VGS(th)", "[nodalys][vdmos]") {
    Core::NodalysBackend backend;

    // Logic-level NMOS presets (5 V gate drive switches a 12 V / 10 Ohm load cleanly)
    for (const char *name : {"2N7002", "BSS138", "AO3400", "IRLZ44N"}) {
        CAPTURE(name);
        const auto run_with_gate = [&](const double vgs) {
            Core::VCC vdd;
            vdd.SetName("VDD");
            vdd.SetValue(12.0);
            Core::Resistor rload;
            rload.SetName("RL");
            rload.SetValue(10.0);
            Core::VoltageSource vgate;
            vgate.SetName("VG");
            vgate.SetValue(vgs);
            Core::MOSFET nmos(Core::ComponentType::NMOS);
            nmos.SetName("M1");
            nmos.SetModel(*Core::FindMOSFETModel(Core::ComponentType::NMOS, name));
            Core::Ground ground;

            Core::Circuit circuit;
            circuit.Add(vdd, {1});
            circuit.Add(rload, {1, 2});
            circuit.Add(vgate, {3, 0});
            circuit.Add(nmos, {2, 3, 0});
            circuit.Add(ground, {0});
            const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
            REQUIRE(run.Result.has_value());
            return run.Result->NodeVoltages[2];
        };
        // Off below VTO (0.5 V) -> drain stays at 12 V; on at 5 V -> power parts drop below 0.1 V
        CHECK_THAT(run_with_gate(0.5), WithinRel(12.0, 1e-4));
        const double v_drain_on = run_with_gate(5.0);
        CHECK(v_drain_on < 3.0);
        if (std::string_view(name) == "AO3400" || std::string_view(name) == "IRLZ44N") {
            CHECK(v_drain_on < 0.08);
        }
    }

    // Logic-level and power PMOS high-side presets (source at 12 V, load to ground)
    for (const char *name : {"BSS84", "AO3401", "IRF9Z34N"}) {
        CAPTURE(name);
        const auto run_with_gate = [&](const double vgate) {
            Core::VCC vdd;
            vdd.SetName("VDD");
            vdd.SetValue(12.0);
            Core::Resistor rload;
            rload.SetName("RL");
            rload.SetValue(10.0);
            Core::VoltageSource vg;
            vg.SetName("VG");
            vg.SetValue(vgate);
            Core::MOSFET pmos(Core::ComponentType::PMOS);
            pmos.SetName("M1");
            pmos.SetModel(*Core::FindMOSFETModel(Core::ComponentType::PMOS, name));
            Core::Ground ground;

            Core::Circuit circuit;
            circuit.Add(vdd, {1});
            circuit.Add(pmos, {2, 3, 1});
            circuit.Add(vg, {3, 0});
            circuit.Add(rload, {2, 0});
            circuit.Add(ground, {0});
            const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
            REQUIRE(run.Result.has_value());
            return run.Result->NodeVoltages[2];
        };
        // VGS = 0 V (gate at 12 V) keeps PMOS off; gate pulled to 0 V turns it on cleanly
        CHECK_THAT(run_with_gate(12.0), WithinAbs(0.0, 1e-4));
        const double v_load_on = run_with_gate(0.0);
        CHECK(v_load_on > 7.5);
        if (std::string_view(name) == "AO3401" || std::string_view(name) == "IRF9Z34N") {
            CHECK(v_load_on > 11.7);
        }
    }
}

TEST_CASE("VDMOS presets exhibit gate charge Miller delay and intrinsic body diode conduction", "[nodalys][vdmos]") {
    Core::NodalysBackend backend;

    // 1) Nonlinear Miller CGD slows drain turn-on through a 1 kOhm gate drive resistor compared with 0 F capacitances
    const auto measure_mid_drain = [&](const bool with_caps) {
        Core::VCC vdd;
        vdd.SetName("VDD");
        vdd.SetValue(12.0);
        Core::Resistor rload;
        rload.SetName("RL");
        rload.SetValue(24.0);
        Core::Resistor rgate;
        rgate.SetName("RG");
        rgate.SetValue(1000.0);
        Core::VoltageSource vdrive;
        vdrive.SetName("V1");
        vdrive.SetSourceType(Core::Source::SourceType::PULSE);
        vdrive.SetPulse(Core::PulseParameters{.Low = 0.0,
                                              .High = 5.0,
                                              .Delay = 100e-9,
                                              .RiseTime = 10e-9,
                                              .FallTime = 10e-9,
                                              .Width = 5e-6,
                                              .Period = 10e-6});
        Core::MOSFET nmos(Core::ComponentType::NMOS);
        nmos.SetName("M1");
        nmos.SetModel(*Core::FindMOSFETModel(Core::ComponentType::NMOS, "IRLZ44N"));
        if (!with_caps) {
            Core::MOSFETParameters nocap = nmos.GetParameters();
            nocap.GateSourceCapacitance = 0.0;
            nocap.GateDrainMinCapacitance = 0.0;
            nocap.GateDrainMaxCapacitance = 0.0;
            nmos.SetCustomParameters(nocap);
        }
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(vdd, {1});
        circuit.Add(rload, {1, 2});
        circuit.Add(vdrive, {4, 0});
        circuit.Add(rgate, {4, 3});
        circuit.Add(nmos, {2, 3, 0});
        circuit.Add(ground, {0});
        const Core::TransientRun run =
            backend.RunTransient(circuit, {.StopTime = 350e-9, .TimeStep = 5e-9}, std::nullopt, {});
        REQUIRE(run.Result.has_value());
        return run.Result->NodeVoltages[2].back();
    };
    // At t = 350 ns (250 ns after gate step), zero-cap IRLZ44N is fully on while full-cap is slowed by Cgs + Miller Cgd
    CHECK(measure_mid_drain(false) < 0.05);
    CHECK(measure_mid_drain(true) > measure_mid_drain(false) + 0.1);

    // 2) Body diode conducts reverse drain current even with gate shorted to source (VGS = 0)
    {
        Core::CurrentSource irev;
        irev.SetName("I1");
        irev.SetValue(1.0); // Pull 1 A out of drain (node 1) into source (node 0) to forward-bias body diode
        Core::MOSFET nmos(Core::ComponentType::NMOS);
        nmos.SetName("M1");
        const Core::MOSFETModel *irlz = Core::FindMOSFETModel(Core::ComponentType::NMOS, "IRLZ44N");
        REQUIRE(irlz != nullptr);
        nmos.SetModel(*irlz);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(irev, {1, 0});
        circuit.Add(nmos, {1, 0, 0});
        circuit.Add(ground, {0});
        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        // Source-to-drain forward body diode drop clamps drain around -0.7 V..-0.9 V
        CHECK(run.Result->NodeVoltages[1] < -0.5);
        CHECK(run.Result->NodeVoltages[1] > -1.2);
    }
    {
        Core::CurrentSource irev;
        irev.SetName("I1");
        irev.SetValue(1.0); // Push 1 A from source (node 0) into drain (node 1) for PMOS body diode
        Core::MOSFET pmos(Core::ComponentType::PMOS);
        pmos.SetName("M1");
        const Core::MOSFETModel *ao3401 = Core::FindMOSFETModel(Core::ComponentType::PMOS, "AO3401");
        REQUIRE(ao3401 != nullptr);
        pmos.SetModel(*ao3401);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(irev, {0, 1});
        circuit.Add(pmos, {1, 0, 0});
        circuit.Add(ground, {0});
        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        CHECK(run.Result->NodeVoltages[1] > 0.5);
        CHECK(run.Result->NodeVoltages[1] < 1.2);
    }
}

TEST_CASE("Tri-state buffer part drives active output, floats to bias voltage when disabled, and refuses ngspice",
          "[nodalys][digital]") {
    const Core::NgspiceBackend ngspice;
    CHECK(Core::FindUnsupported(ngspice,
                                std::set<Core::ComponentType>{Core::ComponentType::TRI_STATE_BUFFER},
                                Core::AnalysisKind::OPERATING_POINT)
              .has_value());

    Core::LogicInput data_in;
    data_in.SetName("IN1");
    data_in.SetHigh(true);
    Core::LogicInput enable_in;
    enable_in.SetName("EN1");
    enable_in.SetHigh(true);
    Core::VCC vbias;
    vbias.SetName("VB");
    vbias.SetValue(2.5);
    Core::Resistor rbias;
    rbias.SetName("RB");
    rbias.SetValue(100e3);
    Core::LogicPart buffer(Core::ComponentType::TRI_STATE_BUFFER);
    buffer.SetName("U1");
    Core::Ground ground;

    Core::Circuit enabled_circuit;
    enabled_circuit.Add(data_in, {1});
    enabled_circuit.Add(enable_in, {2});
    enabled_circuit.Add(vbias, {3});
    enabled_circuit.Add(rbias, {3, 4});
    enabled_circuit.Add(buffer, {1, 2, 4});
    enabled_circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun enabled = backend.RunOperatingPoint(enabled_circuit, std::nullopt, false);
    REQUIRE(enabled.Result.has_value());
    CHECK_THAT(enabled.Result->NodeVoltages[4], WithinRel(5.0, 1e-2));

    // Disable EN -> Y enters HIGH_Z and 100 kOhm bias pulls output node 4 to 2.5 V
    enable_in.SetHigh(false);
    Core::Circuit disabled_circuit;
    disabled_circuit.Add(data_in, {1});
    disabled_circuit.Add(enable_in, {2});
    disabled_circuit.Add(vbias, {3});
    disabled_circuit.Add(rbias, {3, 4});
    disabled_circuit.Add(buffer, {1, 2, 4});
    disabled_circuit.Add(ground, {0});

    const Core::OperatingPointRun disabled = backend.RunOperatingPoint(disabled_circuit, std::nullopt, false);
    REQUIRE(disabled.Result.has_value());
    CHECK_THAT(disabled.Result->NodeVoltages[4], WithinRel(2.5 * 1e9 / (1e9 + 100e3), 1e-6));
}
