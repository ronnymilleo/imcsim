/**
 * @file    ac_heatmap.cpp
 * @brief   The grid of one AC trace's gain or phase over a stepped run, as the heat map view reads it.
 */

#include "results/ac_heatmap.h"

#include <algorithm>
#include <format>
#include <limits>

namespace GUI {

namespace {

/// The frequency axis of every heat map, which the sweeps share.
constexpr const char *FREQUENCY_PARAMETER = "Frequency";
constexpr const char *FREQUENCY_UNIT = "Hz";

/**
 * @brief   The values of one trace along the frequencies of a sweep, empty when the sweep does not hold it.
 */
const std::vector<double> &
TraceValues(const Core::ACSweep &sweep, const HeatmapTrace &trace, const HeatmapQuantity quantity) {
    static const std::vector<double> empty_values;
    if (trace.Node >= 0) {
        const std::vector<std::vector<double>> &nodes =
            quantity == HeatmapQuantity::MAGNITUDE ? sweep.NodeMagnitudesDecibels : sweep.NodePhasesDegrees;
        const std::size_t node = static_cast<std::size_t>(trace.Node);
        return node < nodes.size() ? nodes[node] : empty_values;
    }
    const std::vector<Core::ComponentTrace> &currents =
        quantity == HeatmapQuantity::MAGNITUDE ? sweep.CurrentMagnitudesDecibels : sweep.CurrentPhasesDegrees;
    const auto found = std::ranges::find(currents, trace.Name, &Core::ComponentTrace::Name);
    return found != currents.end() ? found->Values : empty_values;
}

/**
 * @brief   The frequencies of the first sweep of a family, which every step of a run shares.
 */
const std::vector<double> &FamilyFrequencies(const StepFamily<Core::ACSweep> &family) {
    static const std::vector<double> empty_values;
    return family.Results.empty() ? empty_values : family.Results.front().Frequencies;
}

/**
 * @brief   One cell of the heat map: the trace's value at a frequency, or NaN when the sweep lacks it.
 */
double CellAt(const std::vector<double> &values, const std::size_t index) {
    return index < values.size() ? values[index] : std::numeric_limits<double>::quiet_NaN();
}

} // namespace

/**
 * @brief   Lists the traces a heat map can color: every node voltage the sweep holds and every component current.
 * @param[in] sweep  One sweep of the stepped run, whose nodes and currents every step shares.
 * @return  The traces in plot order, node voltages first; empty when the sweep holds none.
 */
std::vector<HeatmapTrace> ListHeatmapTraces(const Core::ACSweep &sweep) {
    std::vector<HeatmapTrace> traces;
    for (std::size_t node = 1; node < sweep.NodeMagnitudesDecibels.size(); ++node) {
        if (!sweep.NodeMagnitudesDecibels[node].empty()) {
            traces.push_back({.Name = std::format("V({})", node), .Node = static_cast<int>(node)});
        }
    }
    for (const Core::ComponentTrace &current : sweep.CurrentMagnitudesDecibels) {
        traces.push_back({.Name = current.Name, .Node = -1});
    }
    return traces;
}

/**
 * @brief   Lays one trace of a one-dimensional step out as a heat map: a row per step, a column per frequency.
 * @param[in] family    Every step of the run, which share their frequencies.
 * @param[in] trace     The trace to color.
 * @param[in] quantity  Gain in decibels or phase in degrees.
 * @return  The cells row-major, with the step values on the rows and the frequencies on the columns; empty when the
 *          family holds no result.
 */
HeatmapGrid
MakeStepHeatmap(const StepFamily<Core::ACSweep> &family, const HeatmapTrace &trace, const HeatmapQuantity quantity) {
    HeatmapGrid heatmap{.RowParameter = family.Parameter,
                        .RowUnit = family.Unit,
                        .RowValues = family.Values,
                        .ColParameter = FREQUENCY_PARAMETER,
                        .ColUnit = FREQUENCY_UNIT,
                        .ColValues = FamilyFrequencies(family),
                        .Cells = {}};
    const std::size_t rows = std::min(family.Values.size(), family.Results.size());
    const std::size_t cols = heatmap.ColValues.size();
    heatmap.Cells.reserve(rows * cols);
    for (std::size_t row = 0; row < rows; ++row) {
        const std::vector<double> &values = TraceValues(family.Results[row], trace, quantity);
        for (std::size_t col = 0; col < cols; ++col) {
            heatmap.Cells.push_back(CellAt(values, col));
        }
    }
    heatmap.RowValues.resize(rows);
    return heatmap;
}

/**
 * @brief   Lays one trace of a two-dimensional step grid out as a heat map of the plane asked for.
 * @param[in] grid      Every pair's sweep, the outer value changing slowest.
 * @param[in] trace     The trace to color.
 * @param[in] quantity  Gain in decibels or phase in degrees.
 * @param[in] plane     Which two dimensions to show; the third is held at the slice.
 * @param[in] slice     Index into the third dimension: the inner value for FREQUENCY_OUTER, the outer value for
 *                      FREQUENCY_INNER, the frequency point for OUTER_INNER. Clamped to what the grid holds.
 * @return  The cells row-major with the plane's values on the axes; empty when the grid holds no result.
 */
HeatmapGrid MakeGridHeatmap(const StepFamily2D<Core::ACSweep> &grid,
                            const HeatmapTrace &trace,
                            const HeatmapQuantity quantity,
                            const HeatmapPlane plane,
                            const std::size_t slice) {
    if (grid.Families.empty()) {
        return {};
    }
    const StepFamily<Core::ACSweep> &first = grid.Families.front();
    const std::vector<double> &frequencies = FamilyFrequencies(first);
    HeatmapGrid heatmap;
    switch (plane) {
    case HeatmapPlane::FREQUENCY_OUTER: {
        heatmap.RowParameter = grid.Parameter;
        heatmap.RowUnit = grid.Unit;
        heatmap.RowValues = grid.Values;
        heatmap.ColParameter = FREQUENCY_PARAMETER;
        heatmap.ColUnit = FREQUENCY_UNIT;
        heatmap.ColValues = frequencies;
        const std::size_t rows = std::min(grid.Values.size(), grid.Families.size());
        heatmap.Cells.reserve(rows * frequencies.size());
        static const std::vector<double> empty_values;
        for (std::size_t row = 0; row < rows; ++row) {
            const StepFamily<Core::ACSweep> &family = grid.Families[row];
            const std::size_t inner = std::min(slice, family.Results.empty() ? 0 : family.Results.size() - 1);
            const std::vector<double> &values =
                family.Results.empty() ? empty_values : TraceValues(family.Results[inner], trace, quantity);
            for (std::size_t col = 0; col < frequencies.size(); ++col) {
                heatmap.Cells.push_back(CellAt(values, col));
            }
        }
        heatmap.RowValues.resize(rows);
        return heatmap;
    }
    case HeatmapPlane::FREQUENCY_INNER: {
        const std::size_t outer = std::min(slice, grid.Families.size() - 1);
        const StepFamily<Core::ACSweep> &family = grid.Families[outer];
        heatmap.RowParameter = family.Parameter;
        heatmap.RowUnit = family.Unit;
        heatmap.RowValues = family.Values;
        heatmap.ColParameter = FREQUENCY_PARAMETER;
        heatmap.ColUnit = FREQUENCY_UNIT;
        heatmap.ColValues = frequencies;
        const std::size_t rows = std::min(family.Values.size(), family.Results.size());
        heatmap.Cells.reserve(rows * frequencies.size());
        for (std::size_t row = 0; row < rows; ++row) {
            const std::vector<double> &values = TraceValues(family.Results[row], trace, quantity);
            for (std::size_t col = 0; col < frequencies.size(); ++col) {
                heatmap.Cells.push_back(CellAt(values, col));
            }
        }
        heatmap.RowValues.resize(rows);
        return heatmap;
    }
    case HeatmapPlane::OUTER_INNER: {
        heatmap.RowParameter = grid.Parameter;
        heatmap.RowUnit = grid.Unit;
        heatmap.RowValues = grid.Values;
        heatmap.ColParameter = first.Parameter;
        heatmap.ColUnit = first.Unit;
        heatmap.ColValues = first.Values;
        const std::size_t rows = std::min(grid.Values.size(), grid.Families.size());
        const std::size_t cols = std::min(first.Values.size(), first.Results.size());
        heatmap.Cells.reserve(rows * cols);
        for (std::size_t row = 0; row < rows; ++row) {
            const StepFamily<Core::ACSweep> &family = grid.Families[row];
            for (std::size_t col = 0; col < cols; ++col) {
                const std::vector<double> &values = TraceValues(family.Results[col], trace, quantity);
                heatmap.Cells.push_back(CellAt(values, slice));
            }
        }
        heatmap.RowValues.resize(rows);
        heatmap.ColValues.resize(cols);
        return heatmap;
    }
    default:
        return {};
    }
}

} // namespace GUI
