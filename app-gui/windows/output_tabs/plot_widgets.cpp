/**
 * @file    plot_widgets.cpp
 * @brief   What the tabs of the Output window share to draw their plots: axes, traces, math channels and the markers of
 * poles and zeros.
 */

#include "windows/output_tabs/plot_widgets.h"

#include "base/node_colors.h"
#include "base/theme.h"
#include "implot_internal.h"
#include "plots/plot_helpers.h"
#include "results/logic_trace.h"
#include "results/pole_zero_view.h"
#include "schematic/probing.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>

namespace GUI {

namespace {

// Current dashes, in font sizes
constexpr float DASH_LENGTH = 0.5f;
constexpr float DASH_GAP = 0.3f;
constexpr float DASH_WEIGHT = 1.5f;
// Reference trace dashes, slightly finer and lighter than current dashes
constexpr float REF_DASH_LENGTH = 0.35f;
constexpr float REF_DASH_GAP = 0.25f;
constexpr float REF_DASH_WEIGHT = 1.25f;
constexpr const char *PIN_REF_LABEL = "Pin ref";
constexpr const char *CLEAR_REF_LABEL = "Clear ref";
/// The lines that mark the poles and zeros on a Bode plot are dashed and thin, so they stay visible without hiding the
/// traces.
constexpr float ROOT_MARKER_ALPHA = 0.85f;
constexpr float ROOT_MARKER_DASH = 6.0f;
constexpr float ROOT_MARKER_GAP = 4.0f;
constexpr float ROOT_MARKER_WEIGHT = 1.5f;
/// Labels of the lines take turns in this many rows at the top of the plot.
constexpr int ROOT_LABEL_ROWS = 3;

std::optional<DecimatedTrace> ComputeDecimatedTrace(const std::span<const double> xs,
                                                    const std::span<const double> ys) {
    const std::size_t count = std::min(xs.size(), ys.size());
    const int pixel_width = static_cast<int>(std::ceil(ImPlot::GetPlotSize().x));
    if (count == 0 || pixel_width <= 0 || count <= static_cast<std::size_t>(pixel_width) * 2) {
        return std::nullopt;
    }
    const ImPlotPlot *plot = ImPlot::GetCurrentPlot();
    if (plot == nullptr || plot->XAxis(0).Scale != ImPlotScale_Linear) {
        return std::nullopt;
    }
    const std::span<const double> x_slice = xs.first(count);
    const std::span<const double> y_slice = ys.first(count);
    if (!std::ranges::is_sorted(x_slice)) {
        return std::nullopt;
    }
    const ImPlotRange x_limits = ImPlot::GetPlotLimits().X;
    const bool is_fitting = plot->FitThisFrame;
    const double x_min = is_fitting ? x_slice.front() : x_limits.Min;
    const double x_max = is_fitting ? x_slice.back() : x_limits.Max;
    if (!std::isfinite(x_min) || !std::isfinite(x_max)) {
        return std::nullopt;
    }
    return DecimateMinMax(x_slice, y_slice, x_min, x_max, pixel_width);
}

void PlotLineWithDecimation(const char *label,
                            const std::span<const double> xs,
                            const std::span<const double> ys,
                            const ImPlotSpec &spec) {
    if (const std::optional<DecimatedTrace> decimated = ComputeDecimatedTrace(xs, ys)) {
        if (!decimated->Xs.empty()) {
            ImPlot::PlotLine(label,
                             decimated->Xs.data(),
                             decimated->Ys.data(),
                             static_cast<int>(decimated->Xs.size()),
                             spec);
        }
        return;
    }
    const std::size_t count = std::min(xs.size(), ys.size());
    if (count > 0) {
        ImPlot::PlotLine(label, xs.data(), ys.data(), static_cast<int>(count), spec);
    }
}

std::vector<ImVec2>
CollectPlotPixels(const std::span<const double> xs, const std::span<const double> ys, const bool skip_nan) {
    // Samples closer than a pixel to the last one add nothing, and long transients have many of them
    std::vector<ImVec2> points;
    for (std::size_t index = 0; index < xs.size(); ++index) {
        const ImVec2 point = ImPlot::PlotToPixels(xs[index], ys[index]);
        if (skip_nan && (!std::isfinite(point.x) || !std::isfinite(point.y))) {
            continue;
        }
        if (points.empty() || std::abs(point.x - points.back().x) >= 1.0f || std::abs(point.y - points.back().y) >= 1.0f
            || index + 1 == xs.size()) {
            points.push_back(point);
        }
    }
    return points;
}

void PlotDashedPolyline(const std::string &legend_label,
                        const std::string &fit_id,
                        const std::vector<double> &xs,
                        const std::vector<double> &ys,
                        const std::size_t count,
                        const ImU32 color,
                        const float dash_length_em,
                        const float gap_length_em,
                        const float weight,
                        const bool skip_nan,
                        const bool is_monotonic_x) {
    if (count == 0) {
        return;
    }
    ImPlotSpec legend_spec;
    legend_spec.LineColor = ImGui::ColorConvertU32ToFloat4(color);
    ImPlot::PlotDummy(legend_label.c_str(), legend_spec);

    const std::optional<DecimatedTrace> decimated =
        is_monotonic_x
            ? ComputeDecimatedTrace(std::span<const double>(xs).first(count), std::span<const double>(ys).first(count))
            : std::nullopt;
    const std::span<const double> draw_xs =
        decimated ? std::span<const double>(decimated->Xs) : std::span<const double>(xs).first(count);
    const std::span<const double> draw_ys =
        decimated ? std::span<const double>(decimated->Ys) : std::span<const double>(ys).first(count);
    if (draw_xs.empty()) {
        return;
    }

    ImPlotSpec fit_spec;
    fit_spec.LineColor = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    fit_spec.Flags = skip_nan ? ImPlotLineFlags_SkipNaN : ImPlotLineFlags_None;
    ImPlot::PlotLine(fit_id.c_str(), draw_xs.data(), draw_ys.data(), static_cast<int>(draw_xs.size()), fit_spec);

    const std::vector<ImVec2> points = CollectPlotPixels(draw_xs, draw_ys, skip_nan);
    const float font_size = ImGui::GetFontSize();
    const ImVec2 plot_min = ImPlot::GetPlotPos();
    const ImVec2 plot_max = plot_min + ImPlot::GetPlotSize();
    ImDrawList *draw_list = ImPlot::GetPlotDrawList();
    ImPlot::PushPlotClipRect();
    for (const LineSegment &dash :
         SplitIntoDashes(points, dash_length_em * font_size, gap_length_em * font_size, plot_min, plot_max)) {
        draw_list->AddLine(dash.Start, dash.End, color, weight);
    }
    ImPlot::PopPlotClipRect();
}

} // namespace

/**
 * @brief   Formats axis ticks with the same suffixes as the values the user types, such as "10m" or "1k", followed by
 *          the unit.
 * @param[in]  value   The value of the tick.
 * @param[out] buffer  Where the text goes.
 * @param[in]  size    Room in the buffer.
 * @param[in]  unit    The unit, as a C string.
 * @return  The length of the text, as snprintf() returns it.
 * @note    ImPlot hands the unit back as untyped user data, which is why callers cast away the const of the literal.
 */
int FormatAxisValue(const double value, char *buffer, const int size, void *unit) {
    const std::string text = std::format("{}{}", Core::FormatValue(value), static_cast<const char *>(unit));
    return std::snprintf(buffer, static_cast<std::size_t>(size), "%s", text.c_str());
}

/**
 * @brief   Begins a plot of traces, without a legend when a list beside it shows the color and style of each trace, so
 *          nothing covers the curves.
 * @param[in] id          ImPlot ID of the plot.
 * @param[in] size        Size of the plot, in pixels.
 * @param[in] has_legend  True for a plot whose traces no list shows, such as the noise of each part; its legend only
 *                        names them, since clicking an entry would hide a curve from the plot alone while the
 *                        statistics and the export still showed it.
 * @return  True when the plot is drawn; then call ImPlot::EndPlot().
 * @note    The trace list is the one place that picks what is shown.
 */
bool BeginTracePlot(const char *id, const ImVec2 size, const bool has_legend) {
    if (!ImPlot::BeginPlot(id, size, has_legend ? ImPlotFlags_None : ImPlotFlags_NoLegend)) {
        return false;
    }
    if (has_legend) {
        ImPlot::SetupLegend(ImPlotLocation_NorthWest, ImPlotLegendFlags_NoButtons);
    }
    return true;
}

/**
 * @brief   Splits the room left in the window between the plots.
 * @param[in] plot_count  How many plots share it.
 * @return  The height of each, never under MIN_PLOT_HEIGHT font sizes.
 */
float PlotHeight(const int plot_count) {
    return std::max(ImGui::GetFontSize() * MIN_PLOT_HEIGHT,
                    ImGui::GetContentRegionAvail().y / static_cast<float>(plot_count)
                        - ImGui::GetStyle().ItemSpacing.y);
}

/**
 * @brief   While other traces are shown and no voltage is, the voltage axis keeps its grid but drops its label and
 *          ticks, so an empty scale is not read as data.
 * @param[in] has_voltages      Whether the plot shows a voltage.
 * @param[in] has_other_traces  Whether it shows currents or math channels.
 * @return  The flags of the voltage axis.
 */
ImPlotAxisFlags VoltageAxisFlags(const bool has_voltages, const bool has_other_traces) {
    if (has_voltages || !has_other_traces) {
        return ImPlotAxisFlags_None;
    }
    return ImPlotAxisFlags_NoLabel | ImPlotAxisFlags_NoTickMarks | ImPlotAxisFlags_NoTickLabels;
}

/**
 * @brief   Fits every axis for a new result; otherwise only the axes whose traces changed, so the zoom of the others
 *          stays.
 * @param[in] fits  Which axes fit this frame.
 * @param[in] math  The math channels of the plot, whose axes fit when they changed.
 * @note    Call it before each BeginPlot().
 */
void SetNextFits(const TraceFits &fits, const std::vector<MathTrace> &math) {
    if (fits.IsNewResult) {
        ImPlot::SetNextAxesToFit();
    } else {
        if (fits.HaveVoltagesChanged) {
            ImPlot::SetNextAxisToFit(ImAxis_Y1);
        }
        if (fits.HaveCurrentsChanged) {
            ImPlot::SetNextAxisToFit(ImAxis_Y2);
        }
    }
    if (fits.HasMathChanged) {
        FitMathAxes(math);
    }
}

/**
 * @brief   Sets up the X axis of a plot against frequency: logarithmic, in hertz.
 * @param[in,out] shared_view  The frequency range the plots of a tab share, so zooming one zooms the others; or null
 *                             for a plot that keeps its own.
 * @note    Call it between BeginPlot() and the first item.
 */
void SetupLogFrequencyAxis(PlotSpan *shared_view) {
    ImPlot::SetupAxisScale(ImAxis_X1, ImPlotScale_Log10);
    if (shared_view != nullptr) {
        ImPlot::SetupAxisLinks(ImAxis_X1, &shared_view->From, &shared_view->To);
    }
    ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisValue, const_cast<char *>("Hz"));
}

