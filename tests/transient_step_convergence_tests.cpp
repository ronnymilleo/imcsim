/**
 * @file    transient_step_convergence_tests.cpp
 * @brief   Quantifies Nodalys transient step convergence, harmonic distortion, envelope timing, and PWL/resampling
 *          error separation on a synthetic diode clipper and the 9 V OTA compressor fixture.
 */

#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/bbd.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/source.h"
#include "circuit/components/voltage_source.h"
#include "circuit/solver_options.h"
#include "dyna_comp_fixture.h"
#include "schematic/audio_quality_presets.h"
#include "simulation/wav_export.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstddef>
#include <format>
#include <iostream>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::array<double, 4> CONVERGENCE_STEPS_SECONDS = {10.0e-6, 5.0e-6, 2.5e-6, 1.25e-6};
constexpr std::array<double, 3> SMOKE_STEPS_SECONDS = {10.0e-6, 5.0e-6, 2.5e-6};
constexpr double TONE_FREQUENCY_HZ = 1'000.0;
/// Highest harmonic included in coherent THD; 15 kHz stays below Nyquist for both 10 us steps and 44.1 kHz audio.
constexpr int MAX_HARMONIC_ORDER = 15;
/// Uniform analysis grid step matching the finest transient step (800 samples per 1 kHz period).
constexpr double COMMON_GRID_STEP_SECONDS = 1.25e-6;
constexpr double DB_FLOOR = -200.0;

constexpr double CLOCKED_TONE_PEAK_VOLTS = 0.1;
constexpr double CLOCKED_SUPPLY_VOLTS = 15.0;
constexpr double CLOCKED_CONTROL_VOLTS = 5.0;
constexpr double CLOCKED_BLEED_VOLTS = 6e-3;
constexpr double CLOCKED_START_TIME_SECONDS = 4e-3;
constexpr double CLOCKED_STOP_TIME_SECONDS = 8e-3;
constexpr double AUDIO_MEASUREMENT_STEP_SECONDS = 0.25e-6;
constexpr double FINE_REFERENCE_STEP_SECONDS = 0.3125e-6;
constexpr double FINE_CLOCK_REFERENCE_STEP_SECONDS = 0.125e-6;

constexpr double CLIPPER_DRIVE_AMPLITUDE_V = 1.5;
constexpr double CLIPPER_SERIES_OHMS = 1'000.0;
constexpr double CLIPPER_LOAD_OHMS = 100'000.0;
constexpr double CLIPPER_STOP_TIME_S = 0.010;
constexpr double CLIPPER_SETTLED_START_S = 0.002;

constexpr double PWL_AUDIO_RATE_HZ = 44'100.0;
constexpr double PWL_HIGH_RATE_HZ = 192'000.0;
constexpr int AUDIO_EXPORT_RATE_HZ = 44'100;

constexpr double DYNA_COMP_AMPLITUDE_V = 0.15;
constexpr double DYNA_COMP_SMOKE_STOP_S = 0.006;
constexpr double DYNA_COMP_SMOKE_SETTLED_START_S = 0.002;
constexpr double DYNA_COMP_LONG_STOP_S = 0.060;
constexpr double DYNA_COMP_LONG_SETTLED_START_S = 0.040;

constexpr Core::SolverOptions FIXED_SOLVER_OPTIONS{
    .RelativeTolerance = Core::DEFAULT_RELATIVE_TOLERANCE,
    .CurrentToleranceAmperes = Core::DEFAULT_CURRENT_TOLERANCE_AMPERES,
    .VoltageToleranceVolts = Core::DEFAULT_VOLTAGE_TOLERANCE_VOLTS,
    .Method = Core::IntegrationMethod::TRAPEZOIDAL,
    .NominalTemperatureCelsius = Core::DEFAULT_NOMINAL_TEMPERATURE_CELSIUS,
};

/**
 * @struct  StepStats
 * @brief   Actual time-step distribution and solver diagnostics recorded for one transient run.
 */
struct StepStats {
    std::size_t PointCount = 0;
    double MinDtSeconds = 0.0;
    double MedianDtSeconds = 0.0;
    double MaxDtSeconds = 0.0;
};

/**
 * @struct  HarmonicMetrics
 * @brief   Coherent single-tone gain and distortion metrics measured over integer periods on a uniform grid.
 */
struct HarmonicMetrics {
    double InputFundAmpV = 0.0;
    double OutputFundAmpV = 0.0;
    double Gain = 0.0;
    double GainDb = DB_FLOOR;
    double ThdPercent = 0.0;
    double ThdDb = DB_FLOOR;
};

/**
 * @struct  ResidualMetrics
 * @brief   Aligned RMS and peak absolute difference between two traces on a common uniform grid.
 */
struct ResidualMetrics {
    double Rms = 0.0;
    double MaxAbs = 0.0;
};

/**
 * @struct  EnvelopeMetrics
 * @brief   Detector envelope summary and 50% drop crossing time measured from the full transient trace.
 */
struct EnvelopeMetrics {
    double InitialValue = 0.0;
    double WindowMean = 0.0;
    double FinalValue = 0.0;
    std::optional<double> HalfDropTimeSeconds;
};

