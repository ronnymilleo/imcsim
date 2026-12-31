/**
 * @file    audio_render_report.cpp
 * @brief   Builds and formats deterministic sidecar JSON reports describing audio renders and electrical levels.
 */

#include "simulation/audio_render_report.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>

namespace Core {

namespace {

std::string_view GetBitDepthName(const WavBitDepth bit_depth) {
    switch (bit_depth) {
    case WavBitDepth::PCM_16:
        return "pcm_16";
    case WavBitDepth::FLOAT_32:
        return "float_32";
    default:
        return "unknown";
    }
}

std::string_view GetInterpolationName(const WavInterpolation interpolation) {
    switch (interpolation) {
    case WavInterpolation::LINEAR:
        return "linear";
    case WavInterpolation::CUBIC:
        return "cubic";
    default:
        return "unknown";
    }
}

std::string_view GetScalingModeName(const WavScalingMode mode) {
    switch (mode) {
    case WavScalingMode::PEAK_NORMALIZE:
        return "peak_normalize";
    case WavScalingMode::FIXED_FULL_SCALE:
        return "fixed_full_scale";
    default:
        return "unknown";
    }
}

std::string EscapeJsonString(const std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size() + 2);
    escaped.push_back('"');
    for (const char raw : text) {
        const auto ch = static_cast<unsigned char>(raw);
        switch (ch) {
        case '"':
            escaped += "\\\"";
            break;
        case '\\':
            escaped += "\\\\";
            break;
        case '\b':
            escaped += "\\b";
            break;
        case '\f':
            escaped += "\\f";
            break;
        case '\n':
            escaped += "\\n";
            break;
        case '\r':
            escaped += "\\r";
            break;
        case '\t':
            escaped += "\\t";
            break;
        default:
            if (ch < 0x20U) {
                escaped += std::format("\\u{:04x}", static_cast<unsigned int>(ch));
            } else {
                escaped.push_back(raw);
            }
            break;
        }
    }
    escaped.push_back('"');
    return escaped;
}

std::string FormatJsonDouble(const double value) {
    if (!std::isfinite(value)) {
        return "null";
    }
    const double normalized = value == 0.0 ? 0.0 : value;
    return std::format("{}", normalized);
}

std::string FormatJsonOptionalString(const std::optional<std::string> &value) {
    return value ? EscapeJsonString(*value) : "null";
}

std::string FormatJsonOptionalDouble(const std::optional<double> &value) {
    return value ? FormatJsonDouble(*value) : "null";
}

std::string FormatJsonOptionalInt(const std::optional<int> &value) {
    return value ? std::format("{}", *value) : "null";
}

std::string FormatJsonOptionalSize(const std::optional<std::size_t> &value) {
    return value ? std::format("{}", *value) : "null";
}

std::string FormatJsonOptionalBool(const std::optional<bool> &value) {
    if (!value) {
        return "null";
    }
    return *value ? "true" : "false";
}

std::string FormatJsonStringArray(const std::vector<std::string> &items) {
    if (items.empty()) {
        return "[]";
    }
    std::string out = "[";
    for (std::size_t index = 0; index < items.size(); ++index) {
        if (index > 0) {
            out += ", ";
        }
        out += EscapeJsonString(items[index]);
    }
    out.push_back(']');
    return out;
}

void AppendUnique(std::vector<std::string> &items, const std::string_view value) {
    if (std::ranges::find(items, value) == items.end()) {
        items.emplace_back(value);
    }
}

double ComputePwlRms(const std::vector<PWLPoint> &points, const double duration_seconds) {
    if (points.empty()) {
        return 0.0;
    }
    if (duration_seconds > 0.0 && points.size() >= 2) {
        double energy = 0.0;
        for (std::size_t index = 1; index < points.size(); ++index) {
            const double dt = points[index].Time - points[index - 1].Time;
            if (dt <= 0.0) {
                continue;
            }
            const double v0 = points[index - 1].Value;
            const double v1 = points[index].Value;
            // Exact integral of a linear segment's square over dt
            energy += dt * (v0 * v0 + v0 * v1 + v1 * v1) / 3.0;
        }
        return std::sqrt(energy / duration_seconds);
    }
    double sum_squares = 0.0;
    for (const PWLPoint &point : points) {
        sum_squares += point.Value * point.Value;
    }
    return std::sqrt(sum_squares / static_cast<double>(points.size()));
}

void AppendPwlSourcesJson(std::string &out, const std::vector<PwlSourceReport> &sources) {
    if (sources.empty()) {
        out += "  \"pwl_sources\": [],\n";
        return;
    }
    out += "  \"pwl_sources\": [\n";
    for (std::size_t index = 0; index < sources.size(); ++index) {
        const PwlSourceReport &source = sources[index];
        out += "    {\n";
        out += std::format("      \"source_name\": {},\n", EscapeJsonString(source.SourceName));
        out += std::format("      \"point_count\": {},\n", source.PointCount);
        out += std::format("      \"duration_seconds\": {},\n", FormatJsonDouble(source.DurationSeconds));
        out += std::format("      \"measured_peak\": {},\n", FormatJsonDouble(source.MeasuredPeak));
        out += std::format("      \"measured_rms\": {},\n", FormatJsonDouble(source.MeasuredRms));
        out += std::format("      \"import_peak_scale\": {},\n", FormatJsonOptionalDouble(source.ImportPeakScale));
        out += std::format("      \"import_sample_rate_hz\": {}\n", FormatJsonOptionalInt(source.ImportSampleRateHz));
        out += index + 1 < sources.size() ? "    },\n" : "    }\n";
    }
    out += "  ],\n";
}

} // namespace

