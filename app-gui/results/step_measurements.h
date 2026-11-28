/**
 * @file    step_measurements.h
 * @brief   Extracts, ranks and exports MeasureKind columns across the steps of a parameter-stepped transient or AC
 *          sweep.
 */

#ifndef IMCSIM_STEP_MEASUREMENTS_H
#define IMCSIM_STEP_MEASUREMENTS_H

#include "results/monte_carlo_results.h"
#include "results/parameter_step.h"
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @struct  StepMeasureTable
 * @brief   Measured quantities evaluated for each step of a parameter-stepped analysis.
 */
struct StepMeasureTable {
    std::string Parameter;
    std::string ParameterUnit;
    std::vector<double> StepValues;
    std::vector<MeasureColumn> Columns;
    std::vector<std::vector<std::optional<double>>> StepMeasures; ///< Outer index: step; inner index: column.
};

// Building
StepMeasureTable MeasureTransientSteps(const StepFamily<Core::Transient> &steps, int reference_node = 1);
StepMeasureTable MeasureACSweepSteps(const StepFamily<Core::ACSweep> &steps);

// Querying
std::vector<int> ListStepMeasureNodes(const StepMeasureTable &table);
std::vector<std::string> ListStepMeasureCurrents(const StepMeasureTable &table);
std::vector<std::size_t> ListStepTraceColumns(const StepMeasureTable &table, int node, std::string_view current);
std::vector<double> CollectStepColumnSamples(const StepMeasureTable &table, std::size_t column);
std::size_t FindDefaultStepColumn(const StepMeasureTable &table, std::span<const int> preferred_nodes);

// Export
std::string WriteStepMeasuresCsv(const StepMeasureTable &table, const std::vector<std::string> &column_labels);

} // namespace GUI

#endif // IMCSIM_STEP_MEASUREMENTS_H