/**
 * @struct  TransientSample
 * @brief   Captured physical-unit traces and diagnostics for one transient convergence sweep point.
 */
struct TransientSample {
    std::string Label;
    double MaxStepSeconds = 0.0;
    double RuntimeMs = 0.0;
    std::size_t WarningCount = 0;
    std::size_t MessageCount = 0;
    StepStats Steps;
    std::vector<double> Times;
    std::vector<double> InputVolts;
    std::vector<double> OutputVolts;
    std::vector<double> EnvVolts;
    std::vector<double> IabcAmps;
    std::vector<double> OutputGrid;
    std::vector<double> EnvGrid;
    std::vector<double> IabcGrid;
    HarmonicMetrics Harmonics;
    EnvelopeMetrics EnvStats;
    EnvelopeMetrics IabcStats;
};

/**
 * @struct  ClipperCircuitBundle
 * @brief   Owns component instances referenced by the synthetic antiparallel 1N4148 clipper circuit.
 */
struct ClipperCircuitBundle {
    Core::Ground Ground;
    Core::VoltageSource Source;
    Core::Resistor Series;
    Core::Resistor Load;
    Core::Diode DiodePos;
    Core::Diode DiodeNeg;
    Core::Circuit Circuit;

    ClipperCircuitBundle() : DiodePos(Core::ComponentType::DIODE), DiodeNeg(Core::ComponentType::DIODE) {}
};

double ToDb(const double ratio) {
    if (ratio <= 0.0) {
        return DB_FLOOR;
    }
    return 20.0 * std::log10(ratio);
}

Core::PWLParameters BuildSampledSinePwl(const double amplitude_v,
                                        const double frequency_hz,
                                        const double stop_time_s,
                                        const double sample_rate_hz) {
    Core::PWLParameters pwl;
    pwl.Points.clear();
    const double dt = 1.0 / sample_rate_hz;
    const auto count = static_cast<std::size_t>(std::ceil(stop_time_s * sample_rate_hz)) + 1;
    pwl.Points.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const double t = std::min(static_cast<double>(index) * dt, stop_time_s);
        if (!pwl.Points.empty() && t <= pwl.Points.back().Time) {
            continue;
        }
        const double value = amplitude_v * std::sin(2.0 * std::numbers::pi * frequency_hz * t);
        pwl.Points.push_back({.Time = t, .Value = value});
    }
    return pwl;
}

std::vector<double> BuildUniformTimes(const double start_s, const double end_s, const double step_s) {
    const auto periods = static_cast<std::size_t>(std::llround((end_s - start_s) / step_s));
    std::vector<double> times;
    times.reserve(periods);
    for (std::size_t index = 0; index < periods; ++index) {
        times.push_back(start_s + static_cast<double>(index) * step_s);
    }
    return times;
}

std::vector<double> InterpolateLinear(const std::span<const double> times,
                                      const std::span<const double> values,
                                      const std::span<const double> target_times) {
    std::vector<double> out;
    out.reserve(target_times.size());
    std::size_t segment = 0;
    const std::size_t last_segment = times.size() - 2;
    for (const double target : target_times) {
        const double clamped = std::clamp(target, times.front(), times.back());
        while (segment < last_segment && times[segment + 1] < clamped) {
            ++segment;
        }
        const double t0 = times[segment];
        const double t1 = times[segment + 1];
        const double width = t1 - t0;
        if (width <= 0.0) {
            out.push_back(values[segment]);
            continue;
        }
        const double frac = (clamped - t0) / width;
        out.push_back(values[segment] + frac * (values[segment + 1] - values[segment]));
    }
    return out;
}

StepStats ComputeStepStats(const std::span<const double> times) {
    StepStats stats;
    stats.PointCount = times.size();
    if (times.size() < 2) {
        return stats;
    }
    std::vector<double> deltas;
    deltas.reserve(times.size() - 1);
    for (std::size_t index = 1; index < times.size(); ++index) {
        deltas.push_back(times[index] - times[index - 1]);
    }
    std::ranges::sort(deltas);
    stats.MinDtSeconds = deltas.front();
    stats.MaxDtSeconds = deltas.back();
    stats.MedianDtSeconds = deltas[deltas.size() / 2];
    return stats;
}

double
ComputeToneBinAmplitude(const std::span<const double> samples, const double sample_rate_hz, const double frequency_hz) {
    const double n = static_cast<double>(samples.size());
    std::complex<double> acc{0.0, 0.0};
    for (std::size_t index = 0; index < samples.size(); ++index) {
        const double phase = -2.0 * std::numbers::pi * frequency_hz * static_cast<double>(index) / sample_rate_hz;
        acc += samples[index] * std::complex<double>(std::cos(phase), std::sin(phase));
    }
    return (2.0 / n) * std::abs(acc);
}

