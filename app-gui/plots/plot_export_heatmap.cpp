/**
 * @file    plot_export_heatmap.cpp
 * @brief   Draws a two-dimensional heat map with a Viridis scale bar as an SVG image for the plot export.
 */

#include "plots/plot_export_heatmap.h"

#include "plots/plot_export_style.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GUI {

namespace {

/// Matches ImPlotColormap_Viridis key stops from lowest to highest value.
constexpr std::array<ExportColor, 11> VIRIDIS_STOPS = {{
    {68, 1, 84},
    {72, 36, 117},
    {65, 68, 135},
    {53, 95, 141},
    {42, 120, 142},
    {33, 145, 140},
    {34, 168, 132},
    {68, 191, 112},
    {122, 209, 81},
    {189, 223, 38},
    {253, 231, 37},
}};

constexpr int COLORBAR_SEGMENTS = 64;
constexpr double COLORBAR_WIDTH = 24.0;
constexpr double COLORBAR_GAP = 18.0;
constexpr double AXIS_TICK_PAD = 6.0;
constexpr double AXIS_NAME_PAD = 10.0;
constexpr double LABEL_SPACING_PAD = 10.0;

/**
 * @struct  ValueBounds
 * @brief   Finite minimum and maximum cell values, or a default unit range when all cells are NaN.
 */
struct ValueBounds {
    double Minimum = 0.0;
    double Maximum = 1.0;
};

/**
 * @struct  HeatmapLayout
 * @brief   Pixel geometry and preformatted tick labels for the heat map grid, axes, and Viridis scale bar.
 */
struct HeatmapLayout {
    double Scale = 1.0;
    double GridLeft = 0.0;
    double GridTop = 0.0;
    double GridWidth = 0.0;
    double GridHeight = 0.0;
    double ColorbarLeft = 0.0;
    double ColorbarWidth = 0.0;
    double ColorbarUnitX = 0.0;
    double LeftAxisNameX = 0.0;
    double BottomAxisNameY = 0.0;
    double TitleY = 0.0;
    std::vector<std::string> RowLabels;
    std::vector<std::string> ColLabels;
    std::array<std::string, 3> ScaleLabels;
    ValueBounds Bounds;
};

ExportColor SampleViridis(const double t) {
    const double clamped = std::clamp(t, 0.0, 1.0);
    const double position = clamped * static_cast<double>(VIRIDIS_STOPS.size() - 1);
    const std::size_t index = std::min(static_cast<std::size_t>(position), VIRIDIS_STOPS.size() - 2);
    const double fraction = position - static_cast<double>(index);
    const ExportColor low = VIRIDIS_STOPS[index];
    const ExportColor high = VIRIDIS_STOPS[index + 1];
    const auto lerp = [fraction](const std::uint8_t a, const std::uint8_t b) {
        return static_cast<std::uint8_t>(std::clamp(std::lround(a + (b - a) * fraction), 0L, 255L));
    };
    return {lerp(low.Red, high.Red), lerp(low.Green, high.Green), lerp(low.Blue, high.Blue)};
}

ValueBounds FindValueBounds(const std::vector<double> &cells) {
    double minimum = std::numeric_limits<double>::max();
    double maximum = std::numeric_limits<double>::lowest();
    for (const double cell : cells) {
        if (!std::isfinite(cell)) {
            continue;
        }
        minimum = std::min(minimum, cell);
        maximum = std::max(maximum, cell);
    }
    if (minimum > maximum) {
        return {};
    }
    return {.Minimum = minimum, .Maximum = maximum};
}

std::string FormatHeatmapAxisValue(const double value, const std::string_view unit) {
    if (unit.empty()) {
        return std::format("{:.4g}", value);
    }
    return std::format("{}{}", Core::FormatValue(value), unit);
}

std::string FormatScaleLabel(const double value, const double span) {
    if ((span >= 1.0 || (span == 0.0 && (value == 0.0 || std::abs(value) >= 0.1))) && std::abs(value) < 1e5) {
        return Core::FormatFixed(value, 1);
    }
    const std::string text = std::format("{:.4g}", value);
    return text == "-0" ? "0" : text;
}

std::vector<std::string> FormatAxisLabels(const std::vector<double> &values, const std::string_view unit) {
    std::vector<std::string> labels;
    labels.reserve(values.size());
    for (const double value : values) {
        labels.push_back(FormatHeatmapAxisValue(value, unit));
    }
    return labels;
}

double MaxLabelWidth(const std::vector<std::string> &labels, const double font_size) {
    double widest = 0.0;
    for (const std::string &label : labels) {
        widest = std::max(widest, EstimateTextWidth(label, font_size));
    }
    return widest;
}

std::vector<std::size_t> SampleIndices(const std::size_t count, const double cell_size, const double min_spacing) {
    std::vector<std::size_t> indices;
    if (count == 0) {
        return indices;
    }
    const auto stride =
        std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(min_spacing / std::max(cell_size, 1e-6))));
    for (std::size_t index = 0; index < count; index += stride) {
        indices.push_back(index);
    }
    if (indices.back() != count - 1 && static_cast<double>(count - 1 - indices.back()) * cell_size >= min_spacing) {
        indices.push_back(count - 1);
    }
    return indices;
}

