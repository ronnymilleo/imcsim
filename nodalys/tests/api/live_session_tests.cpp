/**
 * @file    live_session_tests.cpp
 * @brief   Tests that a live session keeps the compiled model, applies value changes without recompiling, and
 *          warm-starts the operating point from the previous solution with fewer iterations and the same answer.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "analyses/analyses.h"
#include "api/circuit_impl.h"

#include <nodalys/live_session.h>
#include <nodalys/nodalys.h>

#include <cstddef>
#include <nodalys/circuit_builder.h>
#include <string>
#include <utility>
#include <vector>

namespace {

/// A source driving a resistor and a diode to ground: nonlinear, so a cold start takes several Newton iterations.
const std::string DIODE_PARTS = "V1 in 0 DC 5\n"
                                "R1 in out 1k\n"
                                "D1 out 0 DMOD\n"
                                ".model DMOD D(IS=1e-14 N=1.5 RS=2)\n";

/// A linear divider, whose every solve lands on the same exact point whatever the seed.
const std::string DIVIDER_PARTS = "V1 in 0 DC 5\n"
                                  "R1 in out 1k\n"
                                  "R2 out 0 1k\n";

/// An RC low-pass with a unit AC source, for the sweep on the kept model.
const std::string RC_PARTS = "V1 in 0 DC 0 AC 1\n"
                             "R1 in out 1k\n"
                             "C1 out 0 1u\n";

Nodalys::Circuit ParseCircuit(const std::string &parts) {
    auto parsed = Nodalys::ParseNetlist("session\n" + parts + ".end\n");
    REQUIRE(parsed.has_value());
    return std::move(parsed->CircuitInstance);
}

/**
 * @brief   The iteration count of the operating point line the solve reports, or -1 without one.
 */
int IterationsOf(const std::vector<Nodalys::DiagnosticMessage> &messages) {
    const std::string prefix = "nodalys: operating point converged in ";
    for (const Nodalys::DiagnosticMessage &message : messages) {
        if (message.Text.starts_with(prefix)) {
            return std::stoi(message.Text.substr(prefix.size()));
        }
    }
    return -1;
}

bool HasWarmNote(const std::vector<Nodalys::DiagnosticMessage> &messages) {
    for (const Nodalys::DiagnosticMessage &message : messages) {
        if (message.Text == "nodalys: live session warm-started from the previous solution") {
            return true;
        }
    }
    return false;
}

bool HasMessage(const std::vector<Nodalys::DiagnosticMessage> &messages, const std::string &text) {
    for (const Nodalys::DiagnosticMessage &message : messages) {
        if (message.Text == text) {
            return true;
        }
    }
    return false;
}

void CheckTransientMatches(const Nodalys::TransientResult &actual,
                           const Nodalys::TransientResult &expected,
                           const double tol = 1e-9) {
    REQUIRE(actual.Times.size() == expected.Times.size());
    REQUIRE(actual.NodeVoltages.size() == expected.NodeVoltages.size());
    for (std::size_t i = 0; i < actual.Times.size(); ++i) {
        CHECK_THAT(actual.Times[i], Catch::Matchers::WithinAbs(expected.Times[i], tol));
    }
    for (std::size_t node = 0; node < actual.NodeVoltages.size(); ++node) {
        REQUIRE(actual.NodeVoltages[node].size() == expected.NodeVoltages[node].size());
        for (std::size_t i = 0; i < actual.NodeVoltages[node].size(); ++i) {
            CHECK_THAT(actual.NodeVoltages[node][i], Catch::Matchers::WithinAbs(expected.NodeVoltages[node][i], tol));
        }
    }
}

} // namespace

