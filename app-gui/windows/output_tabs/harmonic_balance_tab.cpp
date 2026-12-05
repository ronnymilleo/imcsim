/**
 * @file    harmonic_balance_tab.cpp
 * @brief   The Harmonic balance tab of the Output window: harmonic spectra, reconstructed periodic waveforms and THD.
 */

#include "windows/output_tabs/harmonic_balance_tab.h"

#include "base/node_colors.h"
#include "base/theme.h"
#include "imgui.h"
#include "implot.h"
#include "plots/plot_figures.h"
#include "plots/plot_helpers.h"
#include "results/measure_format.h"
#include "schematic/probing.h"
#include "spice/spice_value.h"
#include "windows/output_tabs/cursor_widgets.h"
#include "windows/output_tabs/plot_widgets.h"
#include "windows/output_tabs/statistics_widgets.h"
#include <algorithm>
#include <format>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace GUI {

namespace {

constexpr const char *NO_RESULT = "No harmonic balance analysis for the current circuit; select Nodalys in Preferences "
                                  "and run Harmonic balance";
constexpr float CYCLES_COMBO_WIDTH = 4.5f;
constexpr float WINDOW_INPUT_WIDTH = 6.0f;
constexpr float TRACE_PICKER_WIDTH = 10.0f;
constexpr float SUMMARY_TABLE_HEIGHT = 7.5f;
constexpr float HARMONICS_TABLE_HEIGHT = 18.0f;
constexpr float STEM_LINE_WEIGHT = 2.0f;
constexpr float STEM_MARKER_SIZE = 4.0f;
constexpr float LABEL_OFFSET_Y = -10.0f;
constexpr float LABEL_PADDING_PIXELS = 4.0f;
/// Minimum linear share of the tallest spectral stem for a two-tone bin to draw an inline (m1, m2) label.
constexpr double LABEL_MIN_LINEAR_SHARE = 1e-3;

struct LabelBox {
    float Left = 0.0f;
    float Top = 0.0f;
    float Right = 0.0f;
    float Bottom = 0.0f;
};

bool OverlapsAnyBox(const LabelBox &box, const std::span<const LabelBox> placed) {
    for (const LabelBox &other : placed) {
        if (box.Left < other.Right && box.Right > other.Left && box.Top < other.Bottom && box.Bottom > other.Top) {
            return true;
        }
    }
    return false;
}

struct StemCandidate {
    std::size_t Bin = 0;
    double Value = 0.0;
};

void CollectAxisPeaks(const std::span<const std::complex<double>> phasors,
                      const std::span<const Core::MixingProduct> products,
                      const HarmonicAmplitudeUnit unit,
                      const HarmonicScale scale,
                      std::vector<double> &top_values,
                      std::vector<double> &top_linear,
                      double &max_linear) {
    const std::vector<double> values = ListSpectrumValues(phasors, unit, scale, products);
    const std::vector<double> linear = ListSpectrumValues(phasors, unit, HarmonicScale::LINEAR, products);
    const std::size_t count = std::min({top_values.size(), values.size(), linear.size()});
    for (std::size_t bin = 0; bin < count; ++bin) {
        top_values[bin] = std::max(top_values[bin], values[bin]);
        top_linear[bin] = std::max(top_linear[bin], linear[bin]);
        max_linear = std::max(max_linear, linear[bin]);
    }
}

void PlotMixingProductLabels(const Core::HarmonicBalance &result,
                             const Schematic &schematic,
                             const HarmonicAmplitudeUnit unit,
                             const HarmonicScale scale,
                             const bool has_voltages,
                             const bool has_currents) {
    if (result.Products.empty() || (!has_voltages && !has_currents)) {
        return;
    }
    const std::size_t count = std::min(result.Frequencies.size(), result.Products.size());
    const double floor_value = scale == HarmonicScale::LINEAR ? 0.0 : HARMONIC_DECIBEL_FLOOR;
    std::vector<double> top_values(count, floor_value);
    std::vector<double> top_linear(count, 0.0);
    double max_linear = 0.0;
    if (has_voltages) {
        for (std::size_t node = 1; node < result.NodePhasors.size(); ++node) {
            if (schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))) {
                CollectAxisPeaks(result.NodePhasors[node],
                                 result.Products,
                                 unit,
                                 scale,
                                 top_values,
                                 top_linear,
                                 max_linear);
            }
        }
    } else {
        ImPlot::SetAxes(ImAxis_X1, ImAxis_Y2);
        for (const Core::ComponentPhasors &current : result.CurrentPhasors) {
            if (schematic.GetMeasurements().IsCurrentMeasured(current.Name)) {
                CollectAxisPeaks(current.Phasors, result.Products, unit, scale, top_values, top_linear, max_linear);
            }
        }
    }
    if (max_linear <= 0.0) {
        ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
        return;
    }

    std::vector<StemCandidate> candidates;
    for (std::size_t bin = 0; bin < count; ++bin) {
        if (top_linear[bin] >= LABEL_MIN_LINEAR_SHARE * max_linear) {
            candidates.push_back({.Bin = bin, .Value = top_values[bin]});
        }
    }
    std::ranges::sort(candidates, [](const StemCandidate &a, const StemCandidate &b) { return a.Value > b.Value; });

    std::vector<LabelBox> placed;
    for (const StemCandidate &candidate : candidates) {
        const std::string text = FormatMixingProduct(result.Products[candidate.Bin]);
        const ImVec2 anchor = ImPlot::PlotToPixels(result.Frequencies[candidate.Bin], candidate.Value);
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        const LabelBox box{.Left = anchor.x - 0.5f * size.x - LABEL_PADDING_PIXELS,
                           .Top = anchor.y + LABEL_OFFSET_Y - 0.5f * size.y - LABEL_PADDING_PIXELS,
                           .Right = anchor.x + 0.5f * size.x + LABEL_PADDING_PIXELS,
                           .Bottom = anchor.y + LABEL_OFFSET_Y + 0.5f * size.y + LABEL_PADDING_PIXELS};
        if (!OverlapsAnyBox(box, placed)) {
            placed.push_back(box);
            ImPlot::PlotText(text.c_str(),
                             result.Frequencies[candidate.Bin],
                             candidate.Value,
                             ImVec2(0.0f, LABEL_OFFSET_Y));
        }
    }
    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
}

