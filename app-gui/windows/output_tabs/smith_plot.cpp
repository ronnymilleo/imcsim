/**
 * @file    smith_plot.cpp
 * @brief   What the Smith charts of the Output window share: the grid drawn in an ImPlot plot, equal axes that fit the
 *          whole chart, and a refit when the room for the chart changes size.
 */

#include "windows/output_tabs/smith_plot.h"

#include "implot.h"
#include "plots/smith_chart.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <utility>
#include <vector>

namespace GUI {

namespace {

constexpr float GRID_ALPHA = 0.35f;
constexpr float OUTER_CIRCLE_ALPHA = 0.7f;
/// Distance, in pixels, of a label of the grid from the point it names.
constexpr float LABEL_OFFSET = 10.0f;
/// Room taken by the axis labels beside and under the chart, in font sizes, which the fit leaves out.
constexpr float PLOT_SIDE_MARGIN = 3.0f;
constexpr float PLOT_BOTTOM_MARGIN = 5.0f;

/**
 * @struct  GridLine
 * @brief   A curve of the Smith grid as the arrays ImPlot reads.
 */
struct GridLine {
    std::vector<double> Xs;
    std::vector<double> Ys;
    SmithCurve Curve;
};

/**
 * @brief   The grid never changes, so its curves are made once.
 */
const std::vector<GridLine> &GetGridLines() {
    static const std::vector<GridLine> lines = [] {
        std::vector<GridLine> built;
        for (SmithCurve &curve : BuildSmithGrid(SMITH_CURVE_SEGMENTS)) {
            GridLine line;
            for (const SmithPoint &point : curve.Points) {
                line.Xs.push_back(point.X);
                line.Ys.push_back(point.Y);
            }
            line.Curve = std::move(curve);
            built.push_back(std::move(line));
        }
        return built;
    }();
    return lines;
}

} // namespace

/**
 * @brief   Tells whether the room for the chart changed size since its axes were last fitted, and keeps the new size.
 * @param[in] room  The room the chart gets this frame, in pixels.
 * @return  True when either side changed by more than a pixel.
 */
bool SmithFit::TakeResized(const ImVec2 room) {
    const bool is_resized = std::abs(room.x - m_FittedWidth) > 1.0f || std::abs(room.y - m_FittedHeight) > 1.0f;
    if (is_resized) {
        m_FittedWidth = room.x;
        m_FittedHeight = room.y;
    }
    return is_resized;
}

/**
 * @brief   The width of the room for the chart over its height, less the axis labels.
 * @param[in] room  The room the chart gets, in pixels.
 * @return  The aspect of the plot area, at least a pixel each way.
 */
double GetSmithChartAspect(const ImVec2 room) {
    const float font_size = ImGui::GetFontSize();
    return std::max(room.x - font_size * PLOT_SIDE_MARGIN, 1.0f)
         / std::max(room.y - font_size * PLOT_BOTTOM_MARGIN, 1.0f);
}

/**
 * @brief   Equal axes that show the whole chart and every curve: the shorter side shows the extent and the longer one
 *          shows more.
 * @param[in] extent      Half the side of the square the chart and the curves fit in.
 * @param[in] aspect      Width of the room over its height.
 * @param[in] is_fitting  Whether the axes fit this frame; otherwise they keep the user's zoom.
 */
void SetupSmithAxes(const double extent, const double aspect, const bool is_fitting) {
    constexpr ImPlotAxisFlags AXIS_FLAGS = ImPlotAxisFlags_NoGridLines;
    ImPlot::SetupAxes("Real", "Imaginary", AXIS_FLAGS, AXIS_FLAGS);
    ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_NoButtons);
    const ImPlotCond condition = is_fitting ? ImPlotCond_Always : ImPlotCond_Once;
    const double half_width = extent * std::max(1.0, aspect);
    ImPlot::SetupAxisLimits(ImAxis_X1, -half_width, half_width, condition);
    ImPlot::SetupAxisLimits(ImAxis_Y1, -extent, extent, condition);
}

/**
 * @brief   Draws the grid of normalized resistance and reactance, the real axis and the labels of the curves into the
 *          plot being built.
 */
void PlotSmithGrid() {
    const std::vector<GridLine> &lines = GetGridLines();
    for (std::size_t index = 0; index < lines.size(); ++index) {
        ImPlotSpec spec;
        spec.LineColor = ImVec4(0.55f, 0.55f, 0.55f, index == 0 ? OUTER_CIRCLE_ALPHA : GRID_ALPHA);
        spec.LineWeight = 1.0f;
        ImPlot::PlotLine(std::format("##smith_grid_{}", index).c_str(),
                         lines[index].Xs.data(),
                         lines[index].Ys.data(),
                         static_cast<int>(lines[index].Xs.size()),
                         spec);
    }
    const std::array<double, 2> real_axis_xs = {-1.0, 1.0};
    const std::array<double, 2> real_axis_ys = {0.0, 0.0};
    ImPlotSpec axis_spec;
    axis_spec.LineColor = ImVec4(0.55f, 0.55f, 0.55f, GRID_ALPHA);
    ImPlot::PlotLine("##smith_real_axis", real_axis_xs.data(), real_axis_ys.data(), 2, axis_spec);
    for (const GridLine &line : lines) {
        if (line.Curve.Label.empty()) {
            continue;
        }
        // A resistance label sits just above the axis where its circle crosses it; a reactance label sits outside the
        // outer circle, along the radius
        ImVec2 offset(0.0f, -LABEL_OFFSET);
        if (!line.Curve.IsResistance) {
            const auto radius = static_cast<float>(std::hypot(line.Curve.LabelPosition.X, line.Curve.LabelPosition.Y));
            offset = ImVec2(static_cast<float>(line.Curve.LabelPosition.X) / radius * LABEL_OFFSET,
                            -static_cast<float>(line.Curve.LabelPosition.Y) / radius * LABEL_OFFSET);
        }
        ImPlot::PlotText(line.Curve.Label.c_str(), line.Curve.LabelPosition.X, line.Curve.LabelPosition.Y, offset);
    }
}

} // namespace GUI
