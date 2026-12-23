/**
 * @file    sweep_run_tests.cpp
 * @brief   Tests that a single AC or DC sweep streams partial results into the store while it runs and that a stop
 *          keeps the partial sweep, as the frame loop takes the deliveries in.
 */

#include "analysis/analysis_controls.h"

#include "nodalys_in_use.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "simulation/run_control.h"
#include "simulation/simulator.h"
#include "test_printers.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;

/// The longest a test waits for a run before it calls it lost.
constexpr auto WAIT_LIMIT = 20s;

/// The app caps points per decade at 1000; twelve decades give a sweep long enough to stream in stretches.
constexpr int POINTS_PER_DECADE = 1000;
constexpr std::size_t AC_POINTS = 12'001;
/// A DC range whose step is exact in binary, so ngspice lands on every value including the last.
constexpr std::size_t DC_POINTS = 2001;

void OpenRCFilter(GUI::Schematic &schematic) {
    const auto example = std::ranges::find(GUI::GetExamples(), "rc_low_pass_filter.imcsim", &GUI::Example::FileName);
    REQUIRE(example != GUI::GetExamples().end());
    auto loaded = GUI::LoadExample(*example);
    REQUIRE(loaded.has_value());
    schematic.Replace(std::move(loaded->Elements), std::move(loaded->Wires), std::move(loaded->Settings));
}

void SelectDenseAcSweep(GUI::Schematic &schematic) {
    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    settings.Selected = GUI::Analysis::AC_SWEEP;
    settings.ACSweep = {.StartFrequency = 1.0, .StopFrequency = 1e12, .PointsPerDecade = POINTS_PER_DECADE};
    settings.ParameterStep.Enabled = false;
    settings.MonteCarlo.Enabled = false;
    schematic.SetSimulationSettings(settings);
}

void SelectDenseDcSweep(GUI::Schematic &schematic) {
    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    settings.Selected = GUI::Analysis::DC_SWEEP;
    settings.SweptRange = {.Source = "Vin1", .Start = 0.0, .Stop = 1000.0, .Step = 0.5};
    settings.StepSource = false;
    settings.ParameterStep.Enabled = false;
    settings.MonteCarlo.Enabled = false;
    schematic.SetSimulationSettings(settings);
}

bool UpdateUntilIdle(GUI::AnalysisControls &controls) {
    const auto deadline = std::chrono::steady_clock::now() + WAIT_LIMIT;
    while (std::chrono::steady_clock::now() < deadline) {
        controls.Update();
        if (!controls.IsRunning()) {
            return true;
        }
        std::this_thread::sleep_for(1ms);
    }
    return false;
}

/**
 * @brief   The number of frequencies the AC sweep on display has, or 0 without one.
 */
std::size_t AcPoints(const GUI::ResultStore &results) {
    const std::optional<Core::ACSweep> &sweep = results.GetACSweep();
    return sweep ? sweep->Frequencies.size() : 0;
}

/**
 * @brief   The number of points the first DC curve on display has, or 0 without one.
 */
std::size_t DcPoints(const GUI::ResultStore &results) {
    const std::optional<Core::DCSweep> &sweep = results.GetDCSweep();
    if (!sweep || sweep->Curves.empty() || sweep->Curves.front().NodeVoltages.size() < 2) {
        return 0;
    }
    return sweep->Curves.front().NodeVoltages[1].size();
}

} // namespace

TEST_CASE("A single AC sweep streams partial results into the store and ends complete", "[sweep_run]") {
    GUI::Schematic schematic;
    GUI::ResultStore results;
    schematic.SetListener(&results);
    OpenRCFilter(schematic);
    SelectDenseAcSweep(schematic);
    GUI::AnalysisControls controls(schematic, results);

    controls.RunSelected();
    CHECK(controls.IsRunning());
    CHECK_FALSE(results.GetACSweep().has_value());
    REQUIRE(UpdateUntilIdle(controls));
    REQUIRE(results.GetACSweep().has_value());
    CHECK(results.GetACSweep()->IsComplete);
    CHECK(AcPoints(results) == AC_POINTS);
    // The store version counts the clearing at the start, every streamed partial result and the final one, so more
    // than two versions prove the partial results reached the store while the run went on
    CHECK(results.GetACSweepVersion() >= 3);
    CHECK(controls.GetOutcome(GUI::Analysis::AC_SWEEP) != GUI::RunOutcome::FAILED);
}

TEST_CASE("Stopping a single AC sweep right away keeps the first stretch", "[sweep_run]") {
    GUI::Schematic schematic;
    GUI::ResultStore results;
    schematic.SetListener(&results);
    OpenRCFilter(schematic);
    SelectDenseAcSweep(schematic);
    GUI::AnalysisControls controls(schematic, results);

    controls.RunSelected();
    controls.StopRun();
    REQUIRE(UpdateUntilIdle(controls));
    REQUIRE(results.GetACSweep().has_value());
    CHECK_FALSE(results.GetACSweep()->IsComplete);
    CHECK(AcPoints(results) > 0);
    CHECK(AcPoints(results) < AC_POINTS);
}