HarmonicMetrics ComputeHarmonics(const std::span<const double> input_grid,
                                 const std::span<const double> output_grid,
                                 const double sample_rate_hz,
                                 const double fundamental_hz) {
    HarmonicMetrics metrics;
    metrics.InputFundAmpV = ComputeToneBinAmplitude(input_grid, sample_rate_hz, fundamental_hz);
    metrics.OutputFundAmpV = ComputeToneBinAmplitude(output_grid, sample_rate_hz, fundamental_hz);
    if (metrics.InputFundAmpV > 0.0) {
        metrics.Gain = metrics.OutputFundAmpV / metrics.InputFundAmpV;
        metrics.GainDb = ToDb(metrics.Gain);
    }
    if (metrics.OutputFundAmpV > 0.0) {
        double harmonic_power = 0.0;
        for (int order = 2; order <= MAX_HARMONIC_ORDER; ++order) {
            const double amp =
                ComputeToneBinAmplitude(output_grid, sample_rate_hz, fundamental_hz * static_cast<double>(order));
            harmonic_power += amp * amp;
        }
        const double thd_ratio = std::sqrt(harmonic_power) / metrics.OutputFundAmpV;
        metrics.ThdPercent = thd_ratio * 100.0;
        metrics.ThdDb = ToDb(thd_ratio);
    }
    return metrics;
}

ResidualMetrics ComputeResidual(const std::span<const double> candidate, const std::span<const double> reference) {
    REQUIRE(candidate.size() == reference.size());
    if (candidate.empty()) {
        return {};
    }
    double sum_sq = 0.0;
    double max_abs = 0.0;
    for (std::size_t index = 0; index < candidate.size(); ++index) {
        const double diff = candidate[index] - reference[index];
        sum_sq += diff * diff;
        max_abs = std::max(max_abs, std::abs(diff));
    }
    return {
        .Rms = std::sqrt(sum_sq / static_cast<double>(candidate.size())),
        .MaxAbs = max_abs,
    };
}

EnvelopeMetrics MeasureEnvelope(const std::span<const double> times,
                                const std::span<const double> values,
                                const double window_start_s,
                                const double window_end_s) {
    EnvelopeMetrics metrics;
    if (times.empty() || values.empty()) {
        return metrics;
    }
    metrics.InitialValue = values.front();
    metrics.FinalValue = values.back();
    double sum = 0.0;
    std::size_t count = 0;
    for (std::size_t index = 0; index < times.size(); ++index) {
        if (times[index] >= window_start_s && times[index] <= window_end_s) {
            sum += values[index];
            ++count;
        }
    }
    if (count > 0) {
        metrics.WindowMean = sum / static_cast<double>(count);
    }
    const double target = 0.5 * (metrics.InitialValue + metrics.WindowMean);
    const bool drops = metrics.WindowMean < metrics.InitialValue;
    const bool moves = std::abs(metrics.WindowMean - metrics.InitialValue) > 0.0;
    if (!moves) {
        return metrics;
    }
    for (std::size_t index = 1; index < times.size(); ++index) {
        const bool crossed = drops ? (values[index - 1] > target && values[index] <= target)
                                   : (values[index - 1] < target && values[index] >= target);
        if (crossed) {
            const double denom = values[index] - values[index - 1];
            const double frac = std::abs(denom) > 0.0 ? (target - values[index - 1]) / denom : 0.0;
            metrics.HalfDropTimeSeconds = times[index - 1] + frac * (times[index] - times[index - 1]);
            break;
        }
    }
    return metrics;
}

std::vector<double> FindTransientCurrent(const Core::Transient &transient, const std::string_view name) {
    for (const Core::ComponentTrace &trace : transient.Currents) {
        if (trace.Name == name) {
            return trace.Values;
        }
    }
    return {};
}

std::unique_ptr<ClipperCircuitBundle> BuildClipperCircuit(const std::optional<Core::PWLParameters> &pwl) {
    auto bundle = std::make_unique<ClipperCircuitBundle>();
    bundle->Source.SetName("Vin");
    if (pwl.has_value()) {
        bundle->Source.SetSourceType(Core::Source::SourceType::PWL);
        bundle->Source.SetPWL(*pwl);
    } else {
        bundle->Source.SetSourceType(Core::Source::SourceType::AC);
        bundle->Source.SetAC(
            {.Amplitude = CLIPPER_DRIVE_AMPLITUDE_V, .Frequency = TONE_FREQUENCY_HZ, .Offset = 0.0, .Magnitude = 1.0});
    }
    bundle->Series.SetName("Rser");
    bundle->Series.SetValue(CLIPPER_SERIES_OHMS);
    bundle->Load.SetName("Rload");
    bundle->Load.SetValue(CLIPPER_LOAD_OHMS);

    const Core::DiodeModel *model = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4148");
    REQUIRE(model != nullptr);
    bundle->DiodePos.SetName("D1");
    bundle->DiodePos.SetModel(*model);
    bundle->DiodeNeg.SetName("D2");
    bundle->DiodeNeg.SetModel(*model);

    bundle->Circuit.Add(bundle->Ground, {0});
    bundle->Circuit.Add(bundle->Source, {1, 0});
    bundle->Circuit.Add(bundle->Series, {1, 2});
    bundle->Circuit.Add(bundle->Load, {2, 0});
    bundle->Circuit.Add(bundle->DiodePos, {2, 0});
    bundle->Circuit.Add(bundle->DiodeNeg, {0, 2});
    bundle->Circuit.SetSolverOptions(FIXED_SOLVER_OPTIONS);
    return bundle;
}

