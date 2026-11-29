/**
 * @file    step_measurements.cpp
 * @brief   Extracts, ranks and exports MeasureKind columns across the steps of a parameter-stepped transient or AC
 *          sweep.
 */

#include "results/step_measurements.h"

#include "base/csv_fields.h"
#include <algorithm>
#include <format>

namespace GUI {

namespace {

template <typename Result, typename MeasureFn>
StepMeasureTable BuildStepTable(const StepFamily<Result> &steps, const MeasureFn &measure) {
    StepMeasureTable table{
        .Parameter = steps.Parameter,
        .ParameterUnit = steps.Unit,
        .StepValues = steps.Values,
        .Columns = {},
        .StepMeasures = {},
    };
    table.StepMeasures.reserve(steps.Results.size());
    for (std::size_t index = 0; index < steps.Results.size(); ++index) {
        Measurement measured = measure(steps.Results[index]);
        if (index == 0) {
            table.Columns = std::move(measured.Columns);
        }
        table.StepMeasures.push_back(std::move(measured.Values));
    }
    return table;
}

} // namespace

/**
 * @brief   Measures every step of a stepped transient over its full time range.
 * @param[in] steps           Parameter-stepped transient family.
 * @param[in] reference_node  1-based reference node for two-trace propagation delay and amplitude ratio.
 * @return  Table of measured quantities across all steps.
 */
StepMeasureTable MeasureTransientSteps(const StepFamily<Core::Transient> &steps, const int reference_node) {
    return BuildStepTable(steps, [reference_node](const Core::Transient &transient) {
        return MeasureTransientWithReference(transient, reference_node);
    });
}

/**
 * @brief   Measures every step of a stepped AC sweep over its full frequency range.
 * @param[in] steps  Parameter-stepped AC sweep family.
 * @return  Table of Bode response quantities across all steps.
 */
StepMeasureTable MeasureACSweepSteps(const StepFamily<Core::ACSweep> &steps) {
    return BuildStepTable(steps, MeasureACSweep);
}

/**
 * @brief   Lists the distinct 1-based node numbers present in `table.Columns` in rising order.
 * @param[in] table  Step measurement table.
 * @return  Sorted node indices, excluding current columns.
 */
std::vector<int> ListStepMeasureNodes(const StepMeasureTable &table) {
    std::vector<int> nodes;
    for (const MeasureColumn &column : table.Columns) {
        if (column.Current.empty() && !std::ranges::contains(nodes, column.Node)) {
            nodes.push_back(column.Node);
        }
    }
    std::ranges::sort(nodes);
    return nodes;
}

/**
 * @brief   Lists the distinct component current names present in `table.Columns` in measurement order.
 * @param[in] table  Step measurement table.
 * @return  Component current names such as "R1" or "Q1.C".
 */
std::vector<std::string> ListStepMeasureCurrents(const StepMeasureTable &table) {
    std::vector<std::string> currents;
    for (const MeasureColumn &column : table.Columns) {
        if (!column.Current.empty() && !std::ranges::contains(currents, column.Current)) {
            currents.push_back(column.Current);
        }
    }
    return currents;
}

/**
 * @brief   Finds all column indices belonging to a given node or component current.
 * @param[in] table    Step measurement table.
 * @param[in] node     1-based node number when `current` is empty.
 * @param[in] current  Component current name, or empty for a node voltage.
 * @return  Matching column indices in measurement order.
 */
std::vector<std::size_t>
ListStepTraceColumns(const StepMeasureTable &table, const int node, const std::string_view current) {
    std::vector<std::size_t> columns;
    for (std::size_t index = 0; index < table.Columns.size(); ++index) {
        const MeasureColumn &column = table.Columns[index];
        const bool is_match =
            current.empty() ? (column.Current.empty() && column.Node == node) : (column.Current == current);
        if (is_match) {
            columns.push_back(index);
        }
    }
    return columns;
}

/**
 * @brief   Collects all valid numeric readings of one column across every step.
 * @param[in] table   Step measurement table.
 * @param[in] column  Column index.
 * @return  Finite readings present in `column` across the steps.
 */
std::vector<double> CollectStepColumnSamples(const StepMeasureTable &table, const std::size_t column) {
    std::vector<double> samples;
    for (const std::vector<std::optional<double>> &row : table.StepMeasures) {
        const std::optional<double> value = column < row.size() ? row[column] : std::nullopt;
        if (value) {
            samples.push_back(*value);
        }
    }
    return samples;
}

/**
 * @brief   Picks the column that spreads most across the steps, preferring measured nodes on ties.
 * @param[in] table            Step measurement table with at least one column.
 * @param[in] preferred_nodes  Nodes probed by the user, in measurement order.
 * @return  Best default column index.
 */
std::size_t FindDefaultStepColumn(const StepMeasureTable &table, const std::span<const int> preferred_nodes) {
    const auto rank_of = [&preferred_nodes](const int node) {
        const auto found = std::ranges::find(preferred_nodes, node);
        return found == preferred_nodes.end() ? -1 : static_cast<int>(found - preferred_nodes.begin());
    };
    std::size_t best = 0;
    double best_spread = -1.0;
    int best_rank = -2;
    for (std::size_t column = 0; column < table.Columns.size(); ++column) {
        const std::vector<double> samples = CollectStepColumnSamples(table, column);
        const double spread = samples.empty() ? -1.0 : ComputeColumnSpread(samples, table.Columns[column].Kind);
        const int rank = table.Columns[column].Current.empty() ? rank_of(table.Columns[column].Node) : -1;
        if (spread > best_spread || (spread == best_spread && rank > best_rank)) {
            best = column;
            best_spread = spread;
            best_rank = rank;
        }
    }
    return best;
}

/**
 * @brief   Writes the step measurement table as CSV, with one row per step and one column per measured quantity.
 * @param[in] table          Step measurement table.
 * @param[in] column_labels  Formatted header text for each column in `table.Columns`.
 * @return  CSV text with a header row and one row per parameter step.
 */
std::string WriteStepMeasuresCsv(const StepMeasureTable &table, const std::vector<std::string> &column_labels) {
    const std::string param_header =
        table.ParameterUnit.empty() ? table.Parameter : std::format("{} ({})", table.Parameter, table.ParameterUnit);
    std::string text = QuoteCsvField(param_header);
    for (const std::string &label : column_labels) {
        text += "," + QuoteCsvField(label);
    }
    text += "\n";
    const std::size_t step_count = std::min(table.StepValues.size(), table.StepMeasures.size());
    for (std::size_t step = 0; step < step_count; ++step) {
        text += FormatCsvMeasureValue(table.StepValues[step]);
        const std::vector<std::optional<double>> &measures = table.StepMeasures[step];
        for (std::size_t column = 0; column < column_labels.size(); ++column) {
            text += "," + FormatCsvMeasureValue(column < measures.size() ? measures[column] : std::nullopt);
        }
        text += "\n";
    }
    return text;
}

} // namespace GUI
