/**
 * @file    plot_export.cpp
 * @brief   Renders plots described as data into SVG images and CSV tables for reports.
 * @details Sizes are designed for a 1600x900 image and scale with it. Text widths are estimated, since the viewer
 *          picks the font that renders the SVG; the estimate only sizes margins and the legend.
 */

#include "plots/plot_export.h"

#include "plots/plot_export_complex.h"
#include "plots/plot_export_heatmap.h"
#include "plots/plot_export_layout.h"
#include "plots/plot_export_smith.h"
#include "plots/plot_export_style.h"
#include <algorithm>
#include <cmath>
#include <format>

namespace GUI {

namespace {

// region Layout

/**
 * @struct  Frame
 * @brief   The plot rectangle of a panel in pixels and the ranges it maps.
 */
struct Frame {
    double Left;
    double Top;
    double Width;
    double Height;
    ValueRange X;
    bool XLogarithmic;

    double ToPixelX(const double x) const {
        const double low = ToAxis(X.Low, XLogarithmic);
        const double high = ToAxis(X.High, XLogarithmic);
        return Left + (ToAxis(x, XLogarithmic) - low) / (high - low) * Width;
    }

    double ToPixelY(const double y, const YAxisLayout &axis) const {
        const double low = ToAxis(axis.Range.Low, axis.Logarithmic);
        const double high = ToAxis(axis.Range.High, axis.Logarithmic);
        return Top + Height - (ToAxis(y, axis.Logarithmic) - low) / (high - low) * Height;
    }
};

// endregion

// region Drawing

bool IsNearXRange(const std::vector<double> &xs,
                  const std::size_t index,
                  const std::size_t count,
                  const ValueRange &x_range) {
    const auto in_range = [&](const std::size_t sample) {
        return xs[sample] >= x_range.Low && xs[sample] <= x_range.High;
    };
    return in_range(index) || (index > 0 && in_range(index - 1)) || (index + 1 < count && in_range(index + 1));
}

bool IsPointTooClose(const std::vector<SvgPoint> &run, const SvgPoint &point, const bool is_last) {
    return run.size() >= 2 && !is_last && std::abs(point.X - run.back().X) < MIN_POINT_DISTANCE
        && std::abs(point.Y - run.back().Y) < MIN_POINT_DISTANCE;
}

/**
 * @brief   The visible part of a series in pixels, split where samples are missing; samples just outside the X range
 *          are kept so the line reaches the edge of the plot.
 */
std::vector<std::vector<SvgPoint>>
BuildRuns(const ExportFigure &figure, const ExportSeries &series, const Frame &frame, const YAxisLayout &y_axis) {
    std::vector<std::vector<SvgPoint>> runs(1);
    const std::vector<double> &xs = series.Xs.empty() ? figure.Xs : series.Xs;
    const std::size_t count = std::min(series.Values.size(), xs.size());
    for (std::size_t index = 0; index < count; ++index) {
        const double x = xs[index];
        const double y = series.Values[index];
        if (!IsNearXRange(xs, index, count, frame.X) || !IsShownOnAxis(x, figure.XLogarithmic)
            || !IsShownOnAxis(y, y_axis.Logarithmic)) {
            if (!runs.back().empty()) {
                runs.emplace_back();
            }
            continue;
        }
        const SvgPoint point = {frame.ToPixelX(x), frame.ToPixelY(y, y_axis)};
        std::vector<SvgPoint> &run = runs.back();
        if (!IsPointTooClose(run, point, index + 1 == count)) {
            run.push_back(point);
        }
    }
    std::erase_if(runs, [](const auto &run) { return run.size() < 2; });
    return runs;
}

std::string DashPattern(const double scale) {
    return std::format("{} {}", FormatCoordinate(DASH_LENGTH * scale), FormatCoordinate(DASH_GAP * scale));
}

void DrawSeries(SvgWriter &svg,
                const ExportFigure &figure,
                const ExportSeries &series,
                const Frame &frame,
                const YAxisLayout &y_axis,
                const ExportColor color,
                const double scale) {
    const double width = (series.Heavy ? HEAVY_LINE_WIDTH : LINE_WIDTH) * scale;
    for (const auto &run : BuildRuns(figure, series, frame, y_axis)) {
        svg.Polyline(run, color, width, series.Dashed ? DashPattern(scale) : "");
    }
}

/**
 * @brief   Notes sit right of their point, or left of it when they would leave the plot; a centered one is over it.
 */
void DrawNote(SvgWriter &svg,
              const ExportNote &note,
              const Frame &frame,
              const YAxisLayout &y_axis,
              const ExportTheme &theme,
              const double scale) {
    const double x = frame.ToPixelX(note.X);
    const double y = frame.ToPixelY(note.Y, y_axis);
    const double font_size = NOTE_FONT * scale;
    const double width = EstimateTextWidth(note.Text, font_size);
    const double padding = 3.0 * scale;
    const bool to_left = x + 4.0 * scale + width + 2.0 * padding > frame.Left + frame.Width;
    double box_left = to_left ? x - 4.0 * scale - width - 2.0 * padding : x + 4.0 * scale;
    if (note.Centered) {
        box_left = x - width / 2.0 - padding;
    }
    svg.Rectangle({box_left, y - font_size * 0.7 - padding},
                  width + 2.0 * padding,
                  font_size * 1.4 + padding,
                  theme.Background,
                  0.85);
    svg.Text({box_left + padding, y + font_size * 0.35}, note.Text, font_size, theme.Text, TextAnchor::START);
}

void DrawLegend(SvgWriter &svg,
                const PanelLayout &layout,
                const Frame &frame,
                const ExportTheme &theme,
                const bool dark,
                const double scale) {
    const double row_height = LEGEND_FONT * scale * 1.6;
    const double first_row_y = layout.Top + layout.HeaderHeight - static_cast<double>(layout.LegendRows) * row_height;
    for (std::size_t row = 0; row < layout.LegendRows; ++row) {
        double row_width = 0.0;
        for (const LegendEntry &entry : layout.Legend) {
            if (entry.Row == row) {
                row_width += (row_width > 0.0 ? LEGEND_SPACING * scale : 0.0) + entry.Width;
            }
        }
        double x = frame.Left + frame.Width - row_width;
        const double y = first_row_y + (static_cast<double>(row) + 0.5) * row_height;
        for (const LegendEntry &entry : layout.Legend) {
            if (entry.Row != row) {
                continue;
            }
            const ExportSeries &series = *entry.Series;
            const ExportColor color = dark ? series.Color : AdjustColorForPrint(series.Color);
            const double width = (series.Heavy ? HEAVY_LINE_WIDTH : LINE_WIDTH) * scale;
            svg.Polyline({{x, y}, {x + LEGEND_SAMPLE * scale, y}},
                         color,
                         width,
                         series.Dashed ? DashPattern(scale) : "");
            svg.Text({x + (LEGEND_SAMPLE + 6.0) * scale, y + LEGEND_FONT * scale * 0.35},
                     series.LegendLabel,
                     LEGEND_FONT * scale,
                     theme.Text,
                     TextAnchor::START);
            x += entry.Width + LEGEND_SPACING * scale;
        }
    }
}

void DrawXAxis(SvgWriter &svg,
               const ExportFigure &figure,
               const Frame &frame,
               const ExportTheme &theme,
               const double scale) {
    const std::vector<double> ticks = FindXTicks(frame.X, figure.XLogarithmic, frame.Width, scale);
    const std::vector<std::string> labels = FormatXTicks(ticks, figure);
    const double bottom = frame.Top + frame.Height;
    for (std::size_t index = 0; index < ticks.size(); ++index) {
        const double x = frame.ToPixelX(ticks[index]);
        svg.Line({x, bottom}, {x, bottom + TICK_LENGTH * scale}, theme.MutedText, scale);
        svg.Text({x, bottom + (TICK_LENGTH + TICK_GAP) * scale + TICK_FONT * scale * 0.8},
                 labels[index],
                 TICK_FONT * scale,
                 theme.MutedText,
                 TextAnchor::MIDDLE);
    }
}

/**
 * @brief   The first axis is on the left; the others stack outwards on the right, each as wide as its widest labels in
 *          any panel, with their names in the same columns across panels.
 */
void DrawYAxes(SvgWriter &svg,
               const ExportPanel &panel,
               const PanelLayout &layout,
               const Frame &frame,
               const AxisColumns &columns,
               const ExportTheme &theme,
               const double scale) {
    double right_edge = frame.Left + frame.Width;
    const double name_y = frame.Top + frame.Height / 2.0;
    for (std::size_t axis = 0; axis < layout.YAxes.size(); ++axis) {
        const YAxisLayout &axis_layout = layout.YAxes[axis];
        const bool left = axis == 0;
        const double edge = left ? frame.Left : right_edge;
        const double direction = left ? -1.0 : 1.0;
        if (!left) {
            svg.Line({edge, frame.Top}, {edge, frame.Top + frame.Height}, theme.Border, scale);
        }
        for (std::size_t index = 0; index < axis_layout.Ticks.size(); ++index) {
            const double y = frame.ToPixelY(axis_layout.Ticks[index], axis_layout);
            svg.Line({edge, y}, {edge + direction * TICK_LENGTH * scale, y}, theme.MutedText, scale);
            svg.Text({edge + direction * (TICK_LENGTH + 3.0) * scale, y + TICK_FONT * scale * 0.35},
                     axis_layout.Labels[index],
                     TICK_FONT * scale,
                     theme.MutedText,
                     left ? TextAnchor::END : TextAnchor::START);
        }
        if (left) {
            svg.Text({columns.LeftNameX, name_y},
                     panel.YAxes[axis].Name,
                     AXIS_NAME_FONT * scale,
                     theme.MutedText,
                     TextAnchor::MIDDLE,
                     true);
            continue;
        }
        // A vertical name extends left of its baseline by about its ascent
        const double width = columns.RightWidths[axis - 1];
        svg.Text({edge + width - AXIS_NAME_FONT * scale * 0.4, name_y},
                 panel.YAxes[axis].Name,
                 AXIS_NAME_FONT * scale,
                 theme.MutedText,
                 TextAnchor::MIDDLE,
                 true);
        right_edge += width;
    }
}

void DrawGrid(SvgWriter &svg,
              const ExportFigure &figure,
              const PanelLayout &layout,
              const Frame &frame,
              const ExportTheme &theme,
              const double scale) {
    const std::vector<double> x_ticks = FindXTicks(frame.X, figure.XLogarithmic, frame.Width, scale);
    for (const double tick : x_ticks) {
        const double x = frame.ToPixelX(tick);
        svg.Line({x, frame.Top}, {x, frame.Top + frame.Height}, theme.Grid, scale, theme.GridOpacity);
    }
    // Minor lines at 2 to 9 times each decade, as on log paper, while there are few decades
    if (figure.XLogarithmic && std::log10(frame.X.High / frame.X.Low) <= 8.0) {
        const int first_exponent = static_cast<int>(std::floor(std::log10(frame.X.Low)));
        for (int exponent = first_exponent; std::pow(10.0, exponent) < frame.X.High; ++exponent) {
            for (int multiple = 2; multiple <= 9; ++multiple) {
                const double x = std::pow(10.0, exponent) * multiple;
                if (x > frame.X.Low && x < frame.X.High) {
                    svg.Line({frame.ToPixelX(x), frame.Top},
                             {frame.ToPixelX(x), frame.Top + frame.Height},
                             theme.Grid,
                             scale,
                             theme.MinorGridOpacity);
                }
            }
        }
    }
    if (!layout.YAxes.empty()) {
        const YAxisLayout &first_axis = layout.YAxes.front();
        for (const double tick : first_axis.Ticks) {
            const double y = frame.ToPixelY(tick, first_axis);
            svg.Line({frame.Left, y}, {frame.Left + frame.Width, y}, theme.Grid, scale, theme.GridOpacity);
        }
    }
}

void DrawPanel(SvgWriter &svg,
               const ExportFigure &figure,
               const ExportPanel &panel,
               const PanelLayout &layout,
               const Frame &frame,
               const AxisColumns &columns,
               const ExportStyle &style,
               const double scale) {
    const ExportTheme &theme = style.Dark ? DARK_THEME : LIGHT_THEME;
    svg.Rectangle({frame.Left, frame.Top}, frame.Width, frame.Height, theme.PlotBackground);
    DrawGrid(svg, figure, layout, frame, theme, scale);
    svg.BeginClip({frame.Left, frame.Top}, frame.Width, frame.Height);
    for (const ExportSeries &series : panel.Series) {
        if (series.Axis < layout.YAxes.size()) {
            DrawSeries(svg,
                       figure,
                       series,
                       frame,
                       layout.YAxes[series.Axis],
                       style.Dark ? series.Color : AdjustColorForPrint(series.Color),
                       scale);
        }
    }
    svg.EndClip();
    for (const ExportNote &note : panel.Notes) {
        if (note.Axis < layout.YAxes.size() && note.X >= frame.X.Low && note.X <= frame.X.High) {
            DrawNote(svg, note, frame, layout.YAxes[note.Axis], theme, scale);
        }
    }
    svg.Polyline({{frame.Left, frame.Top},
                  {frame.Left + frame.Width, frame.Top},
                  {frame.Left + frame.Width, frame.Top + frame.Height},
                  {frame.Left, frame.Top + frame.Height},
                  {frame.Left, frame.Top}},
                 theme.Border,
                 scale);
    DrawXAxis(svg, figure, frame, theme, scale);
    DrawYAxes(svg, panel, layout, frame, columns, theme, scale);
    if (!panel.Title.empty()) {
        svg.Text({frame.Left, layout.Top + TITLE_FONT * scale * 1.1},
                 panel.Title,
                 TITLE_FONT * scale,
                 theme.Text,
                 TextAnchor::START);
    }
    DrawLegend(svg, layout, frame, theme, style.Dark, scale);
}

/**
 * @brief   Draws every panel where the layout placed it, and the name of the X axis under the last one.
 */
void DrawFigure(SvgWriter &svg, const ExportFigure &figure, const FigureLayout &layout, const ExportStyle &style) {
    const ExportTheme &theme = style.Dark ? DARK_THEME : LIGHT_THEME;
    const double scale = layout.Scale;
    for (std::size_t index = 0; index < figure.Panels.size(); ++index) {
        const PanelLayout &panel_layout = layout.Panels[index];
        const Frame frame{.Left = layout.Left,
                          .Top = panel_layout.Top + panel_layout.HeaderHeight,
                          .Width = layout.PlotWidth,
                          .Height = layout.PlotHeight,
                          .X = layout.X,
                          .XLogarithmic = figure.XLogarithmic};
        DrawPanel(svg, figure, figure.Panels[index], panel_layout, frame, layout.Columns, style, scale);
    }
    svg.Text({layout.Left + layout.PlotWidth / 2.0, layout.Bottom + AXIS_NAME_FONT * scale * 1.1},
             figure.XAxis.Name,
             AXIS_NAME_FONT * scale,
             theme.MutedText,
             TextAnchor::MIDDLE);
}

// endregion

bool IsValidExportSize(const ExportStyle &style) {
    return style.Width >= MIN_EXPORT_SIZE && style.Height >= MIN_EXPORT_SIZE && style.Width <= MAX_EXPORT_SIZE
        && style.Height <= MAX_EXPORT_SIZE;
}

} // namespace

/**
 * @brief   Renders a figure as an SVG image.
 * @param[in] figure    Panels and samples to draw; it needs at least one panel and one sample, or a Smith chart with
 *                      a trace, which is drawn alone.
 * @param[in] style     Size, between MinExportSize and MaxExportSize pixels on each side, and theme.
 * @return  The SVG document, or the reason it cannot be drawn.
 * @note    The X axis shows figure.XRange when set, and each Y axis fits the samples in that range. Missing
 *          samples (NaN) break the lines, and dense ones closer than half a pixel are merged.
 */
std::expected<std::string, std::string> RenderSvg(const ExportFigure &figure, const ExportStyle &style) {
    if (!IsValidExportSize(style)) {
        return std::unexpected(
            std::format("Width and height must be between {} and {} pixels", MIN_EXPORT_SIZE, MAX_EXPORT_SIZE));
    }
    if (figure.Smith) {
        return RenderSmith(*figure.Smith, style);
    }
    if (figure.ComplexPlane) {
        return RenderComplexPlane(*figure.ComplexPlane, style);
    }
    if (figure.Heatmap) {
        return RenderHeatmap(*figure.Heatmap, style);
    }
    const bool has_xs = !figure.Xs.empty() || std::ranges::any_of(figure.Panels, [](const ExportPanel &panel) {
        return std::ranges::any_of(panel.Series, [](const ExportSeries &series) { return !series.Xs.empty(); });
    });
    if (figure.Panels.empty() || !has_xs) {
        return std::unexpected("There is nothing to export");
    }
    const FigureLayout layout = LayOutFigure(figure, style);
    SvgWriter svg;
    DrawFigure(svg, figure, layout, style);
    const ExportTheme &theme = style.Dark ? DARK_THEME : LIGHT_THEME;
    return svg.Finish({0.0, 0.0},
                      static_cast<double>(style.Width),
                      static_cast<double>(style.Height),
                      theme.Background);
}

} // namespace GUI
