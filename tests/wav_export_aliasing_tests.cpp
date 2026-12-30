/**
 * @file    wav_export_aliasing_tests.cpp
 * @brief   Characterizes aliasing in direct transient WAV export against an 8x filtered decimation reference.
 */

#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "simulation/impulse_response.h"
#include "simulation/wav_export.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstddef>
#include <format>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int OUTPUT_SAMPLE_RATE_HZ = 44'100;
constexpr int OVERSAMPLE_FACTOR = 8;
constexpr int OVERSAMPLED_RATE_HZ = OUTPUT_SAMPLE_RATE_HZ * OVERSAMPLE_FACTOR;
constexpr std::size_t FIR_TAP_COUNT = 257;
constexpr double FIR_CUTOFF_HZ = 16'500.0;
constexpr double DB_FLOOR = -200.0;

/// Exact integer-cycle block at 44.1 kHz (441 samples = 10 ms), so every multiple of 100 Hz lands on a DFT bin.
constexpr std::size_t COHERENT_BASE_SAMPLES = 441;

constexpr double CONTROL_FREQ_HZ = 7'000.0;
constexpr double CONTROL_AMP_V = 0.5;
constexpr double ALIAS_PROBE_HIGH_HZ = 35'000.0;
constexpr double ALIAS_PROBE_HIGH_AMP_V = 0.25;
constexpr double ALIAS_FOLDED_HZ = OUTPUT_SAMPLE_RATE_HZ - ALIAS_PROBE_HIGH_HZ;

constexpr double CLIPPER_DRIVE_HZ = 3'500.0;
constexpr double CLIPPER_DRIVE_AMP_V = 2.5;
constexpr double CLIPPER_SERIES_OHMS = 1'000.0;
constexpr double CLIPPER_LOAD_OHMS = 100'000.0;

/**
 * @struct  Trace
 * @brief   Non-uniform time-series samples matching the input format of ResampleTraceToAudio.
 */
struct Trace {
    std::vector<double> Times;
    std::vector<double> Values;
};

/**
 * @struct  DecimatedTrace
 * @brief   Uniformly sampled signal at OUTPUT_SAMPLE_RATE_HZ with its transient-free interior bounds.
 */
struct DecimatedTrace {
    std::vector<double> Samples;
    std::size_t ValidStart = 0;
    std::size_t ValidEnd = 0;
};

/**
 * @struct  ToneMetrics
 * @brief   Passband, alias, spur, and RMS error measurements for an analytic control or alias-probe export.
 */
struct ToneMetrics {
    std::string Label;
    double PassbandAmpV = 0.0;
    double PassbandGainDb = 0.0;
    double FoldedAliasAmpV = 0.0;
    double FoldedAliasDbc = 0.0;
    double StopbandRejectionDb = 0.0;
    double WorstSpurHz = 0.0;
    double WorstSpurDbc = 0.0;
    double RmsResidualV = 0.0;
    double ResampleMs = 0.0;
    double FilterMs = 0.0;
};

/**
 * @struct  AliasHarmonicSpec
 * @brief   Maps an odd harmonic of the 3.5 kHz clipper drive above Nyquist to its folded frequency at 44.1 kHz.
 */
struct AliasHarmonicSpec {
    int Order = 0;
    double SourceHz = 0.0;
    double FoldedHz = 0.0;
};

constexpr std::array<AliasHarmonicSpec, 6> CLIPPER_ALIAS_HARMONICS = {{
    {.Order = 7, .SourceHz = 24'500.0, .FoldedHz = 19'600.0},
    {.Order = 9, .SourceHz = 31'500.0, .FoldedHz = 12'600.0},
    {.Order = 11, .SourceHz = 38'500.0, .FoldedHz = 5'600.0},
    {.Order = 13, .SourceHz = 45'500.0, .FoldedHz = 1'400.0},
    {.Order = 15, .SourceHz = 52'500.0, .FoldedHz = 8'400.0},
    {.Order = 17, .SourceHz = 59'500.0, .FoldedHz = 15'400.0},
}};

double ToDb(const double ratio) {
    if (ratio <= 0.0) {
        return DB_FLOOR;
    }
    return 20.0 * std::log10(ratio);
}

double Sinc(const double x) {
    if (std::abs(x) < 1e-12) {
        return 1.0;
    }
    const double pi_x = std::numbers::pi * x;
    return std::sin(pi_x) / pi_x;
}

double BlackmanHarrisWindow(const std::size_t index, const std::size_t count) {
    constexpr double A0 = 0.35875;
    constexpr double A1 = 0.48829;
    constexpr double A2 = 0.14128;
    constexpr double A3 = 0.01168;
    const double phase = 2.0 * std::numbers::pi * static_cast<double>(index) / static_cast<double>(count - 1);
    return A0 - A1 * std::cos(phase) + A2 * std::cos(2.0 * phase) - A3 * std::cos(3.0 * phase);
}

std::vector<double>
BuildBlackmanHarrisLowPass(const std::size_t tap_count, const double cutoff_hz, const double sample_rate_hz) {
    std::vector<double> taps(tap_count, 0.0);
    const double half = static_cast<double>(tap_count - 1) * 0.5;
    const double normalized_cutoff = cutoff_hz / sample_rate_hz;
    double sum = 0.0;
    for (std::size_t index = 0; index < tap_count; ++index) {
        const double offset = static_cast<double>(index) - half;
        const double coeff =
            2.0 * normalized_cutoff * Sinc(2.0 * normalized_cutoff * offset) * BlackmanHarrisWindow(index, tap_count);
        taps[index] = coeff;
        sum += coeff;
    }
    for (double &coeff : taps) {
        coeff /= sum;
    }
    return taps;
}

