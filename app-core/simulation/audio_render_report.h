/**
 * @file    audio_render_report.h
 * @brief   Builds and formats deterministic sidecar JSON reports describing audio renders and electrical levels.
 */

#ifndef IMCSIM_AUDIO_RENDER_REPORT_H
#define IMCSIM_AUDIO_RENDER_REPORT_H

#include "circuit/components/source.h"
#include "simulation/analysis_settings.h"
#include "simulation/impulse_response.h"
#include "simulation/wav_export.h"
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Core {

/// Current schema version written into audio render report JSON documents.
inline constexpr int AUDIO_RENDER_REPORT_SCHEMA_VERSION = 1;

/**
 * @struct  PwlSourceReport
 * @brief   Electrical summary and optional in-memory WAV import provenance of one PWL source.
 */
struct PwlSourceReport {
    std::string SourceName;
    std::size_t PointCount = 0;
    double DurationSeconds = 0.0;
    double MeasuredPeak = 0.0;
    double MeasuredRms = 0.0;
    std::optional<double> ImportPeakScale;
    std::optional<int> ImportSampleRateHz;
};

/**
 * @struct  IrReportInfo
 * @brief   Cabinet or amplifier impulse-response metadata captured for one WAV render.
 */
struct IrReportInfo {
    bool IrApplied = false;
    std::optional<std::string> IrName;
    std::optional<bool> IrIsBuiltIn;
    std::optional<int> IrNativeSampleRateHz;
    std::optional<std::size_t> IrTapCount;
};

/**
 * @struct  AudioRenderReportInput
 * @brief   Context supplied by callers when building an AudioRenderReport around a completed WAV export.
 */
struct AudioRenderReportInput {
    std::optional<std::string> CircuitPathOrName;
    std::string TraceLabel;
    std::string TraceUnit;
    std::optional<int> NodeIndex;
    std::optional<std::string> BackendName;
    std::optional<TransientSettings> Transient;
    double ExportFromTimeSeconds = 0.0;
    double ExportToTimeSeconds = 0.0;
    WavExportOptions ExportOptions;
    std::vector<PwlSourceReport> PwlSources;
};

/**
 * @struct  AudioRenderReport
 * @brief   Complete reproducible render settings, provenance, and pre-IR electrical levels for one WAV export.
 * @details Fields whose origin is unknown stay empty and are named explicitly in `UnavailableProvenance` so reports
 *          never fabricate missing metadata.
 */
struct AudioRenderReport {
    int SchemaVersion = AUDIO_RENDER_REPORT_SCHEMA_VERSION;
    std::optional<std::string> CircuitName;
    std::string TraceLabel;
    std::string TraceUnit;
    std::optional<int> NodeIndex;
    std::optional<std::string> BackendName;
    std::optional<TransientSettings> Transient;
    double ExportFromTimeSeconds = 0.0;
    double ExportToTimeSeconds = 0.0;
    std::size_t SourceSampleCount = 0;
    std::optional<double> SourceEffectiveRateHz;
    std::vector<PwlSourceReport> PwlSources;
    int OutputSampleRateHz = 44'100;
    WavBitDepth BitDepth = WavBitDepth::PCM_16;
    WavInterpolation Interpolation = WavInterpolation::LINEAR;
    bool RemoveDcOffset = true;
    bool AntiAliasFilter = false;
    WavScalingMode ScalingMode = WavScalingMode::PEAK_NORMALIZE;
    double TargetHeadroomDb = -1.0;
    double FullScaleVoltage = 1.0;
    IrReportInfo Ir;
    double RawPreIrPeak = 0.0;
    double RawPreIrRms = 0.0;
    double PreIrAcPeak = 0.0;
    double PreIrAcRms = 0.0;
    double DcOffsetRemoved = 0.0;
    double ScaleFactor = 1.0;
    std::size_t OutputSampleCount = 0;
    std::size_t ClippedSamples = 0;
    /// Explicit identifiers of provenance fields that were unavailable when the report was generated.
    std::vector<std::string> UnavailableProvenance;
};

// Provenance helpers
std::string SanitizeReportLabelPath(std::string_view path_or_name);
PwlSourceReport SummarizePwlSource(std::string_view source_name, const PWLParameters &pwl);

// Building and serialization
AudioRenderReport BuildAudioRenderReport(const AudioRenderReportInput &input,
                                         const WavExportResult &export_result,
                                         const ImpulseResponse *impulse_response = nullptr);
std::string FormatAudioRenderReportJson(const AudioRenderReport &report);

} // namespace Core

#endif // IMCSIM_AUDIO_RENDER_REPORT_H