TEST_CASE("A live session warm-starts the operating point after a value change, with fewer iterations",
          "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIODE_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());

    std::vector<Nodalys::DiagnosticMessage> cold_messages;
    const auto cold = session->ComputeOperatingPoint({}, &cold_messages);
    REQUIRE(cold.has_value());
    const int cold_iterations = IterationsOf(cold_messages);
    REQUIRE(cold_iterations > 1);
    CHECK_FALSE(HasWarmNote(cold_messages));

    // A small resistance change: the previous solution is close, so Newton needs fewer steps from it
    REQUIRE(session->ApplyChanges({{.Element = "R1", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 1100.0}})
                .empty());
    std::vector<Nodalys::DiagnosticMessage> warm_messages;
    const auto warm = session->ComputeOperatingPoint({}, &warm_messages);
    REQUIRE(warm.has_value());
    CHECK(HasWarmNote(warm_messages));
    const int warm_iterations = IterationsOf(warm_messages);
    CHECK(warm_iterations >= 1);
    CHECK(warm_iterations < cold_iterations);

    // The warm answer is the operating point of the changed circuit, as a fresh cold solve finds it
    const Nodalys::Circuit changed = ParseCircuit("V1 in 0 DC 5\nR1 in out 1.1k\nD1 out 0 DMOD\n"
                                                  ".model DMOD D(IS=1e-14 N=1.5 RS=2)\n");
    auto fresh = Nodalys::CircuitAccess::CloneForRun(changed);
    REQUIRE(fresh.has_value());
    const auto reference = Nodalys::ComputeOperatingPoint(*fresh, Nodalys::ConvergenceOptions{}, nullptr);
    REQUIRE(reference.has_value());
    REQUIRE(warm->NodeVoltages.size() == reference->NodeVoltages.size());
    for (std::size_t node = 0; node < warm->NodeVoltages.size(); ++node) {
        CHECK_THAT(warm->NodeVoltages[node], Catch::Matchers::WithinAbs(reference->NodeVoltages[node], 1e-6));
    }
}

TEST_CASE("A live session applies a switch resistance by its netlist element name", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit("V1 in 0 DC 5\nR-SW1 in out 1k\nR2 out 0 1k\n");
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());
    const auto closed = session->ComputeOperatingPoint();
    REQUIRE(closed.has_value());
    CHECK_THAT(closed->NodeVoltages[2], Catch::Matchers::WithinAbs(2.5, 1e-6));

    REQUIRE(session->ApplyChanges({{.Element = "R-SW1", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 1e9}})
                .empty());
    const auto open = session->ComputeOperatingPoint();
    REQUIRE(open.has_value());
    CHECK_THAT(open->NodeVoltages[2], Catch::Matchers::WithinAbs(0.0, 1e-4));
}

TEST_CASE("A live session reports the changes it cannot apply and keeps the model", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());
    const auto before = session->ComputeOperatingPoint();
    REQUIRE(before.has_value());

    const std::vector<std::string> failed =
        session->ApplyChanges({{.Element = "R9", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 2.0},
                               {.Element = "C1", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 2.0}});
    CHECK(failed == std::vector<std::string>{"R9", "C1"});
    const auto after = session->ComputeOperatingPoint();
    REQUIRE(after.has_value());
    CHECK(after->NodeVoltages == before->NodeVoltages);
}

TEST_CASE("A live session's DC sweep matches a fresh sweep of the same circuit", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());
    REQUIRE(session->ComputeOperatingPoint().has_value());
    REQUIRE(session->ApplyChanges({{.Element = "R1", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 2000.0}})
                .empty());

    const Nodalys::DcSweepConfig config{.SweptSource = "V1", .SweptStart = 0.0, .SweptStop = 10.0, .SweptStep = 1.0};
    const auto kept = session->ComputeDCSweep(config);
    REQUIRE(kept.has_value());
    const Nodalys::Circuit changed = ParseCircuit("V1 in 0 DC 5\nR1 in out 2k\nR2 out 0 1k\n");
    auto fresh = Nodalys::CircuitAccess::CloneForRun(changed);
    REQUIRE(fresh.has_value());
    const auto reference = Nodalys::ComputeDCSweep(*fresh, config, Nodalys::ConvergenceOptions{}, nullptr);
    REQUIRE(reference.has_value());
    REQUIRE(kept->Curves.size() == reference->Curves.size());
    CHECK(kept->SweptValues == reference->SweptValues);
    REQUIRE(kept->Curves.front().NodeVoltages.size() == reference->Curves.front().NodeVoltages.size());
    for (std::size_t node = 0; node < kept->Curves.front().NodeVoltages.size(); ++node) {
        REQUIRE(kept->Curves.front().NodeVoltages[node].size() == reference->Curves.front().NodeVoltages[node].size());
        for (std::size_t point = 0; point < kept->Curves.front().NodeVoltages[node].size(); ++point) {
            CHECK_THAT(kept->Curves.front().NodeVoltages[node][point],
                       Catch::Matchers::WithinAbs(reference->Curves.front().NodeVoltages[node][point], 1e-9));
        }
    }
}