double MeasureFirMagnitudeDb(const std::span<const double> taps, const double freq_hz, const double sample_rate_hz) {
    const double half = static_cast<double>(taps.size() - 1) * 0.5;
    double real = 0.0;
    double imag = 0.0;
    for (std::size_t index = 0; index < taps.size(); ++index) {
        const double angle = 2.0 * std::numbers::pi * freq_hz * (static_cast<double>(index) - half) / sample_rate_hz;
        real += taps[index] * std::cos(angle);
        imag -= taps[index] * std::sin(angle);
    }
    return ToDb(std::hypot(real, imag));
}

Core::WavExportOptions MakeFixedExportOptions(const int sample_rate_hz,
                                              const Core::WavInterpolation interpolation,
                                              const double full_scale_voltage = 1.0) {
    return Core::WavExportOptions{
        .SampleRateHz = sample_rate_hz,
        .BitDepth = Core::WavBitDepth::FLOAT_32,
        .Interpolation = interpolation,
        .RemoveDcOffset = false,
        .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
        .FullScaleVoltage = full_scale_voltage,
    };
}

std::vector<double> ToDoubleVector(const std::span<const float> samples, const double scale = 1.0) {
    std::vector<double> values;
    values.reserve(samples.size());
    for (const float sample : samples) {
        values.push_back(static_cast<double>(sample) * scale);
    }
    return values;
}

std::vector<double> ResampleDirect(const Trace &trace,
                                   const double from_time,
                                   const double to_time,
                                   const Core::WavInterpolation interpolation,
                                   double &resample_ms,
                                   const double full_scale_voltage = 1.0) {
    const auto start = std::chrono::steady_clock::now();
    const auto audio =
        Core::ResampleTraceToAudio(trace.Times,
                                   trace.Values,
                                   from_time,
                                   to_time,
                                   MakeFixedExportOptions(OUTPUT_SAMPLE_RATE_HZ, interpolation, full_scale_voltage));
    const auto end = std::chrono::steady_clock::now();
    resample_ms = std::chrono::duration<double, std::milli>(end - start).count();
    REQUIRE(audio.has_value());
    REQUIRE(audio->ClippedSamples == 0U);
    return ToDoubleVector(audio->Samples, full_scale_voltage);
}

/**
 * @brief   Evaluates a symmetric odd-length FIR only at every `factor`-th sample (polyphase decimation).
 * @details Output index `k` is zero-phase aligned to `oversampled[factor * k]`, and `[ValidStart, ValidEnd)`
 *          excludes the filter startup and tail regions.
 */
DecimatedTrace
DecimateWithFir(const std::span<const double> oversampled, const std::span<const double> taps, const int factor) {
    const std::size_t half = (taps.size() - 1) / 2;
    const auto factor_sz = static_cast<std::size_t>(factor);
    const std::size_t out_count = (oversampled.size() + factor_sz - 1) / factor_sz;
    DecimatedTrace result;
    result.Samples.assign(out_count, 0.0);
    result.ValidStart = (half + factor_sz - 1) / factor_sz;
    if (oversampled.size() <= half + 1) {
        result.ValidEnd = result.ValidStart;
        return result;
    }
    const std::size_t last_center = oversampled.size() - 1 - half;
    result.ValidEnd = std::min(out_count, (last_center / factor_sz) + 1);

    for (std::size_t out_index = result.ValidStart; out_index < result.ValidEnd; ++out_index) {
        const std::size_t center = out_index * factor_sz;
        const std::size_t base = center - half;
        double acc = 0.0;
        for (std::size_t tap = 0; tap < taps.size(); ++tap) {
            acc += taps[tap] * oversampled[base + tap];
        }
        result.Samples[out_index] = acc;
    }
    return result;
}

DecimatedTrace ResampleFilteredDecimated(const Trace &trace,
                                         const double from_time,
                                         const double to_time,
                                         const Core::WavInterpolation interpolation,
                                         const std::span<const double> taps,
                                         double &resample_ms,
                                         double &filter_ms,
                                         const double full_scale_voltage = 1.0) {
    const auto t0 = std::chrono::steady_clock::now();
    const auto oversampled =
        Core::ResampleTraceToAudio(trace.Times,
                                   trace.Values,
                                   from_time,
                                   to_time,
                                   MakeFixedExportOptions(OVERSAMPLED_RATE_HZ, interpolation, full_scale_voltage));
    const auto t1 = std::chrono::steady_clock::now();
    REQUIRE(oversampled.has_value());
    REQUIRE(oversampled->ClippedSamples == 0U);
    const std::vector<double> oversampled_double = ToDoubleVector(oversampled->Samples, full_scale_voltage);
    const DecimatedTrace decimated = DecimateWithFir(oversampled_double, taps, OVERSAMPLE_FACTOR);
    const auto t2 = std::chrono::steady_clock::now();
    resample_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    filter_ms = std::chrono::duration<double, std::milli>(t2 - t1).count();
    return decimated;
}

double MeasureToneAmplitude(const std::span<const double> samples,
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
    return 2.0 * std::hypot(real, imag) / static_cast<double>(count);
}

double ComputeRmsDiff(const std::span<const double> a,
                      const std::span<const double> b,
                      const std::size_t start,
                      const std::size_t count) {
    double sum_sq = 0.0;
    for (std::size_t offset = 0; offset < count; ++offset) {
        const double diff = a[start + offset] - b[start + offset];
        sum_sq += diff * diff;
    }
    return std::sqrt(sum_sq / static_cast<double>(count));
}

double ComputeRmsVsSine(const std::span<const double> samples,
                        const std::size_t start,
                        const std::size_t count,
                        const int sample_rate_hz,
                        const double freq_hz,
                        const double amplitude) {
    double sum_sq = 0.0;
    for (std::size_t offset = 0; offset < count; ++offset) {
        const std::size_t index = start + offset;
        const double time = static_cast<double>(index) / static_cast<double>(sample_rate_hz);
        const double expected = amplitude * std::sin(2.0 * std::numbers::pi * freq_hz * time);
        const double diff = samples[index] - expected;
        sum_sq += diff * diff;
    }
    return std::sqrt(sum_sq / static_cast<double>(count));
}