TransientSample RunClipperPoint(const std::string &label,
                                const double max_step_s,
                                const std::optional<Core::PWLParameters> &pwl,
                                const std::span<const double> common_grid) {
    const std::unique_ptr<ClipperCircuitBundle> bundle = BuildClipperCircuit(pwl);
    Core::NodalysBackend backend;
    const Core::TransientSettings settings{.StopTime = CLIPPER_STOP_TIME_S, .TimeStep = max_step_s, .Seed = 0};
    const auto start = std::chrono::steady_clock::now();
    const Core::TransientRun run = backend.RunTransient(bundle->Circuit, settings, std::nullopt, {}, false);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (!run.Result.has_value()) {
        FAIL("Clipper transient failed for " << label << " at " << max_step_s << " s: " << run.Result.error());
    }
    const Core::Transient &tran = *run.Result;
    const std::vector<double> input_grid = InterpolateLinear(tran.Times, tran.NodeVoltages[1], common_grid);
    const std::vector<double> output_grid = InterpolateLinear(tran.Times, tran.NodeVoltages[2], common_grid);

    TransientSample sample;
    sample.Label = label;
    sample.MaxStepSeconds = max_step_s;
    sample.RuntimeMs = std::chrono::duration<double, std::milli>(elapsed).count();
    sample.WarningCount = tran.Warnings.size();
    sample.MessageCount = run.Messages.size();
    sample.Steps = ComputeStepStats(tran.Times);
    sample.Times = tran.Times;
    sample.InputVolts = tran.NodeVoltages[1];
    sample.OutputVolts = tran.NodeVoltages[2];
    sample.OutputGrid = output_grid;
    sample.Harmonics =
        ComputeHarmonics(input_grid, output_grid, 1.0 / (common_grid[1] - common_grid[0]), TONE_FREQUENCY_HZ);
    return sample;
}

TransientSample RunDynaCompPoint(const std::string &label,
                                 const double max_step_s,
                                 const double stop_time_s,
                                 const double settled_start_s,
                                 const std::optional<Core::PWLParameters> &pwl,
                                 const std::span<const double> common_grid) {
    TestSupport::DynaCompFixtureConfig config;
    config.InputAmplitudeVolts = DYNA_COMP_AMPLITUDE_V;
    config.InputFrequencyHz = TONE_FREQUENCY_HZ;
    config.InputPwl = pwl;
    config.StopTime = stop_time_s;
    config.TimeStep = max_step_s;
    config.WindowStart = settled_start_s;
    config.WindowEnd = stop_time_s;

    TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(config);
    fixture.Circuit.SetSolverOptions(FIXED_SOLVER_OPTIONS);

    Core::NodalysBackend backend;
    const Core::TransientSettings settings{.StopTime = stop_time_s, .TimeStep = max_step_s, .Seed = 0};
    const auto start = std::chrono::steady_clock::now();
    const Core::TransientRun run = backend.RunTransient(fixture.Circuit, settings, std::nullopt, {}, false);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (!run.Result.has_value()) {
        FAIL("Dyna Comp transient failed for " << label << " at " << max_step_s << " s: " << run.Result.error());
    }
    const Core::Transient &tran = *run.Result;
    using N = TestSupport::DynaCompNodes;
    const std::vector<double> input_grid = InterpolateLinear(tran.Times, tran.NodeVoltages[N::IN], common_grid);
    const std::vector<double> output_grid = InterpolateLinear(tran.Times, tran.NodeVoltages[N::FX_OUT], common_grid);
    const std::vector<double> env_grid = InterpolateLinear(tran.Times, tran.NodeVoltages[N::ENV], common_grid);
    const std::vector<double> iabc_trace = FindTransientCurrent(tran, "U1.IABC");
    REQUIRE(iabc_trace.size() == tran.Times.size());
    const std::vector<double> iabc_grid = InterpolateLinear(tran.Times, iabc_trace, common_grid);

    TransientSample sample;
    sample.Label = label;
    sample.MaxStepSeconds = max_step_s;
    sample.RuntimeMs = std::chrono::duration<double, std::milli>(elapsed).count();
    sample.WarningCount = tran.Warnings.size();
    sample.MessageCount = run.Messages.size();
    sample.Steps = ComputeStepStats(tran.Times);
    sample.Times = tran.Times;
    sample.InputVolts = tran.NodeVoltages[N::IN];
    sample.OutputVolts = tran.NodeVoltages[N::FX_OUT];
    sample.EnvVolts = tran.NodeVoltages[N::ENV];
    sample.IabcAmps = iabc_trace;
    sample.OutputGrid = output_grid;
    sample.EnvGrid = env_grid;
    sample.IabcGrid = iabc_grid;
    sample.Harmonics =
        ComputeHarmonics(input_grid, output_grid, 1.0 / (common_grid[1] - common_grid[0]), TONE_FREQUENCY_HZ);
    sample.EnvStats = MeasureEnvelope(tran.Times, sample.EnvVolts, settled_start_s, stop_time_s);
    sample.IabcStats = MeasureEnvelope(tran.Times, sample.IabcAmps, settled_start_s, stop_time_s);
    return sample;
}

