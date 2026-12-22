/**
 * @file    run_harmonic_balance.cpp
 * @brief   Starts a harmonic balance, or its power sweep or load-pull.
 * @details Defines part of what analysis_controls.h declares, which has one source per analysis.
 */

#include "analysis/analysis_controls.h"

#include "analysis/run_starts.h"
#include <memory>
#include <optional>
#include <utility>

namespace GUI {

namespace {

/**
 * @brief   A load-pull with its grid and no load yet, which the loads fill in as they converge.
 */
Core::LoadPull MakeStartedLoadPull(const Core::HarmonicBalanceSettings &settings) {
    const Core::LoadPullGrid &grid = settings.LoadPull;
    return {.FundamentalFrequency = settings.FundamentalFrequency,
            .InputPowerDbm = grid.InputPowerDbm,
            .InputReferenceOhms = 0.0,
            .OutputReferenceOhms = 0.0,
            .GridCenter = {grid.CenterReal, grid.CenterImaginary},
            .GridRadius = grid.GridRadius,
            .PointsPerSide = grid.PointsPerSide,
            .LoadCount = 0,
            .Points = {},
            .Warnings = {},
            .IsComplete = false};
}

} // namespace

/**
 * @brief   Solves the circuit once at the fundamental, or sweeps the power into port 1 or pulls the load of port 2 when
 *          the settings ask for it.
 */
void AnalysisControls::RunHarmonicBalanceAnalysis(const Core::Circuit &circuit) {
    const Core::HarmonicBalanceSettings run_settings = m_Schematic.GetSimulationSettings().HarmonicBalance;
    if (run_settings.LoadPull.IsEnabled) {
        StartLoadPull(circuit, run_settings);
        return;
    }
    if (run_settings.PowerSweep.IsEnabled) {
        StartPowerSweep(circuit, run_settings);
        return;
    }
    StartSingleRun(
        Analysis::HARMONIC_BALANCE,
        circuit,
        [run_settings](const Core::Circuit &copy, Core::RunControl &control) {
            return Core::RunHarmonicBalance(copy, run_settings, &control);
        },
        [this](std::optional<Core::HarmonicBalance> result) { m_Results.SetHarmonicBalance(std::move(result)); });
}

/**
 * @brief   A power sweep grows in the results point by point, and a stop keeps the points made.
 */
void AnalysisControls::StartPowerSweep(const Core::Circuit &circuit, const Core::HarmonicBalanceSettings &settings) {
    // The points arrive one by one while the sweep goes on, so the old result gives way to the first one
    m_Results.Clear(Analysis::HARMONIC_BALANCE);
    const std::size_t circuit_version = m_Schematic.GetCircuitVersion();
    StartRun(Analysis::HARMONIC_BALANCE,
             MakeJob<Core::PowerSweepRun, KEEPS_PARTIAL_RESULT>(
                 circuit,
                 [this, settings, circuit_version](const Core::Circuit &copy, Core::RunControl &control) {
                     return Core::RunHarmonicBalancePowerSweep(
                         copy,
                         settings,
                         {.Control = &control,
                          .OnPoint = MakePointSink(control, circuit_version, &ResultStore::AppendPowerSweepPoint)});
                 },
                 [this](Core::PowerSweepRun run) {
                     RecordRunOutcome(Analysis::HARMONIC_BALANCE,
                                      StoreResult(std::move(run.Result),
                                                  [this](auto result) { m_Results.SetPowerSweep(std::move(result)); }),
                                      std::move(run.Messages),
                                      std::move(run.Diagnostics));
                 }));
}

/**
 * @brief   A load-pull fills its grid in the results load by load, so its contours grow on the chart, and a stop keeps
 *          the loads made.
 */
void AnalysisControls::StartLoadPull(const Core::Circuit &circuit, const Core::HarmonicBalanceSettings &settings) {
    // The grid is known before the first load converges, so the loads streamed in can be traced into contours already
    m_Results.SetLoadPull(MakeStartedLoadPull(settings));
    const std::size_t circuit_version = m_Schematic.GetCircuitVersion();
    StartRun(Analysis::HARMONIC_BALANCE,
             MakeJob<Core::LoadPullRun, KEEPS_PARTIAL_RESULT>(
                 circuit,
                 [this, settings, circuit_version](const Core::Circuit &copy, Core::RunControl &control) {
                     return Core::RunHarmonicBalanceLoadPull(
                         copy,
                         settings,
                         {.Control = &control,
                          .OnPoint = MakePointSink(control, circuit_version, &ResultStore::AppendLoadPullPoint)});
                 },
                 [this](Core::LoadPullRun run) {
                     RecordRunOutcome(Analysis::HARMONIC_BALANCE,
                                      StoreResult(std::move(run.Result),
                                                  [this](auto result) { m_Results.SetLoadPull(std::move(result)); }),
                                      std::move(run.Messages),
                                      std::move(run.Diagnostics));
                 }));
}

/**
 * @brief   Where a power sweep or a load-pull on the worker thread hands each point, which reaches the results on the
 *          thread that polls, unless the circuit changed since the run started.
 * @param[in] control          Control of the run, through which the points are posted.
 * @param[in] circuit_version  Version of the circuit the run started from.
 * @param[in] append           The method of the results that adds a point of this kind.
 * @return  The sink to give the run as its OnPoint.
 */
template <typename Point>
std::function<void(Point)> AnalysisControls::MakePointSink(Core::RunControl &control,
                                                           const std::size_t circuit_version,
                                                           void (ResultStore::*append)(const Point &)) {
    return [this, &control, circuit_version, append](Point point) {
        control.Post([this, circuit_version, append, point] {
            if (m_Schematic.GetCircuitVersion() == circuit_version) {
                (m_Results.*append)(point);
            }
        });
    };
}

} // namespace GUI