HeatmapLayout LayOutHeatmap(const ExportHeatmap &heatmap, const ExportStyle &style) {
    const auto width = static_cast<double>(style.Width);
    const auto height = static_cast<double>(style.Height);
    const double scale = std::clamp(std::min(width / DESIGN_WIDTH, height / DESIGN_HEIGHT), MIN_SCALE, MAX_SCALE);
    const double outer = OUTER_MARGIN * scale;
    const double tick_font = TICK_FONT * scale;
    const double axis_font = AXIS_NAME_FONT * scale;
    const double title_font = TITLE_FONT * scale;

    HeatmapLayout layout;
    layout.Scale = scale;
    layout.RowLabels = FormatAxisLabels(heatmap.RowValues, heatmap.RowUnit);
    layout.ColLabels = FormatAxisLabels(heatmap.ColValues, heatmap.ColUnit);
    layout.Bounds = FindValueBounds(heatmap.Cells);
    const double span = layout.Bounds.Maximum - layout.Bounds.Minimum;
    layout.ScaleLabels = {FormatScaleLabel(layout.Bounds.Minimum, span),
                          FormatScaleLabel(0.5 * (layout.Bounds.Minimum + layout.Bounds.Maximum), span),
                          FormatScaleLabel(layout.Bounds.Maximum, span)};

    const double row_label_width = MaxLabelWidth(layout.RowLabels, tick_font);
    const double row_title_room = heatmap.RowParameter.empty() ? 0.0 : axis_font * 1.4 + AXIS_NAME_PAD * scale;
    const double left_room = outer + row_title_room + row_label_width + (TICK_LENGTH + AXIS_TICK_PAD) * scale;

    const double scale_label_width =
        MaxLabelWidth({layout.ScaleLabels[0], layout.ScaleLabels[1], layout.ScaleLabels[2]}, tick_font);
    const double unit_room = heatmap.ValueUnit.empty() ? 0.0 : axis_font * 1.4 + AXIS_NAME_PAD * scale;
    const double colorbar_width = COLORBAR_WIDTH * scale;
    const double colorbar_gap = COLORBAR_GAP * scale;
    const double right_room =
        colorbar_gap + colorbar_width + (TICK_LENGTH + AXIS_TICK_PAD) * scale + scale_label_width + unit_room + outer;

    const double header_height = heatmap.Title.empty() ? 0.0 : title_font * 1.6 + 6.0 * scale;
    const double col_title_room = heatmap.ColParameter.empty() ? 0.0 : axis_font * 1.6;
    const double bottom_room = (TICK_LENGTH + TICK_GAP) * scale + tick_font * 1.2 + col_title_room + outer;

    layout.GridLeft = left_room;
    layout.GridTop = outer + header_height;
    layout.GridWidth = width - left_room - right_room;
    layout.GridHeight = height - layout.GridTop - bottom_room;
    layout.ColorbarLeft = layout.GridLeft + layout.GridWidth + colorbar_gap;
    layout.ColorbarWidth = colorbar_width;
    layout.ColorbarUnitX = layout.ColorbarLeft + colorbar_width + (TICK_LENGTH + AXIS_TICK_PAD) * scale
                         + scale_label_width + AXIS_NAME_PAD * scale + axis_font * 0.6;
    layout.LeftAxisNameX = outer + axis_font * 0.9;
    layout.BottomAxisNameY =
        layout.GridTop + layout.GridHeight + (TICK_LENGTH + TICK_GAP) * scale + tick_font * 1.2 + axis_font * 1.1;
    layout.TitleY = outer + title_font * 1.1;
    return layout;
}

