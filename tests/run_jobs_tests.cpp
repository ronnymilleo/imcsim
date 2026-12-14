/**
 * @file    run_jobs_tests.cpp
 * @brief   Tests for the building blocks that put an analysis on the worker thread: what the runs of a Monte Carlo
 *          analysis keep, how their results are stored, and that a seeded analysis gives the same numbers on any
 *          thread count.
 */

#include "analysis/run_jobs.h"

#include "backends/nodalys/nodalys_backend.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/vcc.h"
#include "nodalys_in_use.h"
#include "results/monte_carlo_results.h"
#include "results/parameter_step.h"
#include "results/result_store.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "test_printers.h"
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <expected>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

/**
 * @brief   A run of these tests makes a number, which it measures as the mean of node 1.
 */
GUI::Measurement MeasureNumber(const double number) {
    return {.Columns = {{.Node = 1, .Kind = GUI::MeasureKind::MEAN, .Current = ""}}, .Values = {number}};
}

/**
 * @brief   One dimension of a two-dimensional step, with its values ready to run.
 */
GUI::StepPlan MakePlan(const GUI::ParameterStepSettings &step, const std::string &unit, std::vector<double> values) {
    return {.Settings = step, .Unit = unit, .Values = std::move(values)};
}

GUI::MonteCarloDraws<double> MakeDraws() {
    return {.Family = {.Parameter = GUI::MONTE_CARLO_PARAMETER, .Unit = "", .Values = {}, .Results = {}}, .Table = {}};
}

/**
 * @brief Checks that two Monte Carlo analyses agree bitwise: traces, table values, measurements and statistics.
 * @details The statistics are recomputed from each table the way the results panel does, so a fold in completion
 *          order would show up here as a different mean or deviation.
 */
void CheckSameMonteCarloRuns(const GUI::MonteCarloRuns<Core::OperatingPoint> &expected,
                             const GUI::MonteCarloRuns<Core::OperatingPoint> &actual) {
    REQUIRE(expected.Family.has_value());
    REQUIRE(actual.Family.has_value());
    REQUIRE(expected.Family->Results.size() == actual.Family->Results.size());
    for (std::size_t index = 0; index < expected.Family->Results.size(); ++index) {
        CHECK(actual.Family->Results[index].NodeVoltages == expected.Family->Results[index].NodeVoltages);
    }
    REQUIRE(expected.Table.Runs.size() == actual.Table.Runs.size());
    for (std::size_t run = 0; run < expected.Table.Runs.size(); ++run) {
        CHECK(actual.Table.Runs[run].Values == expected.Table.Runs[run].Values);
        CHECK(actual.Table.Runs[run].Measures == expected.Table.Runs[run].Measures);
        CHECK(actual.Table.Runs[run].IsFailed == expected.Table.Runs[run].IsFailed);
    }
    REQUIRE(expected.Table.Columns.size() == actual.Table.Columns.size());
    for (std::size_t column = 0; column < expected.Table.Columns.size(); ++column) {
        const std::optional<GUI::SampleStatistics> expected_stats =
            GUI::ComputeSampleStatistics(GUI::CollectMeasure(expected.Table, column));
        const std::optional<GUI::SampleStatistics> actual_stats =
            GUI::ComputeSampleStatistics(GUI::CollectMeasure(actual.Table, column));
        REQUIRE(expected_stats.has_value() == actual_stats.has_value());
        if (expected_stats) {
            CHECK(actual_stats->Count == expected_stats->Count);
            CHECK(actual_stats->Minimum == expected_stats->Minimum);
            CHECK(actual_stats->Maximum == expected_stats->Maximum);
            CHECK(actual_stats->Mean == expected_stats->Mean);
            CHECK(actual_stats->StandardDeviation == expected_stats->StandardDeviation);
            CHECK(actual_stats->Percentile1 == expected_stats->Percentile1);
            CHECK(actual_stats->Percentile99 == expected_stats->Percentile99);
        }
    }
    REQUIRE(expected.Messages.size() == actual.Messages.size());
    for (std::size_t index = 0; index < expected.Messages.size(); ++index) {
        CHECK(actual.Messages[index].Text == expected.Messages[index].Text);
    }
}

} // namespace

