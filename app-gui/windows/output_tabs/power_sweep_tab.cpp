/**
 * @file    power_sweep_tab.cpp
 * @brief   The power sweep view of the Harmonic balance tab: output power and gain with the 1 dB compression point,
 *          power-added efficiency and AM/PM against the input power, with the export of the AM/AM-AM/PM table.
 */

#include "windows/output_tabs/power_sweep_tab.h"

#include "base/theme.h"
#include "imgui.h"
#include "implot.h"
#include "spice/spice_value.h"
#include "windows/output_tabs/am_pm_export_control.h"
#include "windows/output_tabs/plot_widgets.h"
#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace GUI {

namespace {

constexpr float COMPRESSION_MARKER_SIZE = 6.0f;
constexpr float CURVE_MARKER_SIZE = 2.5f;
constexpr int GAIN_DECIMALS = 2;
constexpr int EFFICIENCY_DECIMALS = 1;
constexpr float COLOR_CHANNEL_MAX = 255.0f;

ImVec4 ToPlotColor(const ExportColor color) {
    return {static_cast<float>(color.Red) / COLOR_CHANNEL_MAX,
            static_cast<float>(color.Green) / COLOR_CHANNEL_MAX,
            static_cast<float>(color.Blue) / COLOR_CHANNEL_MAX,
            1.0f};
}

void PlotCurve(const char *label,
               const PowerSweepCurves &curves,
               const std::vector<double> &ys,
               const ExportColor color) {
    ImPlotSpec spec;
    spec.LineColor = ToPlotColor(color);
    spec.LineWeight = MATH_LINE_WEIGHT;
    spec.Marker = ImPlotMarker_Circle;
    spec.MarkerSize = CURVE_MARKER_SIZE;
    spec.MarkerFillColor = spec.LineColor;
    spec.MarkerLineColor = spec.LineColor;
    ImPlot::PlotLine(label,
                     curves.InputPowerDbm.data(),
                     ys.data(),
                     static_cast<int>(curves.InputPowerDbm.size()),
                     spec);
}

/**
 * @brief   Marks the input power of the compression point across the AM/PM plot, which has no output power to put a
 *          point at.
 */
void PlotCompressionLine(const Core::CompressionPoint &compression) {
    ImPlotSpec spec;
    spec.LineColor = GetPalette().Accent;
    ImPlot::PlotInfLines("P1dB", &compression.InputPowerDbm, 1, spec);
}

void PlotCompressionMarker(const Core::CompressionPoint &compression) {
    const ImVec4 accent = GetPalette().Accent;
    ImPlotSpec spec;
    spec.Marker = ImPlotMarker_Diamond;
    spec.MarkerSize = COMPRESSION_MARKER_SIZE;
    spec.MarkerFillColor = accent;
    spec.MarkerLineColor = accent;
    ImPlot::PlotScatter("P1dB", &compression.InputPowerDbm, &compression.OutputPowerDbm, 1, spec);
}

void PlotInterceptAsymptotes(const PowerSweepCurves &curves, const Core::InterceptPoint &intercept) {
    if (curves.InputPowerDbm.empty()) {
        return;
    }
    const double start_x = curves.InputPowerDbm.front();
    if (intercept.InputPowerDbm <= start_x) {
        return;
    }
    const double gain_db = intercept.OutputPowerDbm - intercept.InputPowerDbm;
    const double delta = intercept.InputPowerDbm - start_x;
    const std::vector<double> xs{start_x, intercept.InputPowerDbm};
    const std::vector<double> fund_ys{start_x + gain_db, intercept.OutputPowerDbm};
    const std::vector<double> im3_ys{intercept.OutputPowerDbm - 3.0 * delta, intercept.OutputPowerDbm};
    PlotDashedLine("1:1##ip3_fund", xs, fund_ys, ImGui::ColorConvertFloat4ToU32(ToPlotColor(OUTPUT_POWER_COLOR)));
    PlotDashedLine("3:1##ip3_im3", xs, im3_ys, ImGui::ColorConvertFloat4ToU32(ToPlotColor(IM3_COLOR)));

    const ImVec4 accent = GetPalette().Accent;
    ImPlotSpec spec;
    spec.Marker = ImPlotMarker_Cross;
    spec.MarkerSize = COMPRESSION_MARKER_SIZE + 1.0f;
    spec.MarkerLineColor = accent;
    ImPlot::PlotScatter("IP3", &intercept.InputPowerDbm, &intercept.OutputPowerDbm, 1, spec);
}

void DrawPointTooltip(const Core::PowerSweep &result) {
    if (!ImPlot::IsPlotHovered()) {
        return;
    }
    const std::size_t nearest = FindNearestPowerPoint(result, ImPlot::GetPlotMousePos().x);
    ImGui::SetTooltip("%s", DescribePowerSweepPoint(result, nearest).c_str());
}

std::optional<double> FindPeakEfficiency(const Core::PowerSweep &result) {
    std::optional<double> peak;
    for (const Core::PowerSweepPoint &point : result.Points) {
        if (point.PowerAddedEfficiencyPercent) {
            peak = std::max(peak.value_or(*point.PowerAddedEfficiencyPercent), *point.PowerAddedEfficiencyPercent);
        }
    }
    return peak;
}

} // namespace

