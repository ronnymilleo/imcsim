/**
 * @file    run_operating_point.cpp
 * @brief   Starts an operating point, which a parameter step or a Monte Carlo run repeats.
 * @details Defines part of what analysis_controls.h declares, which has one source per analysis.
 */

#include "analysis/analysis_controls.h"

#include "analysis/run_starts.h"
#include <optional>
#include <utility>

namespace GUI {

/**
 * @brief   A stepped or Monte Carlo operating point keeps every step, and the schematic shows the selected one.
 */
void AnalysisControls::RunOperatingPointAnalysis(const Core::Circuit &circuit, const RunRepeat &repeat) {
    if (IsSingleRun(repeat)) {
        StartSingleOperatingPoint(circuit);
        return;
    }
    StartRepeatable<Core::OperatingPoint>(
        Analysis::OPERATING_POINT,
        circuit,
        repeat,
        {.RunOnce =
             [](const Core::Circuit &copy,
                const std::optional<Core::ParameterValue> &value,
                const std::optional<Core::ParameterValue> &second) {
                 return Core::RunOperatingPoint(copy, value, false, second);
             },
         .Measure = MeasureOperatingPoint,
         .StoreSingle =
             [this](std::optional<Core::OperatingPoint> result) { m_Results.SetOperatingPoint(std::move(result)); },
         .StoreFamily =
             [this](StepFamily<Core::OperatingPoint> family) { m_Results.SetOperatingPointSteps(std::move(family)); },
         .StoreGrid =
             [this](StepFamily2D<Core::OperatingPoint> grid) { m_Results.SetOperatingPointGrid(std::move(grid)); }});
}

/**
 * @brief   A single operating point may reuse the kept model and warm-start from the previous solution.
 */
void AnalysisControls::StartSingleOperatingPoint(const Core::Circuit &circuit) {
    StartSingleRun(
        Analysis::OPERATING_POINT,
        circuit,
        [](const Core::Circuit &copy, Core::RunControl &) { return Core::RunOperatingPoint(copy, std::nullopt, true); },
        [this](std::optional<Core::OperatingPoint> result) { m_Results.SetOperatingPoint(std::move(result)); });
}

} // namespace GUI