TEST_CASE("Traces are kept for the nominal run and the first hundred others", "[run_jobs]") {
    GUI::StepFamily<double> family;
    family.Results.resize(GUI::MAX_KEPT_TRACES);
    CHECK(GUI::HasRoomForTrace(family));
    family.Results.push_back(0.0);
    CHECK_FALSE(GUI::HasRoomForTrace(family));
}

TEST_CASE("A run that converged leaves its measurements and its trace, and the nominal one names the columns",
          "[run_jobs]") {
    GUI::MonteCarloDraws<double> draws = MakeDraws();
    GUI::RecordDraw(draws, 0, {1e3}, std::expected<double, std::string>(5.0), MeasureNumber);
    GUI::RecordDraw(draws, 1, {1.1e3}, std::expected<double, std::string>(4.5), MeasureNumber);

    REQUIRE(draws.Table.Columns.size() == 1);
    CHECK(draws.Table.Columns.front().Node == 1);
    REQUIRE(draws.Table.Runs.size() == 2);
    CHECK(draws.Table.Runs[1].Values == std::vector<double>{1.1e3});
    CHECK(draws.Table.Runs[1].Measures == std::vector<std::optional<double>>{4.5});
    CHECK_FALSE(draws.Table.Runs[1].IsFailed);
    CHECK(draws.Family.Values == std::vector<double>{0.0, 1.0});
    CHECK(draws.Family.Results == std::vector<double>{5.0, 4.5});
}

TEST_CASE("A run that failed is in the table with its reason, and leaves no trace", "[run_jobs]") {
    GUI::MonteCarloDraws<double> draws = MakeDraws();
    GUI::RecordDraw(draws, 0, {1e3}, std::expected<double, std::string>(5.0), MeasureNumber);
    GUI::RecordDraw(draws,
                    1,
                    {2e3},
                    std::expected<double, std::string>(std::unexpected("No convergence")),
                    MeasureNumber);

    REQUIRE(draws.Table.Runs.size() == 2);
    CHECK(draws.Table.Runs[1].IsFailed);
    CHECK(draws.Table.Runs[1].Error == "No convergence");
    CHECK(draws.Table.Runs[1].Measures.empty());
    CHECK(draws.Family.Results.size() == 1);
}

TEST_CASE("A run past the traces kept leaves only its measurements", "[run_jobs]") {
    GUI::MonteCarloDraws<double> draws = MakeDraws();
    draws.Family.Results.resize(GUI::MAX_KEPT_TRACES + 1);
    GUI::RecordDraw(draws, 200, {1e3}, std::expected<double, std::string>(5.0), MeasureNumber);
    CHECK(draws.Table.Runs.size() == 1);
    CHECK(draws.Family.Results.size() == GUI::MAX_KEPT_TRACES + 1);
}

TEST_CASE("The runs of a Monte Carlo analysis store their traces and then their table, or only report why they failed",
          "[run_jobs]") {
    GUI::ResultStore results;
    std::optional<GUI::StepFamily<double>> stored;
    const auto store = [&stored](GUI::StepFamily<double> family) { stored = std::move(family); };

    const std::optional<std::string> failure =
        GUI::StoreMonteCarlo<double>(std::unexpected(std::string("The nominal run failed")),
                                     GUI::MonteCarloTable{},
                                     results,
                                     store);
    CHECK(failure == "The nominal run failed");
    CHECK_FALSE(stored.has_value());
    CHECK_FALSE(results.GetMonteCarlo().has_value());

    GUI::StepFamily<double> family{.Parameter = GUI::MONTE_CARLO_PARAMETER,
                                   .Unit = "",
                                   .Values = {0.0},
                                   .Results = {5.0}};
    const std::optional<std::string> success =
        GUI::StoreMonteCarlo<double>(std::move(family), GUI::MonteCarloTable{.RequestedRuns = 10}, results, store);
    CHECK_FALSE(success.has_value());
    CHECK(stored.has_value());
    REQUIRE(results.GetMonteCarlo().has_value());
    CHECK(results.GetMonteCarlo()->RequestedRuns == 10);
}

