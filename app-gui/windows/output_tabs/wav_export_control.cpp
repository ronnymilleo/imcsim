/**
 * @file    wav_export_control.cpp
 * @brief   Popup dialog and trace/span helpers for exporting a transient trace as a mono WAV audio file.
 */

#include "windows/output_tabs/wav_export_control.h"

#include "base/theme.h"
#include "circuit/components/source.h"
#include "imgui.h"
#include "schematic/probing.h"
#include "windows/output_tabs/cursor_widgets.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <expected>
#include <format>

namespace GUI {

namespace {

constexpr const char *WAV_POPUP = "Export WAV audio";
/// Width of combo boxes and numeric fields inside the WAV export modal, in font sizes.
constexpr float FIELD_WIDTH = 10.0f;
constexpr std::array<Core::WavBitDepth, 2> BIT_DEPTHS = {Core::WavBitDepth::PCM_16, Core::WavBitDepth::FLOAT_32};
constexpr std::array<Core::WavInterpolation, 2> INTERPOLATIONS = {Core::WavInterpolation::LINEAR,
                                                                  Core::WavInterpolation::CUBIC};

const char *GetSampleRateLabel(const int sample_rate_hz) {
    switch (sample_rate_hz) {
    case 44'100:
        return "44.1 kHz";
    case 48'000:
        return "48 kHz";
    default:
        return "Custom";
    }
}

const char *GetBitDepthLabel(const Core::WavBitDepth bit_depth) {
    switch (bit_depth) {
    case Core::WavBitDepth::PCM_16:
        return "16-bit PCM";
    case Core::WavBitDepth::FLOAT_32:
        return "32-bit float";
    default:
        return "Unknown";
    }
}

const char *GetInterpolationLabel(const Core::WavInterpolation interpolation) {
    switch (interpolation) {
    case Core::WavInterpolation::LINEAR:
        return "Linear";
    case Core::WavInterpolation::CUBIC:
        return "Cubic";
    default:
        return "Unknown";
    }
}

} // namespace

/**
 * @brief   Schedules the WAV export modal popup to open on the next DrawPopup() call in the caller's ID stack.
 * @param[in] apply_ir_default    Initial state of the "Apply cabinet IR" checkbox when the modal opens.
 * @param[in] anti_alias_default  Initial state of the "Anti-alias filter (8x)" checkbox when the modal opens.
 */
void WavExportControl::OpenPopup(const bool apply_ir_default, const bool anti_alias_default) {
    m_ShouldOpen = true;
    m_ApplyIr = apply_ir_default;
    m_Options.AntiAliasFilter = anti_alias_default;
    m_Error.clear();
    m_PreviewKey.reset();
}

/**
 * @brief   Draws the WAV export modal popup while open, validating options and starting the save dialog on confirm.
 * @param[in]     transient               Full transient result whose timestamps and raw traces are exported.
 * @param[in]     transient_data_version  Version counter used to refresh the cached clipping preview when data grows.
 * @param[in]     math_traces             Whole-run math channel traces aligned with `transient.Times`.
 * @param[in]     measured_span           Current visible or cursor span from the Transient tab.
 * @param[in,out] schematic               Schematic supplying measurement flags and net labels.
 * @param[in,out] exporter                Plot exporter owning the native save dialog and binary file write.
 * @param[in]     schematic_path          Current schematic file path for default naming, or empty when unsaved.
 * @param[in]     cabinet_ir              Shared session cabinet IR state available for optional convolution on export.
 * @param[in]     render_context          Optional provenance context used when writing a sidecar render report.
 */
void WavExportControl::DrawPopup(const Core::Transient &transient,
                                 const std::size_t transient_data_version,
                                 const std::span<const MathTrace> math_traces,
                                 const PlotSpan measured_span,
                                 Schematic &schematic,
                                 PlotExporter &exporter,
                                 const std::optional<std::filesystem::path> &schematic_path,
                                 const CabinetIrState &cabinet_ir,
                                 const WavRenderContext *render_context) {
    if (m_ShouldOpen) {
        ImGui::OpenPopup(WAV_POPUP);
        m_ShouldOpen = false;
    }
    if (!ImGui::BeginPopupModal(WAV_POPUP, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    const std::vector<WavTraceRef> traces = BuildWavTraceChoices(transient, schematic, math_traces);
    if (traces.empty()) {
        ImGui::TextDisabled("Measure a voltage, current, or math channel to export WAV audio.");
        if (ImGui::Button("Close")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return;
    }

    m_SelectedTrace = std::min(m_SelectedTrace, traces.size() - 1);
    const WavTraceRef &selected = traces[m_SelectedTrace];
    const PlotSpan span = ResolveWavSpan(transient, measured_span, m_IsWholeRun);

    DrawTraceAndSpan(traces);
    ImGui::Separator();
    DrawAudioOptions(cabinet_ir);
    ImGui::Separator();
    DrawScalingOptions(selected.Unit);
    ImGui::Separator();

    UpdatePreview(transient, selected, span, transient_data_version, cabinet_ir);
    const std::string &shown_error = !m_Error.empty() ? m_Error : m_Preview.Error;
    if (!shown_error.empty()) {
        ImGui::TextColored(GetErrorTextColor(), "%s", shown_error.c_str());
    } else if (m_Preview.ClippedSamples > 0) {
        ImGui::TextColored(GetErrorTextColor(),
                           "Warning: %zu of %zu samples will clip",
                           m_Preview.ClippedSamples,
                           m_Preview.SampleCount);
    } else {
        ImGui::TextDisabled("%zu samples", m_Preview.SampleCount);
    }

    ImGui::BeginDisabled(!m_Preview.Error.empty());
    if (PrimaryButton("Save WAV...")) {
        Save(transient, selected, span, schematic, exporter, schematic_path, cabinet_ir, render_context);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        m_Error.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void WavExportControl::DrawTraceAndSpan(const std::span<const WavTraceRef> traces) {
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * FIELD_WIDTH);
    if (ImGui::BeginCombo("Trace", traces[m_SelectedTrace].Label.c_str())) {
        for (std::size_t index = 0; index < traces.size(); ++index) {
            const bool is_selected = index == m_SelectedTrace;
            if (ImGui::Selectable(traces[index].Label.c_str(), is_selected)) {
                m_SelectedTrace = index;
                m_Error.clear();
            }
            if (is_selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    if (ImGui::RadioButton("Whole run", m_IsWholeRun)) {
        m_IsWholeRun = true;
        m_Error.clear();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Visible / cursor span", !m_IsWholeRun)) {
        m_IsWholeRun = false;
        m_Error.clear();
    }
}

void WavExportControl::DrawAudioOptions(const CabinetIrState &cabinet_ir) {
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * FIELD_WIDTH);
    if (ImGui::BeginCombo("Sample rate", GetSampleRateLabel(m_Options.SampleRateHz))) {
        for (const int rate : Core::WAV_SAMPLE_RATES) {
            if (ImGui::Selectable(GetSampleRateLabel(rate), rate == m_Options.SampleRateHz)) {
                m_Options.SampleRateHz = rate;
                m_Error.clear();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * FIELD_WIDTH);
    if (ImGui::BeginCombo("Bit depth", GetBitDepthLabel(m_Options.BitDepth))) {
        for (const Core::WavBitDepth depth : BIT_DEPTHS) {
            if (ImGui::Selectable(GetBitDepthLabel(depth), depth == m_Options.BitDepth)) {
                m_Options.BitDepth = depth;
                m_Error.clear();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * FIELD_WIDTH);
    if (ImGui::BeginCombo("Interpolation", GetInterpolationLabel(m_Options.Interpolation))) {
        for (const Core::WavInterpolation interpolation : INTERPOLATIONS) {
            if (ImGui::Selectable(GetInterpolationLabel(interpolation), interpolation == m_Options.Interpolation)) {
                m_Options.Interpolation = interpolation;
                m_Error.clear();
            }
        }
        ImGui::EndCombo();
    }

    if (ImGui::Checkbox("Remove DC offset", &m_Options.RemoveDcOffset)) {
        m_Error.clear();
    }

    if (ImGui::Checkbox("Anti-alias filter (8x)", &m_Options.AntiAliasFilter)) {
        m_Error.clear();
    }
    ImGui::SetItemTooltip("Oversample 8x and apply a 257-tap Blackman-Harris FIR low-pass filter before decimating "
                          "to suppress folded high-frequency harmonics");

    const bool has_ir = cabinet_ir.HasIr();
    bool apply_ir = has_ir && m_ApplyIr;
    ImGui::BeginDisabled(!has_ir);
    if (ImGui::Checkbox("Apply cabinet IR", &apply_ir)) {
        m_ApplyIr = apply_ir;
        m_Error.clear();
    }
    ImGui::EndDisabled();
    if (has_ir) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", cabinet_ir.GetDisplayName().c_str());
    } else {
        ImGui::SetItemTooltip("Load a cabinet IR in the Transient tab audio strip to enable convolution on export");
        ImGui::SameLine();
        ImGui::TextDisabled("No IR loaded");
    }

    if (ImGui::Checkbox("Save render report (.json)", &m_SaveRenderReport)) {
        m_Error.clear();
    }
    ImGui::SetItemTooltip("Write a sidecar JSON report with render settings, provenance, and pre-IR electrical levels");
}

void WavExportControl::DrawScalingOptions(const std::string &unit) {
    const bool is_peak = m_Options.ScalingMode == Core::WavScalingMode::PEAK_NORMALIZE;
    if (ImGui::RadioButton("Peak normalize", is_peak)) {
        m_Options.ScalingMode = Core::WavScalingMode::PEAK_NORMALIZE;
        m_Error.clear();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Fixed full scale", !is_peak)) {
        m_Options.ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE;
        m_Error.clear();
    }

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * FIELD_WIDTH);
    if (m_Options.ScalingMode == Core::WavScalingMode::PEAK_NORMALIZE) {
        if (ImGui::InputDouble("Headroom (dBFS)", &m_Options.TargetHeadroomDb, 0.5, 1.0, "%.2f")) {
            m_Error.clear();
        }
    } else {
        const std::string label = unit.empty() ? "Full scale" : std::format("Full scale ({})", unit);
        if (ImGui::InputDouble(label.c_str(), &m_Options.FullScaleVoltage, 0.1, 1.0, "%.4g")) {
            m_Error.clear();
        }
    }
}

void WavExportControl::UpdatePreview(const Core::Transient &transient,
                                     const WavTraceRef &trace,
                                     const PlotSpan span,
                                     const std::size_t transient_data_version,
                                     const CabinetIrState &cabinet_ir) {
    const bool apply_ir = m_ApplyIr && cabinet_ir.HasIr();
    const PreviewKey key{
        .TraceIndex = m_SelectedTrace,
        .DataVersion = transient_data_version,
        .IsWholeRun = m_IsWholeRun,
        .FromTime = span.From,
        .ToTime = span.To,
        .Options = m_Options,
        .ApplyIr = apply_ir,
        .IrRevision = cabinet_ir.GetRevision(),
    };
    if (m_PreviewKey && *m_PreviewKey == key) {
        return;
    }
    m_PreviewKey = key;
    m_Preview = {};

    const Core::ImpulseResponse *active_ir = apply_ir ? cabinet_ir.GetIr() : nullptr;
    const auto buffer =
        Core::ResampleTraceToAudio(transient.Times, *trace.Values, span.From, span.To, m_Options, active_ir);
    if (!buffer) {
        m_Preview.Error = buffer.error();
        return;
    }
    m_Preview.SampleCount = buffer->Samples.size();
    m_Preview.ClippedSamples = buffer->ClippedSamples;
}

void WavExportControl::Save(const Core::Transient &transient,
                            const WavTraceRef &trace,
                            const PlotSpan span,
                            const Schematic &schematic,
                            PlotExporter &exporter,
                            const std::optional<std::filesystem::path> &schematic_path,
                            const CabinetIrState &cabinet_ir,
                            const WavRenderContext *render_context) {
    const Core::ImpulseResponse *active_ir = (m_ApplyIr && cabinet_ir.HasIr()) ? cabinet_ir.GetIr() : nullptr;
    auto exported = Core::ExportTraceToWav(transient.Times, *trace.Values, span.From, span.To, m_Options, active_ir);
    if (!exported) {
        m_Error = exported.error();
        return;
    }
    std::optional<std::string> sidecar_report;
    if (m_SaveRenderReport) {
        Core::AudioRenderReportInput report_input;
        if (render_context != nullptr) {
            report_input.CircuitPathOrName = render_context->CircuitPathOrName;
            report_input.BackendName = render_context->BackendName;
            report_input.Transient = render_context->Transient;
        } else if (schematic_path) {
            report_input.CircuitPathOrName = schematic_path->string();
        }
        report_input.PwlSources = CollectPwlSourceReports(schematic);
        report_input.TraceLabel = trace.Label;
        report_input.TraceUnit = trace.Unit;
        report_input.NodeIndex = trace.NodeIndex;
        report_input.ExportFromTimeSeconds = span.From;
        report_input.ExportToTimeSeconds = span.To;
        report_input.ExportOptions = m_Options;
        sidecar_report =
            Core::FormatAudioRenderReportJson(Core::BuildAudioRenderReport(report_input, *exported, active_ir));
    }
    m_Error.clear();
    exporter.StartWav(std::move(exported->Bytes),
                      schematic_path,
                      SanitizeWavSuffix(trace.Label),
                      std::move(sidecar_report));
    ImGui::CloseCurrentPopup();
}

/**
 * @brief   Lists probed node voltages, probed currents, and math channels whose length matches the transient timeline.
 * @param[in]     transient    Transient result holding node voltages, currents, and timestamps.
 * @param[in,out] schematic    Schematic providing measurement flags and net labels.
 * @param[in]     math_traces  Whole-run math channels evaluated for the transient.
 * @return  Non-owning views of exportable traces; they must not outlive `transient` or `math_traces`.
 */
std::vector<WavTraceRef> BuildWavTraceChoices(const Core::Transient &transient,
                                              Schematic &schematic,
                                              const std::span<const MathTrace> math_traces) {
    std::vector<WavTraceRef> choices;
    const std::size_t sample_count = transient.Times.size();
    const Connectivity &connectivity = schematic.GetConnectivity();
    const Measurements &measurements = schematic.GetMeasurements();
    for (std::size_t node = 1; node < transient.NodeVoltages.size(); ++node) {
        if (measurements.IsVoltageMeasured(static_cast<int>(node))
            && transient.NodeVoltages[node].size() == sample_count) {
            choices.push_back({
                .Label = GetVoltageLabel(connectivity, static_cast<int>(node)),
                .Unit = "V",
                .Values = &transient.NodeVoltages[node],
                .NodeIndex = static_cast<int>(node),
            });
        }
    }
    for (const Core::ComponentTrace &current : transient.Currents) {
        if (measurements.IsCurrentMeasured(current.Name) && current.Values.size() == sample_count) {
            choices.push_back({
                .Label = std::format("I({})", current.Name),
                .Unit = "A",
                .Values = &current.Values,
            });
        }
    }
    for (const MathTrace &trace : math_traces) {
        if (trace.Values.size() == sample_count) {
            choices.push_back({.Label = trace.Label, .Unit = trace.Unit, .Values = &trace.Values});
        }
    }
    return choices;
}

/**
 * @brief   Collects electrical summaries and optional in-memory WAV provenance for every PWL source in a schematic.
 * @param[in] schematic  Schematic whose elements are inspected.
 * @return  One PwlSourceReport per voltage or current source currently configured as PWL.
 */
std::vector<Core::PwlSourceReport> CollectPwlSourceReports(const Schematic &schematic) {
    std::vector<Core::PwlSourceReport> reports;
    for (const std::unique_ptr<UIElement> &element : schematic.GetElements()) {
        if (!element) {
            continue;
        }
        const Core::Component &component = element->GetComponent();
        if (!Core::IsSource(component.GetType())) {
            continue;
        }
        const auto &source = static_cast<const Core::Source &>(component);
        if (source.GetSourceType() == Core::Source::SourceType::PWL) {
            reports.push_back(Core::SummarizePwlSource(source.GetName(), source.GetPWL()));
        }
    }
    return reports;
}

/**
 * @brief   Resolves the export time span to either the entire transient run or the clipped visible/cursor span.
 * @param[in] transient      Transient result whose first and last timestamps bound the run.
 * @param[in] measured_span  Visible or cursor span reported by the Transient tab.
 * @param[in] is_whole_run   True to export the whole run, false to clip `measured_span` to the run.
 * @return  Clamped time span inside `[Times.front(), Times.back()]`, or an empty span when `transient.Times` is empty.
 */
PlotSpan ResolveWavSpan(const Core::Transient &transient, const PlotSpan measured_span, const bool is_whole_run) {
    if (transient.Times.empty()) {
        return {};
    }
    const PlotSpan run{.From = transient.Times.front(), .To = transient.Times.back()};
    if (is_whole_run) {
        return run;
    }
    return ClipSpanToRun(measured_span, run);
}

/**
 * @brief   Converts a trace label such as "V(out)" or "I(R1)" into a lowercase filename suffix.
 * @param[in] label  Display label of the exported trace.
 * @return  Sanitized suffix containing lowercase ASCII alphanumerics and single hyphens, or "trace" if empty.
 */
std::string SanitizeWavSuffix(const std::string_view label) {
    std::string suffix;
    suffix.reserve(label.size());
    bool last_was_dash = true;
    for (const char raw : label) {
        const auto ch = static_cast<unsigned char>(raw);
        if (std::isalnum(ch) != 0) {
            suffix.push_back(static_cast<char>(std::tolower(ch)));
            last_was_dash = false;
        } else if (!last_was_dash) {
            suffix.push_back('-');
            last_was_dash = true;
        }
    }
    while (!suffix.empty() && suffix.back() == '-') {
        suffix.pop_back();
    }
    return suffix.empty() ? "trace" : suffix;
}

} // namespace GUI