/**
 * @brief   Decimates a monotonic X trace for the active ImPlot plot when it exceeds the pixel budget.
 * @param[in] xs  X values of the samples.
 * @param[in] ys  Y values of the samples.
 * @return  The decimated trace when decimation applies, or no value when the caller should submit the raw arrays.
 * @note    Call inside an active ImPlot plot. Uses the full X extent while the plot is fitting axes so auto-fit
 *          always sees the whole curve; skips decimation on non-linear or unsorted X axes.
 */
std::optional<DecimatedTrace> DecimateForCurrentPlot(const std::span<const double> xs,
                                                     const std::span<const double> ys) {
    return ComputeDecimatedTrace(xs, ys);
}

/**
 * @brief   Plots the measured node voltages; ground is always 0 V, so plots start at node 1.
 * @param[in]     xs           X values of the samples.
 * @param[in]     node_values  Values of every node, by node number.
 * @param[in]     schematic    Which nodes are measured, and the names of nets.
 * @param[in]     unit         Unit of the values, for the cursor readout.
 * @param[in]     suffix       Tells the curves of a DC sweep family apart in the cursor readout.
 * @param[in,out] plotted      The traces drawn, for the cursor readout.
 * @param[in]     excluded     Nodes drawn elsewhere, such as logic lanes.
 * @note    Each node keeps its color whichever nodes are measured.
 */
