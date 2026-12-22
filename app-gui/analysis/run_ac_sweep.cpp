/**
 * @file    run_ac_sweep.cpp
 * @brief   Starts an AC sweep, which a parameter step or a Monte Carlo run repeats.
 * @details Defines part of what analysis_controls.h declares, which has one source per analysis.
 */

#include "analysis/analysis_controls.h"

#include "analysis/run_starts.h"
#include <optional>
#include <utility>

namespace GUI {

void AnalysisControls::RunACSweepAnalysis(const Core::Circuit &circuit, const RunRepeat &repeat) {
    const Core::ACSweepSettings settings = m_Schematic.GetSimulationSettings().ACSweep;
    if (IsSingleRun(repeat)) {
        StartSingleACSweep(circuit, settings);
        return;
    }
    StartRepeatable<Core::ACSweep>(
        Analysis::AC_SWEEP,
        circuit,
        repeat,
        {.RunOnce =
             [settings](const Core::Circuit &copy,
                        const std::optional<Core::ParameterValue> &value,
                        const std::optional<Core::ParameterValue> &second) {
                 return Core::RunACSweep(copy, settings, value, {}, false, second);
             },
         .Measure = MeasureACSweep,
         .StoreSingle = [this](std::optional<Core::ACSweep> result) { m_Results.SetACSweep(std::move(result)); },
         .StoreFamily = [this](StepFamily<Core::ACSweep> family) { m_Results.SetACSweepSteps(std::move(family)); },
         .StoreGrid = [this](StepFamily2D<Core::ACSweep> grid) { m_Results.SetACSweepGrid(std::move(grid)); }});
}

/**
 * @brief   A single AC sweep grows in the results as its frequencies are solved; a stop keeps the points made.
 */
void AnalysisControls::StartSingleACSweep(const Core::Circuit &circuit, const Core::ACSweepSettings &settings) {
    // The partial results arrive while the run goes on, so the old result gives way to the first one
    m_Results.SetACSweep(std::nullopt);
    const std::size_t circuit_version = m_Schematic.GetCircuitVersion();
    StartRun(Analysis::AC_SWEEP,
             MakeJob<Core::ACSweepRun, KEEPS_PARTIAL_RESULT>(
                 circuit,
                 [this, settings, circuit_version](const Core::Circuit &copy, Core::RunControl &control) {
                     return Core::RunACSweep(
                         copy,
                         settings,
                         std::nullopt,
                         {.Control = &control,
                          .OnAcChunk = MakeSweepSink<Core::ACSweep>(
                              control,
                              circuit_version,
                              [this](std::optional<Core::ACSweep> sweep) { m_Results.SetACSweep(std::move(sweep)); })},
                         true);
                 },
                 [this](Core::ACSweepRun run) {
                     RecordRunOutcome(Analysis::AC_SWEEP,
                                      StoreResult(std::move(run.Result),
                                                  [this](auto result) { m_Results.SetACSweep(std::move(result)); }),
                                      std::move(run.Messages),
                                      std::move(run.Diagnostics));
                 }));
}

} // namespace GUI