TEST_CASE("RunSteps and RunMonteCarlo execute concurrently across threads on Nodalys and preserve run order",
          "[run_jobs]") {
    using namespace std::chrono_literals;
    const TestSupport::NodalysInUse nodalys;
    REQUIRE(Core::GetBackend().GetCapabilities().SupportsConcurrentRuns);

    const GUI::ParameterStepSettings step_settings{.Enabled = true, .Part = "R1"};
    const std::vector<double> step_values = {1e3, 2e3, 3e3, 4e3, 5e3, 6e3, 7e3, 8e3};
    Core::RunControl step_control;
    std::mutex step_mutex;
    std::set<std::thread::id> step_threads;
    std::atomic<int> active_steps = 0;
    std::atomic<int> max_active_steps = 0;

    const GUI::SteppedRuns<double> stepped = GUI::RunSteps<double>(
        step_settings,
        "Ohm",
        step_values,
        step_control,
        [&](const Core::ParameterValue &parameter) -> Core::SimulationRun<double> {
            {
                const std::lock_guard lock(step_mutex);
                step_threads.insert(std::this_thread::get_id());
            }
            const int current = active_steps.fetch_add(1) + 1;
            int previous = max_active_steps.load();
            while (current > previous && !max_active_steps.compare_exchange_weak(previous, current)) {
            }
            std::this_thread::sleep_for(5ms);
            active_steps.fetch_sub(1);
            return {parameter.Value, {{std::format("ran {}", parameter.Value), false}}};
        });

    REQUIRE(stepped.Family.has_value());
    CHECK(stepped.Family->Results == step_values);
    CHECK(step_threads.size() > 1);
    CHECK(max_active_steps.load() > 1);

    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(10.0);
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(1e3);
    resistor.SetTolerance(10.0);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(resistor, {1, 0});
    circuit.Add(ground, {0});

    const Core::MonteCarloSettings mc_settings{
        .Enabled = true,
        .Runs = 16,
        .Distribution = Core::ToleranceDistribution::UNIFORM,
        .Seed = 42,
    };

    Core::RunControl parallel_control;
    std::mutex mc_mutex;
    std::set<std::thread::id> mc_threads;
    const auto simulate_resistor = [&](const Core::Circuit &varied, const bool record_thread) {
        if (record_thread) {
            const std::lock_guard lock(mc_mutex);
            mc_threads.insert(std::this_thread::get_id());
            std::this_thread::sleep_for(2ms);
        }
        const double value = varied.GetEntries()[1].Part->GetValue();
        return Core::SimulationRun<double>{value, {{std::format("R1={:.3f}", value), false}}};
    };

    const GUI::MonteCarloRuns<double> parallel_mc = GUI::RunMonteCarlo<double>(
        mc_settings,
        circuit,
        parallel_control,
        [&](const Core::Circuit &varied) { return simulate_resistor(varied, true); },
        MeasureNumber);

    CHECK(mc_threads.size() > 1);
    REQUIRE(parallel_mc.Family.has_value());
    REQUIRE(parallel_mc.Table.Runs.size() == 17);

    // Compare against single-threaded default backend (ngspice) to verify identical order of traces, table, and log
    Core::SetBackend(nullptr);
    REQUIRE_FALSE(Core::GetBackend().GetCapabilities().SupportsConcurrentRuns);
    Core::RunControl serial_control;
    const GUI::MonteCarloRuns<double> serial_mc = GUI::RunMonteCarlo<double>(
        mc_settings,
        circuit,
        serial_control,
        [&](const Core::Circuit &varied) { return simulate_resistor(varied, false); },
        MeasureNumber);

    REQUIRE(serial_mc.Family.has_value());
    CHECK(parallel_mc.Family->Values == serial_mc.Family->Values);
    CHECK(parallel_mc.Family->Results == serial_mc.Family->Results);
    REQUIRE(parallel_mc.Table.Runs.size() == serial_mc.Table.Runs.size());
    for (std::size_t index = 0; index < parallel_mc.Table.Runs.size(); ++index) {
        CHECK(parallel_mc.Table.Runs[index].Values == serial_mc.Table.Runs[index].Values);
        CHECK(parallel_mc.Table.Runs[index].Measures == serial_mc.Table.Runs[index].Measures);
    }
    REQUIRE(parallel_mc.Messages.size() == serial_mc.Messages.size());
    for (std::size_t index = 0; index < parallel_mc.Messages.size(); ++index) {
        CHECK(parallel_mc.Messages[index].Text == serial_mc.Messages[index].Text);
    }
}