TEST_CASE("A live session's AC sweep matches a fresh sweep of the same circuit", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(RC_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());
    REQUIRE(session->ComputeOperatingPoint().has_value());

    const Nodalys::AcSweepConfig config{.StartFrequency = 10.0,
                                        .StopFrequency = 100e3,
                                        .PointsPerDecade = 10,
                                        .SweepType = Nodalys::FrequencySweepType::DECADE};
    const auto kept = session->ComputeACSweep(config);
    REQUIRE(kept.has_value());
    auto fresh = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(fresh.has_value());
    const auto reference = Nodalys::ComputeACSweep(*fresh, config, Nodalys::ConvergenceOptions{}, nullptr);
    REQUIRE(reference.has_value());
    REQUIRE(kept->Frequencies.size() == reference->Frequencies.size());
    for (std::size_t node = 0; node < kept->NodeMagnitudesDecibels.size(); ++node) {
        REQUIRE(kept->NodeMagnitudesDecibels[node].size() == reference->NodeMagnitudesDecibels[node].size());
        for (std::size_t point = 0; point < kept->NodeMagnitudesDecibels[node].size(); ++point) {
            CHECK_THAT(kept->NodeMagnitudesDecibels[node][point],
                       Catch::Matchers::WithinAbs(reference->NodeMagnitudesDecibels[node][point], 1e-9));
        }
    }
}

TEST_CASE("A live session's first operating point is cold and its second is warm", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());

    std::vector<Nodalys::DiagnosticMessage> first_messages;
    REQUIRE(session->ComputeOperatingPoint({}, &first_messages).has_value());
    CHECK_FALSE(HasWarmNote(first_messages));
    std::vector<Nodalys::DiagnosticMessage> second_messages;
    REQUIRE(session->ComputeOperatingPoint({}, &second_messages).has_value());
    CHECK(HasWarmNote(second_messages));
}

TEST_CASE("A live session's DC sweep brings the swept source back to the circuit's value", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());
    const auto before = session->ComputeOperatingPoint();
    REQUIRE(before.has_value());

    const Nodalys::DcSweepConfig config{.SweptSource = "V1", .SweptStart = 0.0, .SweptStop = 20.0, .SweptStep = 5.0};
    REQUIRE(session->ComputeDCSweep(config).has_value());
    const auto after = session->ComputeOperatingPoint();
    REQUIRE(after.has_value());
    REQUIRE(after->NodeVoltages.size() == before->NodeVoltages.size());
    for (std::size_t node = 0; node < after->NodeVoltages.size(); ++node) {
        CHECK_THAT(after->NodeVoltages[node], Catch::Matchers::WithinAbs(before->NodeVoltages[node], 1e-9));
    }
}