TEST_CASE("A single DC sweep streams partial results into the store and ends complete", "[sweep_run]") {
    GUI::Schematic schematic;
    GUI::ResultStore results;
    schematic.SetListener(&results);
    OpenRCFilter(schematic);
    SelectDenseDcSweep(schematic);
    GUI::AnalysisControls controls(schematic, results);

    controls.RunSelected();
    CHECK_FALSE(results.GetDCSweep().has_value());
    REQUIRE(UpdateUntilIdle(controls));
    REQUIRE(results.GetDCSweep().has_value());
    CHECK(results.GetDCSweep()->IsComplete);
    CHECK(DcPoints(results) == DC_POINTS);
    CHECK(results.GetDCSweepVersion() >= 3);
    CHECK(controls.GetOutcome(GUI::Analysis::DC_SWEEP) != GUI::RunOutcome::FAILED);
}

TEST_CASE("Stopping a single DC sweep right away keeps the first stretch", "[sweep_run]") {
    GUI::Schematic schematic;
    GUI::ResultStore results;
    schematic.SetListener(&results);
    OpenRCFilter(schematic);
    SelectDenseDcSweep(schematic);
    GUI::AnalysisControls controls(schematic, results);

    controls.RunSelected();
    controls.StopRun();
    REQUIRE(UpdateUntilIdle(controls));
    REQUIRE(results.GetDCSweep().has_value());
    CHECK_FALSE(results.GetDCSweep()->IsComplete);
    CHECK(DcPoints(results) > 0);
    CHECK(DcPoints(results) < DC_POINTS);
}

TEST_CASE("The Nodalys AC sweep runs to completion through the streaming job", "[sweep_run]") {
    TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    GUI::ResultStore results;
    schematic.SetListener(&results);
    OpenRCFilter(schematic);
    SelectDenseAcSweep(schematic);
    GUI::AnalysisControls controls(schematic, results);

    controls.RunSelected();
    REQUIRE(UpdateUntilIdle(controls));
    REQUIRE(results.GetACSweep().has_value());
    CHECK(results.GetACSweep()->IsComplete);
    CHECK(AcPoints(results) == AC_POINTS);
}

TEST_CASE("The Nodalys DC sweep streams partial results into the store and ends complete", "[sweep_run]") {
    TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    GUI::ResultStore results;
    schematic.SetListener(&results);
    OpenRCFilter(schematic);
    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    settings.Selected = GUI::Analysis::DC_SWEEP;
    // The DC sweep is serial, so its point cap streams a chunk at a fixed point count, whatever the machine
    settings.SweptRange = {.Source = "Vin1", .Start = 0.0, .Stop = 10000.0, .Step = 0.5};
    settings.StepSource = false;
    settings.ParameterStep.Enabled = false;
    settings.MonteCarlo.Enabled = false;
    schematic.SetSimulationSettings(settings);
    GUI::AnalysisControls controls(schematic, results);

    controls.RunSelected();
    REQUIRE(UpdateUntilIdle(controls));
    REQUIRE(results.GetDCSweep().has_value());
    CHECK(results.GetDCSweep()->IsComplete);
    CHECK(DcPoints(results) == 20'001);
    CHECK(results.GetDCSweepVersion() >= 3);
}

TEST_CASE("Stopping the Nodalys DC sweep before its first point keeps an empty partial curve", "[sweep_run]") {
    TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    OpenRCFilter(schematic);
    SelectDenseDcSweep(schematic);
    // Cancel before the sweep starts so checking point 0 does not race the worker thread
    Core::RunControl control;
    control.Cancel();

    const Core::DCSweepRun run = Core::RunDCSweep(schematic.GetCircuit(),
                                                  {.Swept = schematic.GetSimulationSettings().SweptRange},
                                                  std::nullopt,
                                                  {.Control = &control},
                                                  true);
    REQUIRE(run.Result.has_value());
    CHECK_FALSE(run.Result->IsComplete);
    REQUIRE_FALSE(run.Result->Curves.empty());
    REQUIRE(run.Result->Curves.front().NodeVoltages.size() >= 2);
    CHECK(run.Result->Curves.front().NodeVoltages[1].empty());
}

TEST_CASE("Stopping a Nodalys DC sweep right away keeps a partial curve", "[sweep_run]") {
    TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    GUI::ResultStore results;
    schematic.SetListener(&results);
    OpenRCFilter(schematic);
    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    settings.Selected = GUI::Analysis::DC_SWEEP;
    settings.SweptRange = {.Source = "Vin1", .Start = 0.0, .Stop = 10000.0, .Step = 0.5};
    settings.StepSource = false;
    settings.ParameterStep.Enabled = false;
    settings.MonteCarlo.Enabled = false;
    schematic.SetSimulationSettings(settings);
    GUI::AnalysisControls controls(schematic, results);

    controls.RunSelected();
    controls.StopRun();
    REQUIRE(UpdateUntilIdle(controls));
    REQUIRE(results.GetDCSweep().has_value());
    CHECK_FALSE(results.GetDCSweep()->IsComplete);
    CHECK(DcPoints(results) < 20'001);
}