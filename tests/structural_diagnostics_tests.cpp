/**
 * @file    structural_diagnostics_tests.cpp
 * @brief   Tests for pre-solve structural diagnostics, failed Newton worst-residual reporting, and GUI marker state.
 */

#include "analysis/run_report.h"
#include "circuit/circuit.h"
#include "circuit/components/behavioral_source.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/clock.h"
#include "circuit/components/controlled_source.h"
#include "circuit/components/current_source.h"
#include "circuit/components/ground.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/logic_output.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/net_label.h"
#include "circuit/components/resistor.h"
#include "circuit/components/subcircuit_pin.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "results/result_store.h"
#include "simulation/simulator.h"
#include "simulation/structural_diagnostics.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <nodalys/nodalys.h>
#include <string>
#include <vector>

namespace {

bool HasKind(const std::vector<Core::StructuralDiagnostic> &diagnostics, const Core::StructuralDiagnosticKind kind) {
    return std::ranges::any_of(diagnostics,
                               [kind](const Core::StructuralDiagnostic &diag) { return diag.Kind == kind; });
}

Core::VoltageSource MakeVoltageSource(const char *name, const double volts) {
    Core::VoltageSource source;
    source.SetName(name);
    source.SetValue(volts);
    return source;
}

Core::CurrentSource MakeCurrentSource(const char *name, const double amps) {
    Core::CurrentSource source;
    source.SetName(name);
    source.SetValue(amps);
    return source;
}

Core::Resistor MakeResistor(const char *name, const double ohms) {
    Core::Resistor resistor;
    resistor.SetName(name);
    resistor.SetValue(ohms);
    return resistor;
}

Core::Capacitor MakeCapacitor(const char *name, const double farads) {
    Core::Capacitor capacitor;
    capacitor.SetName(name);
    capacitor.SetValue(farads);
    return capacitor;
}

} // namespace

TEST_CASE("A floating single-connection node is reported with its node and connected part",
          "[structural_diagnostics]") {
    Core::Ground gnd;
    const Core::VoltageSource v1 = MakeVoltageSource("V1", 5.0);
    const Core::Resistor r1 = MakeResistor("R1", 1000.0);
    Core::NetLabel label;
    label.SetNet("HANG");

    Core::Circuit circuit;
    circuit.Add(gnd, {0});
    circuit.Add(v1, {1, 0});
    circuit.Add(r1, {1, 2});
    circuit.Add(label, {2});
    circuit.NameNet("HANG", 2);

    const std::vector<Core::StructuralDiagnostic> diagnostics = Core::DiagnoseCircuitStructure(circuit);
    REQUIRE(diagnostics.size() == 1);
    CHECK(diagnostics[0].Kind == Core::StructuralDiagnosticKind::FLOATING_NODE);
    CHECK(diagnostics[0].Node == 2);
    CHECK(diagnostics[0].ComponentNames == std::vector<std::string>{"R1"});
    CHECK(diagnostics[0].Message.contains("V(hang)"));
    CHECK(diagnostics[0].Message.contains("R1"));
}

TEST_CASE("Intentional one-pin parts do not trigger floating node warnings", "[structural_diagnostics]") {
    Core::Ground gnd;
    Core::VCC vcc;
    vcc.SetName("V1");
    vcc.SetValue(5.0);
    Core::Clock clk;
    clk.SetName("V2");
    Core::LogicInput in;
    in.SetName("V3");
    Core::LogicOutput out;
    Core::SubcircuitPinMarker pin;

    Core::Circuit circuit;
    circuit.Add(gnd, {0});
    circuit.Add(vcc, {1});
    circuit.Add(clk, {2});
    circuit.Add(in, {3});
    circuit.Add(out, {4});
    circuit.Add(pin, {5});

    const std::vector<Core::StructuralDiagnostic> diagnostics = Core::DiagnoseCircuitStructure(circuit);
    CHECK_FALSE(HasKind(diagnostics, Core::StructuralDiagnosticKind::FLOATING_NODE));
}