/**
 * @brief   Strips Unix and Windows directory prefixes and drive letters so user paths never leak into a report.
 * @param[in] path_or_name  Raw file path or display label.
 * @return  Basename component without directory separators or drive prefix, or empty when nothing remains.
 */
std::string SanitizeReportLabelPath(std::string_view path_or_name) {
    while (!path_or_name.empty() && (path_or_name.back() == '/' || path_or_name.back() == '\\')) {
        path_or_name.remove_suffix(1);
    }
    const std::size_t last_sep = path_or_name.find_last_of("/\\");
    if (last_sep != std::string_view::npos) {
        path_or_name.remove_prefix(last_sep + 1);
    }
    if (path_or_name.size() >= 2 && std::isalpha(static_cast<unsigned char>(path_or_name[0])) != 0
        && path_or_name[1] == ':') {
        path_or_name.remove_prefix(2);
    }
    return std::string(path_or_name);
}

/**
 * @brief   Computes an electrical summary and copies optional in-memory WAV import provenance for one PWL source.
 * @param[in] source_name  Schematic reference designator of the source (such as "V1").
 * @param[in] pwl          PWL points and optional in-memory WAV provenance.
 * @return  Summary record ready for inclusion in an AudioRenderReport.
 */
PwlSourceReport SummarizePwlSource(const std::string_view source_name, const PWLParameters &pwl) {
    PwlSourceReport summary;
    summary.SourceName = std::string(source_name);
    summary.PointCount = pwl.Points.size();
    if (pwl.Points.size() >= 2) {
        summary.DurationSeconds = std::max(0.0, pwl.Points.back().Time - pwl.Points.front().Time);
    }
    for (const PWLPoint &point : pwl.Points) {
        summary.MeasuredPeak = std::max(summary.MeasuredPeak, std::abs(point.Value));
    }
    summary.MeasuredRms = ComputePwlRms(pwl.Points, summary.DurationSeconds);
    if (pwl.Provenance) {
        summary.ImportPeakScale = pwl.Provenance->WavPeakScale;
        summary.ImportSampleRateHz = pwl.Provenance->WavSampleRateHz;
    }
    return summary;
}

/**
 * @brief   Builds a reproducible AudioRenderReport from export context, WAV export statistics, and optional IR.
 * @param[in] input             Circuit, trace, simulation, and PWL context for the export.
 * @param[in] export_result     Statistics emitted by ExportTraceToWav() without altering DSP behavior.
 * @param[in] impulse_response  Applied impulse response, or null when exported dry.
 * @return  Populated report with unavailable provenance fields explicitly listed.
 */
