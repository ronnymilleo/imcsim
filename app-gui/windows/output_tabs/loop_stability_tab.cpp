/**
 * @file    loop_stability_tab.cpp
 * @brief   The Loop stability (.stb) tab of the Output window: Bode and Nyquist views of T(jw), stability verdict and
 *          margins.
 */

#include "windows/output_tabs/loop_stability_tab.h"

#include "base/node_colors.h"
#include "base/theme.h"
#include "imgui.h"
#include "implot.h"
#include "spice/spice_value.h"
#include "windows/output_tabs/plot_widgets.h"
#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace GUI {

namespace {

constexpr float CROSSOVER_MARKER_SIZE = 5.5f;
constexpr float MARGIN_GUIDE_WEIGHT = 2.0f;
/// Phase at which the loop gain crosses over, where the gain margin is read.
constexpr double CROSSOVER_PHASE_DEGREES = -180.0;

/**
 * @struct  MarginGuide
 * @brief   A vertical segment that shows a stability margin, from the reference line to the trace.
 */
struct MarginGuide {
    double Frequency = 0.0;
    double FromY = 0.0;
    double ToY = 0.0;
    double Margin = 0.0; ///< A negative margin draws the guide in the error color.
};

ImVec4 VerdictColor(const LoopStabilityState state) {
    switch (state) {
    case LoopStabilityState::UNSTABLE:
        return GetErrorTextColor();
    case LoopStabilityState::MARGINALLY_STABLE:
    case LoopStabilityState::NO_LOOP_GAIN:
        return GetWarningTextColor();
    case LoopStabilityState::STABLE:
    default:
        return GetPalette().Accent;
    }
}

void DrawMetricCell(const char *label, const std::string &value) {
    ImGui::TableNextColumn();
    ImGui::TextDisabled("%s", label);
    ImGui::SameLine();
    ImGui::TextUnformatted(value.c_str());
}

void PlotCrossoverMarker(const char *id, const double x, const double y) {
    const ImVec4 accent = GetPalette().Accent;
    ImPlotSpec marker_spec;
    marker_spec.Marker = ImPlotMarker_Circle;
    marker_spec.MarkerSize = CROSSOVER_MARKER_SIZE;
    marker_spec.MarkerFillColor = accent;
    marker_spec.MarkerLineColor = accent;
    ImPlot::PlotScatter(id, &x, &y, 1, marker_spec);
}

void PlotMarginGuide(const char *id, const MarginGuide &guide) {
    const std::array<double, 2> xs = {guide.Frequency, guide.Frequency};
    const std::array<double, 2> ys = {guide.FromY, guide.ToY};
    ImPlotSpec spec;
    spec.LineColor = guide.Margin >= 0.0 ? GetPalette().Accent : GetErrorTextColor();
    spec.LineWeight = MARGIN_GUIDE_WEIGHT;
    ImPlot::PlotLine(id, xs.data(), ys.data(), 2, spec);
}

/**
 * @brief   Marks the unity-gain crossover on the magnitude plot, and the gain margin down from 0 dB at the phase
 *          crossover.
 */
void PlotMagnitudeMarks(const Core::LoopStability &result) {
    if (const std::optional<double> ugf = result.UnityGainFrequency) {
        PlotCrossoverMarker("##ugf_pt", *ugf, 0.0);
    }
    if (result.PhaseCrossoverFrequency && result.GainMarginDecibels) {
        PlotMarginGuide("##gm_seg",
                        {.Frequency = *result.PhaseCrossoverFrequency,
                         .FromY = 0.0,
                         .ToY = -*result.GainMarginDecibels,
                         .Margin = *result.GainMarginDecibels});
    }
}

/**
 * @brief   Marks the phase crossover on the phase plot, and the phase margin up from -180 degrees at the unity-gain
 *          crossover.
 */
void PlotPhaseMarks(const Core::LoopStability &result) {
    if (const std::optional<double> pcf = result.PhaseCrossoverFrequency) {
        PlotCrossoverMarker("##pcf_pt", *pcf, CROSSOVER_PHASE_DEGREES);
    }
    if (result.UnityGainFrequency && result.PhaseMarginDegrees) {
        PlotMarginGuide("##pm_seg",
                        {.Frequency = *result.UnityGainFrequency,
                         .FromY = CROSSOVER_PHASE_DEGREES,
                         .ToY = CROSSOVER_PHASE_DEGREES + *result.PhaseMarginDegrees,
                         .Margin = *result.PhaseMarginDegrees});
    }
}

} // namespace