TEST_CASE("A live session applies capacitor and inductor values without recompiling", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(RC_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());
    REQUIRE(session->ComputeOperatingPoint().has_value());
    REQUIRE(session->ApplyChanges({{.Element = "C1", .Quantity = Nodalys::LiveQuantity::CAPACITANCE, .Value = 2e-6}})
                .empty());

    const Nodalys::AcSweepConfig config{.StartFrequency = 10.0,
                                        .StopFrequency = 100e3,
                                        .PointsPerDecade = 10,
                                        .SweepType = Nodalys::FrequencySweepType::DECADE};
    const auto kept = session->ComputeACSweep(config);
    REQUIRE(kept.has_value());
    const Nodalys::Circuit changed = ParseCircuit("V1 in 0 DC 0 AC 1\nR1 in out 1k\nC1 out 0 2u\n");
    auto fresh = Nodalys::CircuitAccess::CloneForRun(changed);
    REQUIRE(fresh.has_value());
    const auto reference = Nodalys::ComputeACSweep(*fresh, config, Nodalys::ConvergenceOptions{}, nullptr);
    REQUIRE(reference.has_value());
    REQUIRE(kept->Frequencies.size() == reference->Frequencies.size());
    for (std::size_t node = 0; node < kept->NodeMagnitudesDecibels.size(); ++node) {
        REQUIRE(kept->NodeMagnitudesDecibels[node].size() == reference->NodeMagnitudesDecibels[node].size());
        for (std::size_t point = 0; point < kept->NodeMagnitudesDecibels[node].size(); ++point) {
            CHECK_THAT(kept->NodeMagnitudesDecibels[node][point],
                       Catch::Matchers::WithinAbs(reference->NodeMagnitudesDecibels[node][point], 1e-9));
        }
    }

    // An inductor takes its value the same way, and a quantity the device does not know is refused
    const Nodalys::Circuit rl = ParseCircuit("V1 in 0 DC 0 AC 1\nR1 in out 1k\nL1 out 0 1m\n");
    auto rl_session = Nodalys::LiveSession::Create(rl);
    REQUIRE(rl_session.has_value());
    REQUIRE(rl_session->ComputeOperatingPoint().has_value());
    REQUIRE(rl_session->ApplyChanges({{.Element = "L1", .Quantity = Nodalys::LiveQuantity::INDUCTANCE, .Value = 2e-3}})
                .empty());
    const auto rl_kept = rl_session->ComputeACSweep(config);
    REQUIRE(rl_kept.has_value());
    const Nodalys::Circuit rl_changed = ParseCircuit("V1 in 0 DC 0 AC 1\nR1 in out 1k\nL1 out 0 2m\n");
    auto rl_fresh = Nodalys::CircuitAccess::CloneForRun(rl_changed);
    REQUIRE(rl_fresh.has_value());
    const auto rl_reference = Nodalys::ComputeACSweep(*rl_fresh, config, Nodalys::ConvergenceOptions{}, nullptr);
    REQUIRE(rl_reference.has_value());
    REQUIRE(rl_kept->NodeMagnitudesDecibels.size() == rl_reference->NodeMagnitudesDecibels.size());
    for (std::size_t node = 0; node < rl_kept->NodeMagnitudesDecibels.size(); ++node) {
        REQUIRE(rl_kept->NodeMagnitudesDecibels[node].size() == rl_reference->NodeMagnitudesDecibels[node].size());
        for (std::size_t point = 0; point < rl_kept->NodeMagnitudesDecibels[node].size(); ++point) {
            CHECK_THAT(rl_kept->NodeMagnitudesDecibels[node][point],
                       Catch::Matchers::WithinAbs(rl_reference->NodeMagnitudesDecibels[node][point], 1e-9));
        }
    }
    CHECK(rl_session->ApplyChanges({{.Element = "L1", .Quantity = Nodalys::LiveQuantity::CAPACITANCE, .Value = 1.0}})
          == std::vector<std::string>{"L1"});
}

TEST_CASE("ForgetSolution makes the next operating point cold, as a batch draw needs", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIODE_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());
    REQUIRE(session->ComputeOperatingPoint().has_value());
    REQUIRE(session->ApplyChanges({{.Element = "R1", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 1100.0}})
                .empty());
    session->ForgetSolution();

    std::vector<Nodalys::DiagnosticMessage> messages;
    const auto cold = session->ComputeOperatingPoint({}, &messages);
    REQUIRE(cold.has_value());
    CHECK_FALSE(HasWarmNote(messages));

    // The cold answer on the kept model is bitwise the one a fresh compile finds, so a draw never depends on the
    // draws its thread ran before it
    const Nodalys::Circuit changed = ParseCircuit("V1 in 0 DC 5\nR1 in out 1.1k\nD1 out 0 DMOD\n"
                                                  ".model DMOD D(IS=1e-14 N=1.5 RS=2)\n");
    auto fresh = Nodalys::CircuitAccess::CloneForRun(changed);
    REQUIRE(fresh.has_value());
    const auto reference = Nodalys::ComputeOperatingPoint(*fresh, Nodalys::ConvergenceOptions{}, nullptr);
    REQUIRE(reference.has_value());
    CHECK(cold->NodeVoltages == reference->NodeVoltages);
}