TEST_CASE("A seeded Monte Carlo analysis gives identical tables and statistics on any thread count",
          "[run_jobs][nodalys]") {
    const TestSupport::NodalysInUse nodalys;
    REQUIRE(Core::GetBackend().GetCapabilities().SupportsConcurrentRuns);

    // A resistive divider whose two resistors carry tolerances, so every draw is a different operating point.
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor r1;
    r1.SetName("R1");
    r1.SetValue(1e3);
    r1.SetTolerance(10.0);
    Core::Resistor r2;
    r2.SetName("R2");
    r2.SetValue(2e3);
    r2.SetTolerance(5.0);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(r1, {1, 2});
    circuit.Add(r2, {2, 0});
    circuit.Add(ground, {0});

    const Core::MonteCarloSettings settings{
        .Enabled = true,
        .Runs = 12,
        .Distribution = Core::ToleranceDistribution::UNIFORM,
        .Seed = 42,
    };
    const auto simulate = [](const Core::Circuit &varied) { return Core::RunOperatingPoint(varied, std::nullopt); };

    Core::RunControl serial_control;
    const GUI::MonteCarloRuns<Core::OperatingPoint> serial =
        GUI::RunMonteCarlo<Core::OperatingPoint>(settings,
                                                 circuit,
                                                 serial_control,
                                                 simulate,
                                                 GUI::MeasureOperatingPoint,
                                                 1);
    REQUIRE(serial.Family.has_value());
    REQUIRE(serial.Table.Runs.size() == 13);

    for (const std::size_t max_threads : {std::size_t{2}, std::size_t{4}, std::size_t{0}}) {
        Core::RunControl control;
        const GUI::MonteCarloRuns<Core::OperatingPoint> runs =
            GUI::RunMonteCarlo<Core::OperatingPoint>(settings,
                                                     circuit,
                                                     control,
                                                     simulate,
                                                     GUI::MeasureOperatingPoint,
                                                     max_threads);
        CheckSameMonteCarloRuns(serial, runs);
    }
}

TEST_CASE("A bounded Monte Carlo team never exceeds its bound and a bound of one stays on the calling thread",
          "[run_jobs][nodalys]") {
    const TestSupport::NodalysInUse nodalys;
    REQUIRE(Core::GetBackend().GetCapabilities().SupportsConcurrentRuns);

    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(10.0);
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(1e3);
    resistor.SetTolerance(10.0);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(resistor, {1, 0});
    circuit.Add(ground, {0});

    const Core::MonteCarloSettings settings{
        .Enabled = true,
        .Runs = 12,
        .Distribution = Core::ToleranceDistribution::UNIFORM,
        .Seed = 7,
    };
    const std::thread::id caller = std::this_thread::get_id();
    for (const std::size_t max_threads : {std::size_t{1}, std::size_t{2}, std::size_t{4}}) {
        std::mutex threads_mutex;
        std::set<std::thread::id> threads;
        const auto simulate = [&](const Core::Circuit &varied) {
            {
                const std::lock_guard lock(threads_mutex);
                threads.insert(std::this_thread::get_id());
            }
            return Core::RunOperatingPoint(varied, std::nullopt);
        };
        Core::RunControl control;
        const GUI::MonteCarloRuns<Core::OperatingPoint> runs =
            GUI::RunMonteCarlo<Core::OperatingPoint>(settings,
                                                     circuit,
                                                     control,
                                                     simulate,
                                                     GUI::MeasureOperatingPoint,
                                                     max_threads);
        REQUIRE(runs.Family.has_value());
        CHECK(threads.size() <= max_threads);
        if (max_threads == 1) {
            CHECK(threads == std::set<std::thread::id>{caller});
        }
    }
}

