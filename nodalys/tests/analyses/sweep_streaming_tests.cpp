/**
 * @file    sweep_streaming_tests.cpp
 * @brief   Tests that AC and DC sweeps stream their partial results in order, stop keeping what they made, and report
 *          monotone progress, serially and on a worker team.
 */

#include <catch2/catch_test_macros.hpp>

#include "analyses/analyses.h"
#include "api/circuit_impl.h"

#include <nodalys/nodalys.h>

#include <atomic>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace {

/// A series RLC low-pass driven by a unit AC source, small enough to solve thousands of points quickly.
const std::string RLC_PARTS = "V1 in 0 DC 0 AC 1\n"
                              "R1 in a 10\n"
                              "L1 a b 1m\n"
                              "C1 b 0 100n\n";

/// A resistive divider swept by its source, one Newton solve per point.
const std::string DIVIDER_PARTS = "V1 in 0 DC 0\n"
                                  "R1 in out 1k\n"
                                  "R2 out 0 1k\n";

Nodalys::Circuit ParseCircuit(const std::string &parts, const std::string &directive) {
    auto parsed = Nodalys::ParseNetlist("stream\n" + parts + directive + "\n.end\n");
    REQUIRE(parsed.has_value());
    return std::move(parsed->CircuitInstance);
}

/// A stop request that latches after `checks` calls, so every worker sees it once it fires.
struct CountingStop {
    std::atomic<std::size_t> Checks{0};
    std::size_t Limit;

    explicit CountingStop(const std::size_t limit) : Limit(limit) {}

    bool operator()() { return Checks.fetch_add(1) >= Limit; }
};

void CheckAcPrefix(const Nodalys::AcSweepResult &chunk, const Nodalys::AcSweepResult &whole) {
    const std::size_t points = chunk.Frequencies.size();
    REQUIRE(points <= whole.Frequencies.size());
    CHECK(
        std::vector<double>(whole.Frequencies.begin(), whole.Frequencies.begin() + static_cast<std::ptrdiff_t>(points))
        == chunk.Frequencies);
    for (std::size_t node = 0; node < whole.NodeMagnitudesDecibels.size(); ++node) {
        // Ground stays empty in both, and an empty vector has no prefix to compare
        if (whole.NodeMagnitudesDecibels[node].empty()) {
            CHECK(chunk.NodeMagnitudesDecibels[node].empty());
            CHECK(chunk.NodePhasesDegrees[node].empty());
            continue;
        }
        CHECK(std::vector<double>(whole.NodeMagnitudesDecibels[node].begin(),
                                  whole.NodeMagnitudesDecibels[node].begin() + static_cast<std::ptrdiff_t>(points))
              == chunk.NodeMagnitudesDecibels[node]);
        CHECK(std::vector<double>(whole.NodePhasesDegrees[node].begin(),
                                  whole.NodePhasesDegrees[node].begin() + static_cast<std::ptrdiff_t>(points))
              == chunk.NodePhasesDegrees[node]);
    }
}

} // namespace

TEST_CASE("An AC sweep streams growing prefixes of itself, serially and on a team", "[nodalys][sweep_streaming]") {
    // More points than the stream's point cap, so at least one chunk goes out however fast the sweep runs
    const Nodalys::Circuit circuit = ParseCircuit(RLC_PARTS, ".ac lin 20000 1k 100k");
    const Nodalys::AcSweepConfig config{.StartFrequency = 1e3,
                                        .StopFrequency = 100e3,
                                        .PointsPerDecade = 20'000,
                                        .SweepType = Nodalys::FrequencySweepType::LINEAR};
    auto reference_run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(reference_run.has_value());
    const auto reference = Nodalys::ComputeACSweep(*reference_run, config, Nodalys::ConvergenceOptions{}, nullptr, 1);
    REQUIRE(reference.has_value());

    for (const std::size_t max_threads : {std::size_t{1}, std::size_t{4}}) {
        auto run = Nodalys::CircuitAccess::CloneForRun(circuit);
        REQUIRE(run.has_value());
        std::vector<Nodalys::AcSweepResult> chunks;
        Nodalys::RunMonitor monitor;
        monitor.PostAcChunk = [&chunks](const Nodalys::AcSweepResult &partial) { chunks.push_back(partial); };
        const auto result =
            Nodalys::ComputeACSweep(*run, config, Nodalys::ConvergenceOptions{}, nullptr, max_threads, monitor);
        REQUIRE(result.has_value());
        CHECK(result->IsComplete);
        CHECK(result->Frequencies == reference->Frequencies);
        CHECK(result->NodeMagnitudesDecibels == reference->NodeMagnitudesDecibels);
        CHECK_FALSE(chunks.empty());
        std::size_t previous = 0;
        for (const Nodalys::AcSweepResult &chunk : chunks) {
            CheckAcPrefix(chunk, *reference);
            CHECK(chunk.Frequencies.size() > previous);
            previous = chunk.Frequencies.size();
        }
    }
}