TEST_CASE("The operating point trace records each Newton iteration and ends within tolerance",
          "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIODE_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());
    const auto point = session->ComputeOperatingPoint();
    REQUIRE(point.has_value());
    REQUIRE_FALSE(point->NewtonTrace.empty());
    for (std::size_t index = 0; index < point->NewtonTrace.size(); ++index) {
        CHECK(point->NewtonTrace[index].Iteration == static_cast<int>(index) + 1);
        CHECK(point->NewtonTrace[index].Residual >= 0.0);
        CHECK(point->NewtonTrace[index].StepDelta >= 0.0);
    }
    const Nodalys::NewtonIteration &last = point->NewtonTrace.back();
    CHECK(last.Residual <= 1.0);
    CHECK(last.StepDelta <= 1.0);
    CHECK_FALSE(last.IsLimited);
    CHECK(point->NewtonTrace.front().Residual > last.Residual);
}

TEST_CASE("A linear divider converges in two iterations with a tiny residual", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS);
    auto session = Nodalys::LiveSession::Create(circuit);
    REQUIRE(session.has_value());
    const auto point = session->ComputeOperatingPoint();
    REQUIRE(point.has_value());
    REQUIRE(point->NewtonTrace.size() == 2);
    CHECK(point->NewtonTrace.back().Residual < 1e-6);
}

TEST_CASE("The free operating point entry carries the trace too", "[nodalys][live_session]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIODE_PARTS);
    auto compiled = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(compiled.has_value());
    const auto point = Nodalys::ComputeOperatingPoint(*compiled, Nodalys::ConvergenceOptions{}, nullptr);
    REQUIRE(point.has_value());
    CHECK_FALSE(point->NewtonTrace.empty());
    CHECK(point->NewtonTrace.back().Residual <= 1.0);
}

