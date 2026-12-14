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
