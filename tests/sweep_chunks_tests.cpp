/**
 * @file    sweep_chunks_tests.cpp
 * @brief   Tests that the backends stream AC and DC sweeps as partial results while they run, and that a stop keeps
 *          what the sweep made, on Nodalys and on ngspice.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "simulation/run_control.h"
#include "simulation/simulation_backend.h"
#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

namespace {

/// An RC low-pass driven by a unit AC source, for the AC sweeps.
struct AcFilter {
    Core::VoltageSource Source;
    Core::Resistor Series;
    Core::Capacitor Shunt;
    Core::Ground Reference;
    Core::Circuit Circuit;
    /// Enough points that the stream's point cap forces chunks however fast the sweep runs.
    Core::ACSweepSettings Settings{.StartFrequency = 1e3, .StopFrequency = 100e3, .PointsPerDecade = 2500};

    AcFilter() {
        Source.SetName("V1");
        Source.SetSourceType(Core::Source::SourceType::AC);
        Source.SetAC({.Amplitude = 1.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});
        Series.SetName("R1");
        Series.SetValue(1e3);
        Shunt.SetName("C1");
        Shunt.SetValue(1.0 / (2.0 * std::numbers::pi * 1e6));
        Circuit.Add(Source, {1, 0});
        Circuit.Add(Series, {1, 2});
        Circuit.Add(Shunt, {2, 0});
        Circuit.Add(Reference, {0});
    }
};

/// A resistive divider swept by its source, for the DC sweeps.
struct SweptDivider {
    Core::VoltageSource Source;
    Core::Resistor Upper;
    Core::Resistor Lower;
    Core::Ground Reference;
    Core::Circuit Circuit;
    /// Enough points that the stream's point cap forces chunks however fast the sweep runs.
    Core::DCSweepSettings Settings{.Swept = {.Source = "V1", .Start = 0.0, .Stop = 100.0, .Step = 0.01}};

    SweptDivider() {
        Source.SetName("V1");
        Source.SetValue(0.0);
        Upper.SetName("R1");
        Upper.SetValue(1e3);
        Lower.SetName("R2");
        Lower.SetValue(1e3);
        Circuit.Add(Source, {1, 0});
        Circuit.Add(Upper, {1, 2});
        Circuit.Add(Lower, {2, 0});
        Circuit.Add(Reference, {0});
    }
};

/// What a monitored sweep handed over: each partial result, so the tests see where the run was cut.
template <typename Sweep>
struct ReceivedSweep {
    std::vector<Sweep> Chunks;
    Core::RunMonitor Monitor;

    explicit ReceivedSweep(Core::RunControl *control = nullptr) { Monitor.Control = control; }
};

void CheckAcPrefix(const Core::ACSweep &chunk, const Core::ACSweep &whole) {
    const std::size_t points = chunk.Frequencies.size();
    REQUIRE(points <= whole.Frequencies.size());
    CHECK(
        std::vector<double>(whole.Frequencies.begin(), whole.Frequencies.begin() + static_cast<std::ptrdiff_t>(points))
        == chunk.Frequencies);
    for (std::size_t node = 1; node < whole.NodeMagnitudesDecibels.size(); ++node) {
        CHECK(std::vector<double>(whole.NodeMagnitudesDecibels[node].begin(),
                                  whole.NodeMagnitudesDecibels[node].begin() + static_cast<std::ptrdiff_t>(points))
              == chunk.NodeMagnitudesDecibels[node]);
    }
}

} // namespace

TEST_CASE("The Nodalys AC sweep streams growing partial results and ends complete", "[sweep_chunks]") {
    AcFilter filter;
    // Enough points that each worker's static range outlasts the stream's point cap, so a chunk goes out mid-sweep
    filter.Settings.PointsPerDecade = 50'000;
    Core::NodalysBackend backend;
    const Core::ACSweepRun reference = backend.RunACSweep(filter.Circuit, filter.Settings, std::nullopt, {}, false);
    REQUIRE(reference.Result.has_value());

    Core::RunControl control;
    ReceivedSweep<Core::ACSweep> received{&control};
    received.Monitor.OnAcChunk = [&received](Core::ACSweep partial) { received.Chunks.push_back(std::move(partial)); };
    const Core::ACSweepRun run =
        backend.RunACSweep(filter.Circuit, filter.Settings, std::nullopt, received.Monitor, false);
    REQUIRE(run.Result.has_value());
    CHECK(run.Result->IsComplete);
    CHECK(run.Result->Frequencies == reference.Result->Frequencies);
    CHECK(run.Result->NodeMagnitudesDecibels == reference.Result->NodeMagnitudesDecibels);
    CHECK_FALSE(received.Chunks.empty());
    std::size_t previous = 0;
    for (const Core::ACSweep &chunk : received.Chunks) {
        CheckAcPrefix(chunk, *reference.Result);
        CHECK(chunk.Frequencies.size() > previous);
        previous = chunk.Frequencies.size();
    }
}

TEST_CASE("The Nodalys AC sweep stopped from a chunk keeps the partial result", "[sweep_chunks]") {
    AcFilter filter;
    // Enough points that the first chunk (the stream's point cap) goes out while most of the sweep is still ahead;
    // with a short sweep the prefix can jump to the end in one pass and the first chunk would already be complete
    filter.Settings.PointsPerDecade = 50'000;
    Core::NodalysBackend backend;
    const Core::ACSweepRun reference = backend.RunACSweep(filter.Circuit, filter.Settings, std::nullopt, {}, false);
    REQUIRE(reference.Result.has_value());

    Core::RunControl control;
    ReceivedSweep<Core::ACSweep> received{&control};
    received.Monitor.OnAcChunk = [&received, &control](Core::ACSweep partial) {
        received.Chunks.push_back(std::move(partial));
        control.Cancel();
    };
    const Core::ACSweepRun run =
        backend.RunACSweep(filter.Circuit, filter.Settings, std::nullopt, received.Monitor, false);
    REQUIRE(run.Result.has_value());
    CHECK_FALSE(run.Result->IsComplete);
    CHECK_FALSE(run.Result->Frequencies.empty());
    CHECK(run.Result->Frequencies.size() < reference.Result->Frequencies.size());
    CheckAcPrefix(*run.Result, *reference.Result);
}

TEST_CASE("The Nodalys DC sweep streams growing curves and a stop keeps the partial one", "[sweep_chunks]") {
    const SweptDivider divider;
    Core::NodalysBackend backend;
    const Core::DCSweepRun reference = backend.RunDCSweep(divider.Circuit, divider.Settings, std::nullopt, {}, false);
    REQUIRE(reference.Result.has_value());

    Core::RunControl control;
    ReceivedSweep<Core::DCSweep> received{&control};
    received.Monitor.OnDcChunk = [&received, &control](Core::DCSweep partial) {
        received.Chunks.push_back(std::move(partial));
        control.Cancel();
    };
    const Core::DCSweepRun run =
        backend.RunDCSweep(divider.Circuit, divider.Settings, std::nullopt, received.Monitor, false);
    REQUIRE(run.Result.has_value());
    CHECK_FALSE(run.Result->IsComplete);
    CHECK_FALSE(received.Chunks.empty());
    REQUIRE(run.Result->Curves.size() == 1);
    const std::size_t points = run.Result->Curves.front().NodeVoltages[2].size();
    CHECK(points > 0);
    CHECK(points < reference.Result->Curves.front().NodeVoltages[2].size());
    CHECK(std::vector<double>(reference.Result->Curves.front().NodeVoltages[2].begin(),
                              reference.Result->Curves.front().NodeVoltages[2].begin()
                                  + static_cast<std::ptrdiff_t>(points))
          == run.Result->Curves.front().NodeVoltages[2]);
}

TEST_CASE("The ngspice AC sweep streams growing partial results and ends complete", "[sweep_chunks]") {
    const AcFilter filter;
    Core::NgspiceBackend backend;
    const Core::ACSweepRun reference = backend.RunACSweep(filter.Circuit, filter.Settings, std::nullopt, {}, false);
    REQUIRE(reference.Result.has_value());

    Core::RunControl control;
    ReceivedSweep<Core::ACSweep> received{&control};
    received.Monitor.OnAcChunk = [&received](Core::ACSweep partial) { received.Chunks.push_back(std::move(partial)); };
    const Core::ACSweepRun run =
        backend.RunACSweep(filter.Circuit, filter.Settings, std::nullopt, received.Monitor, false);
    REQUIRE(run.Result.has_value());
    CHECK(run.Result->IsComplete);
    CHECK(run.Result->Frequencies == reference.Result->Frequencies);
    CHECK_FALSE(received.Chunks.empty());
    std::size_t previous = 0;
    for (const Core::ACSweep &chunk : received.Chunks) {
        CheckAcPrefix(chunk, *reference.Result);
        CHECK(chunk.Frequencies.size() > previous);
        previous = chunk.Frequencies.size();
    }
}

TEST_CASE("The ngspice AC sweep stopped between checkpoints keeps its points", "[sweep_chunks]") {
    const AcFilter filter;
    Core::NgspiceBackend backend;
    const Core::ACSweepRun reference = backend.RunACSweep(filter.Circuit, filter.Settings, std::nullopt, {}, false);
    REQUIRE(reference.Result.has_value());

    Core::RunControl control;
    ReceivedSweep<Core::ACSweep> received{&control};
    received.Monitor.OnAcChunk = [&received, &control](Core::ACSweep partial) {
        received.Chunks.push_back(std::move(partial));
        control.Cancel();
    };
    const Core::ACSweepRun run =
        backend.RunACSweep(filter.Circuit, filter.Settings, std::nullopt, received.Monitor, false);
    REQUIRE(run.Result.has_value());
    CHECK_FALSE(run.Result->IsComplete);
    CHECK_FALSE(run.Result->Frequencies.empty());
    CHECK(run.Result->Frequencies.size() < reference.Result->Frequencies.size());
    CheckAcPrefix(*run.Result, *reference.Result);
}

TEST_CASE("The ngspice DC sweep streams growing curves and a stop keeps the partial one", "[sweep_chunks]") {
    const SweptDivider divider;
    Core::NgspiceBackend backend;
    const Core::DCSweepRun reference = backend.RunDCSweep(divider.Circuit, divider.Settings, std::nullopt, {}, false);
    REQUIRE(reference.Result.has_value());

    Core::RunControl control;
    ReceivedSweep<Core::DCSweep> received{&control};
    received.Monitor.OnDcChunk = [&received, &control](Core::DCSweep partial) {
        received.Chunks.push_back(std::move(partial));
        control.Cancel();
    };
    const Core::DCSweepRun run =
        backend.RunDCSweep(divider.Circuit, divider.Settings, std::nullopt, received.Monitor, false);
    REQUIRE(run.Result.has_value());
    CHECK_FALSE(run.Result->IsComplete);
    CHECK_FALSE(received.Chunks.empty());
    REQUIRE(run.Result->Curves.size() == 1);
    const std::size_t points = run.Result->Curves.front().NodeVoltages[2].size();
    CHECK(points > 0);
    CHECK(points < reference.Result->Curves.front().NodeVoltages[2].size());
    CHECK(std::vector<double>(reference.Result->Curves.front().NodeVoltages[2].begin(),
                              reference.Result->Curves.front().NodeVoltages[2].begin()
                                  + static_cast<std::ptrdiff_t>(points))
          == run.Result->Curves.front().NodeVoltages[2]);
}

TEST_CASE("The ngspice DC sweep with a stepped source runs in one piece, ignoring the monitor", "[sweep_chunks]") {
    SweptDivider divider;
    divider.Settings.Swept = {.Source = "V1", .Start = 0.0, .Stop = 5.0, .Step = 1.0};
    // A second source to step, driving its own node so it does not load the divider
    Core::VoltageSource stepped;
    stepped.SetName("V2");
    stepped.SetValue(0.0);
    divider.Circuit.Add(stepped, {3, 0});
    divider.Settings.Stepped = Core::SweepRange{.Source = "V2", .Start = 0.0, .Stop = 1.0, .Step = 1.0};

    Core::RunControl control;
    ReceivedSweep<Core::DCSweep> received{&control};
    received.Monitor.OnDcChunk = [&received](Core::DCSweep partial) { received.Chunks.push_back(std::move(partial)); };
    Core::NgspiceBackend backend;
    const Core::DCSweepRun run =
        backend.RunDCSweep(divider.Circuit, divider.Settings, std::nullopt, received.Monitor, false);
    REQUIRE(run.Result.has_value());
    CHECK(run.Result->IsComplete);
    CHECK(received.Chunks.empty());
    REQUIRE(run.Result->Curves.size() == 2);
    CHECK(run.Result->Curves[0].NodeVoltages[2].size() == run.Result->SweptValues.size());
    CHECK(run.Result->Curves[1].NodeVoltages[2].size() == run.Result->SweptValues.size());
}