void DrawHeatmapCells(SvgWriter &svg, const ExportHeatmap &heatmap, const HeatmapLayout &layout) {
    const std::size_t rows = heatmap.RowValues.size();
    const std::size_t cols = heatmap.ColValues.size();
    const double cell_width = layout.GridWidth / static_cast<double>(cols);
    const double cell_height = layout.GridHeight / static_cast<double>(rows);
    const double span = layout.Bounds.Maximum - layout.Bounds.Minimum;
    for (std::size_t row = 0; row < rows; ++row) {
        const double y0 = layout.GridTop + static_cast<double>(row) * cell_height;
        const double y1 = layout.GridTop + static_cast<double>(row + 1) * cell_height;
        for (std::size_t col = 0; col < cols; ++col) {
            const double value = heatmap.Cells[row * cols + col];
            if (!std::isfinite(value)) {
                continue;
            }
            const double normalized = span > 0.0 ? (value - layout.Bounds.Minimum) / span : 0.5;
            const double x0 = layout.GridLeft + static_cast<double>(col) * cell_width;
            const double x1 = layout.GridLeft + static_cast<double>(col + 1) * cell_width;
            svg.Rectangle({x0, y0}, x1 - x0, y1 - y0, SampleViridis(normalized));
        }
    }
}

void DrawHeatmapXAxis(SvgWriter &svg,
                      const ExportHeatmap &heatmap,
                      const HeatmapLayout &layout,
                      const ExportTheme &theme) {
    const double scale = layout.Scale;
    const double tick_font = TICK_FONT * scale;
    const double cell_width = layout.GridWidth / static_cast<double>(heatmap.ColValues.size());
    const double min_spacing = MaxLabelWidth(layout.ColLabels, tick_font) + LABEL_SPACING_PAD * scale;
    const double bottom = layout.GridTop + layout.GridHeight;
    for (const std::size_t col : SampleIndices(heatmap.ColValues.size(), cell_width, min_spacing)) {
        const double x = layout.GridLeft + (static_cast<double>(col) + 0.5) * cell_width;
        svg.Line({x, bottom}, {x, bottom + TICK_LENGTH * scale}, theme.MutedText, scale);
        svg.Text({x, bottom + (TICK_LENGTH + TICK_GAP) * scale + tick_font * 0.8},
                 layout.ColLabels[col],
                 tick_font,
                 theme.MutedText,
                 TextAnchor::MIDDLE);
    }
    if (!heatmap.ColParameter.empty()) {
        svg.Text({layout.GridLeft + layout.GridWidth / 2.0, layout.BottomAxisNameY},
                 heatmap.ColParameter,
                 AXIS_NAME_FONT * scale,
                 theme.MutedText,
                 TextAnchor::MIDDLE);
    }
}