void PlotNodes(const std::vector<double> &xs,
               const std::vector<std::vector<double>> &node_values,
               Schematic &schematic,
               const char *unit,
               const std::string &suffix,
               std::vector<PlottedTrace> &plotted,
               const std::vector<int> &excluded) {
    for (std::size_t node = 1; node < node_values.size(); ++node) {
        if (!schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))
            || std::ranges::contains(excluded, static_cast<int>(node))) {
            continue;
        }
        const ImU32 color = GetNodeColor(static_cast<int>(node));
        ImPlotSpec spec;
        spec.LineColor = ImGui::ColorConvertU32ToFloat4(color);
        const std::string label = GetVoltageLabel(schematic.GetConnectivity(), static_cast<int>(node));
        PlotLineWithDecimation(label.c_str(), xs, node_values[node], spec);
        plotted.push_back({label + suffix, &node_values[node], unit, color});
    }
}

/**
 * @brief   Plots a dashed line: ImPlot draws no dashes, so the line is drawn by hand, a dummy item gives the legend
 *          entry, and an invisible line keeps the automatic fit of the axes.
 * @param[in] label  Legend entry.
 * @param[in] xs     X values of the samples.
 * @param[in] ys     Y values of the samples.
 * @param[in] color  Color of the line.
 */
