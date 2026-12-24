/**
 * @file    plot_export_layout.cpp
 * @brief   Lays out the cartesian panels of an SVG plot export: the ranges and ticks of the axes, the legends and the
 *          room each panel takes.
 * @details The layout is worked out before anything is drawn, so the drawing only reads where each part goes.
 */

#include "plots/plot_export_layout.h"

#include "plots/plot_export_style.h"
#include "plots/plot_ticks.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <numeric>
#include <string_view>

namespace GUI {

namespace {

/**
 * @struct  Prefix
 * @brief   An SI prefix and its factor, as Core::FormatValue() writes them.
 */
struct Prefix {
    std::string_view Text;
    double Factor;
};

constexpr auto PREFIXES = std::to_array<Prefix>({
    {"T", 1e12},
    {"G", 1e9},
    {"M", 1e6},
    {"k", 1e3},
    {"", 1.0},
    {"m", 1e-3},
    {"u", 1e-6},
    {"n", 1e-9},
    {"p", 1e-12},
    {"f", 1e-15},
});

// region Ranges and ticks

/**
 * @brief   A range with no width opens around its value, so a flat trace is drawn across the middle of the plot.
 */
ValueRange Widen(const ValueRange range) {
    if (range.High > range.Low) {
        return range;
    }
    const double half_width = range.Low == 0.0 ? 1.0 : std::abs(range.Low) * 0.1;
    return {range.Low - half_width, range.High + half_width};
}

ValueRange FindXRange(const ExportFigure &figure) {
    if (figure.XRange) {
        const double low = std::min(figure.XRange->From, figure.XRange->To);
        const double high = std::max(figure.XRange->From, figure.XRange->To);
        if (IsShownOnAxis(low, figure.XLogarithmic) && IsShownOnAxis(high, figure.XLogarithmic) && high > low) {
            return {low, high};
        }
    }
    ValueRange range{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    for (const double x : figure.Xs) {
        if (IsShownOnAxis(x, figure.XLogarithmic)) {
            range.Low = std::min(range.Low, x);
            range.High = std::max(range.High, x);
        }
    }
    for (const ExportPanel &panel : figure.Panels) {
        for (const ExportSeries &series : panel.Series) {
            for (const double x : series.Xs) {
                if (IsShownOnAxis(x, figure.XLogarithmic)) {
                    range.Low = std::min(range.Low, x);
                    range.High = std::max(range.High, x);
                }
            }
        }
    }
    if (!(range.Low <= range.High)) {
        return figure.XLogarithmic ? ValueRange{1.0, 10.0} : ValueRange{0.0, 1.0};
    }
    if (figure.XLogarithmic && range.High <= range.Low) {
        return {range.Low / 10.0, range.High * 10.0};
    }
    return Widen(range);
}

/**
 * @brief   Range of the samples of an axis whose X is shown, with some room above and below; a logarithmic axis pads by
 *          a share of its decades.
 */
ValueRange
FindYRange(const ExportFigure &figure, const ExportPanel &panel, const std::size_t axis, const ValueRange x_range) {
    const bool logarithmic = panel.YAxes[axis].Logarithmic;
    ValueRange range{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    for (const ExportSeries &series : panel.Series) {
        if (series.Axis != axis) {
            continue;
        }
        const std::vector<double> &xs = series.Xs.empty() ? figure.Xs : series.Xs;
        const std::size_t count = std::min(series.Values.size(), xs.size());
        for (std::size_t index = 0; index < count; ++index) {
            const double x = xs[index];
            const double y = series.Values[index];
            if (IsShownOnAxis(y, logarithmic) && x >= x_range.Low && x <= x_range.High) {
                range.Low = std::min(range.Low, y);
                range.High = std::max(range.High, y);
            }
        }
    }
    if (!(range.Low <= range.High)) {
        return logarithmic ? ValueRange{1.0, 10.0} : ValueRange{0.0, 1.0};
    }
    if (logarithmic) {
        const double low = std::log10(range.Low);
        const double high = std::max(std::log10(range.High), low + 1.0);
        const double padding = (high - low) * Y_PADDING;
        return {std::pow(10.0, low - padding), std::pow(10.0, high + padding)};
    }
    range = Widen(range);
    const double padding = (range.High - range.Low) * Y_PADDING;
    return {range.Low - padding, range.High + padding};
}

/**
 * @brief   The largest prefix that keeps the biggest tick at 1 or more, so all ticks of an axis share it.
 */
const Prefix &ChoosePrefix(const std::vector<double> &ticks) {
    double largest = 0.0;
    for (const double tick : ticks) {
        largest = std::max(largest, std::abs(tick));
    }
    for (const Prefix &prefix : PREFIXES) {
        if (largest >= prefix.Factor) {
            return prefix;
        }
    }
    return PREFIXES.back();
}

std::vector<std::string> FormatLinearTicks(const std::vector<double> &ticks, const ExportAxis &axis) {
    const double step = ticks.size() >= 2 ? ticks[1] - ticks[0] : 1.0;
    std::vector<std::string> labels;
    if (!axis.UsesPrefixes) {
        for (const double tick : ticks) {
            labels.push_back(FormatTick(tick, step));
        }
        return labels;
    }
    const Prefix &prefix = ChoosePrefix(ticks);
    for (const double tick : ticks) {
        labels.push_back(
            std::format("{}{}{}", FormatTick(tick / prefix.Factor, step / prefix.Factor), prefix.Text, axis.Unit));
    }
    return labels;
}

/**
 * @brief   Decades read with their prefix, as the values the user types ("1k", "10m"), followed by the unit.
 */
std::vector<std::string> FormatDecadeTicks(const std::vector<double> &ticks, const ExportAxis &axis) {
    std::vector<std::string> labels;
    for (const double tick : ticks) {
        labels.push_back(Core::FormatValue(tick) + axis.Unit);
    }
    return labels;
}

// endregion

// region Layout

/**
 * @brief   Places the legend entries in rows no wider than the space given, right-aligned later when drawn.
 */
std::size_t
PlaceLegend(const ExportPanel &panel, const double max_width, const double scale, std::vector<LegendEntry> &entries) {
    std::size_t row = 0;
    double row_width = 0.0;
    for (const ExportSeries &series : panel.Series) {
        if (series.LegendLabel.empty()) {
            continue;
        }
        const double width = (LEGEND_SAMPLE + 6.0) * scale + EstimateTextWidth(series.LegendLabel, LEGEND_FONT * scale);
        if (row_width > 0.0 && row_width + LEGEND_SPACING * scale + width > max_width) {
            ++row;
            row_width = 0.0;
        }
        row_width += (row_width > 0.0 ? LEGEND_SPACING * scale : 0.0) + width;
        entries.push_back({&series, row, width});
    }
    return entries.empty() ? 0 : row + 1;
}

/**
 * @brief   Height of the row of X tick labels under each plot.
 */
double GetTickRowHeight(const double scale) {
    return (TICK_LENGTH + TICK_GAP) * scale + TICK_FONT * scale * 1.2;
}

/**
 * @brief   Places the title and the legend of each panel, which set the height of its header.
 */
std::vector<PanelLayout> LayOutHeaders(const ExportFigure &figure, const double width, const double scale) {
    const double outer = OUTER_MARGIN * scale;
    const double legend_row = LEGEND_FONT * scale * 1.6;
    std::vector<PanelLayout> layouts(figure.Panels.size());
    for (std::size_t index = 0; index < figure.Panels.size(); ++index) {
        const ExportPanel &panel = figure.Panels[index];
        PanelLayout &layout = layouts[index];
        // The legend wraps before it reaches the title, or most of the width when there is none
        const double title_width = panel.Title.empty() ? 0.0 : EstimateTextWidth(panel.Title, TITLE_FONT * scale);
        layout.LegendRows = PlaceLegend(panel, (width - 2.0 * outer) * 0.75 - title_width, scale, layout.Legend);
        const double title_height = panel.Title.empty() ? 0.0 : TITLE_FONT * scale * 1.6;
        layout.HeaderHeight = std::max(title_height, static_cast<double>(layout.LegendRows) * legend_row) + 6.0 * scale;
    }
    return layouts;
}

/**
 * @brief   Shares the height left by the headers, the X tick labels, the name of the X axis and the margins equally
 *          between the plots.
 */
double SharePlotHeight(const std::vector<PanelLayout> &panels, const double height, const double scale) {
    const double outer = OUTER_MARGIN * scale;
    double fixed_height = 2.0 * outer + AXIS_NAME_FONT * scale * 1.8;
    for (const PanelLayout &panel : panels) {
        fixed_height += panel.HeaderHeight + GetTickRowHeight(scale);
    }
    return std::max(MIN_PLOT_SIZE * scale, (height - fixed_height) / static_cast<double>(panels.size()));
}

/**
 * @brief   Ticks and tick labels of a Y axis over its range: the ones the axis sets, or decades or round steps.
 */
YAxisLayout
LayOutYAxis(const ExportAxis &export_axis, const ValueRange range, const int tick_count, const double scale) {
    YAxisLayout axis_layout{.Range = range, .Logarithmic = export_axis.Logarithmic};
    if (export_axis.Ticks.empty() && export_axis.Logarithmic) {
        axis_layout.Ticks = FindDecadeTicks(range.Low, range.High, tick_count);
        axis_layout.Labels = FormatDecadeTicks(axis_layout.Ticks, export_axis);
    } else if (export_axis.Ticks.empty()) {
        axis_layout.Ticks = FindNiceTicks(range.Low, range.High, tick_count);
        axis_layout.Labels = FormatLinearTicks(axis_layout.Ticks, export_axis);
    }
    for (const ExportTick &tick : export_axis.Ticks) {
        axis_layout.Ticks.push_back(tick.Value);
        axis_layout.Labels.push_back(tick.Label);
    }
    for (const std::string &label : axis_layout.Labels) {
        axis_layout.LabelWidth = std::max(axis_layout.LabelWidth, EstimateTextWidth(label, TICK_FONT * scale));
    }
    return axis_layout;
}

/**
 * @brief   Lays out the Y axes of a panel; an axis without a range of its own fits the samples in the X range.
 * @param[in] figure  The figure the panel belongs to.
 * @param[in] panel   The panel.
 * @param[in] layout  The figure layout, whose scale, X range and plot height are already set.
 */
std::vector<YAxisLayout>
LayOutPanelAxes(const ExportFigure &figure, const ExportPanel &panel, const FigureLayout &layout) {
    const int tick_count = std::clamp(static_cast<int>(layout.PlotHeight / (60.0 * layout.Scale)), 2, 10);
    std::vector<YAxisLayout> axes;
    for (std::size_t axis = 0; axis < panel.YAxes.size(); ++axis) {
        const ExportAxis &export_axis = panel.YAxes[axis];
        const ValueRange range = export_axis.Range ? ValueRange{export_axis.Range->From, export_axis.Range->To}
                                                   : FindYRange(figure, panel, axis, layout.X);
        axes.push_back(LayOutYAxis(export_axis, range, tick_count, layout.Scale));
    }
    return axes;
}

/**
 * @brief   Width of the widest tick labels of the left axis in any panel, so the left axes line up.
 */
double FindLeftLabelWidth(const std::vector<PanelLayout> &panels) {
    double width = 0.0;
    for (const PanelLayout &panel : panels) {
        if (!panel.YAxes.empty()) {
            width = std::max(width, panel.YAxes.front().LabelWidth);
        }
    }
    return width;
}

/**
 * @brief   Width of each right axis, from the plot outwards, as wide as its widest labels in any panel.
 */
std::vector<double> FindRightAxisWidths(const std::vector<PanelLayout> &panels, const double scale) {
    std::vector<double> widths;
    for (const PanelLayout &panel : panels) {
        for (std::size_t axis = 1; axis < panel.YAxes.size(); ++axis) {
            const double axis_width =
                (TICK_LENGTH + 3.0 + TICK_GAP) * scale + panel.YAxes[axis].LabelWidth + AXIS_NAME_FONT * scale * 1.4;
            widths.resize(std::max(widths.size(), axis));
            widths[axis - 1] = std::max(widths[axis - 1], axis_width);
        }
    }
    return widths;
}

/**
 * @brief   Stacks the panels from the top margin down: header, plot, then the row of X tick labels.
 * @return  The bottom of the last row of X tick labels.
 */
double StackPanels(std::vector<PanelLayout> &panels, const double plot_height, const double scale) {
    double top = OUTER_MARGIN * scale;
    for (PanelLayout &panel : panels) {
        panel.Top = top;
        top = top + panel.HeaderHeight + plot_height + GetTickRowHeight(scale);
    }
    return top;
}

// endregion

} // namespace

/**
 * @brief   Maps a value to the axis, where a logarithmic axis maps decades to equal lengths.
 * @param[in] value        Value on the axis.
 * @param[in] logarithmic  Whether the axis is logarithmic.
 * @return  The value itself, or its decimal logarithm on a logarithmic axis.
 */
double ToAxis(const double value, const bool logarithmic) {
    return logarithmic ? std::log10(value) : value;
}

/**
 * @brief   Checks whether an axis can show a value.
 * @param[in] value        Value on the axis.
 * @param[in] logarithmic  Whether the axis is logarithmic.
 * @return  True for a finite value, which must also be positive on a logarithmic axis.
 */
bool IsShownOnAxis(const double value, const bool logarithmic) {
    return std::isfinite(value) && (!logarithmic || value > 0.0);
}

/**
 * @brief   Finds the ticks of the X axis, about one per 110 pixels of the design.
 * @param[in] range        Range the X axis shows.
 * @param[in] logarithmic  Whether the X axis is logarithmic, which puts the ticks on decades.
 * @param[in] plot_width   Width of the plot, in pixels.
 * @param[in] scale        Size of the image against its design.
 * @return  Between 3 and 12 ticks, about.
 */
std::vector<double>
FindXTicks(const ValueRange range, const bool logarithmic, const double plot_width, const double scale) {
    const int count = std::clamp(static_cast<int>(plot_width / (110.0 * scale)), 3, 12);
    return logarithmic ? FindDecadeTicks(range.Low, range.High, count) : FindNiceTicks(range.Low, range.High, count);
}

/**
 * @brief   Writes the labels of the X ticks, with prefixes and the unit of the axis.
 * @param[in] ticks   Ticks of the X axis.
 * @param[in] figure  The figure, whose X axis sets the unit and the scale.
 * @return  One label per tick.
 */
std::vector<std::string> FormatXTicks(const std::vector<double> &ticks, const ExportFigure &figure) {
    return figure.XLogarithmic ? FormatDecadeTicks(ticks, figure.XAxis) : FormatLinearTicks(ticks, figure.XAxis);
}

/**
 * @brief   Lays out a figure of cartesian panels: the headers first, then the plot height they leave, the Y axes and
 *          from their tick labels the margins, the left axis on the left and the others outwards on the right.
 * @param[in] figure  Panels and samples, at least one of each.
 * @param[in] style   Size of the image.
 * @return  Where every panel goes; the legend entries point into the figure, which must outlive the layout.
 */
FigureLayout LayOutFigure(const ExportFigure &figure, const ExportStyle &style) {
    const auto width = static_cast<double>(style.Width);
    const auto height = static_cast<double>(style.Height);
    const double scale = std::clamp(std::min(width / DESIGN_WIDTH, height / DESIGN_HEIGHT), MIN_SCALE, MAX_SCALE);
    const double outer = OUTER_MARGIN * scale;
    FigureLayout layout{.Scale = scale, .X = FindXRange(figure), .Panels = LayOutHeaders(figure, width, scale)};
    layout.PlotHeight = SharePlotHeight(layout.Panels, height, scale);
    for (std::size_t index = 0; index < figure.Panels.size(); ++index) {
        layout.Panels[index].PlotHeight = layout.PlotHeight;
        layout.Panels[index].YAxes = LayOutPanelAxes(figure, figure.Panels[index], layout);
    }
    layout.Columns = {.LeftNameX = outer + AXIS_NAME_FONT * scale,
                      .RightWidths = FindRightAxisWidths(layout.Panels, scale)};
    layout.Left = outer + AXIS_NAME_FONT * scale * 1.4 + (TICK_LENGTH + 3.0 + TICK_GAP) * scale
                + FindLeftLabelWidth(layout.Panels);
    // Room for half of the last X tick label when no axis is on the right
    const double right =
        std::max(std::accumulate(layout.Columns.RightWidths.begin(), layout.Columns.RightWidths.end(), outer),
                 outer + 30.0 * scale);
    layout.PlotWidth = std::max(MIN_PLOT_SIZE * scale, width - layout.Left - right);
    layout.Bottom = StackPanels(layout.Panels, layout.PlotHeight, scale);
    return layout;
}

} // namespace GUI