TEST_CASE("A stopped AC sweep keeps the completed prefix and reports no error", "[nodalys][sweep_streaming]") {
    const Nodalys::Circuit circuit = ParseCircuit(RLC_PARTS, ".ac lin 5000 1k 100k");
    const Nodalys::AcSweepConfig config{.StartFrequency = 1e3,
                                        .StopFrequency = 100e3,
                                        .PointsPerDecade = 5000,
                                        .SweepType = Nodalys::FrequencySweepType::LINEAR};
    auto reference_run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(reference_run.has_value());
    const auto reference = Nodalys::ComputeACSweep(*reference_run, config, Nodalys::ConvergenceOptions{}, nullptr, 1);
    REQUIRE(reference.has_value());

    // Serial: the stop fires before item 100, so exactly the first 100 points stay. Parallel: workers already past
    // the check finish their current point, so the prefix is at most the limit — and on a loaded machine the stop can
    // even fire before the first point completes, leaving an empty prefix, which is a valid stopped result.
    for (const std::size_t max_threads : {std::size_t{1}, std::size_t{4}}) {
        auto run = Nodalys::CircuitAccess::CloneForRun(circuit);
        REQUIRE(run.has_value());
        CountingStop stop{100};
        Nodalys::RunMonitor monitor;
        monitor.ShouldStop = [&stop]() { return stop(); };
        const auto result =
            Nodalys::ComputeACSweep(*run, config, Nodalys::ConvergenceOptions{}, nullptr, max_threads, monitor);
        REQUIRE(result.has_value());
        CHECK_FALSE(result->IsComplete);
        CHECK(result->Frequencies.size() <= 100);
        if (max_threads == 1) {
            CHECK(result->Frequencies.size() == 100);
        }
        CheckAcPrefix(*result, *reference);
    }
}

TEST_CASE("An AC sweep reports monotone progress reaching one", "[nodalys][sweep_streaming]") {
    const Nodalys::Circuit circuit = ParseCircuit(RLC_PARTS, ".ac dec 25 10 1e6");
    const Nodalys::AcSweepConfig config{.StartFrequency = 10.0,
                                        .StopFrequency = 1e6,
                                        .PointsPerDecade = 25,
                                        .SweepType = Nodalys::FrequencySweepType::DECADE};
    auto run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(run.has_value());
    std::vector<double> progress;
    Nodalys::RunMonitor monitor;
    monitor.OnProgress = [&progress](const double fraction) { progress.push_back(fraction); };
    const auto result = Nodalys::ComputeACSweep(*run, config, Nodalys::ConvergenceOptions{}, nullptr, 4, monitor);
    REQUIRE(result.has_value());
    CHECK_FALSE(progress.empty());
    CHECK(progress.back() == 1.0);
    for (std::size_t index = 1; index < progress.size(); ++index) {
        CHECK(progress[index] >= progress[index - 1]);
    }
}

TEST_CASE("A DC sweep streams growing curves and ends with the whole sweep", "[nodalys][sweep_streaming]") {
    // More points than the stream's point cap, so at least one chunk goes out however fast the sweep runs
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS, ".dc V1 0 100 0.01");
    const Nodalys::DcSweepConfig config{.SweptSource = "V1", .SweptStart = 0.0, .SweptStop = 100.0, .SweptStep = 0.01};
    auto reference_run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(reference_run.has_value());
    const auto reference = Nodalys::ComputeDCSweep(*reference_run, config, Nodalys::ConvergenceOptions{}, nullptr);
    REQUIRE(reference.has_value());

    auto run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(run.has_value());
    std::vector<Nodalys::DcSweepResult> chunks;
    Nodalys::RunMonitor monitor;
    monitor.PostDcChunk = [&chunks](const Nodalys::DcSweepResult &partial) { chunks.push_back(partial); };
    const auto result = Nodalys::ComputeDCSweep(*run, config, Nodalys::ConvergenceOptions{}, nullptr, monitor);
    REQUIRE(result.has_value());
    CHECK(result->IsComplete);
    CHECK(result->Curves.front().NodeVoltages == reference->Curves.front().NodeVoltages);
    CHECK_FALSE(chunks.empty());
    std::size_t previous = 0;
    for (const Nodalys::DcSweepResult &chunk : chunks) {
        REQUIRE(chunk.Curves.size() == 1);
        const std::size_t points = chunk.Curves.front().NodeVoltages[1].size();
        CHECK(points > previous);
        previous = points;
        CHECK(
            std::vector<double>(reference->Curves.front().NodeVoltages[1].begin(),
                                reference->Curves.front().NodeVoltages[1].begin() + static_cast<std::ptrdiff_t>(points))
            == chunk.Curves.front().NodeVoltages[1]);
        CHECK_FALSE(chunk.IsComplete);
    }
}