std::pair<double, double> FindWorstSpurDbc(const std::span<const double> samples,
                                           const std::size_t start,
                                           const std::size_t count,
                                           const int sample_rate_hz,
                                           const double fundamental_hz,
                                           const double fundamental_amp) {
    // Use exact coherent DFT over a 100 Hz grid (every multiple of 100 Hz up to Nyquist) to locate worst spur
    double worst_freq = 0.0;
    double worst_amp = 0.0;
    for (int freq_hz = 100; freq_hz <= sample_rate_hz / 2; freq_hz += 100) {
        if (std::abs(static_cast<double>(freq_hz) - fundamental_hz) < 1.0) {
            continue;
        }
        const double amp = MeasureToneAmplitude(samples, start, count, sample_rate_hz, static_cast<double>(freq_hz));
        if (amp > worst_amp) {
            worst_amp = amp;
            worst_freq = static_cast<double>(freq_hz);
        }
    }
    return {worst_freq, ToDb(worst_amp / fundamental_amp)};
}

ToneMetrics EvaluateToneExport(const std::string_view label,
                               const std::span<const double> samples,
                               const std::size_t start,
                               const std::size_t count,
                               const double expected_passband_amp,
                               const double high_tone_amp,
                               const double resample_ms,
                               const double filter_ms) {
    const double passband_amp = MeasureToneAmplitude(samples, start, count, OUTPUT_SAMPLE_RATE_HZ, CONTROL_FREQ_HZ);
    const double folded_amp = MeasureToneAmplitude(samples, start, count, OUTPUT_SAMPLE_RATE_HZ, ALIAS_FOLDED_HZ);
    const auto [spur_freq, spur_dbc] =
        FindWorstSpurDbc(samples, start, count, OUTPUT_SAMPLE_RATE_HZ, CONTROL_FREQ_HZ, passband_amp);
    return ToneMetrics{
        .Label = std::string(label),
        .PassbandAmpV = passband_amp,
        .PassbandGainDb = ToDb(passband_amp / expected_passband_amp),
        .FoldedAliasAmpV = folded_amp,
        .FoldedAliasDbc = ToDb(folded_amp / passband_amp),
        .StopbandRejectionDb = high_tone_amp > 0.0 ? ToDb(high_tone_amp / folded_amp) : 0.0,
        .WorstSpurHz = spur_freq,
        .WorstSpurDbc = spur_dbc,
        .RmsResidualV =
            ComputeRmsVsSine(samples, start, count, OUTPUT_SAMPLE_RATE_HZ, CONTROL_FREQ_HZ, expected_passband_amp),
        .ResampleMs = resample_ms,
        .FilterMs = filter_ms,
    };
}

std::string FormatToneMetrics(const ToneMetrics &m) {
    return std::format("{:<24} | 7k={:+.4f} dB ({:.5f} V) | 9.1k={:.2f} dBc ({:.6f} V) | rej={:.2f} dB | "
                       "worst={:.0f} Hz ({:.2f} dBc) | rms={:.6f} V | resamp={:.2f} ms | fir={:.2f} ms",
                       m.Label,
                       m.PassbandGainDb,
                       m.PassbandAmpV,
                       m.FoldedAliasDbc,
                       m.FoldedAliasAmpV,
                       m.StopbandRejectionDb,
                       m.WorstSpurHz,
                       m.WorstSpurDbc,
                       m.RmsResidualV,
                       m.ResampleMs,
                       m.FilterMs);
}

