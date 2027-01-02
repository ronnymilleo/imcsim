/**
 * @file    wav_export_control.h
 * @brief   Popup dialog and trace/span helpers for exporting a transient trace as a mono WAV audio file.
 */

#ifndef IMCSIM_WAV_EXPORT_CONTROL_H
#define IMCSIM_WAV_EXPORT_CONTROL_H

#include "plots/math_channels.h"
#include "plots/plot_exporter.h"
#include "plots/plot_types.h"
#include "results/cabinet_ir_state.h"
#include "schematic/schematic.h"
#include "simulation/analysis_settings.h"
#include "simulation/audio_render_report.h"
#include "simulation/simulation_results.h"
#include "simulation/wav_export.h"
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @struct  WavTraceRef
 * @brief   Non-owning view of one exportable transient trace (node voltage, component current, or math channel).
 */
struct WavTraceRef {
    std::string Label;
    std::string Unit;
    const std::vector<double> *Values = nullptr; ///< Points into Core::Transient or MathTrace; must not outlive them.
    std::optional<int> NodeIndex;                ///< Schematic node index for voltage traces, or empty otherwise.
};

/**
 * @struct  WavRenderContext
 * @brief   Optional provenance context forwarded from the Output window into WAV render-report generation.
 */
struct WavRenderContext {
    std::optional<std::string> CircuitPathOrName;
    std::optional<std::string> BackendName;
    std::optional<Core::TransientSettings> Transient;
};

/**
 * @class   WavExportControl
 * @brief   Modal popup that lets the user pick a transient trace, time span, and audio options, previews validation
 *          errors and clipping, and starts a WAV save dialog through PlotExporter.
 */
class WavExportControl {
public:
    void OpenPopup(bool apply_ir_default = false);
    void DrawPopup(const Core::Transient &transient,
                   std::size_t transient_data_version,
                   std::span<const MathTrace> math_traces,
                   PlotSpan measured_span,
                   Schematic &schematic,
                   PlotExporter &exporter,
                   const std::optional<std::filesystem::path> &schematic_path,
                   const CabinetIrState &cabinet_ir,
                   const WavRenderContext *render_context = nullptr);
    const Core::WavExportOptions &GetOptions() const;

private:
    struct PreviewKey {
        std::size_t TraceIndex = 0;
        std::size_t DataVersion = 0;
        bool IsWholeRun = true;
        double FromTime = 0.0;
        double ToTime = 0.0;
        Core::WavExportOptions Options;
        bool ApplyIr = false;
        std::size_t IrRevision = 0;

        bool operator==(const PreviewKey &) const = default;
    };

    struct PreviewState {
        std::string Error;
        std::size_t SampleCount = 0;
        std::size_t ClippedSamples = 0;
    };

    Core::WavExportOptions m_Options;
    std::size_t m_SelectedTrace = 0;
    bool m_IsWholeRun = true;
    bool m_ApplyIr = false;
    bool m_SaveRenderReport = false;
    bool m_ShouldOpen = false;
    std::string m_Error; ///< Error from the last save attempt, or empty.
    std::optional<PreviewKey> m_PreviewKey;
    PreviewState m_Preview;

    void DrawTraceAndSpan(std::span<const WavTraceRef> traces);
    void DrawAudioOptions(const CabinetIrState &cabinet_ir);
    void DrawScalingOptions(const std::string &unit);
    void UpdatePreview(const Core::Transient &transient,
                       const WavTraceRef &trace,
                       PlotSpan span,
                       std::size_t transient_data_version,
                       const CabinetIrState &cabinet_ir);
    void Save(const Core::Transient &transient,
              const WavTraceRef &trace,
              PlotSpan span,
              const Schematic &schematic,
              PlotExporter &exporter,
              const std::optional<std::filesystem::path> &schematic_path,
              const CabinetIrState &cabinet_ir,
              const WavRenderContext *render_context);
};

// Helpers
std::vector<WavTraceRef>
BuildWavTraceChoices(const Core::Transient &transient, Schematic &schematic, std::span<const MathTrace> math_traces);
std::vector<Core::PwlSourceReport> CollectPwlSourceReports(const Schematic &schematic);
PlotSpan ResolveWavSpan(const Core::Transient &transient, PlotSpan measured_span, bool is_whole_run);
std::string SanitizeWavSuffix(std::string_view label);

} // namespace GUI

#endif // IMCSIM_WAV_EXPORT_CONTROL_H