void PlotDashedLine(const std::string &label,
                    const std::vector<double> &xs,
                    const std::vector<double> &ys,
                    const ImU32 color) {
    PlotDashedPolyline(label,
                       std::format("##{}", label),
                       xs,
                       ys,
                       std::min(xs.size(), ys.size()),
                       color,
                       DASH_LENGTH,
                       DASH_GAP,
                       DASH_WEIGHT,
                       false,
                       false);
}

/**
 * @brief   Plots the measured currents dashed on the secondary Y axis, which the caller sets up before plotting
 *          anything.
 * @param[in]     xs         X values of the samples.
 * @param[in]     currents   Every current of the result.
 * @param[in]     schematic  Which currents are measured.
 * @param[in]     unit       Unit of the values, for the cursor readout.
 * @param[in]     suffix     Tells the curves of a DC sweep family apart in the cursor readout.
 * @param[in,out] plotted    The traces drawn, for the cursor readout.
 * @note    Each keeps the color of its position in the circuit, as in the editor.
 */
void PlotCurrents(const std::vector<double> &xs,
                  const std::vector<Core::ComponentTrace> &currents,
                  const Schematic &schematic,
                  const char *unit,
                  const std::string &suffix,
                  std::vector<PlottedTrace> &plotted) {
    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y2);
    for (std::size_t index = 0; index < currents.size(); ++index) {
        if (!schematic.GetMeasurements().IsCurrentMeasured(currents[index].Name)) {
            continue;
        }
        const std::string label = std::format("I({})", currents[index].Name);
        PlotDashedPolyline(label,
                           std::format("##{}", label),
                           xs,
                           currents[index].Values,
                           std::min(xs.size(), currents[index].Values.size()),
                           GetCurrentColor(index),
                           DASH_LENGTH,
                           DASH_GAP,
                           DASH_WEIGHT,
                           false,
                           true);
        plotted.push_back({label + suffix, &currents[index].Values, unit, GetCurrentColor(index)});
    }
    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
}

/**
 * @brief   Tells whether a node of a result other than ground is measured.
 * @param[in] node_count  Nodes of the result.
 * @param[in] schematic   Which nodes are measured.
 * @return  True when a plot of the result shows a voltage.
 */
bool HasMeasuredVoltage(const std::size_t node_count, const Schematic &schematic) {
    for (std::size_t node = 1; node < node_count; ++node) {
        if (schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))) {
            return true;
        }
    }
    return false;
}

/**
 * @brief   Lists the measured nodes of a result, ground excluded.
 * @param[in] node_count  Nodes of the result.
 * @param[in] schematic   Which nodes are measured.
 * @param[in] excluded    Nodes left out, such as logic lanes.
 * @return  The node numbers; empty when the plot shows no voltage.
 */
std::vector<int>
ListMeasuredNodes(const std::size_t node_count, const Schematic &schematic, const std::vector<int> &excluded) {
    std::vector<int> nodes;
    for (std::size_t node = 1; node < node_count; ++node) {
        if (schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))
            && !std::ranges::contains(excluded, static_cast<int>(node))) {
            nodes.push_back(static_cast<int>(node));
        }
    }
    return nodes;
}

/**
 * @brief   Lists the measured currents of a result, in result order.
 * @param[in] currents   Every current of the result.
 * @param[in] schematic  Which currents are measured.
 * @return  Their names; empty when the plot shows no current axis.
 */