TEST_CASE("LiveSession::ComputeTransient resets stateful devices so repeated runs match a cold run",
          "[nodalys][live_session]") {
    SECTION("RLC circuit with initial condition") {
        Nodalys::CircuitBuilder builder;
        builder.AddVdc("V1", 1, 0, 5.0);
        builder.AddResistor("R1", 1, 2, 100.0);
        builder.AddInductor("L1", 2, 3, 1e-3);
        builder.AddCapacitor("C1", 3, 0, 1e-6, 0.0);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const Nodalys::TransientConfig cfg{.StopTime = 1e-3, .TimeStep = 10e-6, .MaxStep = 10e-6};
        const auto cold = Nodalys::ComputeTransient(*circuit, cfg, true);
        REQUIRE(cold.has_value());

        auto session = Nodalys::LiveSession::Create(*circuit);
        REQUIRE(session.has_value());
        const auto first = session->ComputeTransient(cfg, true);
        const auto second = session->ComputeTransient(cfg, true);
        REQUIRE(first.has_value());
        REQUIRE(second.has_value());
        CheckTransientMatches(*first, *cold, 1e-9);
        CheckTransientMatches(*second, *cold, 1e-9);
    }

    SECTION("Hysteretic switch") {
        Nodalys::CircuitBuilder builder;
        builder.AddVpulse("V1",
                          1,
                          0,
                          {.Low = 0.0,
                           .High = 5.0,
                           .Delay = 0.2e-3,
                           .RiseTime = 0.1e-3,
                           .FallTime = 0.1e-3,
                           .Width = 0.4e-3,
                           .Period = 1.0});
        builder.AddSwitch("S1", 1, 2, 1, 0, {.Threshold = 2.5, .Hysteresis = 0.5});
        builder.AddResistor("R1", 2, 0, 1e3);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const Nodalys::TransientConfig cfg{.StopTime = 1e-3, .TimeStep = 10e-6, .MaxStep = 10e-6};
        const auto cold = Nodalys::ComputeTransient(*circuit, cfg);
        REQUIRE(cold.has_value());

        auto session = Nodalys::LiveSession::Create(*circuit);
        REQUIRE(session.has_value());
        const auto first = session->ComputeTransient(cfg);
        const auto second = session->ComputeTransient(cfg);
        REQUIRE(first.has_value());
        REQUIRE(second.has_value());
        CheckTransientMatches(*first, *cold, 1e-9);
        CheckTransientMatches(*second, *cold, 1e-9);
    }

    SECTION("Fuse that blows during the first run starts cold and unblown on the second") {
        Nodalys::CircuitBuilder builder;
        builder.AddVdc("V1", 1, 0, 5.0);
        builder.AddFuse("FU1",
                        1,
                        2,
                        {.RatedCurrent = 1.0, .MeltingI2t = 0.01, .ColdResistance = 0.01, .BlownResistance = 1e9});
        builder.AddResistor("R1", 2, 0, 2.5);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const Nodalys::TransientConfig cfg{.StopTime = 0.1,
                                           .TimeStep = 1e-3,
                                           .MaxStep = 1e-3,
                                           .Method = Nodalys::IntegrationMethod::GEAR2};
        const auto cold = Nodalys::ComputeTransient(*circuit, cfg);
        REQUIRE(cold.has_value());
        CHECK(cold->NodeVoltages[2].front() > 4.9);
        CHECK(cold->NodeVoltages[2].back() < 1e-3);

        auto session = Nodalys::LiveSession::Create(*circuit);
        REQUIRE(session.has_value());
        const auto first = session->ComputeTransient(cfg);
        const auto second = session->ComputeTransient(cfg);
        REQUIRE(first.has_value());
        REQUIRE(second.has_value());
        CheckTransientMatches(*first, *cold, 1e-9);
        CheckTransientMatches(*second, *cold, 1e-9);
    }

    SECTION("Thyristor that latches on during the first run starts blocking on the second") {
        Nodalys::CircuitBuilder builder;
        builder.AddVdc("V1", 1, 0, 12.0);
        builder.AddThyristor("SCR1", 1, 2, 3, {});
        builder.AddResistor("R1", 2, 0, 100.0);
        builder.AddVpulse("Vg",
                          3,
                          2,
                          {.Low = 0.0,
                           .High = 5.0,
                           .Delay = 0.2e-3,
                           .RiseTime = 1e-6,
                           .FallTime = 1e-6,
                           .Width = 50e-6,
                           .Period = 1.0});
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const Nodalys::TransientConfig cfg{.StopTime = 1e-3,
                                           .TimeStep = 10e-6,
                                           .MaxStep = 10e-6,
                                           .Method = Nodalys::IntegrationMethod::GEAR2};
        const auto cold = Nodalys::ComputeTransient(*circuit, cfg);
        REQUIRE(cold.has_value());
        CHECK(cold->NodeVoltages[2].front() < 1e-3);
        CHECK(cold->NodeVoltages[2].back() > 10.0);

        auto session = Nodalys::LiveSession::Create(*circuit);
        REQUIRE(session.has_value());
        const auto first = session->ComputeTransient(cfg);
        const auto second = session->ComputeTransient(cfg);
        REQUIRE(first.has_value());
        REQUIRE(second.has_value());
        CheckTransientMatches(*first, *cold, 1e-9);
        CheckTransientMatches(*second, *cold, 1e-9);
    }

    SECTION("Digital D flip-flop toggles identically across repeated runs") {
        Nodalys::CircuitBuilder builder;
        builder.AddClock("CLK", 1, 0, {.Frequency = 1e6, .DutyCycle = 0.5, .LogicLevel = 5.0, .StartDelay = 0.5e-6});
        builder.AddDigitalDFlipFlop("FF1", 2, 3, 3, 1, {});
        builder.AddResistor("RQ", 2, 0, 1e4);
        builder.AddResistor("RQB", 3, 0, 1e4);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const Nodalys::TransientConfig cfg{.StopTime = 4.5e-6, .TimeStep = 50e-9, .MaxStep = 50e-9};
        const auto cold = Nodalys::ComputeTransient(*circuit, cfg);
        REQUIRE(cold.has_value());

        auto session = Nodalys::LiveSession::Create(*circuit);
        REQUIRE(session.has_value());
        const auto first = session->ComputeTransient(cfg);
        const auto second = session->ComputeTransient(cfg);
        REQUIRE(first.has_value());
        REQUIRE(second.has_value());
        CheckTransientMatches(*first, *cold, 1e-9);
        CheckTransientMatches(*second, *cold, 1e-9);
    }
}

