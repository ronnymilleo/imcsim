/**
 * @file    ac_heatmap_view.cpp
 * @brief   The heat map view of a stepped AC sweep: one trace's gain or phase over the step and frequency axes.
 */

#include "windows/output_tabs/ac_heatmap_view.h"

#include "base/theme.h"
#include "base/value_field.h"
#include "implot.h"
#include "plots/plot_export_heatmap.h"
#include "results/parameter_step.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace GUI {

namespace {

/// The heat map colors gain or phase with this colormap, the same one the scale bar reads.
constexpr ImPlotColormap HEATMAP_COLORMAP = ImPlotColormap_Viridis;

/**
 * @struct  AxisValues
 * @brief   The values an axis tick index names, with the unit its labels carry.
 */
struct AxisValues {
    const std::vector<double> *Values;
    const char *Unit;
    /// The heat map draws its first row at the top, so the row axis reads its values from the last to the first.
    bool IsReversed;
};

/**
 * @brief   Labels an axis tick with the value of the cell it lands on: the axes count cells, not physical values.
 */
int FormatAxisIndex(const double value, char *buffer, const int size, void *user_data) {
    const AxisValues &axis = *static_cast<const AxisValues *>(user_data);
    if (axis.Values->empty()) {
        return std::snprintf(buffer, static_cast<std::size_t>(size), "%g", value);
    }
    const auto count = static_cast<long long>(axis.Values->size());
    long long slot = std::clamp(static_cast<long long>(std::llround(value)), 0LL, count - 1);
    if (axis.IsReversed) {
        slot = count - 1 - slot;
    }
    const double slot_value = (*axis.Values)[static_cast<std::size_t>(slot)];
    const std::string text = axis.Unit[0] == '\0' ? std::format("{:.4g}", slot_value)
                                                  : std::format("{}{}", Core::FormatValue(slot_value), axis.Unit);
    return std::snprintf(buffer, static_cast<std::size_t>(size), "%s", text.c_str());
}

/**
 * @brief   The smallest and largest cell, ignoring the NaN a sweep that lacks the trace leaves.
 */
void FindCellRange(const std::vector<double> &cells, double &minimum, double &maximum) {
    minimum = std::numeric_limits<double>::max();
    maximum = std::numeric_limits<double>::lowest();
    for (const double cell : cells) {
        if (std::isnan(cell)) {
            continue;
        }
        minimum = std::min(minimum, cell);
        maximum = std::max(maximum, cell);
    }
    if (minimum > maximum) {
        minimum = 0.0;
        maximum = 1.0;
    }
}

/**
 * @brief   The combo of the trace the heat map colors.
 */
void DrawTracePicker(const std::vector<HeatmapTrace> &traces, HeatmapViewState &state) {
    state.Trace = std::clamp(state.Trace, 0, static_cast<int>(traces.size()) - 1);
    DrawFieldLabel("Trace");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
    if (ImGui::BeginCombo("##heatmap_trace", traces[static_cast<std::size_t>(state.Trace)].Name.c_str())) {
        for (std::size_t index = 0; index < traces.size(); ++index) {
            if (ImGui::Selectable(traces[index].Name.c_str(), static_cast<int>(index) == state.Trace)) {
                state.Trace = static_cast<int>(index);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Gain (dB)", state.Quantity == HeatmapQuantity::MAGNITUDE)) {
        state.Quantity = HeatmapQuantity::MAGNITUDE;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Phase (deg)", state.Quantity == HeatmapQuantity::PHASE)) {
        state.Quantity = HeatmapQuantity::PHASE;
    }
}

/**
 * @brief   The label of a plane of the grid heat map, naming the two dimensions it shows.
 */
std::string PlaneLabel(const HeatmapPlane plane, const StepFamily2D<Core::ACSweep> &grid) {
    const std::string &inner = grid.Families.front().Parameter;
    switch (plane) {
    case HeatmapPlane::FREQUENCY_OUTER:
        return std::format("Frequency x {}", grid.Parameter);
    case HeatmapPlane::FREQUENCY_INNER:
        return std::format("Frequency x {}", inner);
    case HeatmapPlane::OUTER_INNER:
        return std::format("{} x {}", grid.Parameter, inner);
    default:
        return "";
    }
}

/**
 * @brief   The values of the dimension a plane holds fixed, which the slice picker names.
 */
std::vector<double> SliceValues(const HeatmapPlane plane, const StepFamily2D<Core::ACSweep> &grid) {
    switch (plane) {
    case HeatmapPlane::FREQUENCY_OUTER:
        return grid.Families[grid.Selected].Values;
    case HeatmapPlane::FREQUENCY_INNER:
        return grid.Values;
    case HeatmapPlane::OUTER_INNER:
        return grid.Families[grid.Selected].Results.empty() ? std::vector<double>{}
                                                            : grid.Families[grid.Selected].Results.front().Frequencies;
    default:
        return {};
    }
}

/**
 * @struct  SliceAxis
 * @brief   The dimension a plane holds fixed, as the slice picker names it.
 */
struct SliceAxis {
    std::string Parameter;
    std::string Unit;
};

/**
 * @brief   The axis of the third dimension of a plane: the inner values for FREQUENCY_OUTER, the outer values for
 *          FREQUENCY_INNER, the frequencies for OUTER_INNER.
 */
SliceAxis SliceAxisOf(const HeatmapPlane plane, const StepFamily2D<Core::ACSweep> &grid) {
    const std::size_t selected = std::min(grid.Selected, grid.Families.size() - 1);
    switch (plane) {
    case HeatmapPlane::FREQUENCY_OUTER:
        return {.Parameter = grid.Families[selected].Parameter, .Unit = grid.Families[selected].Unit};
    case HeatmapPlane::FREQUENCY_INNER:
        return {.Parameter = grid.Parameter, .Unit = grid.Unit};
    case HeatmapPlane::OUTER_INNER:
    default:
        return {.Parameter = "Frequency", .Unit = "Hz"};
    }
}

std::string
ResolveSliceLabel(const StepFamily2D<Core::ACSweep> &grid, const HeatmapPlane plane, const std::size_t slice) {
    const std::vector<double> values = SliceValues(plane, grid);
    if (values.empty()) {
        return "";
    }
    const std::size_t clamped = std::min(slice, values.size() - 1);
    const SliceAxis axis = SliceAxisOf(plane, grid);
    return FormatStepValue(axis.Parameter, values[clamped], axis.Unit);
}

/**
 * @struct  ResolvedHeatmapContext
 * @brief   Validated stepped AC sweep, optional 2-D grid, and available heatmap traces.
 */
struct ResolvedHeatmapContext {
    const StepFamily<Core::ACSweep> *Steps = nullptr;
    const StepFamily2D<Core::ACSweep> *Grid = nullptr;
    std::vector<HeatmapTrace> Traces;
};

/**
 * @struct  ResolvedHeatmapGrid
 * @brief   Resolved trace, sliced grid, and optional 3-D slice label ready for rendering or export.
 */
struct ResolvedHeatmapGrid {
    HeatmapTrace Trace;
    HeatmapGrid Grid;
    std::string SliceLabel;
};

std::optional<ResolvedHeatmapContext> ResolveHeatmapContext(const ResultStore &results) {
    const std::optional<StepFamily<Core::ACSweep>> &steps = results.GetACSweepSteps();
    if (!steps || steps->Results.empty()) {
        return std::nullopt;
    }
    std::vector<HeatmapTrace> traces = ListHeatmapTraces(steps->Results.front());
    if (traces.empty()) {
        return std::nullopt;
    }
    const std::optional<StepFamily2D<Core::ACSweep>> &grid = results.GetACSweepGrid();
    return ResolvedHeatmapContext{
        .Steps = &*steps,
        .Grid = grid && !grid->Families.empty() ? &*grid : nullptr,
        .Traces = std::move(traces),
    };
}

ResolvedHeatmapGrid BuildResolvedHeatmapGrid(const ResolvedHeatmapContext &context, const HeatmapViewState &state) {
    const std::size_t trace_index =
        static_cast<std::size_t>(std::clamp(state.Trace, 0, static_cast<int>(context.Traces.size()) - 1));
    const HeatmapTrace trace = context.Traces[trace_index];
    if (context.Grid != nullptr) {
        return {.Trace = trace,
                .Grid = MakeGridHeatmap(*context.Grid, trace, state.Quantity, state.Plane, state.Slice),
                .SliceLabel = ResolveSliceLabel(*context.Grid, state.Plane, state.Slice)};
    }
    return {.Trace = trace, .Grid = MakeStepHeatmap(*context.Steps, trace, state.Quantity), .SliceLabel = ""};
}

std::optional<ResolvedHeatmapGrid> ResolveHeatmapForExport(const ResultStore &results, const HeatmapViewState &state) {
    const std::optional<ResolvedHeatmapContext> context = ResolveHeatmapContext(results);
    if (!context) {
        return std::nullopt;
    }
    return BuildResolvedHeatmapGrid(*context, state);
}

/**
 * @brief   The combo of the plane and the slice of the dimension it holds fixed.
 */
void DrawPlanePicker(const StepFamily2D<Core::ACSweep> &grid, HeatmapViewState &state) {
    DrawFieldLabel("Plane");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    if (ImGui::BeginCombo("##heatmap_plane", PlaneLabel(state.Plane, grid).c_str())) {
        for (const HeatmapPlane candidate :
             {HeatmapPlane::FREQUENCY_OUTER, HeatmapPlane::FREQUENCY_INNER, HeatmapPlane::OUTER_INNER}) {
            if (ImGui::Selectable(PlaneLabel(candidate, grid).c_str(), candidate == state.Plane)) {
                state.Plane = candidate;
                state.Slice = 0;
            }
        }
        ImGui::EndCombo();
    }
    const std::vector<double> values = SliceValues(state.Plane, grid);
    if (values.empty()) {
        return;
    }
    state.Slice = std::min(state.Slice, values.size() - 1);
    const SliceAxis axis = SliceAxisOf(state.Plane, grid);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
    const std::string shown = FormatStepValue(axis.Parameter, values[state.Slice], axis.Unit);
    if (ImGui::BeginCombo("##heatmap_slice", shown.c_str())) {
        for (std::size_t index = 0; index < values.size(); ++index) {
            const std::string label = FormatStepValue(axis.Parameter, values[index], axis.Unit);
            if (ImGui::Selectable(label.c_str(), index == state.Slice)) {
                state.Slice = index;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("The value of the third dimension every cell of the heat map holds");
}

/**
 * @brief   Draws the cells of the heat map with their axes and the scale bar of the quantity.
 */
void DrawCells(const HeatmapGrid &heatmap, const HeatmapQuantity quantity) {
    const auto rows = static_cast<int>(heatmap.RowValues.size());
    const auto cols = static_cast<int>(heatmap.ColValues.size());
    double minimum = 0.0;
    double maximum = 0.0;
    FindCellRange(heatmap.Cells, minimum, maximum);
    const AxisValues row_axis{.Values = &heatmap.RowValues, .Unit = heatmap.RowUnit.c_str(), .IsReversed = true};
    const AxisValues col_axis{.Values = &heatmap.ColValues, .Unit = heatmap.ColUnit.c_str(), .IsReversed = false};

    ImPlot::PushColormap(HEATMAP_COLORMAP);
    if (ImPlot::BeginPlot("##ac_heatmap", ImVec2(-1, -1))) {
        ImPlot::SetupAxis(ImAxis_X1, heatmap.ColParameter.c_str());
        ImPlot::SetupAxis(ImAxis_Y1, heatmap.RowParameter.c_str());
        ImPlot::SetupAxisLimits(ImAxis_X1, 0, cols, ImGuiCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_Y1, 0, rows, ImGuiCond_Always);
        ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisIndex, const_cast<AxisValues *>(&col_axis));
        ImPlot::SetupAxisFormat(ImAxis_Y1, FormatAxisIndex, const_cast<AxisValues *>(&row_axis));
        ImPlot::PlotHeatmap("##heatmap_cells",
                            heatmap.Cells.data(),
                            rows,
                            cols,
                            minimum,
                            maximum,
                            nullptr,
                            ImPlotPoint(0, 0),
                            ImPlotPoint(cols, rows));
        ImPlot::EndPlot();
    }
    ImGui::SameLine();
    ImPlot::ColormapScale(quantity == HeatmapQuantity::MAGNITUDE ? "dB" : "deg",
                          minimum,
                          maximum,
                          ImVec2(0, -1),
                          "%.1f",
                          ImPlotColormapScaleFlags_None,
                          HEATMAP_COLORMAP);
    ImPlot::PopColormap();
}

} // namespace

/**
 * @brief   Draws the heat map of the last stepped AC sweep: one trace's gain or phase over the step and frequency
 *          axes, and for a two-dimensional grid the plane and slice the pickers name.
 * @param[in]     results  Results holding the stepped sweep, or none.
 * @param[in,out] state    What the view shows, which the pickers change and the next frame keeps.
 */
void DrawACSweepHeatmap(const ResultStore &results, HeatmapViewState &state) {
    const std::optional<ResolvedHeatmapContext> context = ResolveHeatmapContext(results);
    if (!context) {
        const std::optional<StepFamily<Core::ACSweep>> &steps = results.GetACSweepSteps();
        ImGui::TextDisabled("%s",
                            !steps || steps->Results.empty() ? "Run a stepped AC sweep to see the heat map"
                                                             : "The sweep holds no trace to color");
        return;
    }
    DrawTracePicker(context->Traces, state);
    if (context->Grid != nullptr) {
        DrawPlanePicker(*context->Grid, state);
    }
    const ResolvedHeatmapGrid resolved = BuildResolvedHeatmapGrid(*context, state);
    if (resolved.Grid.Cells.empty()) {
        ImGui::TextDisabled("The selected plane holds no cells");
        return;
    }
    DrawCells(resolved.Grid, state.Quantity);
}

/**
 * @brief   Tells whether the AC heat map view currently holds a non-empty grid to export.
 * @param[in] results  Results holding the stepped AC sweep, or none.
 * @param[in] state    Selected trace, quantity, plane, and slice.
 * @return  True when a stepped AC sweep has at least one trace and non-empty heat map cells.
 */
bool CanExportACSweepHeatmap(const ResultStore &results, const HeatmapViewState &state) {
    const std::optional<ResolvedHeatmapGrid> resolved = ResolveHeatmapForExport(results, state);
    return resolved.has_value() && !resolved->Grid.Cells.empty();
}

/**
 * @brief   Builds an ExportFigure of the currently selected AC heat map view (2-D step or 3-D slice).
 * @param[in] results  Results holding the stepped AC sweep, or none.
 * @param[in] state    Selected trace, quantity, plane, and slice.
 * @return  The heat map export figure, or an empty figure when no stepped heat map is available.
 */
ExportFigure BuildACSweepHeatmapFigure(const ResultStore &results, const HeatmapViewState &state) {
    const std::optional<ResolvedHeatmapGrid> resolved = ResolveHeatmapForExport(results, state);
    if (!resolved || resolved->Grid.Cells.empty()) {
        return {};
    }
    return BuildHeatmapExportFigure(resolved->Grid, resolved->Trace.Name, state.Quantity, resolved->SliceLabel);
}

} // namespace GUI