std::vector<std::string> ListMeasuredCurrents(const std::vector<Core::ComponentTrace> &currents,
                                              const Schematic &schematic) {
    std::vector<std::string> names;
    for (const Core::ComponentTrace &current : currents) {
        if (schematic.GetMeasurements().IsCurrentMeasured(current.Name)) {
            names.push_back(current.Name);
        }
    }
    return names;
}

/**
 * @brief   Every measured trace of a result, voltages first, with the labels and colors of the plots.
 * @param[in] node_values   Values of every node, by node number.
 * @param[in] currents      Every current of the result.
 * @param[in] schematic     Which traces are measured, and the names of nets.
 * @param[in] voltage_unit  Unit of the voltages.
 * @param[in] current_unit  Unit of the currents.
 * @return  The traces, pointing into the result, which must outlive them.
 */
std::vector<PlottedTrace> ListTraces(const std::vector<std::vector<double>> &node_values,
                                     const std::vector<Core::ComponentTrace> &currents,
                                     Schematic &schematic,
                                     const char *voltage_unit,
                                     const char *current_unit) {
    std::vector<PlottedTrace> traces;
    for (std::size_t node = 1; node < node_values.size(); ++node) {
        if (schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))) {
            traces.push_back({GetVoltageLabel(schematic.GetConnectivity(), static_cast<int>(node)),
                              &node_values[node],
                              voltage_unit,
                              GetNodeColor(static_cast<int>(node))});
        }
    }
    for (std::size_t index = 0; index < currents.size(); ++index) {
        if (schematic.GetMeasurements().IsCurrentMeasured(currents[index].Name)) {
            traces.push_back({std::format("I({})", currents[index].Name),
                              &currents[index].Values,
                              current_unit,
                              GetCurrentColor(index)});
        }
    }
    return traces;
}

/**
 * @brief   Sets up the axes the math channels need besides the voltage axis.
 * @param[in] math                The math channels of the plot.
 * @param[in] current_axis_ready  Whether the current axis is already set up for probed currents.
 * @param[in] third_unit          Unit of the third axis, which must outlive the plot because ImPlot formats the ticks
 *                                when it ends.
 */
void SetupMathAxes(const std::vector<MathTrace> &math, const bool current_axis_ready, const std::string &third_unit) {
    if (!current_axis_ready && UsesAxis(math, ImAxis_Y2)) {
        ImPlot::SetupAxis(ImAxis_Y2, "Current", ImPlotAxisFlags_AuxDefault);
        ImPlot::SetupAxisFormat(ImAxis_Y2, FormatAxisValue, const_cast<char *>("A"));
    }
    if (UsesAxis(math, ImAxis_Y3)) {
        ImPlot::SetupAxis(ImAxis_Y3, third_unit.empty() ? "Math" : third_unit.c_str(), ImPlotAxisFlags_AuxDefault);
        ImPlot::SetupAxisFormat(ImAxis_Y3, FormatAxisValue, const_cast<char *>(third_unit.c_str()));
    }
}

/**
 * @brief   Fits the axes of the math traces when the channels change, like the probed traces.
 * @param[in] math  The math channels of the plot.
 */
void FitMathAxes(const std::vector<MathTrace> &math) {
    for (const ImAxis axis : {ImAxis_Y1, ImAxis_Y2, ImAxis_Y3}) {
        if (UsesAxis(math, axis)) {
            ImPlot::SetNextAxisToFit(axis);
        }
    }
}

/**
 * @brief   A math channel as the cursor readout and the statistics list it.
 * @param[in] trace  The channel, which must outlive the trace.
 * @param[in] unit   Unit the values read in, such as " dB" for the magnitudes of an AC sweep, or null for the unit of
 *                   the channel.
 * @return  The trace, pointing into the channel.
 */
PlottedTrace ToPlottedTrace(const MathTrace &trace, const char *unit) {
    return {trace.Label, &trace.Values, unit != nullptr ? unit : trace.Unit.c_str(), trace.Color};
}

/**
 * @brief   Plots the math channels on their axes; division by zero leaves NaN samples, which are skipped instead of
 *          breaking the line.
 * @param[in]     xs            X values of the samples.
 * @param[in]     math          The math channels.
 * @param[in]     suffix        Tells the curves of a DC sweep family apart in the cursor readout.
 * @param[in,out] plotted       The traces drawn, for the cursor readout.
 * @param[in]     readout_unit  Unit the cursor readout gives the values, such as " dB" for the magnitudes of an AC
 *                              sweep, or null for the unit of each channel.
 */