TransientSample RunClockedPoint(const std::string &label,
                                const double max_step_s,
                                const double clock_hz,
                                const std::span<const double> common_grid) {
    constexpr int INPUT = 1;
    constexpr int CONTROL = 2;
    constexpr int SUPPLY = 3;
    constexpr int FIRST_TAP = 4;
    constexpr int SECOND_TAP = 5;

    Core::Bbd bbd;
    const Core::BbdModel *model = Core::FindBbdModel(Core::ComponentType::BBD, "MN3207");
    REQUIRE(model != nullptr);
    Core::BbdParameters parameters = model->Parameters;
    parameters.StageCount = 256;
    parameters.ClockMode = Core::BbdClockMode::INTERNAL_VCO;
    parameters.MinClockHz = clock_hz / 2.0;
    parameters.MaxClockHz = clock_hz;
    parameters.ControlMaxVoltage = CLOCKED_CONTROL_VOLTS;
    parameters.ClockFeedthroughVolts = CLOCKED_BLEED_VOLTS;
    parameters.NoiseDensityVPerSqrtHz = 0.0;
    bbd.SetCustomParameters(parameters);

    Core::VoltageSource input;
    input.SetName("Vin");
    input.SetSourceType(Core::Source::SourceType::AC);
    input.SetAC({.Amplitude = CLOCKED_TONE_PEAK_VOLTS,
                 .Frequency = TONE_FREQUENCY_HZ,
                 .Offset = parameters.BiasRatio * CLOCKED_SUPPLY_VOLTS});
    Core::VoltageSource supply;
    supply.SetName("VDD1");
    supply.SetValue(CLOCKED_SUPPLY_VOLTS);
    Core::VoltageSource control;
    control.SetName("Vctrl");
    control.SetValue(CLOCKED_CONTROL_VOLTS);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(ground, {0});
    circuit.Add(input, {INPUT, 0});
    circuit.Add(control, {CONTROL, 0});
    circuit.Add(supply, {SUPPLY, 0});
    circuit.Add(bbd, {INPUT, CONTROL, SUPPLY, 0, FIRST_TAP, SECOND_TAP});
    circuit.SetSolverOptions(FIXED_SOLVER_OPTIONS);

    Core::NodalysBackend backend;
    const Core::TransientSettings settings{.StopTime = CLOCKED_STOP_TIME_SECONDS, .TimeStep = max_step_s, .Seed = 0};
    const auto start = std::chrono::steady_clock::now();
    const Core::TransientRun run = backend.RunTransient(circuit, settings, std::nullopt, {}, false);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    INFO(label << " at " << max_step_s << " seconds");
    if (!run.Result.has_value()) {
        FAIL("Clocked transient failed: " << run.Result.error());
    }
    const Core::Transient &transient = *run.Result;
    const std::vector<double> input_grid =
        InterpolateLinear(transient.Times, transient.NodeVoltages[INPUT], common_grid);
    std::vector<double> output_grid =
        InterpolateLinear(transient.Times, transient.NodeVoltages[FIRST_TAP], common_grid);
    const HarmonicMetrics harmonics =
        ComputeHarmonics(input_grid, output_grid, 1.0 / AUDIO_MEASUREMENT_STEP_SECONDS, TONE_FREQUENCY_HZ);
    return {.Label = label,
            .MaxStepSeconds = max_step_s,
            .RuntimeMs = std::chrono::duration<double, std::milli>(elapsed).count(),
            .WarningCount = transient.Warnings.size(),
            .MessageCount = run.Messages.size(),
            .Steps = ComputeStepStats(transient.Times),
            .OutputGrid = std::move(output_grid),
            .Harmonics = harmonics};
}

double MeasureResamplingResidual(const TransientSample &reference,
                                 const double settled_start_s,
                                 const double stop_time_s,
                                 const Core::WavInterpolation interpolation) {
    const Core::WavExportOptions options{
        .SampleRateHz = AUDIO_EXPORT_RATE_HZ,
        .BitDepth = Core::WavBitDepth::FLOAT_32,
        .Interpolation = interpolation,
        .RemoveDcOffset = false,
        .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
        .FullScaleVoltage = 1.0,
    };
    const auto exported =
        Core::ResampleTraceToAudio(reference.Times, reference.OutputVolts, settled_start_s, stop_time_s, options);
    REQUIRE(exported.has_value());

    std::vector<double> audio_times;
    audio_times.reserve(exported->Samples.size());
    std::vector<double> audio_values;
    audio_values.reserve(exported->Samples.size());
    for (std::size_t index = 0; index < exported->Samples.size(); ++index) {
        audio_times.push_back(settled_start_s + static_cast<double>(index) / static_cast<double>(AUDIO_EXPORT_RATE_HZ));
        audio_values.push_back(static_cast<double>(exported->Samples[index]));
    }
    const std::vector<double> ref_at_audio = InterpolateLinear(reference.Times, reference.OutputVolts, audio_times);
    return ComputeResidual(audio_values, ref_at_audio).Rms;
}