TEST_CASE("LiveSession::ComputeTransient seeds from kept OP without replacing LastSolution",
          "[nodalys][live_session]") {
    Nodalys::CircuitBuilder builder;
    builder.AddVpulse(
        "V1",
        1,
        0,
        {.Low = 5.0, .High = 0.0, .Delay = 0.2e-3, .RiseTime = 1e-6, .FallTime = 1e-6, .Width = 1.0, .Period = 2.0});
    builder.AddResistor("R1", 1, 2, 1e3);
    builder.AddDiode("D1", 2, 0, {.SaturationCurrent = 1e-14, .EmissionCoefficient = 1.5, .SeriesResistance = 2.0});
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    auto session = Nodalys::LiveSession::Create(*circuit);
    REQUIRE(session.has_value());
    const auto op_before = session->ComputeOperatingPoint();
    REQUIRE(op_before.has_value());
    REQUIRE(op_before->NodeVoltages[2] > 0.5);

    std::vector<Nodalys::DiagnosticMessage> messages;
    const Nodalys::TransientConfig cfg{.StopTime = 1e-3, .TimeStep = 10e-6, .MaxStep = 10e-6};
    const auto tran = session->ComputeTransient(cfg, false, {}, {}, &messages);
    REQUIRE(tran.has_value());
    CHECK(HasMessage(messages, "nodalys: live session seeded the transient from the previous solution"));
    // Transient ends at 0 V input, far from the 5 V DC operating point
    CHECK_THAT(tran->NodeVoltages[2].back(), Catch::Matchers::WithinAbs(0.0, 1e-3));

    // LastSolution remained at the 5 V DC operating point (not replaced by the 0 V transient endpoint)
    std::vector<Nodalys::DiagnosticMessage> op_messages;
    const auto op_after = session->ComputeOperatingPoint({}, &op_messages);
    REQUIRE(op_after.has_value());
    CHECK(HasWarmNote(op_messages));
    CHECK_THAT(op_after->NodeVoltages[2], Catch::Matchers::WithinAbs(op_before->NodeVoltages[2], 1e-5));
    CHECK(op_after->NewtonTrace.size() <= 2);
}

TEST_CASE("LiveSession::ComputeTransient applies mid-run live changes and restores pre-run values afterwards",
          "[nodalys][live_session]") {
    Nodalys::CircuitBuilder builder;
    builder.AddVdc("V1", 1, 0, 10.0);
    builder.AddResistor("R-SW1", 1, 2, 1e9);
    builder.AddPotentiometer("RV1", 2, 3, 0, 10e3, 0.5);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    auto session = Nodalys::LiveSession::Create(*circuit);
    REQUIRE(session.has_value());

    bool sent = false;
    Nodalys::RunMonitor monitor;
    monitor.ChunkSpan = 2e-3;
    monitor.AfterChunk = [](double) { return true; };
    monitor.TakeLiveChanges = [&sent]() -> std::vector<Nodalys::LiveChange> {
        if (sent) {
            return {};
        }
        sent = true;
        return {{.Element = "R-SW1", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 1e-3},
                {.Element = "R-RV1a", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 2e3},
                {.Element = "R-RV1b", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 8e3}};
    };

    const Nodalys::TransientConfig cfg{.StopTime = 10e-3, .TimeStep = 100e-6, .MaxStep = 100e-6};
    const auto live_run = session->ComputeTransient(cfg, false, monitor);
    REQUIRE(live_run.has_value());
    // Initially open -> ~0 V; after closing switch and turning pot to 2k/8k -> 8 V
    CHECK_THAT(live_run->NodeVoltages[3].front(), Catch::Matchers::WithinAbs(0.0, 1e-3));
    CHECK_THAT(live_run->NodeVoltages[3].back(), Catch::Matchers::WithinAbs(8.0, 1e-3));

    // Subsequent run without live changes sees the restored pre-run model (switch open, pot at 0.5)
    const auto next_run = session->ComputeTransient(cfg);
    REQUIRE(next_run.has_value());
    CHECK_THAT(next_run->NodeVoltages[3].front(), Catch::Matchers::WithinAbs(0.0, 1e-3));
    CHECK_THAT(next_run->NodeVoltages[3].back(), Catch::Matchers::WithinAbs(0.0, 1e-3));

    // Closing only the switch via ApplyChanges confirms the potentiometer track also returned to 50% (5 V)
    REQUIRE(session->ApplyChanges({{.Element = "R-SW1", .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = 1e-3}})
                .empty());
    const auto op = session->ComputeOperatingPoint();
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[3], Catch::Matchers::WithinAbs(5.0, 1e-3));
}
