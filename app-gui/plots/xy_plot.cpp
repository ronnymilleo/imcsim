/**
 * @file    xy_plot.cpp
 * @brief   XY and Lissajous plot data preparation, X-axis trace selection, min/max readout and export figures.
 */

#include "plots/xy_plot.h"

#include "results/measure_format.h"
#include "results/parameter_step.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

namespace GUI {

namespace {

constexpr ExportColor DEFAULT_X_COLOR{.Red = 160, .Green = 160, .Blue = 160};

ExportColor FindXColor(const XAxisSelection &selection,
                       std::span<const XYMeasuredNode> nodes,
                       std::span<const XYMeasuredCurrent> currents,
                       std::span<const XYMathTrace> math) {
    if (const auto *node = std::get_if<NodeVoltageXAxis>(&selection)) {
        const auto found = std::ranges::find(nodes, node->Node, &XYMeasuredNode::Node);
        return found != nodes.end() ? found->Color : DEFAULT_X_COLOR;
    }
    if (const auto *current = std::get_if<ComponentCurrentXAxis>(&selection)) {
        const auto found = std::ranges::find(currents, current->Name, &XYMeasuredCurrent::Name);
        return found != currents.end() ? found->Color : DEFAULT_X_COLOR;
    }
    if (const auto *channel = std::get_if<MathChannelXAxis>(&selection)) {
        const auto found = std::ranges::find(math, channel->Label, &XYMathTrace::Label);
        return found != math.end() ? found->Color : DEFAULT_X_COLOR;
    }
    return DEFAULT_X_COLOR;
}

std::span<const double> ResolveXSamples(const XAxisSelection &selection,
                                        std::span<const double> default_xs,
                                        const std::vector<std::vector<double>> &node_voltages,
                                        const std::vector<Core::ComponentTrace> &currents,
                                        std::span<const XYMathTrace> math) {
    if (std::holds_alternative<DefaultXAxis>(selection)) {
        return default_xs;
    }
    if (const auto *node = std::get_if<NodeVoltageXAxis>(&selection)) {
        if (node->Node > 0 && static_cast<std::size_t>(node->Node) < node_voltages.size()) {
            return node_voltages[static_cast<std::size_t>(node->Node)];
        }
        return {};
    }
    if (const auto *current = std::get_if<ComponentCurrentXAxis>(&selection)) {
        const auto found = std::ranges::find(currents, current->Name, &Core::ComponentTrace::Name);
        return found != currents.end() ? std::span<const double>(found->Values) : std::span<const double>{};
    }
    if (const auto *channel = std::get_if<MathChannelXAxis>(&selection)) {
        const auto found = std::ranges::find(math, channel->Label, &XYMathTrace::Label);
        return found != math.end() ? found->Values : std::span<const double>{};
    }
    return {};
}

XYTraceRange
ComputeTraceRange(std::string label, std::string unit, const ExportColor color, std::span<const double> values) {
    double low = std::numeric_limits<double>::infinity();
    double high = -std::numeric_limits<double>::infinity();
    for (const double value : values) {
        if (std::isfinite(value)) {
            low = std::min(low, value);
            high = std::max(high, value);
        }
    }
    if (low <= high) {
        return {.Label = std::move(label), .Unit = std::move(unit), .Color = color, .Min = low, .Max = high};
    }
    return {.Label = std::move(label),
            .Unit = std::move(unit),
            .Color = color,
            .Min = std::nullopt,
            .Max = std::nullopt};
}

XYSeries MakePairedSeries(std::string label,
                          const std::string &step_suffix,
                          const bool in_legend,
                          std::string unit,
                          const XYValueAxis axis,
                          const ExportColor color,
                          const bool dashed,
                          const bool heavy,
                          std::span<const double> x_samples,
                          std::span<const double> y_samples) {
    const std::size_t count = std::min(x_samples.size(), y_samples.size());
    XYSeries series{.Label = label,
                    .StepSuffix = step_suffix,
                    .LegendLabel = in_legend ? label : "",
                    .Unit = std::move(unit),
                    .Axis = axis,
                    .Color = color,
                    .Dashed = dashed,
                    .Heavy = heavy,
                    .Xs = {},
                    .Values = {}};
    series.Xs.assign(x_samples.begin(), x_samples.begin() + static_cast<std::ptrdiff_t>(count));
    series.Values.assign(y_samples.begin(), y_samples.begin() + static_cast<std::ptrdiff_t>(count));
    return series;
}

void AppendStepSeries(const XAxisSelection &resolved,
                      std::span<const double> x_samples,
                      const std::vector<std::vector<double>> &node_voltages,
                      const std::vector<Core::ComponentTrace> &currents,
                      std::span<const XYMeasuredNode> measured_nodes,
                      std::span<const XYMeasuredCurrent> measured_currents,
                      std::span<const XYMathTrace> math,
                      const std::string &step_suffix,
                      const bool in_legend,
                      std::vector<XYSeries> &out) {
    const auto *x_node = std::get_if<NodeVoltageXAxis>(&resolved);
    for (const XYMeasuredNode &node : measured_nodes) {
        if (x_node != nullptr && x_node->Node == node.Node) {
            continue;
        }
        if (node.Node <= 0 || static_cast<std::size_t>(node.Node) >= node_voltages.size()) {
            continue;
        }
        out.push_back(MakePairedSeries(node.Label,
                                       step_suffix,
                                       in_legend,
                                       "V",
                                       XYValueAxis::Y1,
                                       node.Color,
                                       false,
                                       false,
                                       x_samples,
                                       node_voltages[static_cast<std::size_t>(node.Node)]));
    }
    const auto *x_current = std::get_if<ComponentCurrentXAxis>(&resolved);
    for (const XYMeasuredCurrent &current : measured_currents) {
        if (x_current != nullptr && x_current->Name == current.Name) {
            continue;
        }
        const auto found = std::ranges::find(currents, current.Name, &Core::ComponentTrace::Name);
        if (found == currents.end()) {
            continue;
        }
        out.push_back(MakePairedSeries(current.Label,
                                       step_suffix,
                                       in_legend,
                                       "A",
                                       XYValueAxis::Y2,
                                       current.Color,
                                       true,
                                       false,
                                       x_samples,
                                       found->Values));
    }
    const auto *x_math = std::get_if<MathChannelXAxis>(&resolved);
    for (const XYMathTrace &trace : math) {
        if (x_math != nullptr && x_math->Label == trace.Label) {
            continue;
        }
        out.push_back(MakePairedSeries(trace.Label,
                                       step_suffix,
                                       in_legend,
                                       trace.Unit,
                                       trace.Axis,
                                       trace.Color,
                                       false,
                                       true,
                                       x_samples,
                                       trace.Values));
    }
}

void FinalizeAxisMetadata(XYPlotData &data) {
    std::optional<std::string> third_unit;
    bool third_units_differ = false;
    for (const XYSeries &series : data.Series) {
        switch (series.Axis) {
        case XYValueAxis::Y1:
            data.HasY1 = true;
            break;
        case XYValueAxis::Y2:
            data.HasY2 = true;
            break;
        case XYValueAxis::Y3:
            data.HasY3 = true;
            if (!third_unit) {
                third_unit = series.Unit;
            } else if (*third_unit != series.Unit) {
                third_units_differ = true;
            }
            break;
        default:
            break;
        }
    }
    data.ThirdAxisUnit = third_units_differ ? std::string{} : third_unit.value_or("");
}

} // namespace

/**
 * @brief   Checks whether the X-axis selection uses the default time or swept-source axis.
 * @param[in] selection  X-axis selection to inspect.
 * @return  True when DefaultXAxis is active; false when in XY trace mode.
 */
bool IsDefaultXAxis(const XAxisSelection &selection) {
    return std::holds_alternative<DefaultXAxis>(selection);
}

/**
 * @brief   Lists all candidate X axes: default axis first, then measured voltages, currents and math traces.
 * @param[in] default_label  Display label for the default axis (such as "Time" or swept source name).
 * @param[in] default_unit   Unit of the default axis (such as "s", "V" or "A").
 * @param[in] nodes          Measured node voltages.
 * @param[in] currents       Measured component currents.
 * @param[in] math           Evaluated math traces.
 * @return  Ordered list starting with the default option.
 */
std::vector<XAxisOption> ListXAxisOptions(const std::string_view default_label,
                                          const std::string_view default_unit,
                                          const std::span<const XYMeasuredNode> nodes,
                                          const std::span<const XYMeasuredCurrent> currents,
                                          const std::span<const XYMathTrace> math) {
    std::vector<XAxisOption> options;
    options.push_back({.Selection = DefaultXAxis{},
                       .Label = default_label.empty() ? std::string("X") : std::string(default_label),
                       .Unit = std::string(default_unit)});
    for (const XYMeasuredNode &node : nodes) {
        options.push_back({.Selection = NodeVoltageXAxis{node.Node}, .Label = node.Label, .Unit = "V"});
    }
    for (const XYMeasuredCurrent &current : currents) {
        options.push_back({.Selection = ComponentCurrentXAxis{current.Name}, .Label = current.Label, .Unit = "A"});
    }
    for (const XYMathTrace &trace : math) {
        options.push_back({.Selection = MathChannelXAxis{trace.Label}, .Label = trace.Label, .Unit = trace.Unit});
    }
    return options;
}

/**
 * @brief   Resolves a stored X-axis selection against available options, falling back to default when stale.
 * @param[in] selection  Previously chosen X-axis selection.
 * @param[in] options    Candidate options currently available.
 * @return  @p selection when it still appears in @p options; otherwise DefaultXAxis.
 */
XAxisSelection ResolveXAxisSelection(const XAxisSelection &selection, const std::span<const XAxisOption> options) {
    const auto found = std::ranges::find(options, selection, &XAxisOption::Selection);
    return found != options.end() ? found->Selection : XAxisSelection{DefaultXAxis{}};
}

/**
 * @brief   Finds the option descriptor matching an X-axis selection, falling back to the first option or empty.
 * @param[in] selection  X-axis selection to match.
 * @param[in] options    Available X-axis options.
 * @return  Matching XAxisOption, or the default option when not found.
 */
XAxisOption FindXAxisOption(const XAxisSelection &selection, const std::span<const XAxisOption> options) {
    const auto found = std::ranges::find(options, selection, &XAxisOption::Selection);
    if (found != options.end()) {
        return *found;
    }
    return options.empty() ? XAxisOption{.Selection = DefaultXAxis{}, .Label = "X", .Unit = ""} : options.front();
}

/**
 * @brief   Pairs the selected X trace samples against every other measured or math trace of a transient run.
 * @param[in] transient  Transient result (full run or playback window).
 * @param[in] selection  Selected X axis; stale selections fall back to Time.
 * @param[in] nodes      Measured node voltages to consider.
 * @param[in] currents   Measured component currents to consider.
 * @param[in] math       Evaluated math traces for the transient.
 * @return  Paired XY series assigned to Y1 (voltages), Y2 (currents) and Y3 (other math), excluding the X trace.
 */
XYPlotData BuildXYPlotData(const Core::Transient &transient,
                           const XAxisSelection &selection,
                           const std::span<const XYMeasuredNode> nodes,
                           const std::span<const XYMeasuredCurrent> currents,
                           const std::span<const XYMathTrace> math) {
    const std::vector<XAxisOption> options = ListXAxisOptions("Time", "s", nodes, currents, math);
    const XAxisSelection resolved = ResolveXAxisSelection(selection, options);
    const XAxisOption x_axis = FindXAxisOption(resolved, options);
    const ExportColor x_color = FindXColor(resolved, nodes, currents, math);
    const std::span<const double> x_samples =
        ResolveXSamples(resolved, transient.Times, transient.NodeVoltages, transient.Currents, math);

    XYPlotData data{.XAxis = x_axis, .XColor = x_color, .XRanges = {}, .Series = {}, .IsStepped = false};
    data.XRanges.push_back(ComputeTraceRange(x_axis.Label, x_axis.Unit, x_color, x_samples));
    AppendStepSeries(resolved,
                     x_samples,
                     transient.NodeVoltages,
                     transient.Currents,
                     nodes,
                     currents,
                     math,
                     "",
                     true,
                     data.Series);
    FinalizeAxisMetadata(data);
    return data;
}

/**
 * @brief   Pairs each step's selected X trace samples against every other measured or math trace of a DC sweep.
 * @param[in] sweep     DC sweep result, single-curve or stepped.
 * @param[in] selection Selected X axis; stale selections fall back to the swept source.
 * @param[in] nodes     Measured node voltages to consider.
 * @param[in] currents  Measured component currents to consider.
 * @param[in] math      Evaluated math traces per curve of @p sweep.
 * @return  Paired XY series across all curves of @p sweep, excluding the X trace from Y series.
 */
XYPlotData BuildXYPlotData(const Core::DCSweep &sweep,
                           const XAxisSelection &selection,
                           const std::span<const XYMeasuredNode> nodes,
                           const std::span<const XYMeasuredCurrent> currents,
                           const std::span<const std::vector<XYMathTrace>> math) {
    const std::string_view default_label = sweep.SweptSource.empty() ? "Sweep" : std::string_view(sweep.SweptSource);
    const std::span<const XYMathTrace> first_math = math.empty() ? std::span<const XYMathTrace>{} : math.front();
    const std::vector<XAxisOption> options =
        ListXAxisOptions(default_label, sweep.SweptUnit, nodes, currents, first_math);
    const XAxisSelection resolved = ResolveXAxisSelection(selection, options);
    const XAxisOption x_axis = FindXAxisOption(resolved, options);
    const ExportColor x_color = FindXColor(resolved, nodes, currents, first_math);
    const bool stepped = !sweep.SteppedSource.empty();

    XYPlotData data{.XAxis = x_axis, .XColor = x_color, .XRanges = {}, .Series = {}, .IsStepped = stepped};
    for (std::size_t curve_index = 0; curve_index < sweep.Curves.size(); ++curve_index) {
        const Core::DCSweepCurve &curve = sweep.Curves[curve_index];
        const std::span<const XYMathTrace> curve_math = curve_index < math.size()
                                                          ? std::span<const XYMathTrace>(math[curve_index])
                                                          : std::span<const XYMathTrace>{};
        const std::span<const double> x_samples =
            ResolveXSamples(resolved, sweep.SweptValues, curve.NodeVoltages, curve.Currents, curve_math);
        const std::string suffix =
            stepped ? " at " + FormatStepValue(sweep.SteppedSource, curve.StepValue, sweep.SteppedUnit) : "";
        data.XRanges.push_back(ComputeTraceRange(x_axis.Label + suffix, x_axis.Unit, x_color, x_samples));
        AppendStepSeries(resolved,
                         x_samples,
                         curve.NodeVoltages,
                         curve.Currents,
                         nodes,
                         currents,
                         curve_math,
                         suffix,
                         curve_index == 0,
                         data.Series);
    }
    FinalizeAxisMetadata(data);
    return data;
}

/**
 * @brief   Collects min/max bounds for the X trace(s) followed by each Y series in an XY plot.
 * @param[in] data  Paired XY plot dataset.
 * @return  Ordered list of min/max ranges starting with X and continuing with every Y series.
 */
std::vector<XYTraceRange> ListXYTraceRanges(const XYPlotData &data) {
    std::vector<XYTraceRange> ranges = data.XRanges;
    for (const XYSeries &series : data.Series) {
        ranges.push_back(ComputeTraceRange(series.Label + series.StepSuffix, series.Unit, series.Color, series.Values));
    }
    return ranges;
}

/**
 * @brief   Formats a min/max bound for the XY readout table.
 * @param[in] value  Finite extreme value, or empty when no finite samples exist.
 * @param[in] unit   Unit suffix for the trace (such as "V" or "A").
 * @return  Formatted quantity with SI suffix and unit, or an em dash when empty.
 */
std::string FormatXYBound(const std::optional<double> value, const std::string_view unit) {
    return value ? FormatQuantity(*value, unit) : std::string("\xE2\x80\x94");
}

/**
 * @brief   Builds an SVG/CSV ExportFigure from an XY plot dataset.
 * @param[in] data     Paired XY plot dataset.
 * @param[in] x_range  Optional visible X range for cropping SVG exports, or empty for the full data range.
 * @return  ExportFigure with the X trace as XAxis/Xs and remaining traces on Y axes; shares figure.Xs when all
 *          series share the same X samples, and attaches per-series Xs otherwise.
 */
ExportFigure BuildXYExportFigure(const XYPlotData &data, const std::optional<ExportRange> &x_range) {
    ExportFigure figure;
    figure.XAxis = {.Name = data.XAxis.Label, .Unit = data.XAxis.Unit};
    figure.XRange = x_range;
    if (data.Series.empty()) {
        return figure;
    }
    const std::vector<double> &first_xs = data.Series.front().Xs;
    const bool shares_x =
        std::ranges::all_of(data.Series, [&first_xs](const XYSeries &series) { return series.Xs == first_xs; });
    if (shares_x) {
        figure.Xs = first_xs;
    }

    ExportPanel panel;
    std::vector<XYValueAxis> used_axes;
    const auto use_axis = [&](const XYValueAxis axis) -> std::size_t {
        const auto found = std::ranges::find(used_axes, axis);
        if (found != used_axes.end()) {
            return static_cast<std::size_t>(found - used_axes.begin());
        }
        used_axes.push_back(axis);
        if (axis == XYValueAxis::Y1) {
            panel.YAxes.push_back({.Name = "Voltage", .Unit = "V"});
        } else if (axis == XYValueAxis::Y2) {
            panel.YAxes.push_back({.Name = "Current", .Unit = "A"});
        } else {
            panel.YAxes.push_back(
                {.Name = data.ThirdAxisUnit.empty() ? "Math" : data.ThirdAxisUnit, .Unit = data.ThirdAxisUnit});
        }
        return used_axes.size() - 1;
    };

    for (const XYSeries &series : data.Series) {
        ExportSeries exported{.Name = series.Label + series.StepSuffix,
                              .LegendLabel = series.LegendLabel,
                              .Values = series.Values,
                              .Axis = use_axis(series.Axis),
                              .Color = series.Color,
                              .Dashed = series.Dashed,
                              .Heavy = series.Heavy};
        if (!shares_x) {
            exported.Xs = series.Xs;
            exported.XName = data.XAxis.Label + series.StepSuffix;
        }
        panel.Series.push_back(std::move(exported));
    }
    figure.Panels.push_back(std::move(panel));
    return figure;
}

} // namespace GUI
