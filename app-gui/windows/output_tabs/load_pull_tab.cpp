/**
 * @file    load_pull_tab.cpp
 * @brief   The load-pull view of the Harmonic balance tab: the contours of output power and efficiency and the optimum
 *          loads on a Smith chart, with the reading of the load under the pointer.
 */

#include "windows/output_tabs/load_pull_tab.h"

#include "base/theme.h"
#include "imgui.h"
#include "implot.h"
#include "plots/load_pull_view.h"
#include "spice/spice_value.h"
#include "windows/output_tabs/s_parameter_widgets.h"
#include <array>
#include <cmath>
#include <complex>
#include <format>
#include <optional>
#include <string>
#include <utility>

namespace GUI {

namespace {

/// How near the pointer must be to a load, in pixels, to read it.
constexpr float HOVER_DISTANCE = 16.0f;
/// Radius, in pixels, of the ring around the load being read.
constexpr float READING_RING_RADIUS = 7.0f;
/// Size, in pixels, of the dots of the loads solved and of the optimum loads.
constexpr float LOAD_MARKER_SIZE = 1.5f;
constexpr float OPTIMUM_MARKER_SIZE = 6.0f;
constexpr float LOAD_MARKER_ALPHA = 0.5f;
constexpr int POWER_DECIMALS = 2;
constexpr std::array<LoadPullQuantity, 2> QUANTITIES = {LoadPullQuantity::OUTPUT_POWER, LoadPullQuantity::EFFICIENCY};

/**
 * @brief   A small dot at every load solved, so the grid and its gaps show.
 */
void PlotLoads(const Core::LoadPull &result) {
    std::vector<double> xs;
    std::vector<double> ys;
    for (const Core::LoadPullPoint &point : result.Points) {
        xs.push_back(point.LoadReflection.real());
        ys.push_back(point.LoadReflection.imag());
    }
    ImPlotSpec spec;
    spec.Marker = ImPlotMarker_Circle;
    spec.MarkerSize = LOAD_MARKER_SIZE;
    spec.MarkerFillColor = ImVec4(0.6f, 0.6f, 0.6f, LOAD_MARKER_ALPHA);
    spec.MarkerLineColor = spec.MarkerFillColor;
    spec.Flags = ImPlotItemFlags_NoLegend;
    ImPlot::PlotScatter("##loads", xs.data(), ys.data(), static_cast<int>(xs.size()), spec);
}

/**
 * @brief   A dot at the load with the most output power and at the one with the most efficiency.
 */
void PlotOptima(const Core::LoadPull &result) {
    for (const LoadPullQuantity quantity : QUANTITIES) {
        const std::optional<std::size_t> optimum = FindLoadPullOptimum(result, quantity);
        if (!optimum) {
            continue;
        }
        const double x = result.Points[*optimum].LoadReflection.real();
        const double y = result.Points[*optimum].LoadReflection.imag();
        ImPlotSpec spec;
        spec.Marker = quantity == LoadPullQuantity::EFFICIENCY ? ImPlotMarker_Diamond : ImPlotMarker_Circle;
        spec.MarkerSize = OPTIMUM_MARKER_SIZE;
        spec.MarkerFillColor = ToImVec4(GetLoadPullColor(quantity));
        spec.MarkerLineColor = spec.MarkerFillColor;
        spec.Flags = ImPlotItemFlags_NoFit;
        ImPlot::PlotScatter(NameLoadPullOptimum(quantity).c_str(), &x, &y, 1, spec);
    }
}

/**
 * @brief   Rings the load nearest to the pointer and reads it in a tooltip, when it is near enough.
 */
void ShowLoadReading(const Core::LoadPull &result) {
    if (!ImPlot::IsPlotHovered() || result.Points.empty()) {
        return;
    }
    const ImPlotPoint mouse = ImPlot::GetPlotMousePos();
    const std::size_t nearest = FindNearestLoad(result, {mouse.x, mouse.y});
    const std::complex<double> load = result.Points[nearest].LoadReflection;
    const ImVec2 mark = ImPlot::PlotToPixels(load.real(), load.imag());
    const ImVec2 pointer = ImGui::GetMousePos();
    if (std::hypot(mark.x - pointer.x, mark.y - pointer.y) > HOVER_DISTANCE) {
        return;
    }
    ImPlot::GetPlotDrawList()->AddCircle(mark, READING_RING_RADIUS, ImGui::GetColorU32(ImGuiCol_Text), 0, CURVE_WEIGHT);
    ImGui::SetTooltip("%s", DescribeLoadPullPoint(result, nearest).c_str());
}

} // namespace

/**
 * @brief   Creates the view bound to the results.
 * @param[in] results  Result store holding the latest load-pull; must outlive the view.
 */
LoadPullTab::LoadPullTab(const ResultStore &results) : m_Results(results) {
}

/**
 * @brief   Draws the summary and the Smith chart with the contours, the optimum loads and the loads solved.
 */
void LoadPullTab::Draw() {
    const std::optional<Core::LoadPull> &result = m_Results.GetLoadPull();
    if (!result) {
        return;
    }
    if (const std::size_t version = m_Results.GetLoadPullVersion(); version != m_TracedVersion) {
        m_TracedVersion = version;
        TraceContours(*result);
    }
    DrawHeader(*result);
    if (result->Points.empty()) {
        ImGui::TextDisabled("Solving the first load...");
        return;
    }
    DrawChart(*result);
}

/**
 * @brief   Tells whether the Export button has a figure to save.
 * @return  True when a load-pull with at least one load is stored.
 */
bool LoadPullTab::CanExport() const {
    const std::optional<Core::LoadPull> &result = m_Results.GetLoadPull();
    return result.has_value() && !result->Points.empty();
}

/**
 * @brief   Builds the figure the Export button saves as an SVG image or a CSV table.
 * @return  The Smith chart of the contours and the optimum loads with the table of every load, or an empty figure
 *          without a load-pull.
 */
ExportFigure LoadPullTab::BuildFigure() const {
    const std::optional<Core::LoadPull> &result = m_Results.GetLoadPull();
    if (!result) {
        return {};
    }
    return BuildLoadPullFigure(*result);
}

void LoadPullTab::TraceContours(const Core::LoadPull &result) {
    m_Contours.clear();
    for (const LoadPullQuantity quantity : QUANTITIES) {
        for (LoadPullContour &contour : ComputeLoadPullContours(result, quantity)) {
            m_Contours.push_back(std::move(contour));
        }
    }
}

void LoadPullTab::DrawHeader(const Core::LoadPull &result) const {
    std::string title = std::format("Load-pull, {} loads", result.Points.size());
    if (result.LoadCount > 0) {
        title = std::format("Load-pull, {} of {} loads", result.Points.size(), result.LoadCount);
    }
    title += std::format(" at {} dBm input", Core::FormatFixed(result.InputPowerDbm, POWER_DECIMALS));
    if (result.FundamentalFrequency > 0.0) {
        title += std::format(", {}Hz", Core::FormatValue(result.FundamentalFrequency));
    }
    if (result.OutputReferenceOhms > 0.0) {
        title += std::format(", Gamma against {} ohm", Core::FormatValue(result.OutputReferenceOhms));
    }
    if (!result.IsComplete) {
        title += ", not complete";
    }
    ImGui::TextUnformatted(title.c_str());
    if (const std::string optima = DescribeLoadPullOptima(result); !optima.empty()) {
        ImGui::TextColored(GetPalette().Accent, "%s", optima.c_str());
    }
    ImGui::PushTextWrapPos(0.0f);
    for (const std::string &warning : result.Warnings) {
        ImGui::TextColored(GetWarningTextColor(), "%s", warning.c_str());
    }
    ImGui::PopTextWrapPos();
}

/**
 * @brief   The Smith chart on equal axes that fit the whole chart whatever the shape of the window, with the loads, the
 *          contours, the optimum loads and the reading under the pointer.
 */
void LoadPullTab::DrawChart(const Core::LoadPull &result) {
    const ImVec2 room = ImGui::GetContentRegionAvail();
    if (m_Fit.TakeResized(room)) {
        m_IsFitting = true;
    }
    const double aspect = GetSmithChartAspect(room);
    if (!ImPlot::BeginPlot("##load_pull_smith", ImVec2(-1.0f, -1.0f), ImPlotFlags_Equal)) {
        return;
    }
    SetupSmithAxes(SMITH_MARGIN, aspect, m_IsFitting);
    m_IsFitting = false;
    PlotSmithGrid();
    PlotLoads(result);
    PlotContours();
    PlotOptima(result);
    ShowLoadReading(result);
    ImPlot::EndPlot();
}

/**
 * @brief   The contours of output power and of efficiency, each in the color of its figure, one legend entry each.
 */
void LoadPullTab::PlotContours() const {
    for (const LoadPullContour &contour : m_Contours) {
        const std::string name = NameLoadPullContour(contour);
        ImPlotSpec spec;
        spec.LineColor = ToImVec4(GetLoadPullColor(contour.Quantity));
        spec.LineWeight = CURVE_WEIGHT;
        spec.Flags = ImPlotItemFlags_NoFit;
        for (const std::vector<std::complex<double>> &piece : contour.Pieces) {
            std::vector<double> xs;
            std::vector<double> ys;
            for (const std::complex<double> point : piece) {
                xs.push_back(point.real());
                ys.push_back(point.imag());
            }
            ImPlot::PlotLine(name.c_str(), xs.data(), ys.data(), static_cast<int>(xs.size()), spec);
        }
    }
}

} // namespace GUI