TEST_CASE("Capacitor-isolated and current-source-isolated nodes report no DC path to ground",
          "[structural_diagnostics]") {
    Core::Ground gnd;
    const Core::VoltageSource v1 = MakeVoltageSource("V1", 5.0);
    const Core::Capacitor c1 = MakeCapacitor("C1", 1e-6);
    const Core::Capacitor c2 = MakeCapacitor("C2", 1e-6);
    const Core::CurrentSource i1 = MakeCurrentSource("I1", 1e-3);
    const Core::Resistor r1 = MakeResistor("R1", 1000.0);

    Core::Circuit cap_isolated;
    cap_isolated.Add(gnd, {0});
    cap_isolated.Add(v1, {1, 0});
    cap_isolated.Add(c1, {1, 2});
    cap_isolated.Add(c2, {2, 0});

    const std::vector<Core::StructuralDiagnostic> cap_diags = Core::DiagnoseCircuitStructure(cap_isolated);
    REQUIRE(cap_diags.size() == 1);
    CHECK(cap_diags[0].Kind == Core::StructuralDiagnosticKind::NO_DC_PATH_TO_GROUND);
    CHECK(cap_diags[0].Node == 2);
    CHECK(cap_diags[0].ComponentNames == std::vector<std::string>{"C1", "C2"});

    Core::Circuit current_isolated;
    current_isolated.Add(gnd, {0});
    current_isolated.Add(i1, {1, 2});
    current_isolated.Add(r1, {1, 2});

    const std::vector<Core::StructuralDiagnostic> cur_diags = Core::DiagnoseCircuitStructure(current_isolated);
    REQUIRE(cur_diags.size() == 2);
    CHECK(HasKind(cur_diags, Core::StructuralDiagnosticKind::NO_DC_PATH_TO_GROUND));
}

TEST_CASE("Pure ideal voltage-source loops are detected including controlled voltage sources",
          "[structural_diagnostics]") {
    Core::Ground gnd;
    const Core::VoltageSource v1 = MakeVoltageSource("V1", 5.0);
    const Core::VoltageSource v2 = MakeVoltageSource("V2", 3.0);
    Core::ControlledSource e1(Core::ComponentType::VCVS);
    e1.SetName("E1");
    e1.SetValue(2.0);

    // Two sources in parallel
    Core::Circuit parallel;
    parallel.Add(gnd, {0});
    parallel.Add(v1, {1, 0});
    parallel.Add(v2, {1, 0});

    const std::vector<Core::StructuralDiagnostic> parallel_diags = Core::DiagnoseCircuitStructure(parallel);
    REQUIRE(HasKind(parallel_diags, Core::StructuralDiagnosticKind::VOLTAGE_SOURCE_LOOP));
    CHECK(parallel_diags.front().ComponentNames == std::vector<std::string>{"V1", "V2"});

    // Ring formed by V1, V2, and VCVS E1
    Core::Circuit ring;
    ring.Add(gnd, {0});
    ring.Add(v1, {1, 0});
    ring.Add(v2, {1, 2});
    ring.Add(e1, {2, 0, 1, 0});

    const std::vector<Core::StructuralDiagnostic> ring_diags = Core::DiagnoseCircuitStructure(ring);
    REQUIRE(ring_diags.size() == 1);
    CHECK(ring_diags[0].Kind == Core::StructuralDiagnosticKind::VOLTAGE_SOURCE_LOOP);
    CHECK(std::ranges::contains(ring_diags[0].ComponentNames, "V1"));
    CHECK(std::ranges::contains(ring_diags[0].ComponentNames, "V2"));
    CHECK(std::ranges::contains(ring_diags[0].ComponentNames, "E1"));
}

TEST_CASE("Valid analog and groundless purely-digital circuits produce zero structural diagnostics",
          "[structural_diagnostics]") {
    Core::Ground gnd;
    const Core::VoltageSource v1 = MakeVoltageSource("V1", 5.0);
    const Core::Resistor r1 = MakeResistor("R1", 1000.0);
    const Core::Resistor r2 = MakeResistor("R2", 1000.0);
    const Core::Capacitor c1 = MakeCapacitor("C1", 1e-6);

    Core::Circuit analog;
    analog.Add(gnd, {0});
    analog.Add(v1, {1, 0});
    analog.Add(r1, {1, 2});
    analog.Add(r2, {2, 0});
    analog.Add(c1, {2, 0});
    CHECK(Core::DiagnoseCircuitStructure(analog).empty());

    Core::LogicInput in_a;
    in_a.SetName("V1");
    Core::LogicInput in_b;
    in_b.SetName("V2");
    Core::LogicPart gate(Core::ComponentType::AND);
    gate.SetName("U1");
    Core::LogicOutput out;

    Core::Circuit digital;
    digital.Add(in_a, {1});
    digital.Add(in_b, {2});
    digital.Add(gate, {1, 2, 3});
    digital.Add(out, {3});
    CHECK(Core::DiagnoseCircuitStructure(digital).empty());
}