void PlotMath(const std::vector<double> &xs,
              const std::vector<MathTrace> &math,
              const std::string &suffix,
              std::vector<PlottedTrace> &plotted,
              const char *readout_unit) {
    for (const MathTrace &trace : math) {
        ImPlot::SetAxes(ImAxis_X1, trace.Axis);
        ImPlotSpec spec;
        spec.LineColor = ImGui::ColorConvertU32ToFloat4(trace.Color);
        spec.LineWeight = MATH_LINE_WEIGHT;
        spec.Flags = ImPlotLineFlags_SkipNaN;
        PlotLineWithDecimation(trace.Label.c_str(), xs, trace.Values, spec);
        plotted.push_back(ToPlottedTrace(trace, readout_unit));
        plotted.back().Label += suffix;
    }
    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
}

/**
 * @brief   Shows why math channels could not be worked out, in the warning color.
 * @param[in] errors  One line per channel that failed.
 */
void DrawMathErrors(const std::vector<std::string> &errors) {
    for (const std::string &error : errors) {
        ImGui::TextColored(GetWarningTextColor(), "%s", error.c_str());
    }
}

/**
 * @brief   Returns the width taken by the compact Pin ref / Clear ref buttons.
 * @return  Total width in pixels, including the gap between the two buttons.
 */
float GetReferenceControlsWidth() {
    const ImGuiStyle &style = ImGui::GetStyle();
    return ImGui::CalcTextSize(PIN_REF_LABEL).x + ImGui::CalcTextSize(CLEAR_REF_LABEL).x + style.FramePadding.x * 4.0f
         + style.ItemSpacing.x;
}

/**
 * @brief   Draws the compact Pin ref and Clear ref buttons inline at the cursor.
 * @param[in] can_pin        True when the active plot has a result with measured or math traces to pin.
 * @param[in] has_reference  True when a pinned reference snapshot exists for this tab.
 * @return  Which action the user clicked this frame, or ReferenceAction::NONE.
 */