/**
 * @brief   Creates the view bound to the results.
 * @param[in] schematic  Schematic whose file names the exported table; must outlive the view.
 * @param[in] results    Result store holding the latest power sweep; must outlive the view.
 */
PowerSweepTab::PowerSweepTab(const Schematic &schematic, const ResultStore &results)
    : m_Schematic(schematic), m_Results(results) {
}

/**
 * @brief   Draws the summary with the export of the AM/AM-AM/PM table, and the plots against the input power: output
 *          power and gain, the efficiency when the circuit has a supply, and the AM/PM.
 * @param[in,out] exporter  Saves the AM/AM-AM/PM table when the user asks for it.
 */
void PowerSweepTab::Draw(PlotExporter &exporter) {
    const std::optional<Core::PowerSweep> &result = m_Results.GetPowerSweep();
    if (!result) {
        return;
    }
    if (const std::size_t version = m_Results.GetPowerSweepVersion(); version != m_FittedVersion) {
        m_FittedVersion = version;
        m_IsFitting = true;
    }
    DrawHeader(*result, exporter);
    if (result->Points.empty()) {
        ImGui::TextDisabled("Solving the first power...");
        return;
    }
    const PowerSweepCurves curves = BuildPowerSweepCurves(*result);
    const bool has_efficiency = !curves.PowerAddedEfficiencyPercent.empty();
    const float height = PlotHeight(has_efficiency ? 3 : 2);
    DrawPowerPlot(*result, curves, height);
    if (has_efficiency) {
        DrawEfficiencyPlot(*result, curves, height);
    }
    DrawPhasePlot(*result, curves, height);
    m_IsFitting = false;
}

/**
 * @brief   Tells whether the Export button has a figure to save.
 * @return  True when a power sweep with at least one point is stored.
 */
bool PowerSweepTab::CanExport() const {
    const std::optional<Core::PowerSweep> &result = m_Results.GetPowerSweep();
    return result.has_value() && !result->Points.empty();
}

/**
 * @brief   Builds the figure the Export button saves as an SVG image or a CSV table.
 * @return  The figure of every curve against the input power, or an empty one without a sweep.
 */
ExportFigure PowerSweepTab::BuildFigure() const {
    const std::optional<Core::PowerSweep> &result = m_Results.GetPowerSweep();
    if (!result) {
        return {};
    }
    return BuildPowerSweepFigure(*result);
}