AudioRenderReport BuildAudioRenderReport(const AudioRenderReportInput &input,
                                         const WavExportResult &export_result,
                                         const ImpulseResponse *impulse_response) {
    AudioRenderReport report;
    report.TraceLabel = input.TraceLabel;
    report.TraceUnit = input.TraceUnit;
    report.NodeIndex = input.NodeIndex;
    report.ExportFromTimeSeconds = input.ExportFromTimeSeconds;
    report.ExportToTimeSeconds = input.ExportToTimeSeconds;
    report.SourceSampleCount = export_result.SourceSampleCount;
    report.PwlSources = input.PwlSources;

    if (input.CircuitPathOrName) {
        const std::string sanitized = SanitizeReportLabelPath(*input.CircuitPathOrName);
        if (!sanitized.empty()) {
            report.CircuitName = sanitized;
        }
    }
    if (!report.CircuitName) {
        AppendUnique(report.UnavailableProvenance, "circuit_identity");
    }

    if (input.BackendName && !input.BackendName->empty()) {
        report.BackendName = *input.BackendName;
    } else {
        AppendUnique(report.UnavailableProvenance, "backend");
    }

    if (input.Transient) {
        report.Transient = *input.Transient;
    } else {
        AppendUnique(report.UnavailableProvenance, "transient_settings");
    }

    if (std::isfinite(export_result.SourceEffectiveRateHz) && export_result.SourceEffectiveRateHz > 0.0) {
        report.SourceEffectiveRateHz = export_result.SourceEffectiveRateHz;
    } else {
        AppendUnique(report.UnavailableProvenance, "source_effective_rate");
    }

    for (const PwlSourceReport &source : report.PwlSources) {
        if (!source.ImportPeakScale || !source.ImportSampleRateHz) {
            AppendUnique(report.UnavailableProvenance, "pwl_import_scaling");
            break;
        }
    }

    report.OutputSampleRateHz = input.ExportOptions.SampleRateHz;
    report.BitDepth = input.ExportOptions.BitDepth;
    report.Interpolation = input.ExportOptions.Interpolation;
    report.RemoveDcOffset = input.ExportOptions.RemoveDcOffset;
    report.AntiAliasFilter = input.ExportOptions.AntiAliasFilter;
    report.ScalingMode = input.ExportOptions.ScalingMode;
    report.TargetHeadroomDb = input.ExportOptions.TargetHeadroomDb;
    report.FullScaleVoltage = input.ExportOptions.FullScaleVoltage;

    if (impulse_response != nullptr) {
        report.Ir.IrApplied = true;
        const std::string sanitized_ir = SanitizeReportLabelPath(impulse_response->Name);
        if (!sanitized_ir.empty()) {
            report.Ir.IrName = sanitized_ir;
        } else {
            AppendUnique(report.UnavailableProvenance, "ir_identity");
        }
        report.Ir.IrIsBuiltIn = impulse_response->IsBuiltIn;
        report.Ir.IrNativeSampleRateHz = impulse_response->SampleRateHz;
        report.Ir.IrTapCount = impulse_response->Samples.size();
    }

    report.RawPreIrPeak = export_result.RawPreIrPeak;
    report.RawPreIrRms = export_result.RawPreIrRms;
    report.PreIrAcPeak = export_result.PreIrAcPeak;
    report.PreIrAcRms = export_result.PreIrAcRms;
    report.DcOffsetRemoved = export_result.DcOffsetRemoved;
    report.ScaleFactor = export_result.ScaleFactor;
    report.OutputSampleCount = export_result.SampleCount;
    report.ClippedSamples = export_result.ClippedSamples;
    return report;
}

/**
 * @brief   Formats an AudioRenderReport as deterministic pretty-printed JSON using standard C++ facilities.
 * @param[in] report  Report to serialize.
 * @return  UTF-8 JSON text ending with a newline.
 */