ImPlotSpec BuildStemSpec(const ImU32 color, const ImPlotMarker marker) {
    ImPlotSpec spec;
    spec.LineColor = ImGui::ColorConvertU32ToFloat4(color);
    spec.LineWeight = STEM_LINE_WEIGHT;
    spec.Marker = marker;
    spec.MarkerSize = STEM_MARKER_SIZE;
    spec.MarkerLineColor = spec.LineColor;
    spec.MarkerFillColor = spec.LineColor;
    return spec;
}

/**
 * @brief   Plots the harmonics of one trace as stems from the reference up to each amplitude.
 * @details A trace with fewer values than frequencies plots the ones it has; one with none plots nothing.
 */
void PlotStemTrace(const std::string &label,
                   const std::vector<double> &frequencies,
                   const std::vector<double> &values,
                   const double reference,
                   const ImU32 color,
                   const ImPlotMarker marker) {
    const int stem_count = static_cast<int>(std::min(frequencies.size(), values.size()));
    if (stem_count <= 0) {
        return;
    }
    ImPlot::PlotStems(label.c_str(),
                      frequencies.data(),
                      values.data(),
                      stem_count,
                      reference,
                      BuildStemSpec(color, marker));
}

const char *GetVoltageSpectrumAxisLabel(const HarmonicAmplitudeUnit amp_unit, const HarmonicScale scale) {
    switch (scale) {
    case HarmonicScale::LINEAR:
        return amp_unit == HarmonicAmplitudeUnit::RMS ? "Voltage (RMS)" : "Voltage (Peak)";
    case HarmonicScale::DECIBEL:
        return "Voltage (dBV)";
    case HarmonicScale::DBC:
        return "Voltage (dBc)";
    default:
        return "Voltage";
    }
}

const char *GetCurrentSpectrumAxisLabel(const HarmonicAmplitudeUnit amp_unit, const HarmonicScale scale) {
    switch (scale) {
    case HarmonicScale::LINEAR:
        return amp_unit == HarmonicAmplitudeUnit::RMS ? "Current (RMS)" : "Current (Peak)";
    case HarmonicScale::DECIBEL:
        return "Current (dBA)";
    case HarmonicScale::DBC:
        return "Current (dBc)";
    default:
        return "Current";
    }
}

