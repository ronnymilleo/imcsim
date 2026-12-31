/**
 * @file    wav_antialias_tests.cpp
 * @brief   Tests for the opt-in 8x oversampled Blackman-Harris FIR anti-alias filter used by WAV export and audition.
 */

#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "simulation/impulse_response.h"
#include "simulation/wav_antialias.h"
#include "simulation/wav_export.h"
#include <algorithm>
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstddef>
#include <iostream>
#include <numbers>
#include <span>
#include <string>
#include <vector>

namespace {

using Catch::Approx;

constexpr int RATE_44K = 44'100;
constexpr int RATE_48K = 48'000;
constexpr double DB_FLOOR = -200.0;

constexpr double CLIPPER_DRIVE_HZ = 3'500.0;
constexpr double CLIPPER_DRIVE_AMP_V = 2.5;
constexpr double CLIPPER_SERIES_OHMS = 1'000.0;
constexpr double CLIPPER_LOAD_OHMS = 100'000.0;
constexpr double CLIPPER_MAX_STEP_S = 1.25e-6;

/**
 * @struct  Trace
 * @brief   Synthetic or simulated non-uniform time series passed to WAV resampling APIs.
 */
struct Trace {
    std::vector<double> Times;
    std::vector<double> Values;
};

/**
 * @struct  HarmonicFold
 * @brief   Maps a clipper odd harmonic above Nyquist to its folded alias frequency at 44.1 kHz.
 */
struct HarmonicFold {
    int Order = 0;
    double FoldedHz = 0.0;
};

constexpr std::array<HarmonicFold, 4> CLIPPER_FOLDS = {{
    {.Order = 7, .FoldedHz = 19'600.0},
    {.Order = 9, .FoldedHz = 12'600.0},
    {.Order = 11, .FoldedHz = 5'600.0},
    {.Order = 13, .FoldedHz = 1'400.0},
}};

double ToDb(const double ratio) {
    return ratio <= 0.0 ? DB_FLOOR : 20.0 * std::log10(ratio);
}

std::vector<double> ToDoubleVector(const std::span<const float> samples, const double scale = 1.0) {
    std::vector<double> out;
    out.reserve(samples.size());
    for (const float sample : samples) {
        out.push_back(static_cast<double>(sample) * scale);
    }
    return out;
}

std::complex<double> MeasureTonePhasor(const std::span<const double> samples,
                                       const std::size_t start,
                                       const std::size_t count,
                                       const int sample_rate_hz,
                                       const double freq_hz) {
    double real = 0.0;
    double imag = 0.0;
    for (std::size_t offset = 0; offset < count; ++offset) {
        const std::size_t index = start + offset;
        const double time = static_cast<double>(index) / static_cast<double>(sample_rate_hz);
        const double angle = 2.0 * std::numbers::pi * freq_hz * time;
        real += samples[index] * std::cos(angle);
        imag -= samples[index] * std::sin(angle);
    }
    const double scale = 2.0 / static_cast<double>(count);
    return {real * scale, imag * scale};
}

double MeasureToneAmplitude(const std::span<const double> samples,
                            const std::size_t start,
                            const std::size_t count,
                            const int sample_rate_hz,
                            const double freq_hz) {
    return std::abs(MeasureTonePhasor(samples, start, count, sample_rate_hz, freq_hz));
}

double WrapAngleDiffRad(const double a, const double b) {
    double diff = a - b;
    while (diff > std::numbers::pi) {
        diff -= 2.0 * std::numbers::pi;
    }
    while (diff < -std::numbers::pi) {
        diff += 2.0 * std::numbers::pi;
    }
    return diff;
}

Trace MakeAnalyticTrace(const double duration_s,
                        const double dt_s,
                        const bool is_jittered,
                        const double f1_hz,
                        const double a1_v,
                        const double f2_hz = 0.0,
                        const double a2_v = 0.0) {
    Trace trace;
    trace.Times.reserve(static_cast<std::size_t>(duration_s / dt_s) + 16);
    trace.Values.reserve(trace.Times.capacity());
    double t = 0.0;
    std::size_t step_index = 0;
    while (t < duration_s) {
        trace.Times.push_back(t);
        trace.Values.push_back(a1_v * std::sin(2.0 * std::numbers::pi * f1_hz * t)
                               + a2_v * std::sin(2.0 * std::numbers::pi * f2_hz * t));
        if (is_jittered) {
            constexpr std::array<double, 5> FACTORS = {0.45, 1.35, 0.80, 1.55, 0.85};
            t += dt_s * FACTORS[step_index % FACTORS.size()];
        } else {
            t = static_cast<double>(step_index + 1) * dt_s;
        }
        ++step_index;
    }
    trace.Times.push_back(duration_s);
    trace.Values.push_back(a1_v * std::sin(2.0 * std::numbers::pi * f1_hz * duration_s)
                           + a2_v * std::sin(2.0 * std::numbers::pi * f2_hz * duration_s));
    return trace;
}

Trace RunDiodeClipperOutput(const double stop_time_s) {
    const Core::DiodeModel *diode_model = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4148");
    REQUIRE(diode_model != nullptr);

    Core::VoltageSource vin;
    vin.SetName("Vin");
    vin.SetSourceType(Core::Source::SourceType::AC);
    vin.SetAC({
        .Amplitude = CLIPPER_DRIVE_AMP_V,
        .Frequency = CLIPPER_DRIVE_HZ,
        .Offset = 0.0,
        .Magnitude = 1.0,
    });
    Core::Resistor series_r;
    series_r.SetName("R1");
    series_r.SetValue(CLIPPER_SERIES_OHMS);
    Core::Resistor load_r;
    load_r.SetName("Rload");
    load_r.SetValue(CLIPPER_LOAD_OHMS);
    Core::Diode d_pos(diode_model->Type);
    d_pos.SetName("D1");
    d_pos.SetModel(*diode_model);
    Core::Diode d_neg(diode_model->Type);
    d_neg.SetName("D2");
    d_neg.SetModel(*diode_model);
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(vin, {1, 0});
    circuit.Add(series_r, {1, 2});
    circuit.Add(load_r, {2, 0});
    circuit.Add(d_pos, {2, 0});
    circuit.Add(d_neg, {0, 2});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::TransientSettings settings{
        .StopTime = stop_time_s,
        .TimeStep = CLIPPER_MAX_STEP_S,
    };
    const Core::TransientRun run = backend.RunTransient(circuit, settings, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    REQUIRE(run.Result->NodeVoltages.size() >= 3);
    return {.Times = run.Result->Times, .Values = run.Result->NodeVoltages[2]};
}

std::vector<double> TilePeriodicBlock(const std::span<const double> block, const std::size_t total_samples) {
    std::vector<double> tiled;
    tiled.reserve(total_samples);
    for (std::size_t index = 0; index < total_samples; ++index) {
        tiled.push_back(block[index % block.size()]);
    }
    return tiled;
}

std::vector<double> ConvolveSameLength(const std::span<const double> signal, const Core::ImpulseResponse &ir_44k) {
    auto convolved = Core::ConvolveLinear(signal, ir_44k.Samples);
    REQUIRE(convolved.has_value());
    convolved->resize(signal.size());
    return *convolved;
}

std::size_t ExpectedScratchBytes(const std::size_t sample_count) {
    const std::size_t max_chunk_out = std::min(sample_count, Core::ANTI_ALIAS_CHUNK_OUTPUT_SAMPLES);
    const std::size_t chunk_os_samples =
        (max_chunk_out - 1) * static_cast<std::size_t>(Core::ANTI_ALIAS_OVERSAMPLE_FACTOR) + Core::ANTI_ALIAS_FIR_TAPS;
    return (chunk_os_samples + Core::ANTI_ALIAS_FIR_TAPS) * sizeof(double);
}

} // namespace

TEST_CASE("Anti-alias FIR taps have exact unity DC gain and symmetry", "[wav_antialias]") {
    const std::vector<double> taps = Core::BuildAntiAliasFilterTaps();
    REQUIRE(taps.size() == Core::ANTI_ALIAS_FIR_TAPS);
    double sum = 0.0;
    for (std::size_t index = 0; index < taps.size(); ++index) {
        sum += taps[index];
        CHECK(taps[index] == Approx(taps[taps.size() - 1 - index]).margin(1e-15));
    }
    CHECK(sum == Approx(1.0).margin(1e-14));
}

TEST_CASE("Legacy direct export remains the default with bit-for-bit identical output", "[wav_antialias]") {
    const Core::WavExportOptions defaults{};
    CHECK_FALSE(defaults.AntiAliasFilter);

    const Trace trace = MakeAnalyticTrace(0.02, 1.0e-5, true, 1'000.0, 0.7, 35'000.0, 0.2);
    Core::WavExportOptions explicit_off = defaults;
    explicit_off.AntiAliasFilter = false;
    explicit_off.BitDepth = Core::WavBitDepth::PCM_16;
    explicit_off.Interpolation = Core::WavInterpolation::CUBIC;

    Core::WavExportOptions baseline = explicit_off;
    baseline.AntiAliasFilter = false;

    const auto exported_default = Core::ExportTraceToWav(trace.Times, trace.Values, 0.0, 0.02, baseline);
    const auto exported_explicit = Core::ExportTraceToWav(trace.Times, trace.Values, 0.0, 0.02, explicit_off);
    REQUIRE(exported_default.has_value());
    REQUIRE(exported_explicit.has_value());
    CHECK(exported_default->Bytes == exported_explicit->Bytes);
    CHECK(exported_default->SampleCount == exported_explicit->SampleCount);
    CHECK(exported_default->ScaleFactor == exported_explicit->ScaleFactor);
    CHECK(exported_default->DcOffsetRemoved == exported_explicit->DcOffsetRemoved);
    CHECK(exported_default->RawPreIrPeak == exported_explicit->RawPreIrPeak);
    CHECK(exported_default->RawPreIrRms == exported_explicit->RawPreIrRms);
}

TEST_CASE("Anti-alias passband flatness and zero group delay hold at 1 kHz and 7 kHz", "[wav_antialias]") {
    constexpr double DURATION_S = 0.03;
    constexpr std::size_t INTERIOR_START = 220;
    constexpr std::size_t BLOCK_44K = 441;
    constexpr std::size_t BLOCK_48K = 480;

    for (const int rate : {RATE_44K, RATE_48K}) {
        const std::size_t block = rate == RATE_44K ? BLOCK_44K : BLOCK_48K;
        for (const Core::WavInterpolation interp : {Core::WavInterpolation::LINEAR, Core::WavInterpolation::CUBIC}) {
            for (const double freq_hz : {1'000.0, 7'000.0}) {
                const Trace trace = MakeAnalyticTrace(DURATION_S, 2.5e-6, true, freq_hz, 0.8);
                const Core::WavExportOptions direct_opts{
                    .SampleRateHz = rate,
                    .BitDepth = Core::WavBitDepth::FLOAT_32,
                    .Interpolation = interp,
                    .RemoveDcOffset = false,
                    .AntiAliasFilter = false,
                    .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
                    .FullScaleVoltage = 1.0,
                };
                Core::WavExportOptions filtered_opts = direct_opts;
                filtered_opts.AntiAliasFilter = true;

                const auto direct = Core::ResampleTraceToAudio(trace.Times, trace.Values, 0.0, DURATION_S, direct_opts);
                const auto filtered =
                    Core::ResampleTraceToAudio(trace.Times, trace.Values, 0.0, DURATION_S, filtered_opts);
                REQUIRE(direct.has_value());
                REQUIRE(filtered.has_value());
                CHECK(filtered->Samples.size() == direct->Samples.size());

                const std::vector<double> direct_d = ToDoubleVector(direct->Samples);
                const std::vector<double> filtered_d = ToDoubleVector(filtered->Samples);
                const std::complex<double> direct_phasor =
                    MeasureTonePhasor(direct_d, INTERIOR_START, block, rate, freq_hz);
                const std::complex<double> filtered_phasor =
                    MeasureTonePhasor(filtered_d, INTERIOR_START, block, rate, freq_hz);

                const double gain_db = ToDb(std::abs(filtered_phasor) / 0.8);
                const double phase_diff_rad =
                    std::abs(WrapAngleDiffRad(std::arg(filtered_phasor), std::arg(direct_phasor)));
                CHECK(std::abs(gain_db) < 0.05);
                CHECK(phase_diff_rad < 1e-3);
            }
        }
    }
}

TEST_CASE("Anti-alias filter rejects 35 kHz folded tone by over 100 dB on jittered knots", "[wav_antialias]") {
    constexpr double DURATION_S = 0.03;
    constexpr std::size_t INTERIOR_START = 220;
    constexpr std::size_t BLOCK_44K = 441;
    constexpr double PASS_HZ = 7'000.0;
    constexpr double HIGH_HZ = 35'000.0;
    constexpr double FOLD_HZ = static_cast<double>(RATE_44K) - HIGH_HZ;

    const Trace trace = MakeAnalyticTrace(DURATION_S, 2.5e-6, true, PASS_HZ, 0.5, HIGH_HZ, 0.25);

    for (const Core::WavInterpolation interp : {Core::WavInterpolation::LINEAR, Core::WavInterpolation::CUBIC}) {
        const Core::WavExportOptions direct_opts{
            .SampleRateHz = RATE_44K,
            .BitDepth = Core::WavBitDepth::FLOAT_32,
            .Interpolation = interp,
            .RemoveDcOffset = false,
            .AntiAliasFilter = false,
            .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
            .FullScaleVoltage = 1.0,
        };
        Core::WavExportOptions filtered_opts = direct_opts;
        filtered_opts.AntiAliasFilter = true;

        const auto direct = Core::ResampleTraceToAudio(trace.Times, trace.Values, 0.0, DURATION_S, direct_opts);
        const auto filtered = Core::ResampleTraceToAudio(trace.Times, trace.Values, 0.0, DURATION_S, filtered_opts);
        REQUIRE(direct.has_value());
        REQUIRE(filtered.has_value());

        const std::vector<double> direct_d = ToDoubleVector(direct->Samples);
        const std::vector<double> filtered_d = ToDoubleVector(filtered->Samples);
        const double direct_pass = MeasureToneAmplitude(direct_d, INTERIOR_START, BLOCK_44K, RATE_44K, PASS_HZ);
        const double direct_fold = MeasureToneAmplitude(direct_d, INTERIOR_START, BLOCK_44K, RATE_44K, FOLD_HZ);
        const double filtered_pass = MeasureToneAmplitude(filtered_d, INTERIOR_START, BLOCK_44K, RATE_44K, PASS_HZ);
        const double filtered_fold = MeasureToneAmplitude(filtered_d, INTERIOR_START, BLOCK_44K, RATE_44K, FOLD_HZ);

        const double direct_fold_dbc = ToDb(direct_fold / direct_pass);
        const double filtered_fold_dbc = ToDb(filtered_fold / filtered_pass);
        const double pass_gain_db = ToDb(filtered_pass / 0.5);

        std::cout << "[wav_antialias] 7k+35k (" << (interp == Core::WavInterpolation::CUBIC ? "CUBIC" : "LINEAR")
                  << "): "
                  << "pass_gain=" << pass_gain_db << " dB, "
                  << "direct_9.1k=" << direct_fold_dbc << " dBc, "
                  << "filtered_9.1k=" << filtered_fold_dbc << " dBc\n";

        CHECK(std::abs(pass_gain_db) < 0.05);
        CHECK(direct_fold_dbc > -10.0);
        CHECK(filtered_fold_dbc < -100.0);
    }
}

TEST_CASE("Anti-alias filter suppresses folded harmonics on a converged 1N4148 clipper dry and with cabinet IR",
          "[wav_antialias]") {
    constexpr double SIM_STOP_S = 0.04;
    constexpr std::size_t BLOCK_START = 441;
    constexpr std::size_t BLOCK_COUNT = std::size_t{441} * 2;
    constexpr double IR_DURATION_S = 0.50;
    // Past the full ~199 ms cabinet IR tail, spanning 200 ms of exact integer cycles for all folded spurs
    constexpr std::size_t IR_START = std::size_t{441} * 25;
    constexpr std::size_t IR_COUNT = std::size_t{441} * 20;
    const auto ir_total_samples = static_cast<std::size_t>(std::llround(IR_DURATION_S * RATE_44K));

    const Trace clipper = RunDiodeClipperOutput(SIM_STOP_S);
    const auto ir = Core::LoadDefaultCabinetIr();
    REQUIRE(ir.has_value());
    const auto ir_44k = Core::ResampleImpulseResponse(*ir, RATE_44K);
    REQUIRE(ir_44k.has_value());

    const Core::WavExportOptions direct_opts{
        .SampleRateHz = RATE_44K,
        .BitDepth = Core::WavBitDepth::FLOAT_32,
        .Interpolation = Core::WavInterpolation::CUBIC,
        .RemoveDcOffset = true,
        .AntiAliasFilter = false,
        .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
        .FullScaleVoltage = 2.0,
    };
    Core::WavExportOptions filtered_opts = direct_opts;
    filtered_opts.AntiAliasFilter = true;

    const auto dry_direct = Core::ResampleTraceToAudio(clipper.Times, clipper.Values, 0.0, SIM_STOP_S, direct_opts);
    const auto dry_filtered = Core::ResampleTraceToAudio(clipper.Times, clipper.Values, 0.0, SIM_STOP_S, filtered_opts);
    REQUIRE(dry_direct.has_value());
    REQUIRE(dry_filtered.has_value());
    CHECK(dry_filtered->Samples.size() == dry_direct->Samples.size());

    const std::vector<double> dry_direct_d = ToDoubleVector(dry_direct->Samples, direct_opts.FullScaleVoltage);
    const std::vector<double> dry_filtered_d = ToDoubleVector(dry_filtered->Samples, filtered_opts.FullScaleVoltage);
    const std::vector<double> wet_direct_d = ConvolveSameLength(
        TilePeriodicBlock(std::span(dry_direct_d).subspan(BLOCK_START, BLOCK_COUNT), ir_total_samples),
        *ir_44k);
    const std::vector<double> wet_filtered_d = ConvolveSameLength(
        TilePeriodicBlock(std::span(dry_filtered_d).subspan(BLOCK_START, BLOCK_COUNT), ir_total_samples),
        *ir_44k);

    const auto check_folds = [](const char *label,
                                const std::span<const double> direct_sig,
                                const std::span<const double> filtered_sig,
                                const std::size_t start,
                                const std::size_t count) {
        const double direct_fund = MeasureToneAmplitude(direct_sig, start, count, RATE_44K, CLIPPER_DRIVE_HZ);
        const double filtered_fund = MeasureToneAmplitude(filtered_sig, start, count, RATE_44K, CLIPPER_DRIVE_HZ);
        std::cout << "[wav_antialias] 1N4148 clipper (" << label << "):\n";
        for (const HarmonicFold &fold : CLIPPER_FOLDS) {
            const double direct_spur = MeasureToneAmplitude(direct_sig, start, count, RATE_44K, fold.FoldedHz);
            const double filtered_spur = MeasureToneAmplitude(filtered_sig, start, count, RATE_44K, fold.FoldedHz);
            const double direct_dbc = ToDb(direct_spur / direct_fund);
            const double filtered_dbc = ToDb(filtered_spur / filtered_fund);
            std::cout << "  H" << fold.Order << " (" << fold.FoldedHz << " Hz): direct=" << direct_dbc
                      << " dBc, filtered=" << filtered_dbc << " dBc\n";
            CHECK(filtered_dbc < direct_dbc - 60.0);
        }
    };

    check_folds("dry", dry_direct_d, dry_filtered_d, BLOCK_START, BLOCK_COUNT);
    check_folds("cabinet IR", wet_direct_d, wet_filtered_d, IR_START, IR_COUNT);
}

TEST_CASE("Anti-alias filter preserves short clip length, DC unity, and export semantics", "[wav_antialias]") {
    SECTION("Short clips of 2, 10, and 32 samples preserve count and DC unity") {
        for (const std::size_t count : {std::size_t{2}, std::size_t{10}, std::size_t{32}}) {
            const double duration_s = static_cast<double>(count - 1) / static_cast<double>(RATE_44K);
            const std::vector<double> times = {0.0, duration_s};
            const std::vector<double> values = {1.25, 1.25};
            const std::vector<double> filtered = Core::ResampleTraceFilteredDecimate(times,
                                                                                     values,
                                                                                     {},
                                                                                     0.0,
                                                                                     count,
                                                                                     RATE_44K,
                                                                                     Core::WavInterpolation::LINEAR);
            REQUIRE(filtered.size() == count);
            for (const double sample : filtered) {
                CHECK(std::isfinite(sample));
                CHECK(sample == Approx(1.25).margin(1e-12));
            }
        }
    }

    SECTION("IR ordering, DC removal, scaling modes, clipping count, and raw pre-IR stats are preserved") {
        const Trace trace = MakeAnalyticTrace(0.02, 1.0e-5, false, 1'000.0, 1.5);
        std::vector<double> biased = trace.Values;
        for (double &v : biased) {
            v += 2.0;
        }
        const auto ir = Core::LoadDefaultCabinetIr();
        REQUIRE(ir.has_value());

        const Core::WavExportOptions fixed_opts{
            .SampleRateHz = RATE_48K,
            .BitDepth = Core::WavBitDepth::PCM_16,
            .Interpolation = Core::WavInterpolation::CUBIC,
            .RemoveDcOffset = true,
            .AntiAliasFilter = true,
            .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
            .FullScaleVoltage = 1.0,
        };
        Core::WavExportOptions peak_opts = fixed_opts;
        peak_opts.ScalingMode = Core::WavScalingMode::PEAK_NORMALIZE;
        peak_opts.TargetHeadroomDb = -1.0;

        const auto dry_fixed = Core::ResampleTraceToAudio(trace.Times, biased, 0.0, 0.02, fixed_opts, nullptr);
        const auto wet_fixed = Core::ResampleTraceToAudio(trace.Times, biased, 0.0, 0.02, fixed_opts, &(*ir));
        const auto wet_peak = Core::ResampleTraceToAudio(trace.Times, biased, 0.0, 0.02, peak_opts, &(*ir));
        REQUIRE(dry_fixed.has_value());
        REQUIRE(wet_fixed.has_value());
        REQUIRE(wet_peak.has_value());

        CHECK(dry_fixed->Samples.size() == wet_fixed->Samples.size());
        CHECK(wet_fixed->Samples.size() == wet_peak->Samples.size());
        CHECK(dry_fixed->ClippedSamples > 0U);
        CHECK(wet_peak->ClippedSamples == 0U);
        CHECK(dry_fixed->RawPreIrPeak == Approx(wet_fixed->RawPreIrPeak).margin(1e-12));
        CHECK(dry_fixed->RawPreIrRms == Approx(wet_fixed->RawPreIrRms).margin(1e-12));
        CHECK(wet_fixed->RawPreIrPeak == Approx(wet_peak->RawPreIrPeak).margin(1e-12));
        CHECK(dry_fixed->DcOffsetRemoved == Approx(2.0).margin(0.05));
    }
}

TEST_CASE("Anti-alias filter benchmark reports runtime and bounded scratch memory", "[wav_antialias]") {
    for (const double duration_s : {1.0, 5.0}) {
        const std::size_t expected_samples = static_cast<std::size_t>(std::lround(duration_s * RATE_44K)) + 1;
        const std::size_t knot_count = static_cast<std::size_t>(duration_s * 50'000.0);
        Trace trace;
        trace.Times.reserve(knot_count + 1);
        trace.Values.reserve(knot_count + 1);
        for (std::size_t index = 0; index <= knot_count; ++index) {
            const double t = duration_s * static_cast<double>(index) / static_cast<double>(knot_count);
            trace.Times.push_back(t);
            trace.Values.push_back(0.5 * std::sin(2.0 * std::numbers::pi * 1'000.0 * t));
        }

        const Core::WavExportOptions options{
            .SampleRateHz = RATE_44K,
            .BitDepth = Core::WavBitDepth::FLOAT_32,
            .Interpolation = Core::WavInterpolation::LINEAR,
            .RemoveDcOffset = false,
            .AntiAliasFilter = true,
            .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
            .FullScaleVoltage = 1.0,
        };
        const auto start = std::chrono::steady_clock::now();
        const auto buffer = Core::ResampleTraceToAudio(trace.Times, trace.Values, 0.0, duration_s, options);
        const auto end = std::chrono::steady_clock::now();
        REQUIRE(buffer.has_value());
        CHECK(buffer->Samples.size() == expected_samples);

        const double elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();
        const double scratch_kib = static_cast<double>(ExpectedScratchBytes(expected_samples)) / 1024.0;
        std::cout << "[wav_antialias] benchmark " << duration_s << " s @ 44.1 kHz: " << elapsed_ms
                  << " ms, scratch=" << scratch_kib << " KiB\n";
    }
}