std::string FormatAudioRenderReportJson(const AudioRenderReport &report) {
    std::string out;
    out.reserve(1024);
    out += "{\n";
    out += std::format("  \"schema_version\": {},\n", report.SchemaVersion);

    out += "  \"circuit\": {\n";
    out += std::format("    \"name\": {}\n", FormatJsonOptionalString(report.CircuitName));
    out += "  },\n";

    out += "  \"trace\": {\n";
    out += std::format("    \"label\": {},\n", EscapeJsonString(report.TraceLabel));
    out += std::format("    \"unit\": {},\n", EscapeJsonString(report.TraceUnit));
    out += std::format("    \"node_index\": {}\n", FormatJsonOptionalInt(report.NodeIndex));
    out += "  },\n";

    out += "  \"simulation\": {\n";
    out += std::format("    \"backend\": {},\n", FormatJsonOptionalString(report.BackendName));
    if (report.Transient) {
        out += "    \"transient_settings\": {\n";
        out += std::format("      \"stop_time_seconds\": {},\n", FormatJsonDouble(report.Transient->StopTime));
        out += std::format("      \"max_time_step_seconds\": {},\n", FormatJsonDouble(report.Transient->TimeStep));
        out += std::format("      \"seed\": {}\n", report.Transient->Seed);
        out += "    },\n";
    } else {
        out += "    \"transient_settings\": null,\n";
    }
    out += std::format("    \"export_from_time_seconds\": {},\n", FormatJsonDouble(report.ExportFromTimeSeconds));
    out += std::format("    \"export_to_time_seconds\": {},\n", FormatJsonDouble(report.ExportToTimeSeconds));
    out += std::format("    \"source_sample_count\": {},\n", report.SourceSampleCount);
    out +=
        std::format("    \"source_effective_rate_hz\": {}\n", FormatJsonOptionalDouble(report.SourceEffectiveRateHz));
    out += "  },\n";

    AppendPwlSourcesJson(out, report.PwlSources);

    out += "  \"export_settings\": {\n";
    out += std::format("    \"output_sample_rate_hz\": {},\n", report.OutputSampleRateHz);
    out += std::format("    \"bit_depth\": {},\n", EscapeJsonString(GetBitDepthName(report.BitDepth)));
    out += std::format("    \"interpolation\": {},\n", EscapeJsonString(GetInterpolationName(report.Interpolation)));
    out += std::format("    \"remove_dc_offset\": {},\n", report.RemoveDcOffset ? "true" : "false");
    out += std::format("    \"anti_alias_filter\": {},\n", report.AntiAliasFilter ? "true" : "false");
    out += std::format("    \"scaling_mode\": {},\n", EscapeJsonString(GetScalingModeName(report.ScalingMode)));
    out += std::format("    \"target_headroom_db\": {},\n", FormatJsonDouble(report.TargetHeadroomDb));
    out += std::format("    \"full_scale_voltage\": {},\n", FormatJsonDouble(report.FullScaleVoltage));
    out += "    \"ir\": {\n";
    out += std::format("      \"applied\": {},\n", report.Ir.IrApplied ? "true" : "false");
    out += std::format("      \"name\": {},\n", FormatJsonOptionalString(report.Ir.IrName));
    out += std::format("      \"is_built_in\": {},\n", FormatJsonOptionalBool(report.Ir.IrIsBuiltIn));
    out += std::format("      \"native_sample_rate_hz\": {},\n", FormatJsonOptionalInt(report.Ir.IrNativeSampleRateHz));
    out += std::format("      \"tap_count\": {}\n", FormatJsonOptionalSize(report.Ir.IrTapCount));
    out += "    }\n";
    out += "  },\n";

    out += "  \"electrical_levels\": {\n";
    out += std::format("    \"raw_pre_ir_peak\": {},\n", FormatJsonDouble(report.RawPreIrPeak));
    out += std::format("    \"raw_pre_ir_rms\": {},\n", FormatJsonDouble(report.RawPreIrRms));
    out += std::format("    \"pre_ir_ac_peak\": {},\n", FormatJsonDouble(report.PreIrAcPeak));
    out += std::format("    \"pre_ir_ac_rms\": {},\n", FormatJsonDouble(report.PreIrAcRms));
    out += std::format("    \"dc_offset_removed\": {},\n", FormatJsonDouble(report.DcOffsetRemoved));
    out += std::format("    \"scale_factor\": {},\n", FormatJsonDouble(report.ScaleFactor));
    out += std::format("    \"output_sample_count\": {},\n", report.OutputSampleCount);
    out += std::format("    \"clipped_samples\": {}\n", report.ClippedSamples);
    out += "  },\n";

    out += std::format("  \"unavailable_provenance\": {}\n", FormatJsonStringArray(report.UnavailableProvenance));
    out += "}\n";
    return out;
}

} // namespace Core