void DrawHeatmapYAxis(SvgWriter &svg,
                      const ExportHeatmap &heatmap,
                      const HeatmapLayout &layout,
                      const ExportTheme &theme) {
    const double scale = layout.Scale;
    const double tick_font = TICK_FONT * scale;
    const double cell_height = layout.GridHeight / static_cast<double>(heatmap.RowValues.size());
    const double min_spacing = tick_font * 1.4;
    for (const std::size_t row : SampleIndices(heatmap.RowValues.size(), cell_height, min_spacing)) {
        const double y = layout.GridTop + (static_cast<double>(row) + 0.5) * cell_height;
        svg.Line({layout.GridLeft, y}, {layout.GridLeft - TICK_LENGTH * scale, y}, theme.MutedText, scale);
        svg.Text({layout.GridLeft - (TICK_LENGTH + AXIS_TICK_PAD) * scale, y + tick_font * 0.35},
                 layout.RowLabels[row],
                 tick_font,
                 theme.MutedText,
                 TextAnchor::END);
    }
    if (!heatmap.RowParameter.empty()) {
        svg.Text({layout.LeftAxisNameX, layout.GridTop + layout.GridHeight / 2.0},
                 heatmap.RowParameter,
                 AXIS_NAME_FONT * scale,
                 theme.MutedText,
                 TextAnchor::MIDDLE,
                 true);
    }
}

void DrawColorbar(SvgWriter &svg, const ExportHeatmap &heatmap, const HeatmapLayout &layout, const ExportTheme &theme) {
    const double scale = layout.Scale;
    const double segment_height = layout.GridHeight / static_cast<double>(COLORBAR_SEGMENTS);
    for (int segment = 0; segment < COLORBAR_SEGMENTS; ++segment) {
        const double y0 = layout.GridTop + static_cast<double>(segment) * segment_height;
        const double y1 = layout.GridTop + static_cast<double>(segment + 1) * segment_height;
        const double t = 1.0 - (static_cast<double>(segment) + 0.5) / static_cast<double>(COLORBAR_SEGMENTS);
        svg.Rectangle({layout.ColorbarLeft, y0}, layout.ColorbarWidth, y1 - y0, SampleViridis(t));
    }
    const double bar_right = layout.ColorbarLeft + layout.ColorbarWidth;
    const double bar_bottom = layout.GridTop + layout.GridHeight;
    svg.Polyline({{layout.ColorbarLeft, layout.GridTop},
                  {bar_right, layout.GridTop},
                  {bar_right, bar_bottom},
                  {layout.ColorbarLeft, bar_bottom}},
                 theme.Border,
                 scale,
                 "",
                 true);

    const double tick_font = TICK_FONT * scale;
    const std::array<double, 3> tick_ys = {bar_bottom, layout.GridTop + layout.GridHeight / 2.0, layout.GridTop};
    for (std::size_t index = 0; index < tick_ys.size(); ++index) {
        const double y = tick_ys[index];
        svg.Line({bar_right, y}, {bar_right + TICK_LENGTH * scale, y}, theme.MutedText, scale);
        svg.Text({bar_right + (TICK_LENGTH + AXIS_TICK_PAD) * scale, y + tick_font * 0.35},
                 layout.ScaleLabels[index],
                 tick_font,
                 theme.MutedText,
                 TextAnchor::START);
    }
    if (!heatmap.ValueUnit.empty()) {
        svg.Text({layout.ColorbarUnitX, layout.GridTop + layout.GridHeight / 2.0},
                 heatmap.ValueUnit,
                 AXIS_NAME_FONT * scale,
                 theme.MutedText,
                 TextAnchor::MIDDLE,
                 true);
    }
}

} // namespace

/**
 * @brief   Renders a heat map grid, subsampled physical axes, and a Viridis scale bar into an SVG document.
 * @param[in] heatmap  Heat map rows, columns, cell matrix, and axis/value labels.
 * @param[in] style    Image dimensions and dark or light print theme.
 * @return  The complete SVG document, or an error message when the grid is empty, mismatched, or too small.
 */