TEST_CASE("A stopped DC sweep keeps the partial curve and reports no error", "[nodalys][sweep_streaming]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS, ".dc V1 0 10 0.1");
    const Nodalys::DcSweepConfig config{.SweptSource = "V1", .SweptStart = 0.0, .SweptStop = 10.0, .SweptStep = 0.1};
    auto reference_run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(reference_run.has_value());
    const auto reference = Nodalys::ComputeDCSweep(*reference_run, config, Nodalys::ConvergenceOptions{}, nullptr);
    REQUIRE(reference.has_value());

    auto run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(run.has_value());
    CountingStop stop{20};
    Nodalys::RunMonitor monitor;
    monitor.ShouldStop = [&stop]() { return stop(); };
    const auto result = Nodalys::ComputeDCSweep(*run, config, Nodalys::ConvergenceOptions{}, nullptr, monitor);
    REQUIRE(result.has_value());
    CHECK_FALSE(result->IsComplete);
    REQUIRE(result->Curves.size() == 1);
    CHECK(result->Curves.front().NodeVoltages[1].size() == 20);
    CHECK(std::vector<double>(reference->Curves.front().NodeVoltages[1].begin(),
                              reference->Curves.front().NodeVoltages[1].begin() + 20)
          == result->Curves.front().NodeVoltages[1]);
}

TEST_CASE("A stopped two-dimensional DC sweep keeps the completed curves and the partial one",
          "[nodalys][sweep_streaming]") {
    // The stepped source drives its own node, so it steps without loading the divider
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS + "V2 aux 0 DC 0\n", ".dc V1 0 5 1 V2 0 1 1");
    const Nodalys::DcSweepConfig config{.SweptSource = "V1",
                                        .SweptStart = 0.0,
                                        .SweptStop = 5.0,
                                        .SweptStep = 1.0,
                                        .SteppedSource = "V2",
                                        .SteppedStart = 0.0,
                                        .SteppedStop = 1.0,
                                        .SteppedStep = 1.0};
    auto run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(run.has_value());
    // 6 points per curve; stop during the second curve
    CountingStop stop{9};
    Nodalys::RunMonitor monitor;
    monitor.ShouldStop = [&stop]() { return stop(); };
    const auto result = Nodalys::ComputeDCSweep(*run, config, Nodalys::ConvergenceOptions{}, nullptr, monitor);
    REQUIRE(result.has_value());
    CHECK_FALSE(result->IsComplete);
    REQUIRE(result->Curves.size() == 2);
    CHECK(result->Curves[0].NodeVoltages[1].size() == 6);
    CHECK(result->Curves[1].NodeVoltages[1].size() == 3);
    CHECK(result->Curves[0].StepValue == 0.0);
    CHECK(result->Curves[1].StepValue == 1.0);
}

TEST_CASE("A DC sweep reports monotone progress reaching one", "[nodalys][sweep_streaming]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS, ".dc V1 0 10 0.1");
    const Nodalys::DcSweepConfig config{.SweptSource = "V1", .SweptStart = 0.0, .SweptStop = 10.0, .SweptStep = 0.1};
    auto run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(run.has_value());
    std::vector<double> progress;
    Nodalys::RunMonitor monitor;
    monitor.OnProgress = [&progress](const double fraction) { progress.push_back(fraction); };
    const auto result = Nodalys::ComputeDCSweep(*run, config, Nodalys::ConvergenceOptions{}, nullptr, monitor);
    REQUIRE(result.has_value());
    CHECK_FALSE(progress.empty());
    CHECK(progress.back() == 1.0);
    for (std::size_t index = 1; index < progress.size(); ++index) {
        CHECK(progress[index] >= progress[index - 1]);
    }
}