TEST_CASE("A two-dimensional step runs every pair in order, concurrently on Nodalys, and serial gives the same",
          "[run_jobs][nodalys]") {
    using namespace std::chrono_literals;
    const TestSupport::NodalysInUse nodalys;
    REQUIRE(Core::GetBackend().GetCapabilities().SupportsConcurrentRuns);

    const GUI::StepPlan outer = MakePlan({.Enabled = true, .Part = "R1"}, "Ohm", {1e3, 2e3});
    const GUI::StepPlan inner = MakePlan({.Enabled = true, .Part = "C1"}, "F", {10e-9, 20e-9, 30e-9});
    Core::RunControl control;
    std::mutex mutex;
    std::set<std::thread::id> threads;
    const auto run_pair = [&](const Core::ParameterValue &outer_value,
                              const Core::ParameterValue &inner_value,
                              const bool record_thread) -> Core::SimulationRun<double> {
        if (record_thread) {
            const std::lock_guard lock(mutex);
            threads.insert(std::this_thread::get_id());
            std::this_thread::sleep_for(2ms);
        }
        const double number = outer_value.Value + inner_value.Value;
        return {number, {{std::format("ran {}", number), false}}};
    };

    const GUI::GridRuns<double> parallel = GUI::RunSteps2D<double>(
        outer,
        inner,
        control,
        [&](const Core::ParameterValue &o, const Core::ParameterValue &i) { return run_pair(o, i, true); });
    REQUIRE(parallel.Family.has_value());
    CHECK(threads.size() > 1);
    REQUIRE(parallel.Family->Families.size() == 2);
    CHECK(parallel.Family->Parameter == "R1");
    CHECK(parallel.Family->Values == std::vector<double>{1e3, 2e3});
    for (std::size_t outer_index = 0; outer_index < 2; ++outer_index) {
        const GUI::StepFamily<double> &family = parallel.Family->Families[outer_index];
        CHECK(family.Parameter == "C1");
        CHECK(family.Values == inner.Values);
        REQUIRE(family.Results.size() == 3);
        for (std::size_t inner_index = 0; inner_index < 3; ++inner_index) {
            CHECK(family.Results[inner_index] == outer.Values[outer_index] + inner.Values[inner_index]);
        }
    }
    REQUIRE(parallel.Messages.size() == 12);
    // Each pair leaves a header and then the messages of its run
    CHECK(parallel.Messages[0].Text == "Step R1=1kOhm, C1=10nF");
    CHECK(parallel.Messages[2].Text == "Step R1=1kOhm, C1=20nF");
    CHECK(parallel.Messages[6].Text == "Step R1=2kOhm, C1=10nF");

    Core::SetBackend(nullptr);
    Core::RunControl serial_control;
    const GUI::GridRuns<double> serial = GUI::RunSteps2D<double>(
        outer,
        inner,
        serial_control,
        [&](const Core::ParameterValue &o, const Core::ParameterValue &i) { return run_pair(o, i, false); });
    REQUIRE(serial.Family.has_value());
    REQUIRE(serial.Family->Families.size() == parallel.Family->Families.size());
    for (std::size_t outer_index = 0; outer_index < 2; ++outer_index) {
        CHECK(serial.Family->Families[outer_index].Results == parallel.Family->Families[outer_index].Results);
    }
    REQUIRE(serial.Messages.size() == parallel.Messages.size());
    for (std::size_t index = 0; index < serial.Messages.size(); ++index) {
        CHECK(serial.Messages[index].Text == parallel.Messages[index].Text);
    }
}

