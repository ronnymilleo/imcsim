/**
 * @file    run_harmonic_balance.cpp
 * @brief   Starts a harmonic balance, or its power sweep.
 * @details Defines part of what analysis_controls.h declares, which has one source per analysis.
 */

#include "analysis/analysis_controls.h"

#include "analysis/run_starts.h"
#include <memory>
#include <optional>
#include <utility>

namespace GUI {

/**
 * @brief   Solves the circuit once at the fundamental, or sweeps the power into port 1 when the settings ask for it.
 */
void AnalysisControls::RunHarmonicBalanceAnalysis(const Core::Circuit &circuit) {
    const Core::HarmonicBalanceSettings run_settings = m_Schematic.GetSimulationSettings().HarmonicBalance;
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
                         {.Control = &control, .OnPoint = MakePointSink(control, circuit_version)});
                 },
                 [this](Core::PowerSweepRun run) {
                     RecordRunOutcome(Analysis::HARMONIC_BALANCE,
                                      StoreResult(std::move(run.Result),
                                                  [this](auto result) { m_Results.SetPowerSweep(std::move(result)); }),
                                      std::move(run.Messages));
                 }));
}

/**
 * @brief   Where a power sweep on the worker thread hands each point, which reaches the results on the thread that
 *          polls, unless the circuit changed since the sweep started.
 * @param[in] control          Control of the run, through which the points are posted.
 * @param[in] circuit_version  Version of the circuit the sweep started from.
 * @return  The sink to give the sweep as its OnPoint.
 */
std::function<void(Core::PowerSweepPoint)> AnalysisControls::MakePointSink(Core::RunControl &control,
                                                                           const std::size_t circuit_version) {
    return [this, &control, circuit_version](Core::PowerSweepPoint point) {
        control.Post([this, circuit_version, point] {
            if (m_Schematic.GetCircuitVersion() == circuit_version) {
                m_Results.AppendPowerSweepPoint(point);
            }
        });
    };
}

} // namespace GUI