void PrintSampleRow(const TransientSample &sample,
                    const ResidualMetrics &out_residual,
                    const std::optional<ResidualMetrics> &env_residual = std::nullopt,
                    const std::optional<ResidualMetrics> &iabc_residual = std::nullopt) {
    std::cout << std::format(
        "{:<18} dt_max={:>5.2f}us pts={:>6} dt=[{:.2f},{:.2f},{:.2f}]us t={:>7.1f}ms warn={} msg={} "
        "gain={:.6f} ({:+.3f}dB) THD={:.4f}% ({:.2f}dB) res_rms={:.3e}V res_max={:.3e}V",
        sample.Label,
        sample.MaxStepSeconds * 1e6,
        sample.Steps.PointCount,
        sample.Steps.MinDtSeconds * 1e6,
        sample.Steps.MedianDtSeconds * 1e6,
        sample.Steps.MaxDtSeconds * 1e6,
        sample.RuntimeMs,
        sample.WarningCount,
        sample.MessageCount,
        sample.Harmonics.Gain,
        sample.Harmonics.GainDb,
        sample.Harmonics.ThdPercent,
        sample.Harmonics.ThdDb,
        out_residual.Rms,
        out_residual.MaxAbs);
    if (env_residual.has_value() && iabc_residual.has_value()) {
        std::cout << std::format(" ENV_mean={:.6f}V ENV_res={:.3e}V IABC_mean={:.4f}uA IABC_res={:.3e}A t50={}ms",
                                 sample.EnvStats.WindowMean,
                                 env_residual->Rms,
                                 sample.IabcStats.WindowMean * 1e6,
                                 iabc_residual->Rms,
                                 sample.EnvStats.HalfDropTimeSeconds.has_value()
                                     ? std::format("{:.3f}", *sample.EnvStats.HalfDropTimeSeconds * 1e3)
                                     : std::string("n/a"));
    }
    std::cout << '\n';
}

template <typename RunFixture>
void CheckAudioPresetConvergence(const RunFixture &run_fixture,
                                 const double fine_step,
                                 const double reference_rms_limit) {
    const TransientSample reference = run_fixture("finer comparison", fine_step);
    REQUIRE(reference.Harmonics.Gain > 0.0);
    PrintSampleRow(reference, {});
    for (const GUI::AudioQualityPreset &preset : GUI::GetAudioQualityPresets()) {
        const TransientSample sample = run_fixture(preset.Label, preset.TimeStep);
        const ResidualMetrics residual = ComputeResidual(sample.OutputGrid, reference.OutputGrid);
        PrintSampleRow(sample, residual);
        CAPTURE(preset.Label);
        CHECK(std::isfinite(sample.Harmonics.Gain));
        CHECK(std::isfinite(sample.Harmonics.ThdPercent));
        CHECK(std::isfinite(residual.Rms));
        if (&preset == &GUI::GetAudioQualityPresets().back()) {
            CHECK(residual.Rms < reference_rms_limit);
        }
    }
}

} // namespace

TEST_CASE("Nonlinear diode clipper isolates transient step error from PWL reconstruction and output sampling",
          "[transient][convergence]") {
    const std::vector<double> common_grid =
        BuildUniformTimes(CLIPPER_SETTLED_START_S, CLIPPER_STOP_TIME_S, COMMON_GRID_STEP_SECONDS);
    const Core::PWLParameters pwl_44k =
        BuildSampledSinePwl(CLIPPER_DRIVE_AMPLITUDE_V, TONE_FREQUENCY_HZ, CLIPPER_STOP_TIME_S, PWL_AUDIO_RATE_HZ);
    const Core::PWLParameters pwl_192k =
        BuildSampledSinePwl(CLIPPER_DRIVE_AMPLITUDE_V, TONE_FREQUENCY_HZ, CLIPPER_STOP_TIME_S, PWL_HIGH_RATE_HZ);

    std::vector<TransientSample> analytic;
    std::vector<TransientSample> sampled_44k;
    std::vector<TransientSample> sampled_192k;
    for (const double step_s : CONVERGENCE_STEPS_SECONDS) {
        analytic.push_back(RunClipperPoint("analytic", step_s, std::nullopt, common_grid));
        sampled_44k.push_back(RunClipperPoint("pwl_44.1k", step_s, pwl_44k, common_grid));
        sampled_192k.push_back(RunClipperPoint("pwl_192k", step_s, pwl_192k, common_grid));
    }

    const TransientSample &ref = analytic.back();
    std::cout << "\n=== Clipper step convergence (TRAPEZOIDAL, reltol=1e-3, abstol=1e-12, vntol=1e-6, H2..H15, "
                 "settled 2..10 ms) ===\n";
    for (const TransientSample &s : analytic) {
        PrintSampleRow(s, ComputeResidual(s.OutputGrid, ref.OutputGrid));
    }
    for (const TransientSample &s : sampled_44k) {
        PrintSampleRow(s, ComputeResidual(s.OutputGrid, ref.OutputGrid));
    }
    for (const TransientSample &s : sampled_192k) {
        PrintSampleRow(s, ComputeResidual(s.OutputGrid, ref.OutputGrid));
    }

    const ResidualMetrics solver_2p5_vs_1p25 = ComputeResidual(analytic[2].OutputGrid, ref.OutputGrid);
    const ResidualMetrics pwl_44k_vs_analytic = ComputeResidual(sampled_44k.back().OutputGrid, ref.OutputGrid);
    const ResidualMetrics pwl_192k_vs_analytic = ComputeResidual(sampled_192k.back().OutputGrid, ref.OutputGrid);
    const double resample_lin_rms =
        MeasureResamplingResidual(ref, CLIPPER_SETTLED_START_S, CLIPPER_STOP_TIME_S, Core::WavInterpolation::LINEAR);
    const double resample_cub_rms =
        MeasureResamplingResidual(ref, CLIPPER_SETTLED_START_S, CLIPPER_STOP_TIME_S, Core::WavInterpolation::CUBIC);

    std::cout << std::format(
        "Clipper error budget: solver(2.5us vs 1.25us)={:.3e}V | pwl_44.1k(1.25us)={:.3e}V | pwl_192k(1.25us)={:.3e}V "
        "| out_resample_44.1k linear={:.3e}V cubic={:.3e}V\n",
        solver_2p5_vs_1p25.Rms,
        pwl_44k_vs_analytic.Rms,
        pwl_192k_vs_analytic.Rms,
        resample_lin_rms,
        resample_cub_rms);

    for (const TransientSample &s : analytic) {
        CHECK(s.WarningCount == 0);
        CHECK(s.Steps.PointCount > 0);
        CHECK(std::isfinite(s.Harmonics.Gain));
        CHECK(std::isfinite(s.Harmonics.ThdPercent));
    }
    CHECK(solver_2p5_vs_1p25.Rms < 1.0e-3);
    CHECK(std::abs(analytic[2].Harmonics.Gain - ref.Harmonics.Gain) < 1.0e-3);
    CHECK(std::abs(analytic[2].Harmonics.ThdPercent - ref.Harmonics.ThdPercent) < 0.1);
    CHECK(pwl_192k_vs_analytic.Rms < pwl_44k_vs_analytic.Rms);
    CHECK(pwl_44k_vs_analytic.Rms > solver_2p5_vs_1p25.Rms * 0.5);
    CHECK(resample_lin_rms >= 0.0);
    CHECK(resample_cub_rms >= 0.0);
}

