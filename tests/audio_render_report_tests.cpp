/**
 * @file    audio_render_report_tests.cpp
 * @brief   Tests for pre-IR export statistics, in-memory PWL provenance, sidecar JSON render reports, and safe path
 *          sanitization.
 */

#include "circuit/components/source.h"
#include "circuit/components/voltage_source.h"
#include "plots/plot_exporter.h"
#include "schematic/element_factory.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "simulation/audio_render_report.h"
#include "simulation/impulse_response.h"
#include "simulation/wav_export.h"
#include "windows/output_tabs/wav_export_control.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>
#include <string>
#include <vector>

namespace {

using Catch::Approx;

/**
 * @struct  TracePair
 * @brief   Synthetic transient timestamps and matching voltage samples.
 */
struct TracePair {
    std::vector<double> Times;
    std::vector<double> Values;
};

TracePair MakeBiasedSineTrace(const int sample_rate_hz, const double duration_s, const double dc, const double amp) {
    TracePair trace;
    const int count = static_cast<int>(std::lround(duration_s * static_cast<double>(sample_rate_hz)));
    trace.Times.reserve(static_cast<std::size_t>(count + 1));
    trace.Values.reserve(static_cast<std::size_t>(count + 1));
    for (int index = 0; index <= count; ++index) {
        const double t = static_cast<double>(index) / static_cast<double>(sample_rate_hz);
        trace.Times.push_back(t);
        trace.Values.push_back(dc + amp * std::sin(2.0 * std::numbers::pi * 1000.0 * t));
    }
    return trace;
}

Core::ImpulseResponse MakeSimpleFilterIr() {
    return Core::ImpulseResponse{
        .Name = "/home/alice/irs/cab_model.wav",
        .SampleRateHz = 48'000,
        .Samples = {0.5, -0.25, 0.125, 0.0625},
        .IsBuiltIn = false,
    };
}

std::string ReadWholeText(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::vector<std::byte> ReadWholeBinary(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    REQUIRE(file.good());
    const std::streamsize size = file.tellg();
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char *>(bytes.data()), size);
    return bytes;
}

bool ContainsString(const nlohmann::json &array, const std::string &value) {
    for (const auto &item : array) {
        if (item.is_string() && item.get<std::string>() == value) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("Pre-IR electrical levels stay identical across scaling modes and dry vs IR exports",
          "[audio_render_report]") {
    constexpr int SAMPLE_RATE = 48'000;
    const TracePair trace = MakeBiasedSineTrace(SAMPLE_RATE, 0.01, 2.0, 1.5);
    const Core::ImpulseResponse ir = MakeSimpleFilterIr();

    const Core::WavExportOptions peak_options{
        .SampleRateHz = SAMPLE_RATE,
        .BitDepth = Core::WavBitDepth::PCM_16,
        .Interpolation = Core::WavInterpolation::LINEAR,
        .RemoveDcOffset = true,
        .ScalingMode = Core::WavScalingMode::PEAK_NORMALIZE,
        .TargetHeadroomDb = -1.0,
    };
    const Core::WavExportOptions fixed_options{
        .SampleRateHz = SAMPLE_RATE,
        .BitDepth = Core::WavBitDepth::PCM_16,
        .Interpolation = Core::WavInterpolation::LINEAR,
        .RemoveDcOffset = true,
        .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
        .FullScaleVoltage = 4.0,
    };

    const auto dry_peak = Core::ExportTraceToWav(trace.Times, trace.Values, 0.0, 0.01, peak_options);
    const auto dry_fixed = Core::ExportTraceToWav(trace.Times, trace.Values, 0.0, 0.01, fixed_options);
    const auto wet_peak = Core::ExportTraceToWav(trace.Times, trace.Values, 0.0, 0.01, peak_options, &ir);
    const auto wet_fixed = Core::ExportTraceToWav(trace.Times, trace.Values, 0.0, 0.01, fixed_options, &ir);
    REQUIRE(dry_peak.has_value());
    REQUIRE(dry_fixed.has_value());
    REQUIRE(wet_peak.has_value());
    REQUIRE(wet_fixed.has_value());

    // Pre-IR peak/RMS and AC peak/RMS depend solely on the resampled trace and DC-removal choice
    CHECK(dry_peak->RawPreIrPeak == Approx(dry_fixed->RawPreIrPeak).margin(1e-12));
    CHECK(dry_peak->RawPreIrRms == Approx(dry_fixed->RawPreIrRms).margin(1e-12));
    CHECK(dry_peak->RawPreIrPeak == Approx(wet_peak->RawPreIrPeak).margin(1e-12));
    CHECK(dry_peak->RawPreIrRms == Approx(wet_peak->RawPreIrRms).margin(1e-12));
    CHECK(dry_peak->RawPreIrPeak == Approx(wet_fixed->RawPreIrPeak).margin(1e-12));
    CHECK(dry_peak->RawPreIrRms == Approx(wet_fixed->RawPreIrRms).margin(1e-12));

    CHECK(dry_peak->PreIrAcPeak == Approx(dry_fixed->PreIrAcPeak).margin(1e-12));
    CHECK(dry_peak->PreIrAcRms == Approx(dry_fixed->PreIrAcRms).margin(1e-12));
    CHECK(dry_peak->PreIrAcPeak == Approx(wet_peak->PreIrAcPeak).margin(1e-12));
    CHECK(dry_peak->PreIrAcRms == Approx(wet_peak->PreIrAcRms).margin(1e-12));

    // Raw pre-IR peak includes the +2 V DC bias (~3.5 V), while pre-IR AC peak removes it (~1.5 V)
    CHECK(dry_peak->RawPreIrPeak == Approx(3.5).margin(0.02));
    CHECK(dry_peak->PreIrAcPeak == Approx(1.5).margin(0.02));
    CHECK(dry_peak->DcOffsetRemoved == Approx(2.0).margin(0.02));

    // Source knot accounting reflects the raw transient points in [from_time, to_time]
    CHECK(dry_peak->SourceSampleCount == trace.Times.size());
    CHECK(dry_peak->SourceEffectiveRateHz == Approx(static_cast<double>(SAMPLE_RATE)).margin(1e-6));

    // Scaling modes produce distinct WAV bytes while sharing identical pre-IR statistics
    CHECK(dry_peak->Bytes != dry_fixed->Bytes);
    CHECK(dry_peak->Bytes != wet_peak->Bytes);
}

TEST_CASE("Audio render report sanitizes Unix and Windows absolute paths and escapes JSON", "[audio_render_report]") {
    CHECK(Core::SanitizeReportLabelPath("/home/alice/projects/pedal.imcsim") == "pedal.imcsim");
    CHECK(Core::SanitizeReportLabelPath("C:\\Users\\alice\\Music\\pedal.imcsim") == "pedal.imcsim");
    CHECK(Core::SanitizeReportLabelPath("D:/mixed/path/cab.wav") == "cab.wav");
    CHECK(Core::SanitizeReportLabelPath("C:relative.wav") == "relative.wav");
    CHECK(Core::SanitizeReportLabelPath("/trailing/slash/") == "slash");
    CHECK(Core::SanitizeReportLabelPath("/") == "");

    const TracePair trace = MakeBiasedSineTrace(48'000, 0.005, 0.0, 1.0);
    const Core::WavExportOptions options{.SampleRateHz = 48'000};
    const auto exported = Core::ExportTraceToWav(trace.Times, trace.Values, 0.0, 0.005, options);
    REQUIRE(exported.has_value());

    const Core::ImpulseResponse ir{
        .Name = "C:\\Users\\secret\\irs\\my\"cab\t1.wav",
        .SampleRateHz = 48'000,
        .Samples = {1.0},
        .IsBuiltIn = false,
    };
    const Core::AudioRenderReportInput input{
        .CircuitPathOrName = "/home/secret/private/fuzz.imcsim",
        .TraceLabel = "V(\"out\")",
        .TraceUnit = "V",
        .NodeIndex = 3,
        .BackendName = "nodalys",
        .Transient = Core::TransientSettings{.StopTime = 0.005, .TimeStep = 10e-6, .Seed = 42},
        .ExportFromTimeSeconds = 0.0,
        .ExportToTimeSeconds = 0.005,
        .ExportOptions = options,
    };
    const Core::AudioRenderReport report = Core::BuildAudioRenderReport(input, *exported, &ir);
    const std::string json_text = Core::FormatAudioRenderReportJson(report);

    // No absolute user paths leak into the serialized report
    CHECK(json_text.find("/home/secret") == std::string::npos);
    CHECK(json_text.find("C:\\Users\\secret") == std::string::npos);
    CHECK(json_text.find("Users") == std::string::npos);

    const nlohmann::json parsed = nlohmann::json::parse(json_text);
    CHECK(parsed["schema_version"] == Core::AUDIO_RENDER_REPORT_SCHEMA_VERSION);
    CHECK(parsed["circuit"]["name"] == "fuzz.imcsim");
    CHECK(parsed["trace"]["label"] == "V(\"out\")");
    CHECK(parsed["trace"]["node_index"] == 3);
    CHECK(parsed["simulation"]["backend"] == "nodalys");
    CHECK(parsed["simulation"]["transient_settings"]["seed"] == 42);
    CHECK(parsed["export_settings"]["remove_dc_offset"] == true);
    CHECK(parsed["export_settings"]["anti_alias_filter"] == false);
    CHECK(parsed["export_settings"]["ir"]["applied"] == true);
    CHECK(parsed["export_settings"]["ir"]["name"] == "my\"cab\t1.wav");
    CHECK(parsed["export_settings"]["ir"]["is_built_in"] == false);
    CHECK(parsed["export_settings"]["ir"]["tap_count"] == 1);
    CHECK(parsed["unavailable_provenance"].empty());

    // Explicit anti-alias filter flag is preserved in serialized JSON
    Core::AudioRenderReportInput filtered_input = input;
    filtered_input.ExportOptions.AntiAliasFilter = true;
    const Core::AudioRenderReport filtered_report = Core::BuildAudioRenderReport(filtered_input, *exported, &ir);
    const nlohmann::json filtered_json = nlohmann::json::parse(Core::FormatAudioRenderReportJson(filtered_report));
    CHECK(filtered_json["export_settings"]["anti_alias_filter"] == true);
}

TEST_CASE("Audio render report explicitly lists unavailable provenance fields", "[audio_render_report]") {
    Core::WavExportResult empty_result;
    empty_result.SampleCount = 10;
    empty_result.SourceEffectiveRateHz = 0.0;

    const Core::ImpulseResponse unnamed_ir{
        .Name = "",
        .SampleRateHz = 44'100,
        .Samples = {1.0},
        .IsBuiltIn = false,
    };
    const Core::PWLParameters manual_pwl{
        .Points = {{0.0, 0.0}, {1e-3, 1.0}, {2e-3, -1.0}},
        .Provenance = std::nullopt,
    };
    const Core::AudioRenderReportInput input{
        .TraceLabel = "V(out)",
        .TraceUnit = "V",
        .PwlSources = {Core::SummarizePwlSource("V1", manual_pwl)},
    };
    const Core::AudioRenderReport report = Core::BuildAudioRenderReport(input, empty_result, &unnamed_ir);
    const nlohmann::json parsed = nlohmann::json::parse(Core::FormatAudioRenderReportJson(report));

    CHECK(parsed["circuit"]["name"].is_null());
    CHECK(parsed["simulation"]["backend"].is_null());
    CHECK(parsed["simulation"]["transient_settings"].is_null());
    CHECK(parsed["simulation"]["source_effective_rate_hz"].is_null());
    CHECK(parsed["pwl_sources"][0]["import_peak_scale"].is_null());
    CHECK(parsed["pwl_sources"][0]["import_sample_rate_hz"].is_null());
    CHECK(parsed["export_settings"]["anti_alias_filter"] == false);
    CHECK(parsed["export_settings"]["ir"]["name"].is_null());

    const auto &unavailable = parsed["unavailable_provenance"];
    CHECK(ContainsString(unavailable, "circuit_identity"));
    CHECK(ContainsString(unavailable, "backend"));
    CHECK(ContainsString(unavailable, "transient_settings"));
    CHECK(ContainsString(unavailable, "source_effective_rate"));
    CHECK(ContainsString(unavailable, "pwl_import_scaling"));
    CHECK(ContainsString(unavailable, "ir_identity"));
}

TEST_CASE("PWL WAV provenance stays in memory and never changes schematic JSON", "[audio_render_report]") {
    GUI::Schematic without_prov;
    without_prov.AddElement(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0));
    auto &src_without = static_cast<Core::Source &>(without_prov.GetElement(0).GetComponent());
    src_without.SetSourceType(Core::Source::SourceType::PWL);
    src_without.SetPWL({.Points = {{0.0, 0.0}, {0.001, 0.5}, {0.002, -0.5}}, .Provenance = std::nullopt});

    GUI::Schematic with_prov;
    with_prov.AddElement(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0));
    auto &src_with = static_cast<Core::Source &>(with_prov.GetElement(0).GetComponent());
    src_with.SetSourceType(Core::Source::SourceType::PWL);
    src_with.SetPWL({
        .Points = {{0.0, 0.0}, {0.001, 0.5}, {0.002, -0.5}},
        .Provenance = Core::PwlProvenance{.WavPeakScale = 0.5, .WavSampleRateHz = 44'100},
    });

    const std::string saved_without = GUI::SaveSchematic(without_prov.GetElements(),
                                                         without_prov.GetWires(),
                                                         without_prov.GetSimulationSettings(),
                                                         {});
    const std::string saved_with =
        GUI::SaveSchematic(with_prov.GetElements(), with_prov.GetWires(), with_prov.GetSimulationSettings(), {});
    CHECK(saved_without == saved_with);

    // Report helper captures in-memory provenance when present
    const std::vector<Core::PwlSourceReport> with_reports = GUI::CollectPwlSourceReports(with_prov);
    REQUIRE(with_reports.size() == 1U);
    CHECK(with_reports[0].ImportPeakScale == Approx(0.5));
    CHECK(with_reports[0].ImportSampleRateHz == 44'100);
    CHECK(with_reports[0].PointCount == 3U);
    CHECK(with_reports[0].MeasuredPeak == Approx(0.5));

    // Reloaded schematic has no fabricated provenance
    const auto reloaded = GUI::LoadSchematic(saved_with);
    REQUIRE(reloaded.has_value());
    REQUIRE(reloaded->Elements.size() == 1U);
    const auto &reloaded_src = static_cast<const Core::Source &>(reloaded->Elements[0]->GetComponent());
    CHECK_FALSE(reloaded_src.GetPWL().Provenance.has_value());
}

TEST_CASE("WriteWavWithOptionalSidecar preserves WAV bytes and writes sidecar JSON only when requested",
          "[audio_render_report]") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "imcsim_render_report_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);

    const std::filesystem::path wav_path = dir / "tone.wav";
    const std::filesystem::path sidecar_path = GUI::GetWavSidecarReportPath(wav_path);
    CHECK(sidecar_path == dir / "tone.render-report.json");

    const std::vector<std::byte> wav_bytes = {std::byte{0x52}, std::byte{0x49}, std::byte{0x46}, std::byte{0x46}};
    REQUIRE(GUI::WriteWavWithOptionalSidecar(wav_path, wav_bytes, std::nullopt).has_value());
    CHECK(ReadWholeBinary(wav_path) == wav_bytes);
    CHECK_FALSE(std::filesystem::exists(sidecar_path));

    const std::string report_json = "{\"schema_version\": 1}\n";
    REQUIRE(GUI::WriteWavWithOptionalSidecar(wav_path, wav_bytes, report_json).has_value());
    CHECK(ReadWholeBinary(wav_path) == wav_bytes);
    CHECK(ReadWholeText(sidecar_path) == report_json);

    std::filesystem::remove_all(dir);
}