/**
 * @brief   Creates the Loop stability tab bound to `results`.
 * @param[in] results  Result store holding the latest `LoopStability` output; must outlive the tab.
 */
LoopStabilityTab::LoopStabilityTab(const ResultStore &results) : m_Results(results) {
}

/**
 * @brief   Draws the tab header, stability verdict, margin readout table, view selector, and Bode or Nyquist plot.
 */
void LoopStabilityTab::Draw() {
    const std::optional<Core::LoopStability> &result = m_Results.GetLoopStability();
    if (!result || result->Frequencies.empty()) {
        ImGui::TextDisabled(
            "No loop stability result yet; place a Loop probe in series with the feedback loop and run Loop stability");
        return;
    }
    const Core::LoopStability &stb = *result;
    if (const std::size_t version = m_Results.GetLoopStabilityVersion(); m_FittedVersion != version) {
        m_FittedVersion = version;
        StartResult(stb);
    }

    DrawHeader(stb);
    DrawSummaryTable(stb);
    DrawControls();
    if (m_Display == LoopStabilityView::NYQUIST) {
        DrawNyquist(stb);
    } else {
        DrawBode(stb);
    }
}

/**
 * @brief   Reports whether the tab holds a loop stability result ready for SVG or CSV export.
 * @return  True when a non-empty result is stored.
 */
bool LoopStabilityTab::CanExport() const {
    const std::optional<Core::LoopStability> &result = m_Results.GetLoopStability();
    return result.has_value() && !result->Frequencies.empty();
}

/**
 * @brief   Builds the SVG or CSV `ExportFigure` matching the currently selected Bode or Nyquist view.
 * @param[in] is_table  True when exporting CSV (Bode exports dB/phase columns; Nyquist exports real/imag columns).
 * @return  Populated `ExportFigure`, or empty without a result.
 */
ExportFigure LoopStabilityTab::BuildFigure(const bool is_table) const {
    const std::optional<Core::LoopStability> &result = m_Results.GetLoopStability();
    if (!result || result->Frequencies.empty()) {
        return {};
    }
    const Core::LoopStability &stb = *result;
    if (m_Display == LoopStabilityView::NYQUIST) {
        return BuildLoopStabilityNyquistFigure(stb, !is_table && m_MirrorNegativeFrequencies);
    }
    return BuildLoopStabilityBodeFigure(stb, m_View);
}

void LoopStabilityTab::StartResult(const Core::LoopStability &result) {
    m_IsFitting = true;
    m_View = {.From = result.Frequencies.front(), .To = result.Frequencies.back()};
}

void LoopStabilityTab::DrawHeader(const Core::LoopStability &result) {
    ImGui::TextUnformatted(std::format("Loop stability at {}, {}Hz to {}Hz, {} points",
                                       result.Probe,
                                       Core::FormatValue(result.Frequencies.front()),
                                       Core::FormatValue(result.Frequencies.back()),
                                       result.Frequencies.size())
                               .c_str());
    const LoopStabilityVerdict verdict = EvaluateLoopStabilityVerdict(result);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(VerdictColor(verdict.State), "%s", verdict.Summary.c_str());
    for (const std::string &warning : result.Warnings) {
        ImGui::TextColored(GetWarningTextColor(), "%s", warning.c_str());
    }
    ImGui::PopTextWrapPos();
}

void LoopStabilityTab::DrawSummaryTable(const Core::LoopStability &result) const {
    if (!ImGui::BeginTable("##stb_metrics", 3, ImGuiTableFlags_SizingStretchSame)) {
        return;
    }
    const std::optional<double> pm = result.PhaseMarginDegrees;
    const std::optional<double> ugf = result.UnityGainFrequency;
    const std::optional<double> gm = result.GainMarginDecibels;
    const std::optional<double> pcf = result.PhaseCrossoverFrequency;
    const double dc_gain_db = result.MagnitudesDecibels.front();
    const double peak_gain_db = *std::ranges::max_element(result.MagnitudesDecibels);

    ImGui::TableNextRow();
    DrawMetricCell("Phase margin:", pm ? std::format("{} deg", Core::FormatFixed(*pm, 2)) : "n/a");
    DrawMetricCell("0 dB crossover:", ugf ? std::format("{}Hz", Core::FormatValue(*ugf)) : "none");
    DrawMetricCell("Low-freq |T|:", std::format("{} dB", Core::FormatFixed(dc_gain_db, 2)));

    ImGui::TableNextRow();
    DrawMetricCell("Gain margin:", gm ? std::format("{} dB", Core::FormatFixed(*gm, 2)) : "n/a");
    DrawMetricCell("-180 deg crossover:", pcf ? std::format("{}Hz", Core::FormatValue(*pcf)) : "none");
    DrawMetricCell("Peak |T|:", std::format("{} dB", Core::FormatFixed(peak_gain_db, 2)));
    ImGui::EndTable();
}

