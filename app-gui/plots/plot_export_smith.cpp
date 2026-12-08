/**
 * @file    plot_export_smith.cpp
 * @brief   Draws a Smith chart of reflection coefficients as an SVG image for the plot export.
 */

#include "plots/plot_export_smith.h"

#include "plots/plot_export_style.h"
#include "plots/smith_chart.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <string>

namespace GUI {

namespace {

constexpr double SMITH_LABEL_FONT = 12.0;
constexpr double SMITH_MARKER_RADIUS = 4.0;
/// Room left around the unit circle for the labels of the reactance arcs, in label font sizes.
constexpr double SMITH_LABEL_ROOM = 3.0;
/// The chart reaches this far past the farthest point when a trace leaves the unit circle, as a gain above 1 does.
constexpr double SMITH_EXTENT_MARGIN = 1.05;
/// The hatching of an unstable region is thin and light, so the grid and the traces show through.
constexpr double HATCH_WIDTH = 1.0;
constexpr double HATCH_OPACITY = 0.35;

/**
 * @struct  SmithFrame
 * @brief   Where the reflection plane lies in the image: the pixel of its origin and the pixels of one unit.
 */
struct SmithFrame {
    SvgPoint Center;
    double PixelsPerUnit = 1.0;

    SvgPoint ToPixel(const double x, const double y) const {
        return {Center.X + x * PixelsPerUnit, Center.Y - y * PixelsPerUnit};
    }
};

/**
 * @brief   Half the side of the plane the chart shows: the unit circle, or more when a trace leaves it.
 */
double FindSmithExtent(const ExportSmith &smith) {
    double extent = 1.0;
    for (const ExportSmithTrace &trace : smith.Traces) {
        for (const std::complex<double> value : trace.Values) {
            if (std::isfinite(std::abs(value))) {
                extent = std::max(extent, std::abs(value) * SMITH_EXTENT_MARGIN);
            }
        }
    }
    return extent;
}

std::vector<SvgPoint> ToPixels(const std::vector<SmithPoint> &points, const SmithFrame &frame) {
    std::vector<SvgPoint> pixels;
    pixels.reserve(points.size());
    for (const SmithPoint &point : points) {
        pixels.push_back(frame.ToPixel(point.X, point.Y));
    }
    return pixels;
}

/**
 * @brief   Names a curve of the grid: a resistance circle above the real axis where it crosses it, a reactance arc
 *          outside the outer circle where it starts.
 */
void DrawSmithLabel(SvgWriter &svg,
                    const SmithCurve &curve,
                    const SmithFrame &frame,
                    const ExportTheme &theme,
                    const double scale) {
    if (curve.Label.empty()) {
        return;
    }
    const double font_size = SMITH_LABEL_FONT * scale;
    SvgPoint anchor = frame.ToPixel(curve.LabelPosition.X, curve.LabelPosition.Y);
    if (curve.IsResistance) {
        svg.Text({anchor.X - 2.0 * scale, anchor.Y - 3.0 * scale},
                 curve.Label,
                 font_size,
                 theme.MutedText,
                 TextAnchor::END);
        return;
    }
    // Pushed outward along the radius, so the label clears the outer circle on either side
    const double radius = std::hypot(curve.LabelPosition.X, curve.LabelPosition.Y);
    const double push = font_size * 0.9 / frame.PixelsPerUnit / std::max(radius, 1e-9);
    anchor = frame.ToPixel(curve.LabelPosition.X * (1.0 + push), curve.LabelPosition.Y * (1.0 + push));
    svg.Text({anchor.X, anchor.Y + font_size * 0.35}, curve.Label, font_size, theme.MutedText, TextAnchor::MIDDLE);
}

void DrawSmithGrid(SvgWriter &svg, const SmithFrame &frame, const ExportTheme &theme, const double scale) {
    svg.Line(frame.ToPixel(-1.0, 0.0), frame.ToPixel(1.0, 0.0), theme.Border, scale);
    for (const SmithCurve &curve : BuildSmithGrid(SMITH_CURVE_SEGMENTS)) {
        const bool is_outer = curve.Label.empty();
        svg.Polyline(ToPixels(curve.Points, frame), theme.Border, (is_outer ? 1.6 : 1.0) * scale);
        DrawSmithLabel(svg, curve, frame, theme, scale);
    }
}

void DrawSmithTraces(SvgWriter &svg,
                     const ExportSmith &smith,
                     const SmithFrame &frame,
                     const ExportStyle &style,
                     const double scale) {
    for (const ExportSmithTrace &trace : smith.Traces) {
        const ExportColor color = style.Dark ? trace.Color : AdjustColorForPrint(trace.Color);
        std::vector<SvgPoint> run;
        for (const std::complex<double> value : trace.Values) {
            if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
                svg.Polyline(run, color, LINE_WIDTH * scale);
                run.clear();
                continue;
            }
            run.push_back(frame.ToPixel(value.real(), value.imag()));
        }
        svg.Polyline(run, color, LINE_WIDTH * scale);
        // The first frequency is marked with a dot, so the direction the curve runs can be told
        if (!trace.Values.empty() && std::isfinite(std::abs(trace.Values.front()))) {
            svg.FilledCircle(frame.ToPixel(trace.Values.front().real(), trace.Values.front().imag()),
                             SMITH_MARKER_RADIUS * scale,
                             color);
        }
    }
}

/**
 * @brief   The boundary of a stability circle is dashed, which tells it from the solid traces.
 */
std::string CircleDash(const double scale) {
    return std::format("{} {}", FormatCoordinate(DASH_LENGTH * scale), FormatCoordinate(DASH_GAP * scale));
}

/**
 * @brief   Draws the stability circles: the hatching of the unstable side under the traces, and the boundary with it.
 */
void DrawSmithCircles(SvgWriter &svg,
                      const ExportSmith &smith,
                      const SmithFrame &frame,
                      const ExportStyle &style,
                      const double scale) {
    for (const ExportSmithCircle &circle : smith.Circles) {
        const ExportColor color = style.Dark ? circle.Color : AdjustColorForPrint(circle.Color);
        for (const ExportSmithStroke &stroke : circle.Hatch) {
            svg.Line(frame.ToPixel(stroke.From.real(), stroke.From.imag()),
                     frame.ToPixel(stroke.To.real(), stroke.To.imag()),
                     color,
                     HATCH_WIDTH * scale,
                     HATCH_OPACITY);
        }
        for (const std::vector<std::complex<double>> &piece : circle.Boundary) {
            std::vector<SvgPoint> pixels;
            pixels.reserve(piece.size());
            for (const std::complex<double> point : piece) {
                pixels.push_back(frame.ToPixel(point.real(), point.imag()));
            }
            svg.Polyline(pixels, color, LINE_WIDTH * scale, CircleDash(scale));
        }
    }
}

/**
 * @brief   Draws the contours of a load-pull, solid or dashed, and the dots of the points it marks over them.
 */
void DrawSmithContours(SvgWriter &svg,
                       const ExportSmith &smith,
                       const SmithFrame &frame,
                       const ExportStyle &style,
                       const double scale) {
    for (const ExportSmithContour &contour : smith.Contours) {
        const ExportColor color = style.Dark ? contour.Color : AdjustColorForPrint(contour.Color);
        for (const std::vector<std::complex<double>> &piece : contour.Pieces) {
            std::vector<SvgPoint> pixels;
            pixels.reserve(piece.size());
            for (const std::complex<double> point : piece) {
                pixels.push_back(frame.ToPixel(point.real(), point.imag()));
            }
            svg.Polyline(pixels, color, LINE_WIDTH * scale, contour.Dashed ? CircleDash(scale) : "");
        }
    }
    for (const ExportSmithMarker &marker : smith.Markers) {
        const ExportColor color = style.Dark ? marker.Color : AdjustColorForPrint(marker.Color);
        svg.FilledCircle(frame.ToPixel(marker.Point.real(), marker.Point.imag()), SMITH_MARKER_RADIUS * scale, color);
    }
}

/**
 * @brief   The circles that are drawn, which are the ones with a boundary; the others are only in the table.
 */
bool IsCircleDrawn(const ExportSmithCircle &circle) {
    return !circle.Boundary.empty();
}

double GetLegendEntryWidth(const std::string &name, const double scale) {
    return (LEGEND_SAMPLE + 6.0) * scale + EstimateTextWidth(name, LEGEND_FONT * scale) + LEGEND_SPACING * scale;
}

double GetSmithLegendWidth(const ExportSmith &smith, const double scale) {
    double legend_width = 0.0;
    for (const ExportSmithTrace &trace : smith.Traces) {
        legend_width += GetLegendEntryWidth(trace.Name, scale);
    }
    for (const ExportSmithCircle &circle : smith.Circles) {
        legend_width += IsCircleDrawn(circle) ? GetLegendEntryWidth(circle.Name, scale) : 0.0;
    }
    for (const ExportSmithContour &contour : smith.Contours) {
        legend_width += GetLegendEntryWidth(contour.Name, scale);
    }
    for (const ExportSmithMarker &marker : smith.Markers) {
        legend_width += GetLegendEntryWidth(marker.Name, scale);
    }
    return legend_width;
}

void DrawSmithLegend(SvgWriter &svg,
                     const ExportSmith &smith,
                     const double baseline,
                     const double right,
                     const ExportStyle &style,
                     const ExportTheme &theme,
                     const double scale) {
    double x = right - GetSmithLegendWidth(smith, scale) + LEGEND_SPACING * scale;
    for (const ExportSmithTrace &trace : smith.Traces) {
        const ExportColor color = style.Dark ? trace.Color : AdjustColorForPrint(trace.Color);
        svg.Polyline({{x, baseline}, {x + LEGEND_SAMPLE * scale, baseline}}, color, LINE_WIDTH * scale);
        svg.Text({x + (LEGEND_SAMPLE + 6.0) * scale, baseline + LEGEND_FONT * scale * 0.35},
                 trace.Name,
                 LEGEND_FONT * scale,
                 theme.Text,
                 TextAnchor::START);
        x += GetLegendEntryWidth(trace.Name, scale);
    }
    for (const ExportSmithCircle &circle : smith.Circles) {
        if (!IsCircleDrawn(circle)) {
            continue;
        }
        const ExportColor color = style.Dark ? circle.Color : AdjustColorForPrint(circle.Color);
        svg.Polyline({{x, baseline}, {x + LEGEND_SAMPLE * scale, baseline}},
                     color,
                     LINE_WIDTH * scale,
                     CircleDash(scale));
        svg.Text({x + (LEGEND_SAMPLE + 6.0) * scale, baseline + LEGEND_FONT * scale * 0.35},
                 circle.Name,
                 LEGEND_FONT * scale,
                 theme.Text,
                 TextAnchor::START);
        x += GetLegendEntryWidth(circle.Name, scale);
    }
    for (const ExportSmithContour &contour : smith.Contours) {
        const ExportColor color = style.Dark ? contour.Color : AdjustColorForPrint(contour.Color);
        svg.Polyline({{x, baseline}, {x + LEGEND_SAMPLE * scale, baseline}},
                     color,
                     LINE_WIDTH * scale,
                     contour.Dashed ? CircleDash(scale) : "");
        svg.Text({x + (LEGEND_SAMPLE + 6.0) * scale, baseline + LEGEND_FONT * scale * 0.35},
                 contour.Name,
                 LEGEND_FONT * scale,
                 theme.Text,
                 TextAnchor::START);
        x += GetLegendEntryWidth(contour.Name, scale);
    }
    for (const ExportSmithMarker &marker : smith.Markers) {
        const ExportColor color = style.Dark ? marker.Color : AdjustColorForPrint(marker.Color);
        svg.FilledCircle({x + LEGEND_SAMPLE * scale / 2.0, baseline}, SMITH_MARKER_RADIUS * scale, color);
        svg.Text({x + (LEGEND_SAMPLE + 6.0) * scale, baseline + LEGEND_FONT * scale * 0.35},
                 marker.Name,
                 LEGEND_FONT * scale,
                 theme.Text,
                 TextAnchor::START);
        x += GetLegendEntryWidth(marker.Name, scale);
    }
}

} // namespace