TEST_CASE("A two-dimensional step stops at the pair that fails and names both values", "[run_jobs]") {
    const GUI::StepPlan outer = MakePlan({.Enabled = true, .Part = "R1"}, "Ohm", {1e3, 2e3});
    const GUI::StepPlan inner = MakePlan({.Enabled = true, .Part = "C1"}, "F", {10e-9, 20e-9});
    Core::RunControl control;
    const GUI::GridRuns<double> runs = GUI::RunSteps2D<double>(
        outer,
        inner,
        control,
        [&](const Core::ParameterValue &o, const Core::ParameterValue &i) -> Core::SimulationRun<double> {
            if (o.Value == 2e3 && i.Value == 20e-9) {
                return {std::unexpected("No convergence"), {}};
            }
            return {o.Value + i.Value, {}};
        });
    REQUIRE_FALSE(runs.Family.has_value());
    CHECK(runs.Family.error().find("R1=2kOhm, C1=20nF") != std::string::npos);
    CHECK(runs.Family.error().find("No convergence") != std::string::npos);
}

TEST_CASE("A stopped two-dimensional step keeps none of its results", "[run_jobs]") {
    const GUI::StepPlan outer = MakePlan({.Enabled = true, .Part = "R1"}, "Ohm", {1e3, 2e3});
    const GUI::StepPlan inner = MakePlan({.Enabled = true, .Part = "C1"}, "F", {10e-9});
    Core::RunControl control;
    control.Cancel();
    const GUI::GridRuns<double> runs = GUI::RunSteps2D<double>(
        outer,
        inner,
        control,
        [](const Core::ParameterValue &o, const Core::ParameterValue &i) -> Core::SimulationRun<double> {
            return {o.Value + i.Value, {}};
        });
    REQUIRE_FALSE(runs.Family.has_value());
    CHECK(runs.Family.error() == "Stopped");
}

TEST_CASE("The grid of a two-dimensional step is stored, or only its failure is reported", "[run_jobs]") {
    GUI::StepFamily2D<double> grid{.Parameter = "R1", .Unit = "Ohm", .Values = {1e3}, .Families = {}};
    GUI::StepFamily2D<double> stored;
    const std::optional<std::string> error =
        GUI::StoreGridSteps(std::expected<GUI::StepFamily2D<double>, std::string>(grid),
                            [&](GUI::StepFamily2D<double> family) { stored = std::move(family); });
    CHECK_FALSE(error.has_value());
    CHECK(stored.Parameter == "R1");

    const std::optional<std::string> refused = GUI::StoreGridSteps(
        std::expected<GUI::StepFamily2D<double>, std::string>(std::unexpected("At R1=1kOhm: No convergence")),
        [&](GUI::StepFamily2D<double>) { FAIL("A failed grid must not be stored"); });
    REQUIRE(refused.has_value());
    CHECK(*refused == "At R1=1kOhm: No convergence");
}

TEST_CASE("Serial Monte Carlo draws on Nodalys compile once and reuse the kept model", "[run_jobs][nodalys]") {
    const TestSupport::NodalysInUse nodalys;
    auto &backend = static_cast<Core::NodalysBackend &>(Core::GetBackend());

    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor r1;
    r1.SetName("R1");
    r1.SetValue(1e3);
    r1.SetTolerance(10.0);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(r1, {1, 0});
    circuit.Add(ground, {0});

    const Core::MonteCarloSettings settings{
        .Enabled = true,
        .Runs = 12,
        .Distribution = Core::ToleranceDistribution::UNIFORM,
        .Seed = 42,
    };
    const std::size_t reuses_before = backend.GetColdReuseCount();
    const std::size_t rebuilds_before = backend.GetColdRebuildCount();
    Core::RunControl control;
    const GUI::MonteCarloRuns<Core::OperatingPoint> runs = GUI::RunMonteCarlo<Core::OperatingPoint>(
        settings,
        circuit,
        control,
        [](const Core::Circuit &varied) { return Core::RunOperatingPoint(varied, std::nullopt); },
        GUI::MeasureOperatingPoint,
        1);
    REQUIRE(runs.Family.has_value());
    REQUIRE(runs.Table.Runs.size() == 13);
    // The nominal run compiles; every draw applies its values to the kept model instead of recompiling
    CHECK(backend.GetColdRebuildCount() - rebuilds_before == 1);
    CHECK(backend.GetColdReuseCount() - reuses_before == 12);
}