void PowerSweepTab::DrawHeader(const Core::PowerSweep &result, PlotExporter &exporter) const {
    std::string title = result.SecondToneFrequency
                          ? std::format("Two-tone power sweep, {} points", result.Points.size())
                          : std::format("Power sweep, {} points", result.Points.size());
    if (result.FundamentalFrequency > 0.0) {
        const std::string freq_text = result.SecondToneFrequency
                                        ? std::format("{}Hz + {}Hz",
                                                      Core::FormatValue(result.FundamentalFrequency),
                                                      Core::FormatValue(*result.SecondToneFrequency))
                                        : std::format("{}Hz", Core::FormatValue(result.FundamentalFrequency));
        title += std::format(" at {}, port 1 ({} ohm) to port 2 ({} ohm)",
                             freq_text,
                             Core::FormatValue(result.InputReferenceOhms),
                             Core::FormatValue(result.OutputReferenceOhms));
    }
    if (!result.IsComplete) {
        title += ", not complete";
    }
    ImGui::TextUnformatted(title.c_str());
    ImGui::SameLine();
    DrawAmPmExportButton(result, exporter, m_Schematic.GetFilePath());
    if (!result.Points.empty()) {
        std::string summary = std::format("Small-signal gain {} dB; {}",
                                          Core::FormatFixed(result.Points.front().GainDecibels, GAIN_DECIMALS),
                                          DescribeCompression(result));
        if (result.SecondToneFrequency) {
            summary += std::format("; {}", DescribeIntercept(result));
        }
        if (const std::optional<double> peak = FindPeakEfficiency(result)) {
            summary += std::format("; peak PAE {} %", Core::FormatFixed(*peak, EFFICIENCY_DECIMALS));
        }
        ImGui::TextColored(GetPalette().Accent, "%s", summary.c_str());
    }
    ImGui::PushTextWrapPos(0.0f);
    for (const std::string &warning : result.Warnings) {
        ImGui::TextColored(GetWarningTextColor(), "%s", warning.c_str());
    }
    ImGui::PopTextWrapPos();
}

void PowerSweepTab::DrawPowerPlot(const Core::PowerSweep &result,
                                  const PowerSweepCurves &curves,
                                  const float height) const {
    if (m_IsFitting) {
        ImPlot::SetNextAxesToFit();
    }
    const char *plot_title = curves.Im3OutputPowerDbm.empty() ? "Output power and gain##power_sweep"
                                                              : "Output power, IM3 and gain##power_sweep";
    if (!BeginTracePlot(plot_title, ImVec2(-1.0f, height), true)) {
        return;
    }
    ImPlot::SetupAxes("Input power (dBm)", "Output power (dBm)");
    ImPlot::SetupAxis(ImAxis_Y2, "Gain (dB)", ImPlotAxisFlags_AuxDefault);
    PlotCurve("Pout", curves, curves.OutputPowerDbm, OUTPUT_POWER_COLOR);
    if (!curves.Im3OutputPowerDbm.empty()) {
        PlotCurve("IM3", curves, curves.Im3OutputPowerDbm, IM3_COLOR);
    }
    if (result.ThirdOrderIntercept) {
        PlotInterceptAsymptotes(curves, *result.ThirdOrderIntercept);
    }
    if (result.OneDecibelCompression) {
        PlotCompressionMarker(*result.OneDecibelCompression);
    }
    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y2);
    PlotCurve("Gain", curves, curves.GainDecibels, GAIN_COLOR);
    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
    DrawPointTooltip(result);
    ImPlot::EndPlot();
}

void PowerSweepTab::DrawEfficiencyPlot(const Core::PowerSweep &result,
                                       const PowerSweepCurves &curves,
                                       const float height) const {
    if (m_IsFitting) {
        ImPlot::SetNextAxesToFit();
    }
    if (!BeginTracePlot("Power-added efficiency##power_sweep", ImVec2(-1.0f, height))) {
        return;
    }
    ImPlot::SetupAxes("Input power (dBm)", "PAE (%)");
    PlotCurve("PAE", curves, curves.PowerAddedEfficiencyPercent, EFFICIENCY_COLOR);
    DrawPointTooltip(result);
    ImPlot::EndPlot();
}

void PowerSweepTab::DrawPhasePlot(const Core::PowerSweep &result,
                                  const PowerSweepCurves &curves,
                                  const float height) const {
    if (m_IsFitting) {
        ImPlot::SetNextAxesToFit();
    }
    if (!BeginTracePlot("AM/PM##power_sweep", ImVec2(-1.0f, height))) {
        return;
    }
    ImPlot::SetupAxes("Input power (dBm)", "Phase shift of S21 (deg)");
    PlotCurve("AM/PM", curves, curves.PhaseShiftDegrees, PHASE_COLOR);
    if (result.OneDecibelCompression) {
        PlotCompressionLine(*result.OneDecibelCompression);
    }
    DrawPointTooltip(result);
    ImPlot::EndPlot();
}

} // namespace GUI