TEST_CASE("Dyna Comp fixture checks transient step convergence in a short automated window",
          "[transient][convergence]") {
    const std::vector<double> common_grid =
        BuildUniformTimes(DYNA_COMP_SMOKE_SETTLED_START_S, DYNA_COMP_SMOKE_STOP_S, COMMON_GRID_STEP_SECONDS);
    const Core::PWLParameters pwl_44k =
        BuildSampledSinePwl(DYNA_COMP_AMPLITUDE_V, TONE_FREQUENCY_HZ, DYNA_COMP_SMOKE_STOP_S, PWL_AUDIO_RATE_HZ);

    std::vector<TransientSample> analytic;
    std::vector<TransientSample> sampled;
    for (const double step_s : SMOKE_STEPS_SECONDS) {
        analytic.push_back(RunDynaCompPoint("dc_analytic",
                                            step_s,
                                            DYNA_COMP_SMOKE_STOP_S,
                                            DYNA_COMP_SMOKE_SETTLED_START_S,
                                            std::nullopt,
                                            common_grid));
        sampled.push_back(RunDynaCompPoint("dc_pwl_44.1k",
                                           step_s,
                                           DYNA_COMP_SMOKE_STOP_S,
                                           DYNA_COMP_SMOKE_SETTLED_START_S,
                                           pwl_44k,
                                           common_grid));
    }

    const TransientSample &ref = analytic.back();
    std::cout << "\n=== Dyna Comp smoke convergence (settled 2..6 ms, H2..H15) ===\n";
    for (const TransientSample &s : analytic) {
        PrintSampleRow(s,
                       ComputeResidual(s.OutputGrid, ref.OutputGrid),
                       ComputeResidual(s.EnvGrid, ref.EnvGrid),
                       ComputeResidual(s.IabcGrid, ref.IabcGrid));
    }
    for (const TransientSample &s : sampled) {
        PrintSampleRow(s,
                       ComputeResidual(s.OutputGrid, ref.OutputGrid),
                       ComputeResidual(s.EnvGrid, ref.EnvGrid),
                       ComputeResidual(s.IabcGrid, ref.IabcGrid));
    }

    for (const TransientSample &s : analytic) {
        CHECK(s.WarningCount == 0);
        CHECK(std::isfinite(s.Harmonics.Gain));
        CHECK(std::isfinite(s.Harmonics.ThdPercent));
    }
    CHECK(ComputeResidual(analytic[1].OutputGrid, ref.OutputGrid).Rms < 1.0e-3);
    CHECK(std::abs(analytic[1].Harmonics.Gain - ref.Harmonics.Gain) < 2.0e-3);
    CHECK(std::abs(analytic[1].Harmonics.ThdPercent - ref.Harmonics.ThdPercent) < 0.2);
}