void DrawSpectrumTooltip(const Core::HarmonicBalance &result,
                         Schematic &schematic,
                         const HarmonicAmplitudeUnit amp_unit) {
    if (!ImPlot::IsPlotHovered() || result.Frequencies.empty()) {
        return;
    }
    const ImPlotPoint mouse = ImPlot::GetPlotMousePos();
    const std::size_t bin = FindNearestSample(result.Frequencies, mouse.x, false);
    const std::vector<HarmonicTraceSummary> summaries = BuildHarmonicSummaries(result, schematic, amp_unit);
    if (summaries.empty()) {
        return;
    }
    ImGui::BeginTooltip();
    if (bin < result.Products.size()) {
        const Core::MixingProduct p = result.Products[bin];
        const int order = std::abs(p.Tone1Order) + std::abs(p.Tone2Order);
        ImGui::Text("(%d, %d)  order %d  %sHz",
                    p.Tone1Order,
                    p.Tone2Order,
                    order,
                    Core::FormatValue(result.Frequencies[bin]).c_str());
    } else {
        ImGui::Text("h%zu  %sHz", bin, Core::FormatValue(result.Frequencies[bin]).c_str());
    }
    for (const HarmonicTraceSummary &summary : summaries) {
        if (bin >= summary.Rows.size()) {
            continue;
        }
        const HarmonicTableRow &row = summary.Rows[bin];
        ImGui::Text("%s: %s (%.2f dBc, %.1f deg)",
                    summary.Label.c_str(),
                    FormatQuantity(row.MagnitudeLinear, summary.Unit.c_str()).c_str(),
                    row.MagnitudeDbc,
                    row.PhaseDegrees);
    }
    ImGui::EndTooltip();
}