std::expected<std::string, std::string> RenderHeatmap(const ExportHeatmap &heatmap, const ExportStyle &style) {
    if (style.Width < MIN_EXPORT_SIZE || style.Height < MIN_EXPORT_SIZE || style.Width > MAX_EXPORT_SIZE
        || style.Height > MAX_EXPORT_SIZE) {
        return std::unexpected(
            std::format("Width and height must be between {} and {} pixels", MIN_EXPORT_SIZE, MAX_EXPORT_SIZE));
    }
    if (heatmap.RowValues.empty() || heatmap.ColValues.empty()) {
        return std::unexpected("The heat map has no cells to export");
    }
    if (heatmap.Cells.size() != heatmap.RowValues.size() * heatmap.ColValues.size()) {
        return std::unexpected("Heat map cell count does not match its row and column dimensions");
    }

    const HeatmapLayout layout = LayOutHeatmap(heatmap, style);
    if (layout.GridWidth < MIN_PLOT_SIZE * layout.Scale || layout.GridHeight < MIN_PLOT_SIZE * layout.Scale) {
        return std::unexpected("The image is too small for the heat map");
    }

    const ExportTheme &theme = style.Dark ? DARK_THEME : LIGHT_THEME;
    SvgWriter svg;
    svg.Rectangle({layout.GridLeft, layout.GridTop}, layout.GridWidth, layout.GridHeight, theme.PlotBackground);
    DrawHeatmapCells(svg, heatmap, layout);
    const double grid_right = layout.GridLeft + layout.GridWidth;
    const double grid_bottom = layout.GridTop + layout.GridHeight;
    svg.Polyline({{layout.GridLeft, layout.GridTop},
                  {grid_right, layout.GridTop},
                  {grid_right, grid_bottom},
                  {layout.GridLeft, grid_bottom}},
                 theme.Border,
                 layout.Scale,
                 "",
                 true);
    DrawHeatmapXAxis(svg, heatmap, layout, theme);
    DrawHeatmapYAxis(svg, heatmap, layout, theme);
    DrawColorbar(svg, heatmap, layout, theme);
    if (!heatmap.Title.empty()) {
        svg.Text({layout.GridLeft, layout.TitleY},
                 heatmap.Title,
                 TITLE_FONT * layout.Scale,
                 theme.Text,
                 TextAnchor::START);
    }
    return svg.Finish({0.0, 0.0},
                      static_cast<double>(style.Width),
                      static_cast<double>(style.Height),
                      theme.Background);
}

/**
 * @brief   Packs a sliced AC heat map grid into an ExportFigure for SVG and CSV export.
 * @param[in] grid         Heat map grid with row/column parameters, axis values, and row-major cells.
 * @param[in] trace_name   Label of the colored voltage or current trace, such as "V(OUT)" or "I(R1)".
 * @param[in] quantity     Whether the cells represent magnitude in decibels or phase in degrees.
 * @param[in] slice_label  Fixed third-dimension label for 3-D slices, or empty for 2-D stepped runs.
 * @return  Export figure carrying Heatmap.
 */
ExportFigure BuildHeatmapExportFigure(const HeatmapGrid &grid,
                                      const std::string_view trace_name,
                                      const HeatmapQuantity quantity,
                                      const std::string_view slice_label) {
    const std::string value_label = quantity == HeatmapQuantity::MAGNITUDE ? "Gain (dB)" : "Phase (deg)";
    const std::string value_unit = quantity == HeatmapQuantity::MAGNITUDE ? "dB" : "deg";
    const std::string base_title = std::format("{} \u2014 {}", trace_name, value_label);
    ExportHeatmap heatmap;
    heatmap.Title = slice_label.empty() ? base_title : std::format("{} ({})", base_title, slice_label);
    heatmap.ColParameter = grid.ColParameter;
    heatmap.ColUnit = grid.ColUnit;
    heatmap.ColValues = grid.ColValues;
    heatmap.RowParameter = grid.RowParameter;
    heatmap.RowUnit = grid.RowUnit;
    heatmap.RowValues = grid.RowValues;
    heatmap.ValueLabel = value_label;
    heatmap.ValueUnit = value_unit;
    heatmap.Cells = grid.Cells;
    ExportFigure figure;
    figure.Heatmap = std::move(heatmap);
    return figure;
}

} // namespace GUI