TEST_CASE("Dyna Comp fixture characterizes full four-step convergence for analytic and sampled excitation",
          "[dyna_comp_convergence][.long]") {
    const std::vector<double> common_grid =
        BuildUniformTimes(DYNA_COMP_LONG_SETTLED_START_S, DYNA_COMP_LONG_STOP_S, COMMON_GRID_STEP_SECONDS);
    const Core::PWLParameters pwl_44k =
        BuildSampledSinePwl(DYNA_COMP_AMPLITUDE_V, TONE_FREQUENCY_HZ, DYNA_COMP_LONG_STOP_S, PWL_AUDIO_RATE_HZ);

    std::vector<TransientSample> analytic;
    std::vector<TransientSample> sampled;
    for (const double step_s : CONVERGENCE_STEPS_SECONDS) {
        analytic.push_back(RunDynaCompPoint("dc_analytic",
                                            step_s,
                                            DYNA_COMP_LONG_STOP_S,
                                            DYNA_COMP_LONG_SETTLED_START_S,
                                            std::nullopt,
                                            common_grid));
        sampled.push_back(RunDynaCompPoint("dc_pwl_44.1k",
                                           step_s,
                                           DYNA_COMP_LONG_STOP_S,
                                           DYNA_COMP_LONG_SETTLED_START_S,
                                           pwl_44k,
                                           common_grid));
    }

    const TransientSample &ref = analytic.back();
    std::cout << "\n=== Dyna Comp full 4-step convergence (TRAPEZOIDAL, reltol=1e-3, abstol=1e-12, vntol=1e-6, "
                 "H2..H15, settled 40..60 ms) ===\n";
    for (const TransientSample &s : analytic) {
        PrintSampleRow(s,
                       ComputeResidual(s.OutputGrid, ref.OutputGrid),
                       ComputeResidual(s.EnvGrid, ref.EnvGrid),
                       ComputeResidual(s.IabcGrid, ref.IabcGrid));
    }
    for (const TransientSample &s : sampled) {
        PrintSampleRow(s,
                       ComputeResidual(s.OutputGrid, ref.OutputGrid),
                       ComputeResidual(s.EnvGrid, ref.EnvGrid),
                       ComputeResidual(s.IabcGrid, ref.IabcGrid));
    }

    const ResidualMetrics solver_2p5_vs_1p25 = ComputeResidual(analytic[2].OutputGrid, ref.OutputGrid);
    const ResidualMetrics pwl_vs_analytic = ComputeResidual(sampled.back().OutputGrid, ref.OutputGrid);
    std::cout << std::format(
        "Dyna Comp summary: solver(2.5us vs 1.25us)={:.3e}V | pwl_44.1k(1.25us vs analytic)={:.3e}V "
        "| gain_delta={:.6f} | thd_delta={:.4f}pp\n",
        solver_2p5_vs_1p25.Rms,
        pwl_vs_analytic.Rms,
        std::abs(analytic[2].Harmonics.Gain - ref.Harmonics.Gain),
        std::abs(analytic[2].Harmonics.ThdPercent - ref.Harmonics.ThdPercent));

    CHECK(solver_2p5_vs_1p25.Rms < 1.0e-3);
    CHECK(std::abs(analytic[2].Harmonics.Gain - ref.Harmonics.Gain) < 1.0e-3);
    CHECK(std::abs(analytic[2].Harmonics.ThdPercent - ref.Harmonics.ThdPercent) < 0.1);
}

TEST_CASE("Audio preset steps converge against finer clipper and compressor runs", "[audio_presets][transient]") {
    SECTION("Synthetic antiparallel diode clipper") {
        const std::vector<double> grid =
            BuildUniformTimes(CLIPPER_SETTLED_START_S, CLIPPER_STOP_TIME_S, AUDIO_MEASUREMENT_STEP_SECONDS);
        std::cout << "\n=== Audio preset steps: diode clipper ===\n";
        CheckAudioPresetConvergence(
            [&grid](const std::string &label, const double step) {
                return RunClipperPoint(label, step, std::nullopt, grid);
            },
            FINE_REFERENCE_STEP_SECONDS,
            1e-3);
    }
    SECTION("Synthetic OTA compressor") {
        const std::vector<double> grid =
            BuildUniformTimes(DYNA_COMP_SMOKE_SETTLED_START_S, DYNA_COMP_SMOKE_STOP_S, AUDIO_MEASUREMENT_STEP_SECONDS);
        std::cout << "\n=== Audio preset steps: OTA compressor ===\n";
        CheckAudioPresetConvergence(
            [&grid](const std::string &label, const double step) {
                return RunDynaCompPoint(label,
                                        step,
                                        DYNA_COMP_SMOKE_STOP_S,
                                        DYNA_COMP_SMOKE_SETTLED_START_S,
                                        std::nullopt,
                                        grid);
            },
            FINE_REFERENCE_STEP_SECONDS,
            1e-3);
    }
}

TEST_CASE("Clocked audio fixture compares preset steps with a resolved BBD clock", "[audio_presets][transient][bbd]") {
    const std::vector<double> grid =
        BuildUniformTimes(CLOCKED_START_TIME_SECONDS, CLOCKED_STOP_TIME_SECONDS, AUDIO_MEASUREMENT_STEP_SECONDS);
    for (const double clock_hz : {100e3, 400e3}) {
        std::cout << std::format("\n=== Audio preset steps: BBD single tap, {:g} kHz ===\n", clock_hz / 1e3);
        CheckAudioPresetConvergence(
            [&grid, clock_hz](const std::string &label, const double step) {
                return RunClockedPoint(label, step, clock_hz, grid);
            },
            FINE_CLOCK_REFERENCE_STEP_SECONDS,
            15e-3);
    }
}