ReferenceAction DrawReferenceControls(const bool can_pin, const bool has_reference) {
    ReferenceAction action = ReferenceAction::NONE;
    ImGui::BeginDisabled(!can_pin);
    if (ImGui::SmallButton(PIN_REF_LABEL)) {
        action = ReferenceAction::PIN;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Pin the current measured traces as a translucent dashed reference for comparison");
    ImGui::SameLine();
    ImGui::BeginDisabled(!has_reference);
    if (ImGui::SmallButton(CLEAR_REF_LABEL)) {
        action = ReferenceAction::CLEAR;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Clear the pinned reference traces from this plot");
    return action;
}

/**
 * @brief   Sets up secondary and third Y axes required solely by pinned reference series.
 * @param[in] series              Pinned reference series for the plot.
 * @param[in] current_axis_ready  True when ImAxis_Y2 was already configured for live traces or math.
 * @param[in] third_axis_ready    True when ImAxis_Y3 was already configured for live math.
 * @param[in] third_unit          Unit of the pinned third axis, which must outlive the plot.
 */
void SetupReferenceAxes(const std::vector<ReferenceSeries> &series,
                        const bool current_axis_ready,
                        const bool third_axis_ready,
                        const std::string &third_unit) {
    if (!current_axis_ready && HasReferenceOnAxis(series, ImAxis_Y2)) {
        ImPlot::SetupAxis(ImAxis_Y2, "Current", ImPlotAxisFlags_AuxDefault);
        ImPlot::SetupAxisFormat(ImAxis_Y2, FormatAxisValue, const_cast<char *>("A"));
    }
    if (!third_axis_ready && HasReferenceOnAxis(series, ImAxis_Y3)) {
        ImPlot::SetupAxis(ImAxis_Y3, third_unit.empty() ? "Math" : third_unit.c_str(), ImPlotAxisFlags_AuxDefault);
        ImPlot::SetupAxisFormat(ImAxis_Y3, FormatAxisValue, const_cast<char *>(third_unit.c_str()));
    }
}

/**
 * @brief   Plots pinned reference series on their matching axes with translucent dashed styling and " (ref)" legend
 *          labels.
 * @param[in] xs      X values of the pinned snapshot.
 * @param[in] series  Pinned Y series with axis, color and unit metadata.
 * @note    Call before plotting live traces so current runs remain drawn clearly on top.
 */
void PlotReferenceSeries(const std::vector<double> &xs, const std::vector<ReferenceSeries> &series) {
    for (std::size_t index = 0; index < series.size(); ++index) {
        const ReferenceSeries &entry = series[index];
        const std::size_t count = std::min(xs.size(), entry.Values.size());
        if (count == 0) {
            continue;
        }
        ImPlot::SetAxes(ImAxis_X1, entry.Axis);
        PlotDashedPolyline(FormatReferenceLabel(entry.Label),
                           std::format("##ref_{}", index),
                           xs,
                           entry.Values,
                           count,
                           ScaleAlpha(entry.Color, REFERENCE_LINE_ALPHA),
                           REF_DASH_LENGTH,
                           REF_DASH_GAP,
                           REF_DASH_WEIGHT,
                           true,
                           true);
    }
    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
}

/**
 * @brief   The color of a pole or a zero, which the s-plane and the Bode plot markers share.
 * @param[in] is_pole              True for a pole, false for a zero.
 * @param[in] is_right_half_plane  True for a root with a positive real part, which takes the warning color.
 * @return  The plot colors one and two for the left half-plane, so a pole and a zero differ.
 */
ImVec4 GetPoleZeroColor(const bool is_pole, const bool is_right_half_plane) {
    if (is_right_half_plane) {
        return GetWarningTextColor();
    }
    return ImPlot::GetColormapColor(is_pole ? 0 : 1);
}

/**
 * @brief   Draws a dashed vertical line at the natural frequency of every pole and zero, over a plot with a frequency
 * in Hz as its X axis, colored as in the s-plane.
 * @param[in] result      The pole-zero result.
 * @param[in] has_labels  Whether each line also has its kind and frequency, such as "p 1.07k", at the top of the plot.
 * @note    Call it inside a plot. Roots at 0 Hz have no place on a logarithmic axis and are left out. The labels are
 *          staggered in height, so lines close together do not hide each other's.
 */
void DrawRootMarkers(const Core::PoleZero &result, const bool has_labels) {
    ImDrawList *draw_list = ImPlot::GetPlotDrawList();
    const ImVec2 corner = ImPlot::GetPlotPos();
    const ImVec2 size = ImPlot::GetPlotSize();
    const float line_height = ImGui::GetTextLineHeight();
    ImPlot::PushPlotClipRect();
    int drawn = 0;
    for (const bool is_pole : {true, false}) {
        for (const bool is_right_half_plane : {false, true}) {
            ImVec4 color = GetPoleZeroColor(is_pole, is_right_half_plane);
            color.w = ROOT_MARKER_ALPHA;
            const ImU32 line_color = ImGui::ColorConvertFloat4ToU32(color);
            for (const double frequency : ListRootFrequencies(result, is_pole, is_right_half_plane)) {
                const float x = ImPlot::PlotToPixels(frequency, 0.0).x;
                if (x < corner.x || x > corner.x + size.x) {
                    continue;
                }
                const int dash_count = static_cast<int>(size.y / (ROOT_MARKER_DASH + ROOT_MARKER_GAP)) + 1;
                for (int dash = 0; dash < dash_count; ++dash) {
                    const float y = corner.y + static_cast<float>(dash) * (ROOT_MARKER_DASH + ROOT_MARKER_GAP);
                    draw_list->AddLine({x, y},
                                       {x, std::min(y + ROOT_MARKER_DASH, corner.y + size.y)},
                                       line_color,
                                       ROOT_MARKER_WEIGHT);
                }
                if (has_labels) {
                    const float label_y = corner.y + 2.0f + static_cast<float>(drawn % ROOT_LABEL_ROWS) * line_height;
                    const std::string label = std::format("{} {}", is_pole ? "p" : "z", Core::FormatValue(frequency));
                    draw_list->AddText({x + 3.0f, label_y}, line_color, label.c_str());
                }
                ++drawn;
            }
        }
    }
    ImPlot::PopPlotClipRect();
}

/**
 * @brief   Toggles every trace of a section at once; the ID keeps the buttons of each section apart.
 * @param[in] id  ImGui ID of the section.
 * @return  The new state for all of them, or no value when neither button was pressed.
 */
std::optional<bool> DrawAllNoneButtons(const char *id) {
    ImGui::PushID(id);
    std::optional<bool> measure_all;
    if (ImGui::SmallButton("All")) {
        measure_all = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("None")) {
        measure_all = false;
    }
    ImGui::PopID();
    return measure_all;
}

} // namespace GUI