/**
 * @brief   Draws the chart in the largest square the image leaves under its header, with room around it for the labels
 *          of the reactance arcs.
 * @param[in] smith  Reflection traces, stability circles, contours, marked points and title to plot.
 * @param[in] style  Image dimensions and dark or print theme.
 * @return  The complete SVG document, or an error message when the chart has nothing to draw or the image is too small
 *          for it.
 */
std::expected<std::string, std::string> RenderSmith(const ExportSmith &smith, const ExportStyle &style) {
    if (smith.Traces.empty() && smith.Circles.empty() && smith.Contours.empty() && smith.Markers.empty()) {
        return std::unexpected("There is nothing to export");
    }
    const auto width = static_cast<double>(style.Width);
    const auto height = static_cast<double>(style.Height);
    const double scale = std::clamp(std::min(width / DESIGN_WIDTH, height / DESIGN_HEIGHT), MIN_SCALE, MAX_SCALE);
    const double outer = OUTER_MARGIN * scale;
    const double header = std::max(smith.Title.empty() ? 0.0 : TITLE_FONT * scale * 1.6, LEGEND_FONT * scale * 1.6);
    const double room = SMITH_LABEL_FONT * scale * SMITH_LABEL_ROOM;
    const double side = std::min(width - 2.0 * (outer + room), height - 2.0 * outer - header - 2.0 * room);
    if (side < MIN_PLOT_SIZE * scale) {
        return std::unexpected("The image is too small for the Smith chart");
    }
    const ExportTheme &theme = style.Dark ? DARK_THEME : LIGHT_THEME;
    const double extent = FindSmithExtent(smith);
    const SmithFrame frame{.Center = {width / 2.0, outer + header + room + side / 2.0},
                           .PixelsPerUnit = side / 2.0 / extent};
    SvgWriter svg;
    DrawSmithGrid(svg, frame, theme, scale);
    svg.BeginClip({frame.Center.X - side / 2.0 - room, frame.Center.Y - side / 2.0 - room},
                  side + 2.0 * room,
                  side + 2.0 * room);
    DrawSmithCircles(svg, smith, frame, style, scale);
    DrawSmithContours(svg, smith, frame, style, scale);
    DrawSmithTraces(svg, smith, frame, style, scale);
    svg.EndClip();
    if (!smith.Title.empty()) {
        svg.Text({outer, outer + TITLE_FONT * scale * 1.1},
                 smith.Title,
                 TITLE_FONT * scale,
                 theme.Text,
                 TextAnchor::START);
    }
    DrawSmithLegend(svg, smith, outer + header / 2.0, width - outer, style, theme, scale);
    return svg.Finish({0.0, 0.0}, width, height, theme.Background);
}

} // namespace GUI