void LoopStabilityTab::DrawControls() {
    if (ImGui::RadioButton("Bode", m_Display == LoopStabilityView::BODE)) {
        m_Display = LoopStabilityView::BODE;
        m_IsFitting = true;
    }
    ImGui::SetItemTooltip("Loop gain magnitude (dB) and unwrapped phase (deg) against logarithmic frequency");
    ImGui::SameLine();
    if (ImGui::RadioButton("Nyquist", m_Display == LoopStabilityView::NYQUIST)) {
        m_Display = LoopStabilityView::NYQUIST;
        m_IsFitting = true;
    }
    ImGui::SetItemTooltip("Complex return ratio T(jw) with the unit circle and critical point (-1 + j0)");
    if (m_Display == LoopStabilityView::NYQUIST) {
        ImGui::SameLine();
        if (ImGui::Checkbox("Mirror negative frequencies", &m_MirrorNegativeFrequencies)) {
            m_IsFitting = true;
        }
    }
}

void LoopStabilityTab::DrawBode(const Core::LoopStability &result) {
    const float height = PlotHeight(2);
    DrawBodePlot(result, false, height);
    DrawBodePlot(result, true, height);
    m_IsFitting = false;
}

void LoopStabilityTab::DrawBodePlot(const Core::LoopStability &result, const bool is_phase, const float height) {
    if (m_IsFitting) {
        ImPlot::SetNextAxesToFit();
    }
    if (!BeginTracePlot(is_phase ? "Phase##stb" : "Magnitude##stb", ImVec2(-1.0f, height), false)) {
        return;
    }
    ImPlot::SetupAxes("Frequency", is_phase ? "Phase (deg)" : "Magnitude (dB)");
    SetupLogFrequencyAxis(&m_View);

    const double ref_y = is_phase ? CROSSOVER_PHASE_DEGREES : 0.0;
    const std::array<double, 2> ref_xs = {result.Frequencies.front(), result.Frequencies.back()};
    const std::array<double, 2> ref_ys = {ref_y, ref_y};
    PlotDashedLine("##stb_ref",
                   {ref_xs.begin(), ref_xs.end()},
                   {ref_ys.begin(), ref_ys.end()},
                   ImGui::GetColorU32(GetPalette().TextMuted));

    const ImVec4 trace_color = ImGui::ColorConvertU32ToFloat4(AdaptToBackground(GetNodeColor(1)));
    const std::vector<double> &ys = is_phase ? result.PhasesDegrees : result.MagnitudesDecibels;
    const std::string label = std::format("T({})", result.Probe);
    ImPlotSpec curve_spec;
    curve_spec.LineColor = trace_color;
    curve_spec.LineWeight = MATH_LINE_WEIGHT;
    ImPlot::PlotLine(label.c_str(),
                     result.Frequencies.data(),
                     ys.data(),
                     static_cast<int>(result.Frequencies.size()),
                     curve_spec);

    if (is_phase) {
        PlotPhaseMarks(result);
    } else {
        PlotMagnitudeMarks(result);
    }

    if (ImPlot::IsPlotHovered()) {
        const std::size_t nearest = FindNearestLoopFrequency(result, ImPlot::GetPlotMousePos().x);
        ImGui::SetTooltip("%s", DescribeLoopStabilityPoint(result, nearest).c_str());
    }
    ImPlot::EndPlot();
}

void LoopStabilityTab::DrawNyquist(const Core::LoopStability &result) {
    const std::vector<ComplexLocus> loci = {BuildLoopStabilityLocus(result)};
    m_NyquistPlot.Draw("##stb_nyquist",
                       ComplexPlaneKind::NYQUIST,
                       loci,
                       m_MirrorNegativeFrequencies,
                       true,
                       m_IsFitting,
                       [&result](const std::size_t /*locus_index*/, const std::size_t sample_index) {
                           return DescribeLoopStabilityPoint(result, sample_index);
                       });
}

} // namespace GUI