void DrawTwoToneSummaryTable(const std::span<const HarmonicTraceSummary> summaries, const float font_size) {
    const ImGuiTableFlags summary_flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
    if (!ImGui::BeginTable("##hb_summary", 5, summary_flags, ImVec2(0.0f, font_size * SUMMARY_TABLE_HEIGHT))) {
        return;
    }
    ImGui::TableSetupColumn("Signal");
    ImGui::TableSetupColumn("DC");
    ImGui::TableSetupColumn("Tone 1");
    ImGui::TableSetupColumn("Tone 2");
    ImGui::TableSetupColumn("IM3");
    ImGui::TableHeadersRow();
    for (const HarmonicTraceSummary &summary : summaries) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(summary.Label.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(FormatQuantity(summary.DcValue, summary.Unit.c_str()).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(FormatQuantity(summary.Tone1Magnitude, summary.Unit.c_str()).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(FormatQuantity(summary.Tone2Magnitude, summary.Unit.c_str()).c_str());
        ImGui::TableNextColumn();
        if (summary.WorstIm3Dbc) {
            ImGui::Text("%.2f dBc", *summary.WorstIm3Dbc);
        } else {
            ImGui::TextDisabled("--");
        }
    }
    ImGui::EndTable();
}

void DrawSingleToneSummaryTable(const std::span<const HarmonicTraceSummary> summaries, const float font_size) {
    const ImGuiTableFlags summary_flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
    if (!ImGui::BeginTable("##hb_summary", 3, summary_flags, ImVec2(0.0f, font_size * SUMMARY_TABLE_HEIGHT))) {
        return;
    }
    ImGui::TableSetupColumn("Signal");
    ImGui::TableSetupColumn("DC");
    ImGui::TableSetupColumn("THD");
    ImGui::TableHeadersRow();
    for (const HarmonicTraceSummary &summary : summaries) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(summary.Label.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(FormatQuantity(summary.DcValue, summary.Unit.c_str()).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%.2f%%", summary.ThdPercent);
    }
    ImGui::EndTable();
}

void DrawTwoToneProductsTable(const HarmonicTraceSummary &shown, const std::string &mag_header, const float font_size) {
    const ImGuiTableFlags table_flags =
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("##hb_products", 6, table_flags, ImVec2(0.0f, font_size * HARMONICS_TABLE_HEIGHT))) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("(m1, m2)");
    ImGui::TableSetupColumn("Order");
    ImGui::TableSetupColumn("Freq");
    ImGui::TableSetupColumn(mag_header.c_str());
    ImGui::TableSetupColumn("dBc");
    ImGui::TableSetupColumn("Phase");
    ImGui::TableHeadersRow();
    for (const HarmonicTableRow &row : shown.Rows) {
        const std::string product_text = FormatMixingProduct(row.Product.value_or(Core::MixingProduct{}));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(product_text.c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%zu", row.Order);
        ImGui::TableNextColumn();
        ImGui::Text("%sHz", Core::FormatValue(row.FrequencyHertz).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(FormatQuantity(row.MagnitudeLinear, shown.Unit.c_str()).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%.1f", row.MagnitudeDbc);
        ImGui::TableNextColumn();
        ImGui::Text("%.1f deg", row.PhaseDegrees);
    }
    ImGui::EndTable();
}

void DrawSingleToneHarmonicsTable(const HarmonicTraceSummary &shown,
                                  const std::string &mag_header,
                                  const float font_size) {
    const ImGuiTableFlags table_flags =
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("##hb_harmonics", 5, table_flags, ImVec2(0.0f, font_size * HARMONICS_TABLE_HEIGHT))) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("h");
    ImGui::TableSetupColumn("Freq");
    ImGui::TableSetupColumn(mag_header.c_str());
    ImGui::TableSetupColumn("dBc");
    ImGui::TableSetupColumn("Phase");
    ImGui::TableHeadersRow();
    for (const HarmonicTableRow &row : shown.Rows) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Text("%zu", row.Order);
        ImGui::TableNextColumn();
        ImGui::Text("%sHz", Core::FormatValue(row.FrequencyHertz).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(FormatQuantity(row.MagnitudeLinear, shown.Unit.c_str()).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%.1f", row.MagnitudeDbc);
        ImGui::TableNextColumn();
        ImGui::Text("%.1f deg", row.PhaseDegrees);
    }
    ImGui::EndTable();
}

} // namespace

/**
 * @brief   Creates the tab for a schematic and user preferences.
 * @param[in]     schematic    Schematic that keeps the measurements and the names of nets; must outlive the tab.
 * @param[in]     results      Results holding the harmonic balance result; must outlive the tab.
 * @param[in,out] preferences  User preferences storing the Peak/RMS amplitude convention; must outlive the tab.
 */
HarmonicBalanceTab::HarmonicBalanceTab(Schematic &schematic, const ResultStore &results, Preferences &preferences)
    : m_Schematic(schematic), m_Results(results), m_Preferences(preferences) {
    SetWaveformWindow(m_WindowSeconds);
}

/**
 * @brief   Draws the controls, stacked spectrum and waveform plots, and DC/THD or mixing product tables.
 * @param[in,out] exporter  Plot/CSV exporter handling the save dialog for the CSV button.
 */
void HarmonicBalanceTab::Draw(PlotExporter &exporter) {
    const std::optional<Core::HarmonicBalance> &result = m_Results.GetHarmonicBalance();
    if (!result) {
        ImGui::TextDisabled("%s", NO_RESULT);
        return;
    }
    SyncWaveformWindow(*result);
    const std::size_t harmonic_count = result->Frequencies.empty() ? 0 : result->Frequencies.size() - 1;
    if (result->SecondToneFrequency.has_value()) {
        ImGui::TextDisabled("%s",
                            std::format("Tones {}Hz and {}Hz, {} products ({}, {} iterations)",
                                        Core::FormatValue(result->FundamentalFrequency),
                                        Core::FormatValue(*result->SecondToneFrequency),
                                        harmonic_count,
                                        result->Strategy,
                                        result->Iterations)
                                .c_str());
    } else {
        ImGui::TextDisabled("%s",
                            std::format("Fundamental {}Hz, {} harmonics, {} samples ({}, {} iterations)",
                                        Core::FormatValue(result->FundamentalFrequency),
                                        harmonic_count,
                                        result->Times.size(),
                                        result->Strategy,
                                        result->Iterations)
                                .c_str());
    }
    for (const std::string &warning : result->Warnings) {
        ImGui::TextColored(GetWarningTextColor(), "%s", warning.c_str());
    }

    const bool has_voltages = HasMeasuredVoltage(result->NodePhasors.size(), m_Schematic);
    const bool has_currents = HasMeasuredCurrent(result->CurrentWaveforms, m_Schematic);
    DrawControls(*result, has_voltages || has_currents, exporter);

    DrawWithStatistics(
        [&] {
            if (!has_voltages && !has_currents) {
                ImGui::TextDisabled("%s", NOTHING_MEASURED);
            }
            const float height = PlotHeight(2);
            DrawSpectrumPlot(*result, has_voltages, has_currents, height);
            DrawWaveformPlot(*result, has_voltages, has_currents, height);
        },
        [&] { DrawStatistics(*result); });
}

/**
 * @brief   Tells whether the toolbar Export button can export the reconstructed waveform figure.
 * @return  True when a harmonic balance result exists and at least one voltage or current is measured.
 */
bool HarmonicBalanceTab::CanExport() const {
    const std::optional<Core::HarmonicBalance> &result = m_Results.GetHarmonicBalance();
    if (!result || result->Frequencies.empty()) {
        return false;
    }
    if (result->Products.empty() && result->Times.empty()) {
        return false;
    }
    return HasMeasuredVoltage(result->NodePhasors.size(), m_Schematic)
        || HasMeasuredCurrent(result->CurrentWaveforms, m_Schematic);
}

/**
 * @brief   Builds the exportable figure of the reconstructed waveforms across the chosen periods or time window.
 * @return  Figure for SVG or CSV export, or an empty figure when no result is present.
 */
ExportFigure HarmonicBalanceTab::BuildFigure() const {
    const std::optional<Core::HarmonicBalance> &result = m_Results.GetHarmonicBalance();
    if (!result) {
        return {};
    }
    const std::optional<ExportRange> view =
        m_WaveformView.To > m_WaveformView.From
            ? std::optional<ExportRange>({.From = m_WaveformView.From, .To = m_WaveformView.To})
            : std::nullopt;
    if (!result->Products.empty()) {
        const double window = m_LoadedWindowVersion == m_Results.GetHarmonicBalanceVersion()
                                ? m_WindowSeconds
                                : DefaultTwoToneWindowSeconds(*result);
        return BuildTwoToneHarmonicBalanceFigure(*result, m_Schematic, window, view);
    }
    return BuildHarmonicBalanceFigure(*result, m_Schematic, m_Cycles, view);
}

void HarmonicBalanceTab::SyncWaveformWindow(const Core::HarmonicBalance &result) {
    const std::size_t version = m_Results.GetHarmonicBalanceVersion();
    if (m_LoadedWindowVersion == version) {
        return;
    }
    m_LoadedWindowVersion = version;
    if (!result.Products.empty()) {
        SetWaveformWindow(DefaultTwoToneWindowSeconds(result));
    }
}

void HarmonicBalanceTab::SetWaveformWindow(const double window_seconds) {
    m_WindowSeconds = window_seconds;
    const std::string text = Core::FormatValue(window_seconds);
    m_WindowText.fill('\0');
    text.copy(m_WindowText.data(), m_WindowText.size() - 1);
    m_IsWindowInvalid = false;
}

void HarmonicBalanceTab::DrawControls(const Core::HarmonicBalance &result,
                                      const bool has_measured,
                                      PlotExporter &exporter) {
    ImGui::TextUnformatted("Amplitudes:");
    ImGui::SameLine();
    if (ImGui::RadioButton("Peak##hb_peak", m_Preferences.HarmonicAmplitudes == HarmonicAmplitudeUnit::PEAK)) {
        m_Preferences.HarmonicAmplitudes = HarmonicAmplitudeUnit::PEAK;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("RMS##hb_rms", m_Preferences.HarmonicAmplitudes == HarmonicAmplitudeUnit::RMS)) {
        m_Preferences.HarmonicAmplitudes = HarmonicAmplitudeUnit::RMS;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    ImGui::TextUnformatted("Scale:");
    ImGui::SameLine();
    if (ImGui::RadioButton("Linear##hb_lin", m_Scale == HarmonicScale::LINEAR)) {
        m_Scale = HarmonicScale::LINEAR;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("dB##hb_db", m_Scale == HarmonicScale::DECIBEL)) {
        m_Scale = HarmonicScale::DECIBEL;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("dBc##hb_dbc", m_Scale == HarmonicScale::DBC)) {
        m_Scale = HarmonicScale::DBC;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    if (!result.Products.empty()) {
        DrawWindowControl(result);
    } else {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * CYCLES_COMBO_WIDTH);
        if (ImGui::BeginCombo("Periods##hb_cycles", std::format("{}", m_Cycles).c_str())) {
            for (int candidate = 1; candidate <= MAX_HARMONIC_WAVEFORM_CYCLES; ++candidate) {
                if (ImGui::Selectable(std::format("{}", candidate).c_str(), m_Cycles == candidate)) {
                    m_Cycles = candidate;
                }
            }
            ImGui::EndCombo();
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!has_measured);
    if (ImGui::Button("Export CSV...")) {
        const std::optional<double> window =
            result.Products.empty() ? std::nullopt : std::optional<double>(m_WindowSeconds);
        exporter.StartText(BuildHarmonicBalanceCsv(result, m_Schematic, m_Preferences.HarmonicAmplitudes, window),
                           m_Schematic.GetFilePath(),
                           "harmonic-balance");
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s",
                          result.Products.empty()
                              ? "Save DC, THD, harmonic spectra and one-cycle waveforms as a CSV table"
                              : "Save DC, carrier levels, mixing product table and waveforms as a CSV table");
}

void HarmonicBalanceTab::DrawWindowControl(const Core::HarmonicBalance &result) {
    ImGui::TextUnformatted("Window:");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * WINDOW_INPUT_WIDTH);
    if (ImGui::InputText("##hb_window", m_WindowText.data(), m_WindowText.size())) {
        const std::optional<double> parsed = Core::ParseValue(m_WindowText.data(), "s");
        m_IsWindowInvalid = !parsed || !std::isfinite(*parsed) || *parsed <= 0.0;
        if (!m_IsWindowInvalid) {
            m_WindowSeconds = *parsed;
        }
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && !m_IsWindowInvalid) {
        SetWaveformWindow(m_WindowSeconds);
    }
    ImGui::SetItemTooltip("Duration of the reconstructed real-time phasor sum (e.g. 10u or 1m)");
    ImGui::SameLine();
    if (m_IsWindowInvalid) {
        ImGui::TextColored(GetErrorTextColor(), "s!");
    } else {
        ImGui::TextUnformatted("s");
    }
    ImGui::SameLine();
    if (ImGui::Button("Beat##hb_beat")) {
        SetWaveformWindow(DefaultTwoToneWindowSeconds(result));
    }
    ImGui::SetItemTooltip("Reset the waveform window to one beat period 1 / |f1 - f2|");
}

void HarmonicBalanceTab::DrawSpectrumPlot(const Core::HarmonicBalance &result,
                                          const bool has_voltages,
                                          const bool has_currents,
                                          const float height) {
    if (result.Frequencies.empty()) {
        return;
    }
    SetNextFits(TakeSpectrumFits(result));
    if (!BeginTracePlot("##hb_spectrum", ImVec2(-1.0f, height))) {
        return;
    }
    SetupSpectrumAxes(has_voltages, has_currents);
    PlotSpectrumStems(result, has_voltages, has_currents);
    DrawSpectrumTooltip(result, m_Schematic, m_Preferences.HarmonicAmplitudes);
    ImPlot::EndPlot();
}

/**
 * @brief   Frequency, the voltage amplitude and, when a current is shown, the current amplitude, in the scale chosen.
 * @note    Call it between BeginPlot and the first item.
 */
void HarmonicBalanceTab::SetupSpectrumAxes(const bool has_voltages, const bool has_currents) const {
    ImPlot::SetupAxes("Frequency",
                      GetVoltageSpectrumAxisLabel(m_Preferences.HarmonicAmplitudes, m_Scale),
                      ImPlotAxisFlags_None,
                      VoltageAxisFlags(has_voltages, has_currents));
    ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisValue, const_cast<char *>("Hz"));
    if (m_Scale == HarmonicScale::LINEAR) {
        ImPlot::SetupAxisFormat(ImAxis_Y1, FormatAxisValue, const_cast<char *>("V"));
    }
    if (!has_currents) {
        return;
    }
    ImPlot::SetupAxis(ImAxis_Y2,
                      GetCurrentSpectrumAxisLabel(m_Preferences.HarmonicAmplitudes, m_Scale),
                      ImPlotAxisFlags_AuxDefault);
    if (m_Scale == HarmonicScale::LINEAR) {
        ImPlot::SetupAxisFormat(ImAxis_Y2, FormatAxisValue, const_cast<char *>("A"));
    }
}

/**
 * @brief   Plots the harmonics of every measured voltage, and of every measured current on the current axis.
 * @note    Call it after SetupSpectrumAxes().
 */
void HarmonicBalanceTab::PlotSpectrumStems(const Core::HarmonicBalance &result,
                                           const bool has_voltages,
                                           const bool has_currents) const {
    // In decibels the stems rise from the floor of the scale, since an amplitude of zero has no decibels
    const double reference = m_Scale == HarmonicScale::LINEAR ? 0.0 : HARMONIC_DECIBEL_FLOOR;
    for (std::size_t node = 1; node < result.NodePhasors.size(); ++node) {
        if (!m_Schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))) {
            continue;
        }
        PlotStemTrace(
            GetVoltageLabel(m_Schematic.GetConnectivity(), static_cast<int>(node)),
            result.Frequencies,
            ListSpectrumValues(result.NodePhasors[node], m_Preferences.HarmonicAmplitudes, m_Scale, result.Products),
            reference,
            GetNodeColor(static_cast<int>(node)),
            ImPlotMarker_Circle);
    }
    if (has_currents) {
        ImPlot::SetAxes(ImAxis_X1, ImAxis_Y2);
        for (std::size_t index = 0; index < result.CurrentPhasors.size(); ++index) {
            const Core::ComponentPhasors &current = result.CurrentPhasors[index];
            if (!m_Schematic.GetMeasurements().IsCurrentMeasured(current.Name)) {
                continue;
            }
            PlotStemTrace(
                std::format("I({})", current.Name),
                result.Frequencies,
                ListSpectrumValues(current.Phasors, m_Preferences.HarmonicAmplitudes, m_Scale, result.Products),
                reference,
                GetCurrentColor(index),
                ImPlotMarker_Square);
        }
        ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
    }
    PlotMixingProductLabels(result, m_Schematic, m_Preferences.HarmonicAmplitudes, m_Scale, has_voltages, has_currents);
}

void HarmonicBalanceTab::DrawWaveformPlot(const Core::HarmonicBalance &result,
                                          const bool has_voltages,
                                          const bool has_currents,
                                          const float height) {
    const HarmonicWaveformSet waveforms = result.Products.empty()
                                            ? BuildHarmonicWaveforms(result, m_Schematic, m_Cycles)
                                            : BuildTwoToneWaveforms(result, m_Schematic, m_WindowSeconds);
    if (waveforms.Times.empty()) {
        return;
    }
    SetNextFits(TakeWaveformFits(result));

    if (!BeginTracePlot("##hb_waveform", ImVec2(-1.0f, height))) {
        return;
    }
    ImPlot::SetupAxes("Time", "Voltage", ImPlotAxisFlags_None, VoltageAxisFlags(has_voltages, has_currents));
    ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisValue, const_cast<char *>("s"));
    ImPlot::SetupAxisFormat(ImAxis_Y1, FormatAxisValue, const_cast<char *>("V"));
    if (has_currents) {
        ImPlot::SetupAxis(ImAxis_Y2, "Current", ImPlotAxisFlags_AuxDefault);
        ImPlot::SetupAxisFormat(ImAxis_Y2, FormatAxisValue, const_cast<char *>("A"));
    }

    // Keep waveforms immutable after plotting so DrawCursorReadout() pointers stay valid without reallocation.
    std::vector<PlottedTrace> plotted;
    plotted.reserve(waveforms.Traces.size());
    const int count = static_cast<int>(waveforms.Times.size());
    bool on_current_axis = false;
    for (const HarmonicWaveformTrace &trace : waveforms.Traces) {
        if (trace.IsCurrent) {
            if (!has_currents) {
                continue;
            }
            if (!on_current_axis) {
                ImPlot::SetAxes(ImAxis_X1, ImAxis_Y2);
                on_current_axis = true;
            }
            const ImU32 color = GetCurrentColor(trace.SourceIndex);
            PlotDashedLine(trace.Label, waveforms.Times, trace.Values, color);
            plotted.push_back({trace.Label, &trace.Values, "A", color});
        } else {
            const ImU32 color = GetNodeColor(static_cast<int>(trace.SourceIndex));
            ImPlotSpec spec;
            spec.LineColor = ImGui::ColorConvertU32ToFloat4(color);
            ImPlot::PlotLine(trace.Label.c_str(), waveforms.Times.data(), trace.Values.data(), count, spec);
            plotted.push_back({trace.Label, &trace.Values, "V", color});
        }
    }
    if (on_current_axis) {
        ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
    }
    const ImPlotRect limits = ImPlot::GetPlotLimits();
    m_WaveformView = {.From = limits.X.Min, .To = limits.X.Max};
    DrawCursorReadout(waveforms.Times, "s", false, plotted);
    ImPlot::EndPlot();
}

void HarmonicBalanceTab::DrawStatistics(const Core::HarmonicBalance &result) {
    const std::vector<HarmonicTraceSummary> summaries =
        BuildHarmonicSummaries(result, m_Schematic, m_Preferences.HarmonicAmplitudes);
    if (summaries.empty()) {
        ImGui::TextDisabled("Measure a voltage or current with the Probe tool to inspect harmonics and THD");
        return;
    }

    const bool is_two_tone = !result.Products.empty();
    const float font_size = ImGui::GetFontSize();
    ImGui::TextUnformatted("Summary");
    if (is_two_tone) {
        DrawTwoToneSummaryTable(summaries, font_size);
    } else {
        DrawSingleToneSummaryTable(summaries, font_size);
    }

    ImGui::Spacing();
    m_SelectedTableTrace = std::min(m_SelectedTableTrace, summaries.size() - 1);
    ImGui::SetNextItemWidth(font_size * TRACE_PICKER_WIDTH);
    const char *combo_label = is_two_tone ? "Products##hb_trace" : "Harmonics##hb_trace";
    if (ImGui::BeginCombo(combo_label, summaries[m_SelectedTableTrace].Label.c_str())) {
        for (std::size_t index = 0; index < summaries.size(); ++index) {
            if (ImGui::Selectable(summaries[index].Label.c_str(), index == m_SelectedTableTrace)) {
                m_SelectedTableTrace = index;
            }
        }
        ImGui::EndCombo();
    }

    const HarmonicTraceSummary &shown = summaries[m_SelectedTableTrace];
    const std::string mag_header =
        std::format("Mag ({})", GetHarmonicAmplitudeUnitName(m_Preferences.HarmonicAmplitudes));
    if (is_two_tone) {
        DrawTwoToneProductsTable(shown, mag_header, font_size);
        m_TwoToneMeasures.Draw(m_Results.GetHarmonicBalanceVersion(), result, m_Schematic);
    } else {
        DrawSingleToneHarmonicsTable(shown, mag_header, font_size);
    }
}

/**
 * @brief   Tells which axes of the spectrum fit this frame: all of them for a new result and for another scale or unit
 *          of the amplitudes, since the old range means nothing in the new one.
 * @param[in] result  The result shown.
 * @return  The axes that fit; what the plot shows is kept for the next frame.
 */
TraceFits HarmonicBalanceTab::TakeSpectrumFits(const Core::HarmonicBalance &result) {
    const bool scale_changed = std::exchange(m_DrawnScale, m_Scale) != m_Scale;
    const bool unit_changed =
        std::exchange(m_DrawnAmplitudeUnit, m_Preferences.HarmonicAmplitudes) != m_Preferences.HarmonicAmplitudes;
    return m_SpectrumFit.TakeFits(m_Results.GetHarmonicBalanceVersion(),
                                  {.Nodes = ListMeasuredNodes(result.NodePhasors.size(), m_Schematic),
                                   .Currents = ListMeasuredCurrents(result.CurrentWaveforms, m_Schematic),
                                   .MathLabels = {}},
                                  scale_changed || unit_changed);
}

/**
 * @brief   Tells which axes of the waveforms fit this frame: all of them for a new result and for another number of
 *          cycles or waveform window, which changes the time axis.
 * @param[in] result  The result shown.
 * @return  The axes that fit; what the plot shows is kept for the next frame.
 */
TraceFits HarmonicBalanceTab::TakeWaveformFits(const Core::HarmonicBalance &result) {
    const bool cycles_changed = std::exchange(m_DrawnCycles, m_Cycles) != m_Cycles;
    const bool window_changed = std::exchange(m_DrawnWindowSeconds, m_WindowSeconds) != m_WindowSeconds;
    return m_WaveformFit.TakeFits(m_Results.GetHarmonicBalanceVersion(),
                                  {.Nodes = ListMeasuredNodes(result.NodePhasors.size(), m_Schematic),
                                   .Currents = ListMeasuredCurrents(result.CurrentWaveforms, m_Schematic),
                                   .MathLabels = {}},
                                  cycles_changed || window_changed);
}

} // namespace GUI