Trace MakeAnalyticTrace(const double duration_s,
                        const double dt_s,
                        const bool is_jittered,
                        const double f1_hz,
                        const double a1_v,
                        const double f2_hz,
                        const double a2_v) {
    Trace trace;
    const auto estimated_count = static_cast<std::size_t>(duration_s / dt_s) + 16;
    trace.Times.reserve(estimated_count);
    trace.Values.reserve(estimated_count);

    double t = 0.0;
    std::size_t step_index = 0;
    while (t < duration_s) {
        trace.Times.push_back(t);
        const double value =
            a1_v * std::sin(2.0 * std::numbers::pi * f1_hz * t) + a2_v * std::sin(2.0 * std::numbers::pi * f2_hz * t);
        trace.Values.push_back(value);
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

std::pair<Trace, Trace> RunDiodeClipper(const double max_step_s, const double stop_time_s) {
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
        .TimeStep = max_step_s,
    };
    const Core::TransientRun run = backend.RunTransient(circuit, settings, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    REQUIRE(run.Result->NodeVoltages.size() >= 3);
    REQUIRE(run.Result->Times.size() > 100);

    Trace input_trace{
        .Times = run.Result->Times,
        .Values = run.Result->NodeVoltages[1],
    };
    Trace output_trace{
        .Times = run.Result->Times,
        .Values = run.Result->NodeVoltages[2],
    };
    return {std::move(input_trace), std::move(output_trace)};
}

std::vector<double> ConvolveSameLength(const std::span<const double> signal, const Core::ImpulseResponse &ir_44k) {
    auto convolved = Core::ConvolveLinear(signal, ir_44k.Samples);
    REQUIRE(convolved.has_value());
    convolved->resize(signal.size());
    return *convolved;
}

std::vector<double> TilePeriodicBlock(const std::span<const double> block, const std::size_t total_samples) {
    std::vector<double> tiled;
    tiled.reserve(total_samples);
    for (std::size_t index = 0; index < total_samples; ++index) {
        tiled.push_back(block[index % block.size()]);
    }
    return tiled;
}

std::string FormatClipperAliases(const std::string_view label,
                                 const std::span<const double> samples,
                                 const std::size_t start,
                                 const std::size_t count) {
    const double fundamental = MeasureToneAmplitude(samples, start, count, OUTPUT_SAMPLE_RATE_HZ, CLIPPER_DRIVE_HZ);
    std::string line = std::format("{:<24} | 3.5k={:.5f} V", label, fundamental);
    for (const AliasHarmonicSpec &spec : CLIPPER_ALIAS_HARMONICS) {
        const double alias_amp = MeasureToneAmplitude(samples, start, count, OUTPUT_SAMPLE_RATE_HZ, spec.FoldedHz);
        line += std::format(" | H{}({:.1f}k)={:+.2f} dBc",
                            spec.Order,
                            spec.FoldedHz / 1000.0,
                            ToDb(alias_amp / fundamental));
    }
    return line;
}

} // namespace

TEST_CASE("Analytic 7 kHz control and 35 kHz alias probe quantify direct vs 8x filtered decimation",
          "[wav_export][aliasing]") {
    const std::vector<double> fir = BuildBlackmanHarrisLowPass(FIR_TAP_COUNT, FIR_CUTOFF_HZ, OVERSAMPLED_RATE_HZ);
    const double fir_7k_db = MeasureFirMagnitudeDb(fir, CONTROL_FREQ_HZ, OVERSAMPLED_RATE_HZ);
    const double fir_35k_db = MeasureFirMagnitudeDb(fir, ALIAS_PROBE_HIGH_HZ, OVERSAMPLED_RATE_HZ);
    const double fir_24p5k_db = MeasureFirMagnitudeDb(fir, 24'500.0, OVERSAMPLED_RATE_HZ);
    const double fir_31p5k_db = MeasureFirMagnitudeDb(fir, 31'500.0, OVERSAMPLED_RATE_HZ);
    const double fir_38p5k_db = MeasureFirMagnitudeDb(fir, 38'500.0, OVERSAMPLED_RATE_HZ);
    const double fir_45p5k_db = MeasureFirMagnitudeDb(fir, 45'500.0, OVERSAMPLED_RATE_HZ);

    CAPTURE(fir_7k_db, fir_24p5k_db, fir_31p5k_db, fir_35k_db, fir_38p5k_db, fir_45p5k_db);
    REQUIRE(std::abs(fir_7k_db) < 0.05);
    REQUIRE(fir_35k_db < -70.0);

    SECTION("7 kHz analytic control on uniform and jittered grids") {
        constexpr double DURATION_S = 0.05;
        constexpr std::size_t ANALYSIS_START = COHERENT_BASE_SAMPLES;     // 10 ms (past 16-sample FIR startup)
        constexpr std::size_t ANALYSIS_COUNT = COHERENT_BASE_SAMPLES * 3; // 30 ms (exact integer cycles)

        for (const bool is_jittered : {false, true}) {
            const double dt_s = is_jittered ? 20e-6 : 2e-6;
            const Trace trace =
                MakeAnalyticTrace(DURATION_S, dt_s, is_jittered, CONTROL_FREQ_HZ, CONTROL_AMP_V, 0.0, 0.0);
            double res_ms = 0.0;
            double fir_ms = 0.0;

            const auto lin = ResampleDirect(trace, 0.0, DURATION_S, Core::WavInterpolation::LINEAR, res_ms);
            const auto m_lin = EvaluateToneExport("direct_linear",
                                                  lin,
                                                  ANALYSIS_START,
                                                  ANALYSIS_COUNT,
                                                  CONTROL_AMP_V,
                                                  0.0,
                                                  res_ms,
                                                  0.0);

            const auto cub = ResampleDirect(trace, 0.0, DURATION_S, Core::WavInterpolation::CUBIC, res_ms);
            const auto m_cub = EvaluateToneExport("direct_cubic",
                                                  cub,
                                                  ANALYSIS_START,
                                                  ANALYSIS_COUNT,
                                                  CONTROL_AMP_V,
                                                  0.0,
                                                  res_ms,
                                                  0.0);

            const auto os_lin =
                ResampleFilteredDecimated(trace, 0.0, DURATION_S, Core::WavInterpolation::LINEAR, fir, res_ms, fir_ms);
            const auto m_os_lin = EvaluateToneExport("os8x_fir_linear",
                                                     os_lin.Samples,
                                                     ANALYSIS_START,
                                                     ANALYSIS_COUNT,
                                                     CONTROL_AMP_V,
                                                     0.0,
                                                     res_ms,
                                                     fir_ms);

            const auto os_cub =
                ResampleFilteredDecimated(trace, 0.0, DURATION_S, Core::WavInterpolation::CUBIC, fir, res_ms, fir_ms);
            const auto m_os_cub = EvaluateToneExport("os8x_fir_cubic",
                                                     os_cub.Samples,
                                                     ANALYSIS_START,
                                                     ANALYSIS_COUNT,
                                                     CONTROL_AMP_V,
                                                     0.0,
                                                     res_ms,
                                                     fir_ms);

            INFO(std::format("Control 7 kHz ({}, base dt={:.0f} us, knots={})",
                             is_jittered ? "jittered" : "uniform",
                             dt_s * 1e6,
                             trace.Times.size()));
            INFO(FormatToneMetrics(m_lin));
            INFO(FormatToneMetrics(m_cub));
            INFO(FormatToneMetrics(m_os_lin));
            INFO(FormatToneMetrics(m_os_cub));

            // Check FIR passband flatness relative to direct resampling (sparse jittered knots attenuate 7 kHz
            // during interpolation itself)
            CHECK(std::abs(m_os_lin.PassbandGainDb - m_lin.PassbandGainDb) < 0.05);
            CHECK(std::abs(m_os_cub.PassbandGainDb - m_cub.PassbandGainDb) < 0.05);
            if (!is_jittered) {
                CHECK(std::abs(m_os_lin.PassbandGainDb) < 0.05);
                CHECK(std::abs(m_os_cub.PassbandGainDb) < 0.05);
                CHECK(m_os_cub.RmsResidualV < 1e-3);
            }
        }
    }

    SECTION("Controlled alias probe (7 kHz + 35 kHz -> 9.1 kHz) and 0.5 s runtime benchmark") {
        constexpr double DURATION_S = 0.50;
        constexpr double DT_S = 2e-6;
        constexpr std::size_t ANALYSIS_START = COHERENT_BASE_SAMPLES * 5;  // 50 ms
        constexpr std::size_t ANALYSIS_COUNT = COHERENT_BASE_SAMPLES * 40; // 400 ms

        const Trace probe = MakeAnalyticTrace(DURATION_S,
                                              DT_S,
                                              false,
                                              CONTROL_FREQ_HZ,
                                              CONTROL_AMP_V,
                                              ALIAS_PROBE_HIGH_HZ,
                                              ALIAS_PROBE_HIGH_AMP_V);
        double res_ms = 0.0;
        double fir_ms = 0.0;

        const auto lin = ResampleDirect(probe, 0.0, DURATION_S, Core::WavInterpolation::LINEAR, res_ms);
        const auto m_lin = EvaluateToneExport("direct_linear",
                                              lin,
                                              ANALYSIS_START,
                                              ANALYSIS_COUNT,
                                              CONTROL_AMP_V,
                                              ALIAS_PROBE_HIGH_AMP_V,
                                              res_ms,
                                              0.0);

        const auto cub = ResampleDirect(probe, 0.0, DURATION_S, Core::WavInterpolation::CUBIC, res_ms);
        const auto m_cub = EvaluateToneExport("direct_cubic",
                                              cub,
                                              ANALYSIS_START,
                                              ANALYSIS_COUNT,
                                              CONTROL_AMP_V,
                                              ALIAS_PROBE_HIGH_AMP_V,
                                              res_ms,
                                              0.0);

        const auto os_lin =
            ResampleFilteredDecimated(probe, 0.0, DURATION_S, Core::WavInterpolation::LINEAR, fir, res_ms, fir_ms);
        const auto m_os_lin = EvaluateToneExport("os8x_fir_linear",
                                                 os_lin.Samples,
                                                 ANALYSIS_START,
                                                 ANALYSIS_COUNT,
                                                 CONTROL_AMP_V,
                                                 ALIAS_PROBE_HIGH_AMP_V,
                                                 res_ms,
                                                 fir_ms);

        const auto os_cub =
            ResampleFilteredDecimated(probe, 0.0, DURATION_S, Core::WavInterpolation::CUBIC, fir, res_ms, fir_ms);
        const auto m_os_cub = EvaluateToneExport("os8x_fir_cubic",
                                                 os_cub.Samples,
                                                 ANALYSIS_START,
                                                 ANALYSIS_COUNT,
                                                 CONTROL_AMP_V,
                                                 ALIAS_PROBE_HIGH_AMP_V,
                                                 res_ms,
                                                 fir_ms);

        INFO(std::format("FIR |H| dB: 7k={:.4f}, 24.5k={:.2f}, 31.5k={:.2f}, 35k={:.2f}, 38.5k={:.2f}, 45.5k={:.2f}",
                         fir_7k_db,
                         fir_24p5k_db,
                         fir_31p5k_db,
                         fir_35k_db,
                         fir_38p5k_db,
                         fir_45p5k_db));
        INFO(std::format("Alias probe 7 kHz (0.5 V) + 35 kHz (0.25 V) -> 9.1 kHz (duration=0.50 s, knots={})",
                         probe.Times.size()));
        INFO(FormatToneMetrics(m_lin));
        INFO(FormatToneMetrics(m_cub));
        INFO(FormatToneMetrics(m_os_lin));
        INFO(FormatToneMetrics(m_os_cub));

        // Direct export folds the 35 kHz tone strongly to 9.1 kHz (~-6 dBc for 0.25 V vs 0.5 V)
        CHECK(m_lin.FoldedAliasDbc > -8.0);
        CHECK(m_cub.FoldedAliasDbc > -8.0);
        // 8x filtered decimation strongly rejects 35 kHz
        CHECK(m_os_lin.StopbandRejectionDb > 70.0);
        CHECK(m_os_cub.StopbandRejectionDb > 70.0);
        CHECK(m_os_lin.FoldedAliasDbc < m_lin.FoldedAliasDbc - 65.0);
        CHECK(m_os_cub.FoldedAliasDbc < m_cub.FoldedAliasDbc - 65.0);
    }
}

TEST_CASE("Converged 3.5 kHz diode clipper separates source, solver, and export aliasing error",
          "[wav_export][aliasing]") {
    const std::vector<double> fir = BuildBlackmanHarrisLowPass(FIR_TAP_COUNT, FIR_CUTOFF_HZ, OVERSAMPLED_RATE_HZ);
    constexpr double STOP_TIME_S = 0.04;
    constexpr std::size_t ANALYSIS_START = COHERENT_BASE_SAMPLES;     // 10 ms
    constexpr std::size_t ANALYSIS_COUNT = COHERENT_BASE_SAMPLES * 2; // 20 ms (exact 70 cycles of 3.5 kHz)

    double unused_ms = 0.0;
    double unused_fir_ms = 0.0;

    const auto [in_20, out_20] = RunDiodeClipper(20e-6, STOP_TIME_S);
    const auto [in_5, out_5] = RunDiodeClipper(5e-6, STOP_TIME_S);
    const auto [in_1, out_1] = RunDiodeClipper(1e-6, STOP_TIME_S);

    // 1. Source error check on the finest (1 us) trace, using 4.0 V full scale to avoid clamping the 2.5 V drive
    const auto src_1_cub = ResampleDirect(in_1, 0.0, STOP_TIME_S, Core::WavInterpolation::CUBIC, unused_ms, 4.0);
    const double src_amp =
        MeasureToneAmplitude(src_1_cub, ANALYSIS_START, ANALYSIS_COUNT, OUTPUT_SAMPLE_RATE_HZ, CLIPPER_DRIVE_HZ);
    const double src_rms = ComputeRmsVsSine(src_1_cub,
                                            ANALYSIS_START,
                                            ANALYSIS_COUNT,
                                            OUTPUT_SAMPLE_RATE_HZ,
                                            CLIPPER_DRIVE_HZ,
                                            CLIPPER_DRIVE_AMP_V);
    const double src_amp_err_pct = 100.0 * (src_amp - CLIPPER_DRIVE_AMP_V) / CLIPPER_DRIVE_AMP_V;

    // 2. Solver convergence across MaxStep = 20 us -> 5 us -> 1 us using the same 8x filtered reference export
    const auto ref_20 = ResampleFilteredDecimated(out_20,
                                                  0.0,
                                                  STOP_TIME_S,
                                                  Core::WavInterpolation::CUBIC,
                                                  fir,
                                                  unused_ms,
                                                  unused_fir_ms);
    const auto ref_5 = ResampleFilteredDecimated(out_5,
                                                 0.0,
                                                 STOP_TIME_S,
                                                 Core::WavInterpolation::CUBIC,
                                                 fir,
                                                 unused_ms,
                                                 unused_fir_ms);
    const auto ref_1 = ResampleFilteredDecimated(out_1,
                                                 0.0,
                                                 STOP_TIME_S,
                                                 Core::WavInterpolation::CUBIC,
                                                 fir,
                                                 unused_ms,
                                                 unused_fir_ms);
    const double solver_rms_20_vs_1 = ComputeRmsDiff(ref_20.Samples, ref_1.Samples, ANALYSIS_START, ANALYSIS_COUNT);
    const double solver_rms_5_vs_1 = ComputeRmsDiff(ref_5.Samples, ref_1.Samples, ANALYSIS_START, ANALYSIS_COUNT);

    // Also measure solver delta with direct linear export for apples-to-apples comparison
    const auto lin_20 = ResampleDirect(out_20, 0.0, STOP_TIME_S, Core::WavInterpolation::LINEAR, unused_ms);
    const auto lin_5 = ResampleDirect(out_5, 0.0, STOP_TIME_S, Core::WavInterpolation::LINEAR, unused_ms);
    const auto lin_1 = ResampleDirect(out_1, 0.0, STOP_TIME_S, Core::WavInterpolation::LINEAR, unused_ms);
    const double solver_lin_20_vs_1 = ComputeRmsDiff(lin_20, lin_1, ANALYSIS_START, ANALYSIS_COUNT);
    const double solver_lin_5_vs_1 = ComputeRmsDiff(lin_5, lin_1, ANALYSIS_START, ANALYSIS_COUNT);

    // 3. Export aliasing error on the converged 1 us trace
    const auto cub_1 = ResampleDirect(out_1, 0.0, STOP_TIME_S, Core::WavInterpolation::CUBIC, unused_ms);
    const auto os_lin_1 = ResampleFilteredDecimated(out_1,
                                                    0.0,
                                                    STOP_TIME_S,
                                                    Core::WavInterpolation::LINEAR,
                                                    fir,
                                                    unused_ms,
                                                    unused_fir_ms);
    const double alias_rms_lin = ComputeRmsDiff(lin_1, ref_1.Samples, ANALYSIS_START, ANALYSIS_COUNT);
    const double alias_rms_cub = ComputeRmsDiff(cub_1, ref_1.Samples, ANALYSIS_START, ANALYSIS_COUNT);
    const double os_lin_vs_cub_rms = ComputeRmsDiff(os_lin_1.Samples, ref_1.Samples, ANALYSIS_START, ANALYSIS_COUNT);

    const double ref_fund =
        MeasureToneAmplitude(ref_1.Samples, ANALYSIS_START, ANALYSIS_COUNT, OUTPUT_SAMPLE_RATE_HZ, CLIPPER_DRIVE_HZ);
    const double lin_h13_dbc =
        ToDb(MeasureToneAmplitude(lin_1, ANALYSIS_START, ANALYSIS_COUNT, OUTPUT_SAMPLE_RATE_HZ, 1'400.0) / ref_fund);
    const double cub_h13_dbc =
        ToDb(MeasureToneAmplitude(cub_1, ANALYSIS_START, ANALYSIS_COUNT, OUTPUT_SAMPLE_RATE_HZ, 1'400.0) / ref_fund);
    const double ref_h13_dbc = ToDb(
        MeasureToneAmplitude(ref_1.Samples, ANALYSIS_START, ANALYSIS_COUNT, OUTPUT_SAMPLE_RATE_HZ, 1'400.0) / ref_fund);

    INFO(std::format("Clipper knots: 20us={}, 5us={}, 1us={}",
                     out_20.Times.size(),
                     out_5.Times.size(),
                     out_1.Times.size()));
    INFO(std::format("Source (1 us cubic): 3.5k={:.5f} V (err={:+.4f}%), rms_vs_sine={:.6f} V",
                     src_amp,
                     src_amp_err_pct,
                     src_rms));
    INFO(std::format("Solver delta (OS8x cubic ref): 20us_vs_1us={:.6f} V, 5us_vs_1us={:.6f} V",
                     solver_rms_20_vs_1,
                     solver_rms_5_vs_1));
    INFO(std::format("Solver delta (direct linear): 20us_vs_1us={:.6f} V, 5us_vs_1us={:.6f} V",
                     solver_lin_20_vs_1,
                     solver_lin_5_vs_1));
    INFO(std::format("Export aliasing RMS on 1 us trace: direct_lin_vs_ref={:.6f} V, direct_cub_vs_ref={:.6f} V, "
                     "os8x_lin_vs_os8x_cub={:.6f} V",
                     alias_rms_lin,
                     alias_rms_cub,
                     os_lin_vs_cub_rms));
    INFO(FormatClipperAliases("20us os8x_fir_cubic", ref_20.Samples, ANALYSIS_START, ANALYSIS_COUNT));
    INFO(FormatClipperAliases("5us  os8x_fir_cubic", ref_5.Samples, ANALYSIS_START, ANALYSIS_COUNT));
    INFO(FormatClipperAliases("1us  os8x_fir_cubic", ref_1.Samples, ANALYSIS_START, ANALYSIS_COUNT));
    INFO(FormatClipperAliases("1us  direct_linear", lin_1, ANALYSIS_START, ANALYSIS_COUNT));
    INFO(FormatClipperAliases("1us  direct_cubic", cub_1, ANALYSIS_START, ANALYSIS_COUNT));
    INFO(FormatClipperAliases("1us  os8x_fir_linear", os_lin_1.Samples, ANALYSIS_START, ANALYSIS_COUNT));

    CHECK(std::abs(src_amp_err_pct) < 0.2);
    CHECK(solver_rms_5_vs_1 < solver_rms_20_vs_1);
    CHECK(alias_rms_lin > solver_rms_5_vs_1);
    CHECK(alias_rms_cub > solver_rms_5_vs_1);
    CHECK(ref_h13_dbc < lin_h13_dbc - 30.0);
    CHECK(ref_h13_dbc < cub_h13_dbc - 30.0);
}

TEST_CASE("Bundled 4x12 British cabinet IR attenuates high aliases while preserving midrange folds",
          "[wav_export][aliasing]") {
    const auto cabinet_48k = Core::LoadDefaultCabinetIr();
    REQUIRE(cabinet_48k.has_value());
    const auto cabinet_44k = Core::ResampleImpulseResponse(*cabinet_48k, OUTPUT_SAMPLE_RATE_HZ);
    REQUIRE(cabinet_44k.has_value());

    const std::vector<double> fir = BuildBlackmanHarrisLowPass(FIR_TAP_COUNT, FIR_CUTOFF_HZ, OVERSAMPLED_RATE_HZ);

    // Measure exact cabinet IR magnitude response across key frequencies using a 0.5 s steady-state window
    constexpr double DURATION_S = 0.50;
    constexpr std::size_t CAB_START = COHERENT_BASE_SAMPLES * 25; // 250 ms (past full ~199 ms cabinet IR tail)
    constexpr std::size_t CAB_COUNT = COHERENT_BASE_SAMPLES * 20; // 200 ms exact integer cycles

    const auto measure_ir_gain_db = [&](const double freq_hz) {
        const auto total = static_cast<std::size_t>(std::llround(DURATION_S * OUTPUT_SAMPLE_RATE_HZ));
        std::vector<double> sine(total);
        for (std::size_t i = 0; i < total; ++i) {
            sine[i] = std::sin(2.0 * std::numbers::pi * freq_hz * static_cast<double>(i) / OUTPUT_SAMPLE_RATE_HZ);
        }
        const std::vector<double> wet = ConvolveSameLength(sine, *cabinet_44k);
        const double amp = MeasureToneAmplitude(wet, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, freq_hz);
        return ToDb(amp);
    };

    const double ir_1p4k_db = measure_ir_gain_db(1'400.0);
    const double ir_3p5k_db = measure_ir_gain_db(3'500.0);
    const double ir_5p6k_db = measure_ir_gain_db(5'600.0);
    const double ir_7k_db = measure_ir_gain_db(7'000.0);
    const double ir_8p4k_db = measure_ir_gain_db(8'400.0);
    const double ir_9p1k_db = measure_ir_gain_db(9'100.0);
    const double ir_12p6k_db = measure_ir_gain_db(12'600.0);
    const double ir_15p4k_db = measure_ir_gain_db(15'400.0);
    const double ir_19p6k_db = measure_ir_gain_db(19'600.0);
    INFO(std::format("Cabinet 44.1 kHz |H| dB: 1.4k={:+.2f}, 3.5k={:+.2f}, 5.6k={:+.2f}, 7k={:+.2f}, 8.4k={:+.2f}, "
                     "9.1k={:+.2f}, 12.6k={:+.2f}, 15.4k={:+.2f}, 19.6k={:+.2f}",
                     ir_1p4k_db,
                     ir_3p5k_db,
                     ir_5p6k_db,
                     ir_7k_db,
                     ir_8p4k_db,
                     ir_9p1k_db,
                     ir_12p6k_db,
                     ir_15p4k_db,
                     ir_19p6k_db));

    SECTION("Analytic 7 kHz + 35 kHz probe through bundled cabinet IR") {
        const Trace probe = MakeAnalyticTrace(DURATION_S,
                                              2e-6,
                                              false,
                                              CONTROL_FREQ_HZ,
                                              CONTROL_AMP_V,
                                              ALIAS_PROBE_HIGH_HZ,
                                              ALIAS_PROBE_HIGH_AMP_V);
        double unused_ms = 0.0;
        double unused_fir_ms = 0.0;

        const auto dry_lin = ResampleDirect(probe, 0.0, DURATION_S, Core::WavInterpolation::LINEAR, unused_ms);
        const auto dry_cub = ResampleDirect(probe, 0.0, DURATION_S, Core::WavInterpolation::CUBIC, unused_ms);
        const auto dry_os = ResampleFilteredDecimated(probe,
                                                      0.0,
                                                      DURATION_S,
                                                      Core::WavInterpolation::CUBIC,
                                                      fir,
                                                      unused_ms,
                                                      unused_fir_ms);

        const auto wet_lin = ConvolveSameLength(dry_lin, *cabinet_44k);
        const auto wet_cub = ConvolveSameLength(dry_cub, *cabinet_44k);
        const auto wet_os = ConvolveSameLength(dry_os.Samples, *cabinet_44k);

        const double dry_lin_dbc =
            ToDb(MeasureToneAmplitude(dry_lin, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, ALIAS_FOLDED_HZ)
                 / MeasureToneAmplitude(dry_lin, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, CONTROL_FREQ_HZ));
        const double wet_lin_dbc =
            ToDb(MeasureToneAmplitude(wet_lin, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, ALIAS_FOLDED_HZ)
                 / MeasureToneAmplitude(wet_lin, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, CONTROL_FREQ_HZ));
        const double wet_cub_dbc =
            ToDb(MeasureToneAmplitude(wet_cub, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, ALIAS_FOLDED_HZ)
                 / MeasureToneAmplitude(wet_cub, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, CONTROL_FREQ_HZ));
        const double wet_os_dbc =
            ToDb(MeasureToneAmplitude(wet_os, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, ALIAS_FOLDED_HZ)
                 / MeasureToneAmplitude(wet_os, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, CONTROL_FREQ_HZ));

        INFO(std::format("7k+35k->9.1k cabinet effect: dry_lin={:+.2f} dBc, wet_lin={:+.2f} dBc, "
                         "wet_cub={:+.2f} dBc, wet_os8x={:+.2f} dBc",
                         dry_lin_dbc,
                         wet_lin_dbc,
                         wet_cub_dbc,
                         wet_os_dbc));
        CHECK(wet_lin_dbc < dry_lin_dbc);
        CHECK(wet_os_dbc < wet_lin_dbc - 60.0);
    }

    SECTION("Converged 3.5 kHz nonlinear clipper through bundled cabinet IR") {
        // Simulate 0.04 s at 1 us and tile one exact 20 ms steady-state block (70 cycles) to 0.50 s
        constexpr double CLIP_STOP_S = 0.04;
        constexpr std::size_t BLOCK_START = COHERENT_BASE_SAMPLES;
        constexpr std::size_t BLOCK_COUNT = COHERENT_BASE_SAMPLES * 2;
        const auto total_samples = static_cast<std::size_t>(std::llround(DURATION_S * OUTPUT_SAMPLE_RATE_HZ));
        const auto [unused_in, out_1] = RunDiodeClipper(1e-6, CLIP_STOP_S);

        double unused_ms = 0.0;
        double unused_fir_ms = 0.0;
        const auto dry_lin = ResampleDirect(out_1, 0.0, CLIP_STOP_S, Core::WavInterpolation::LINEAR, unused_ms);
        const auto dry_cub = ResampleDirect(out_1, 0.0, CLIP_STOP_S, Core::WavInterpolation::CUBIC, unused_ms);
        const auto dry_os = ResampleFilteredDecimated(out_1,
                                                      0.0,
                                                      CLIP_STOP_S,
                                                      Core::WavInterpolation::CUBIC,
                                                      fir,
                                                      unused_ms,
                                                      unused_fir_ms);

        const auto wet_lin =
            ConvolveSameLength(TilePeriodicBlock(std::span(dry_lin).subspan(BLOCK_START, BLOCK_COUNT), total_samples),
                               *cabinet_44k);
        const auto wet_cub =
            ConvolveSameLength(TilePeriodicBlock(std::span(dry_cub).subspan(BLOCK_START, BLOCK_COUNT), total_samples),
                               *cabinet_44k);
        const auto wet_os = ConvolveSameLength(
            TilePeriodicBlock(std::span(dry_os.Samples).subspan(BLOCK_START, BLOCK_COUNT), total_samples),
            *cabinet_44k);

        INFO(FormatClipperAliases("wet direct_linear", wet_lin, CAB_START, CAB_COUNT));
        INFO(FormatClipperAliases("wet direct_cubic", wet_cub, CAB_START, CAB_COUNT));
        INFO(FormatClipperAliases("wet os8x_fir_cubic", wet_os, CAB_START, CAB_COUNT));

        const double wet_lin_fund =
            MeasureToneAmplitude(wet_lin, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, CLIPPER_DRIVE_HZ);
        const double wet_os_fund =
            MeasureToneAmplitude(wet_os, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, CLIPPER_DRIVE_HZ);
        const double wet_lin_h7_dbc =
            ToDb(MeasureToneAmplitude(wet_lin, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, 19'600.0) / wet_lin_fund);
        const double wet_lin_h11_dbc =
            ToDb(MeasureToneAmplitude(wet_lin, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, 5'600.0) / wet_lin_fund);
        const double wet_lin_h13_dbc =
            ToDb(MeasureToneAmplitude(wet_lin, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, 1'400.0) / wet_lin_fund);
        const double wet_os_h11_dbc =
            ToDb(MeasureToneAmplitude(wet_os, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, 5'600.0) / wet_os_fund);
        const double wet_os_h13_dbc =
            ToDb(MeasureToneAmplitude(wet_os, CAB_START, CAB_COUNT, OUTPUT_SAMPLE_RATE_HZ, 1'400.0) / wet_os_fund);
        // The cabinet rolls off high folds (19.6 kHz) while midrange folds (5.6 kHz, 1.4 kHz) survive strongly
        CHECK(ir_1p4k_db > ir_19p6k_db + 40.0);
        CHECK(ir_5p6k_db > ir_19p6k_db + 40.0);
        CHECK(wet_lin_h11_dbc > wet_lin_h7_dbc + 30.0);
        CHECK(wet_lin_h13_dbc > wet_lin_h7_dbc + 30.0);
        CHECK(wet_os_h11_dbc < wet_lin_h11_dbc - 60.0);
        CHECK(wet_os_h13_dbc < wet_lin_h13_dbc - 60.0);
    }
}