TEST_CASE("Failed Newton solve reports the worst-residual node and NodalysBackend maps connected components",
          "[structural_diagnostics]") {
    const TestSupport::NodalysInUse nodalys;

    // A diode network forced to fail Newton convergence in 1 iteration captures its worst-residual node
    Nodalys::CircuitBuilder builder;
    builder.AddVdc("V1", 1, 0, 5.0);
    builder.AddResistor("R1", 1, 2, 100.0);
    builder.AddDiode("D1", 2, 0, Nodalys::DiodeParameters{});
    auto native = builder.Build();
    REQUIRE(native.has_value());

    Nodalys::ConvergenceOptions options;
    options.MaxIterations = 1;
    std::vector<Nodalys::DiagnosticMessage> messages;
    const auto native_result = Nodalys::ComputeOperatingPoint(*native, options, &messages);
    REQUIRE_FALSE(native_result.has_value());
    CHECK(native_result.error().contains("largest residual at"));
    const auto error_msg =
        std::ranges::find_if(messages, [](const Nodalys::DiagnosticMessage &msg) { return msg.IsError; });
    REQUIRE(error_msg != messages.end());
    CHECK((error_msg->Node.has_value() || !error_msg->Element.empty()));

    // Through Core::RunOperatingPoint, a failing behavioral expression reports a diagnostic mapped to the schematic
    Core::Ground gnd;
    const Core::VoltageSource v1 = MakeVoltageSource("V1", 5.0);
    const Core::Resistor r1 = MakeResistor("R1", 1000.0);
    Core::BehavioralSource b1(Core::ComponentType::BEHAVIORAL_VOLTAGE);
    b1.SetName("B1");
    b1.SetExpression("sqrt(-1)");

    Core::Circuit circuit;
    circuit.Add(gnd, {0});
    circuit.Add(v1, {1, 0});
    circuit.Add(r1, {2, 0});
    circuit.Add(b1, {2, 1});

    const Core::OperatingPointRun run = Core::RunOperatingPoint(circuit);
    REQUIRE_FALSE(run.Result.has_value());
    CHECK(run.Result.error().contains("largest residual at"));
    const auto mapped =
        std::ranges::find_if(run.Messages, [](const Core::SimulatorMessage &msg) { return msg.FromErrorStream; });
    REQUIRE(mapped != run.Messages.end());
    CHECK((mapped->Node.has_value() || !mapped->ComponentNames.empty()));
}

TEST_CASE("RunReport marks structural diagnostics as warnings and ResultStore clears markers on circuit edits",
          "[structural_diagnostics]") {
    GUI::ResultStore results;
    results.SetOperatingPoint(Core::OperatingPoint{});
    results.SetDiagnosticMarkers(
        {{.Message = "Floating node 2", .IsError = false, .Node = 2, .ComponentNames = {"R1"}}});
    REQUIRE(results.GetDiagnosticMarkers().size() == 1);

    results.OnCircuitChanged();
    CHECK(results.GetDiagnosticMarkers().empty());

    results.SetOperatingPoint(Core::OperatingPoint{});
    GUI::RunReport report;
    report.Record(GUI::Analysis::OPERATING_POINT,
                  {.Error = std::nullopt,
                   .Messages = {},
                   .Diagnostics = {{.Kind = Core::StructuralDiagnosticKind::FLOATING_NODE,
                                    .Message = "Floating node 2: only connected to R1",
                                    .Node = 2,
                                    .ComponentNames = {"R1"}}},
                   .Seconds = 0.01});
    CHECK(report.GetOutcome(GUI::Analysis::OPERATING_POINT, results, {}) == GUI::RunOutcome::SUCCEEDED_WITH_WARNINGS);
}
