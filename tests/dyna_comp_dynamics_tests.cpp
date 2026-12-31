/**
 * @file    dyna_comp_dynamics_tests.cpp
 * @brief   Characterization tests for the synthetic 9 V OTA compressor feedback dynamics, attack/recovery timing,
 *          frequency response, blend phase cancellation, and output loading.
 */

#include "dyna_comp_fixture.h"
#include "nodalys_in_use.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

constexpr double TONE_FREQUENCY_HZ = 1000.0;
constexpr double TONE_PERIOD_S = 1.0 / TONE_FREQUENCY_HZ;
constexpr std::size_t DFT_SAMPLES_PER_CYCLE = 64;
constexpr double PWL_LONG_SAMPLE_STEP_S = 10.0e-6;
constexpr double PWL_FAST_SAMPLE_STEP_S = 50.0e-6;
constexpr double MIN_POSITIVE_VOLTS = 1.0e-12;
constexpr double MIN_RATIO = 1.0e-12;

/**
 * @struct  CycleMeasurement
 * @brief   Single-cycle fundamental, AC RMS, and control-signal averages over one tone period.
 */
struct CycleMeasurement {
    double CenterTimeS = 0.0;      ///< Midpoint of the measured cycle in seconds.
    double InH1PeakVolts = 0.0;    ///< Fundamental peak amplitude of the input node.
    double OutH1PeakVolts = 0.0;   ///< Fundamental peak amplitude of FX_OUT.
    double OutAcRmsVolts = 0.0;    ///< AC RMS of FX_OUT over the cycle.
    double GainVoltsPerVolt = 0.0; ///< Ratio OutH1PeakVolts / InH1PeakVolts.
    double GainDecibels = 0.0;     ///< Fundamental gain in decibels.
    double EnvMeanVolts = 0.0;     ///< Cycle mean of ENV node voltage.
    double RectMeanVolts = 0.0;    ///< Cycle mean of RECT node voltage.
    double IabcMeanAmps = 0.0;     ///< Cycle mean of U1.IABC current.
};

/**
 * @struct  SettledLevelRow
 * @brief   Settled sinusoidal compression measurement at one input amplitude.
 */
struct SettledLevelRow {
    double InputPeakVolts = 0.0;                 ///< Nominal input sine peak amplitude.
    double OutH1PeakVolts = 0.0;                 ///< Final-cycle FX_OUT fundamental peak.
    double OutAcRmsVolts = 0.0;                  ///< Final-cycle FX_OUT AC RMS.
    double GainVoltsPerVolt = 0.0;               ///< Final-cycle fundamental gain (V/V).
    double GainDecibels = 0.0;                   ///< Final-cycle fundamental gain (dB).
    double EnvMeanVolts = 0.0;                   ///< Final-cycle ENV mean voltage.
    double IabcMeanAmps = 0.0;                   ///< Final-cycle U1.IABC mean current.
    double FxOutDriftPercent = 0.0;              ///< Consecutive final-cycle FX_OUT fundamental drift (%).
    double EnvDriftMillivolts = 0.0;             ///< Consecutive final-cycle ENV mean drift (mV).
    std::optional<double> LocalCompressionRatio; ///< Delta Pin (dB) / delta Pout (dB) vs previous row.
};

/**
 * @struct  PhaseSummary
 * @brief   Average control-node levels over one phase of a stepped-envelope run.
 */
struct PhaseSummary {
    double EnvMeanVolts = 0.0;  ///< Mean ENV voltage across the phase window.
    double RectMeanVolts = 0.0; ///< Mean RECT voltage across the phase window.
    double IabcMeanAmps = 0.0;  ///< Mean U1.IABC current across the phase window.
};

/**
 * @struct  StepDynamicsResult
 * @brief   Gain-step attack and recovery timing alongside control-loop phase summaries.
 */
struct StepDynamicsResult {
    std::string Label;                     ///< Human-readable configuration name.
    double PreGainDecibels = 0.0;          ///< Settled low-level gain before the upward step.
    double HighGainDecibels = 0.0;         ///< Settled compressed gain at the end of the high segment.
    double RecoveryEndGainDecibels = 0.0;  ///< Gain at the end of the recovery segment.
    std::optional<double> AttackMs;        ///< 10-90% attack time in milliseconds, if crossed.
    std::optional<double> RecoveryMs;      ///< 10-90% recovery time in milliseconds, if crossed.
    std::optional<double> RecoveryToPreMs; ///< 10-90% recovery referenced to PreGainDecibels, if crossed.
    PhaseSummary PrePhase;                 ///< Control averages before the high step.
    PhaseSummary AttackPhase;              ///< Control averages over the initial attack window.
    PhaseSummary HighPhase;                ///< Control averages at the end of the high segment.
    PhaseSummary RecoveryPhase;            ///< Control averages at the end of the recovery segment.
    double EnvAtHighStartVolts = 0.0;      ///< ENV voltage sampled at HighStartS.
    double EnvAtRecoveryStartVolts = 0.0;  ///< ENV voltage sampled at RecoveryStartS.
    double EnvAtStopVolts = 0.0;           ///< ENV voltage sampled at StopTimeS.
};

/**
 * @struct  BlendSweepSummary
 * @brief   Frequency-response and phase-relationship metrics for one blend wiper setting.
 */
struct BlendSweepSummary {
    double BlendWiper = 0.0;             ///< RV7 wiper position in [0, 1].
    double LoadResistanceOhms = 1.0e6;   ///< Explicit Rload resistor value in parallel with R30.
    double DryAt1kHzDb = 0.0;            ///< DRY node magnitude at the frequency closest to 1 kHz.
    double WetAt1kHzDb = 0.0;            ///< WET node magnitude at the frequency closest to 1 kHz.
    double FxOutAt1kHzDb = 0.0;          ///< FX_OUT magnitude at the frequency closest to 1 kHz.
    double FxOutMinDb = 0.0;             ///< Minimum FX_OUT magnitude across 80 Hz..8 kHz.
    double FxOutMaxDb = 0.0;             ///< Maximum FX_OUT magnitude across 80 Hz..8 kHz.
    double FxOutMinFreqHz = 0.0;         ///< Frequency of minimum FX_OUT magnitude.
    double PhaseDiffAt1kHzDeg = 0.0;     ///< Wrapped phase(WET) - phase(DRY) near 1 kHz.
    double PhaseDiffMinDeg = 0.0;        ///< Minimum wrapped phase(WET) - phase(DRY).
    double PhaseDiffMaxDeg = 0.0;        ///< Maximum wrapped phase(WET) - phase(DRY).
    double MaxCancellationNotchDb = 0.0; ///< Deepest dip of FX_OUT below max(DRY, WET) at the same frequency.
    double NotchFrequencyHz = 0.0;       ///< Frequency where MaxCancellationNotchDb occurs.
};

/**
 * @struct  SteppedEnvelopeConfig
 * @brief   Timing and amplitude parameters for a synthetic three-segment 1 kHz PWL burst.
 */
struct SteppedEnvelopeConfig {
    double LowAmplitudeVolts = 0.020;         ///< Peak sine amplitude in pre-step and recovery segments.
    double HighAmplitudeVolts = 0.200;        ///< Peak sine amplitude in the compressed high segment.
    double HighStartS = 0.040;                ///< Start time of the high segment (integer multiple of 1 ms).
    double RecoveryStartS = 0.140;            ///< Start time of the recovery segment (integer multiple of 1 ms).
    double StopTimeS = 0.280;                 ///< End time of the PWL stimulus and transient run.
    double TimeStepS = 25.0e-6;               ///< Maximum transient output time step.
    double PwlStepS = PWL_LONG_SAMPLE_STEP_S; ///< Spacing of PWL sine samples.
    double AvgWindowS = 0.005;                ///< Trailing window length used for settled gain estimates.
};

double WrapDegrees(double angle_deg) {
    while (angle_deg > 180.0) {
        angle_deg -= 360.0;
    }
    while (angle_deg <= -180.0) {
        angle_deg += 360.0;
    }
    return angle_deg;
}

double SampleLinear(const std::span<const double> times, const std::span<const double> values, const double query_t) {
    if (times.empty() || values.size() != times.size()) {
        return 0.0;
    }
    if (query_t <= times.front()) {
        return values.front();
    }
    if (query_t >= times.back()) {
        return values.back();
    }
    const auto upper = std::lower_bound(times.begin(), times.end(), query_t);
    const std::size_t idx = static_cast<std::size_t>(std::distance(times.begin(), upper));
    const double t0 = times[idx - 1];
    const double t1 = times[idx];
    const double dt = t1 - t0;
    if (dt <= 0.0) {
        return values[idx];
    }
    const double frac = (query_t - t0) / dt;
    return values[idx - 1] + frac * (values[idx] - values[idx - 1]);
}

double ComputeFundamentalPeak(const std::span<const double> times,
                              const std::span<const double> values,
                              const double cycle_start_s,
                              const double period_s,
                              double *out_ac_rms = nullptr) {
    std::array<double, DFT_SAMPLES_PER_CYCLE> samples{};
    double sum = 0.0;
    for (std::size_t i = 0; i < DFT_SAMPLES_PER_CYCLE; ++i) {
        const double phase_frac = static_cast<double>(i) / static_cast<double>(DFT_SAMPLES_PER_CYCLE);
        const double t = cycle_start_s + phase_frac * period_s;
        samples[i] = SampleLinear(times, values, t);
        sum += samples[i];
    }
    const double mean = sum / static_cast<double>(DFT_SAMPLES_PER_CYCLE);
    double cos_sum = 0.0;
    double sin_sum = 0.0;
    double sq_sum = 0.0;
    for (std::size_t i = 0; i < DFT_SAMPLES_PER_CYCLE; ++i) {
        const double angle =
            2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(DFT_SAMPLES_PER_CYCLE);
        const double centered = samples[i] - mean;
        cos_sum += centered * std::cos(angle);
        sin_sum += centered * std::sin(angle);
        sq_sum += centered * centered;
    }
    const double scale = 2.0 / static_cast<double>(DFT_SAMPLES_PER_CYCLE);
    if (out_ac_rms != nullptr) {
        *out_ac_rms = std::sqrt(sq_sum / static_cast<double>(DFT_SAMPLES_PER_CYCLE));
    }
    return std::hypot(scale * cos_sum, scale * sin_sum);
}

double ComputeWindowMean(const std::span<const double> times,
                         const std::span<const double> values,
                         const double start_s,
                         const double end_s) {
    if (times.empty() || values.size() != times.size()) {
        return 0.0;
    }
    double sum = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_s && times[i] <= end_s) {
            sum += values[i];
            ++count;
        }
    }
    return count > 0 ? sum / static_cast<double>(count) : 0.0;
}

CycleMeasurement
MeasureCycle(const Core::Transient &tran, const std::span<const double> iabc_trace, const double cycle_start_s) {
    using N = TestSupport::DynaCompNodes;
    const double cycle_end_s = cycle_start_s + TONE_PERIOD_S;
    const double in_h1 = ComputeFundamentalPeak(tran.Times, tran.NodeVoltages[N::IN], cycle_start_s, TONE_PERIOD_S);
    double out_ac_rms = 0.0;
    const double out_h1 =
        ComputeFundamentalPeak(tran.Times, tran.NodeVoltages[N::FX_OUT], cycle_start_s, TONE_PERIOD_S, &out_ac_rms);
    const double safe_in = std::max(in_h1, MIN_POSITIVE_VOLTS);
    const double ratio = out_h1 / safe_in;

    return CycleMeasurement{
        .CenterTimeS = cycle_start_s + 0.5 * TONE_PERIOD_S,
        .InH1PeakVolts = in_h1,
        .OutH1PeakVolts = out_h1,
        .OutAcRmsVolts = out_ac_rms,
        .GainVoltsPerVolt = ratio,
        .GainDecibels = 20.0 * std::log10(std::max(ratio, MIN_RATIO)),
        .EnvMeanVolts = ComputeWindowMean(tran.Times, tran.NodeVoltages[N::ENV], cycle_start_s, cycle_end_s),
        .RectMeanVolts = ComputeWindowMean(tran.Times, tran.NodeVoltages[N::RECT], cycle_start_s, cycle_end_s),
        .IabcMeanAmps = ComputeWindowMean(tran.Times, iabc_trace, cycle_start_s, cycle_end_s),
    };
}

std::vector<CycleMeasurement> MeasureAllCycles(const Core::Transient &tran, const double stop_time_s) {
    const std::span<const double> iabc_trace = TestSupport::FindTransientCurrent(tran, "U1.IABC");
    const std::size_t cycle_count = static_cast<std::size_t>(std::floor((stop_time_s + 1.0e-12) / TONE_PERIOD_S));
    std::vector<CycleMeasurement> cycles;
    cycles.reserve(cycle_count);
    for (std::size_t k = 0; k < cycle_count; ++k) {
        cycles.push_back(MeasureCycle(tran, iabc_trace, static_cast<double>(k) * TONE_PERIOD_S));
    }
    return cycles;
}

double MeanCycleGainDb(const std::span<const CycleMeasurement> cycles, const double start_s, const double end_s) {
    double sum = 0.0;
    std::size_t count = 0;
    for (const CycleMeasurement &cycle : cycles) {
        if (cycle.CenterTimeS >= start_s && cycle.CenterTimeS <= end_s) {
            sum += cycle.GainDecibels;
            ++count;
        }
    }
    return count > 0 ? sum / static_cast<double>(count) : 0.0;
}

PhaseSummary SummarizePhase(const std::span<const CycleMeasurement> cycles, const double start_s, const double end_s) {
    double env_sum = 0.0;
    double rect_sum = 0.0;
    double iabc_sum = 0.0;
    std::size_t count = 0;
    for (const CycleMeasurement &cycle : cycles) {
        if (cycle.CenterTimeS >= start_s && cycle.CenterTimeS <= end_s) {
            env_sum += cycle.EnvMeanVolts;
            rect_sum += cycle.RectMeanVolts;
            iabc_sum += cycle.IabcMeanAmps;
            ++count;
        }
    }
    if (count == 0) {
        return {};
    }
    const double denom = static_cast<double>(count);
    return PhaseSummary{
        .EnvMeanVolts = env_sum / denom,
        .RectMeanVolts = rect_sum / denom,
        .IabcMeanAmps = iabc_sum / denom,
    };
}

std::optional<double> FindThresholdCrossingS(const std::span<const CycleMeasurement> cycles,
                                             const double step_time_s,
                                             const double search_end_s,
                                             const double threshold_db,
                                             const bool is_falling) {
    // Include the last cycle immediately before the step so crossings inside the first post-step cycle are caught.
    const double search_start_s = step_time_s - TONE_PERIOD_S;
    const CycleMeasurement *prev = nullptr;
    for (const CycleMeasurement &cycle : cycles) {
        if (cycle.CenterTimeS < search_start_s || cycle.CenterTimeS > search_end_s) {
            continue;
        }
        if (prev != nullptr) {
            const bool crossed = is_falling ? (prev->GainDecibels > threshold_db && cycle.GainDecibels <= threshold_db)
                                            : (prev->GainDecibels < threshold_db && cycle.GainDecibels >= threshold_db);
            if (crossed) {
                const double dg = cycle.GainDecibels - prev->GainDecibels;
                const double frac = std::abs(dg) > 1.0e-12 ? (threshold_db - prev->GainDecibels) / dg : 0.0;
                const double cross_t = prev->CenterTimeS + frac * (cycle.CenterTimeS - prev->CenterTimeS);
                return std::max(cross_t, step_time_s);
            }
        }
        prev = &cycle;
    }
    return std::nullopt;
}

std::optional<double> ComputeTransitionMs(const std::span<const CycleMeasurement> cycles,
                                          const double step_time_s,
                                          const double search_end_s,
                                          const double from_db,
                                          const double to_db) {
    const bool is_falling = to_db < from_db;
    const double delta = to_db - from_db;
    if (std::abs(delta) < 0.05) {
        return std::nullopt;
    }
    const double t10 = from_db + 0.1 * delta;
    const double t90 = from_db + 0.9 * delta;
    const std::optional<double> cross_10 = FindThresholdCrossingS(cycles, step_time_s, search_end_s, t10, is_falling);
    const std::optional<double> cross_90 = FindThresholdCrossingS(cycles, step_time_s, search_end_s, t90, is_falling);
    if (!cross_10.has_value() || !cross_90.has_value() || *cross_90 < *cross_10) {
        return std::nullopt;
    }
    return (*cross_90 - *cross_10) * 1.0e3;
}

Core::PWLParameters BuildSteppedSinePwl(const SteppedEnvelopeConfig &env_cfg) {
    Core::PWLParameters pwl;
    pwl.Points.clear();
    const std::size_t point_count = static_cast<std::size_t>(std::llround(env_cfg.StopTimeS / env_cfg.PwlStepS)) + 1;
    pwl.Points.reserve(point_count);
    for (std::size_t i = 0; i < point_count; ++i) {
        const double t = static_cast<double>(i) * env_cfg.PwlStepS;
        const bool is_high = (t >= env_cfg.HighStartS && t < env_cfg.RecoveryStartS);
        const double amplitude = is_high ? env_cfg.HighAmplitudeVolts : env_cfg.LowAmplitudeVolts;
        const double value = amplitude * std::sin(2.0 * std::numbers::pi * TONE_FREQUENCY_HZ * t);
        pwl.Points.push_back(Core::PWLPoint{.Time = t, .Value = value});
    }
    return pwl;
}

Core::Transient RunTransientChecked(const TestSupport::DynaCompFixtureConfig &config, const char *label) {
    const TestSupport::NodalysInUse nodalys_in_use;
    const TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(config);
    const Core::TransientSettings settings{.StopTime = config.StopTime, .TimeStep = config.TimeStep};
    const Core::TransientRun run = Core::RunTransient(fixture.Circuit, settings);
    if (!run.Result.has_value()) {
        FAIL("Transient failed for " << label << ": " << run.Result.error());
    }
    REQUIRE(run.Result->IsComplete);
    return *run.Result;
}

Core::ACSweep RunAcSweepChecked(const TestSupport::DynaCompFixtureConfig &config, const char *label) {
    const TestSupport::NodalysInUse nodalys_in_use;
    const TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(config);
    const Core::ACSweepSettings settings{.StartFrequency = 80.0, .StopFrequency = 8000.0, .PointsPerDecade = 20};
    const Core::ACSweepRun run = Core::RunACSweep(fixture.Circuit, settings);
    if (!run.Result.has_value()) {
        FAIL("AC sweep failed for " << label << ": " << run.Result.error());
    }
    REQUIRE(run.Result->IsComplete);
    return *run.Result;
}

SettledLevelRow MeasureSettledLevel(const double input_peak_v,
                                    const double stop_time_s,
                                    const double time_step_s,
                                    const SettledLevelRow *previous) {
    TestSupport::DynaCompFixtureConfig config{};
    config.OtaModel = "CA3080";
    config.SupplyVoltage = 9.0;
    config.InputFrequencyHz = TONE_FREQUENCY_HZ;
    config.InputAmplitudeVolts = input_peak_v;
    config.StopTime = stop_time_s;
    config.TimeStep = time_step_s;

    const std::string label = "settled_" + std::to_string(input_peak_v * 1.0e3) + "mV";
    const Core::Transient tran = RunTransientChecked(config, label.c_str());
    const std::vector<CycleMeasurement> cycles = MeasureAllCycles(tran, stop_time_s);
    REQUIRE(cycles.size() >= 2);

    const CycleMeasurement &last = cycles.back();
    const CycleMeasurement &prev = cycles[cycles.size() - 2];
    const double fx_drift_pct = prev.OutH1PeakVolts > MIN_POSITIVE_VOLTS
                                  ? 100.0 * std::abs(last.OutH1PeakVolts - prev.OutH1PeakVolts) / prev.OutH1PeakVolts
                                  : 0.0;
    const double env_drift_mv = std::abs(last.EnvMeanVolts - prev.EnvMeanVolts) * 1.0e3;

    SettledLevelRow row{
        .InputPeakVolts = input_peak_v,
        .OutH1PeakVolts = last.OutH1PeakVolts,
        .OutAcRmsVolts = last.OutAcRmsVolts,
        .GainVoltsPerVolt = last.GainVoltsPerVolt,
        .GainDecibels = last.GainDecibels,
        .EnvMeanVolts = last.EnvMeanVolts,
        .IabcMeanAmps = last.IabcMeanAmps,
        .FxOutDriftPercent = fx_drift_pct,
        .EnvDriftMillivolts = env_drift_mv,
    };

    if (previous != nullptr && previous->InputPeakVolts > MIN_POSITIVE_VOLTS
        && previous->OutH1PeakVolts > MIN_POSITIVE_VOLTS && row.OutH1PeakVolts > MIN_POSITIVE_VOLTS) {
        const double delta_pin_db = 20.0 * std::log10(row.InputPeakVolts / previous->InputPeakVolts);
        const double delta_pout_db = 20.0 * std::log10(row.OutH1PeakVolts / previous->OutH1PeakVolts);
        if (std::abs(delta_pout_db) > 1.0e-9) {
            row.LocalCompressionRatio = delta_pin_db / delta_pout_db;
        }
    }
    return row;
}

void PrintSettledTable(const char *title,
                       const double stop_time_s,
                       const double time_step_s,
                       const std::span<const SettledLevelRow> rows) {
    std::cout << "\n=== " << title << " (CA3080, 9 V, 1 kHz, StopTime=" << std::fixed << std::setprecision(1)
              << stop_time_s * 1.0e3 << " ms, dt=" << time_step_s * 1.0e6 << " us) ===\n";
    std::cout << "  " << std::setw(10) << "V_in_pk" << std::setw(13) << "V_out_h1_pk" << std::setw(14) << "V_out_ac_rms"
              << std::setw(10) << "Gain(V/V)" << std::setw(10) << "Gain(dB)" << std::setw(11) << "ENV_mean"
              << std::setw(12) << "IABC_mean" << std::setw(10) << "CR_local" << std::setw(11) << "dFX_out%"
              << std::setw(11) << "dENV(mV)"
              << "\n";
    std::cout << "  " << std::setw(10) << "(mV)" << std::setw(13) << "(mV)" << std::setw(14) << "(mV)" << std::setw(10)
              << "(V/V)" << std::setw(10) << "(dB)" << std::setw(11) << "(V)" << std::setw(12) << "(uA)"
              << std::setw(10) << "(dB/dB)" << std::setw(11) << "(%)" << std::setw(11) << "(mV)"
              << "\n";
    for (const SettledLevelRow &row : rows) {
        std::cout << "  " << std::fixed << std::setw(10) << std::setprecision(1) << row.InputPeakVolts * 1.0e3
                  << std::setw(13) << std::setprecision(3) << row.OutH1PeakVolts * 1.0e3 << std::setw(14)
                  << std::setprecision(3) << row.OutAcRmsVolts * 1.0e3 << std::setw(10) << std::setprecision(4)
                  << row.GainVoltsPerVolt << std::setw(10) << std::setprecision(2) << row.GainDecibels << std::setw(11)
                  << std::setprecision(4) << row.EnvMeanVolts << std::setw(12) << std::setprecision(2)
                  << row.IabcMeanAmps * 1.0e6;
        if (row.LocalCompressionRatio.has_value()) {
            std::cout << std::setw(10) << std::setprecision(2) << *row.LocalCompressionRatio;
        } else {
            std::cout << std::setw(10) << "-";
        }
        std::cout << std::setw(11) << std::setprecision(4) << row.FxOutDriftPercent << std::setw(11)
                  << std::setprecision(4) << row.EnvDriftMillivolts << "\n";
    }
}

StepDynamicsResult MeasureStepDynamics(const std::string &label,
                                       TestSupport::DynaCompFixtureConfig config,
                                       const SteppedEnvelopeConfig &env_cfg) {
    config.OtaModel = "CA3080";
    config.SupplyVoltage = 9.0;
    config.InputFrequencyHz = TONE_FREQUENCY_HZ;
    config.InputPwl = BuildSteppedSinePwl(env_cfg);
    config.StopTime = env_cfg.StopTimeS;
    config.TimeStep = env_cfg.TimeStepS;

    const Core::Transient tran = RunTransientChecked(config, label.c_str());
    const std::vector<CycleMeasurement> cycles = MeasureAllCycles(tran, env_cfg.StopTimeS);

    const double pre_gain_db = MeanCycleGainDb(cycles, env_cfg.HighStartS - env_cfg.AvgWindowS, env_cfg.HighStartS);
    const double high_gain_db =
        MeanCycleGainDb(cycles, env_cfg.RecoveryStartS - env_cfg.AvgWindowS, env_cfg.RecoveryStartS);
    const double rec_end_db = MeanCycleGainDb(cycles, env_cfg.StopTimeS - env_cfg.AvgWindowS, env_cfg.StopTimeS);

    using N = TestSupport::DynaCompNodes;
    const std::span<const double> env_trace = tran.NodeVoltages[N::ENV];

    return StepDynamicsResult{
        .Label = label,
        .PreGainDecibels = pre_gain_db,
        .HighGainDecibels = high_gain_db,
        .RecoveryEndGainDecibels = rec_end_db,
        .AttackMs = ComputeTransitionMs(cycles, env_cfg.HighStartS, env_cfg.RecoveryStartS, pre_gain_db, high_gain_db),
        .RecoveryMs = ComputeTransitionMs(cycles, env_cfg.RecoveryStartS, env_cfg.StopTimeS, high_gain_db, rec_end_db),
        .RecoveryToPreMs =
            ComputeTransitionMs(cycles, env_cfg.RecoveryStartS, env_cfg.StopTimeS, high_gain_db, pre_gain_db),
        .PrePhase = SummarizePhase(cycles, env_cfg.HighStartS - env_cfg.AvgWindowS, env_cfg.HighStartS),
        .AttackPhase =
            SummarizePhase(cycles, env_cfg.HighStartS, std::min(env_cfg.HighStartS + 0.020, env_cfg.RecoveryStartS)),
        .HighPhase = SummarizePhase(cycles, env_cfg.RecoveryStartS - env_cfg.AvgWindowS, env_cfg.RecoveryStartS),
        .RecoveryPhase = SummarizePhase(cycles, env_cfg.StopTimeS - env_cfg.AvgWindowS, env_cfg.StopTimeS),
        .EnvAtHighStartVolts = SampleLinear(tran.Times, env_trace, env_cfg.HighStartS),
        .EnvAtRecoveryStartVolts = SampleLinear(tran.Times, env_trace, env_cfg.RecoveryStartS),
        .EnvAtStopVolts = SampleLinear(tran.Times, env_trace, env_cfg.StopTimeS),
    };
}

void PrintOptionalMs(const std::optional<double> value_ms, const int width) {
    if (value_ms.has_value()) {
        std::cout << std::fixed << std::setw(width) << std::setprecision(2) << *value_ms;
    } else {
        std::cout << std::setw(width) << "n/r";
    }
}

void PrintStepDynamicsTable(const char *title,
                            const SteppedEnvelopeConfig &env_cfg,
                            const std::span<const StepDynamicsResult> results) {
    std::cout << "\n=== " << title << " (20->200->20 mV pk @ 1 kHz, high=" << std::fixed << std::setprecision(0)
              << env_cfg.HighStartS * 1.0e3 << " ms, rec=" << env_cfg.RecoveryStartS * 1.0e3
              << " ms, stop=" << env_cfg.StopTimeS * 1.0e3 << " ms) ===\n";
    std::cout << "  " << std::left << std::setw(22) << "Config" << std::right << std::setw(8) << "G_pre" << std::setw(8)
              << "G_high" << std::setw(8) << "G_rec" << std::setw(9) << "Drop" << std::setw(9) << "Atk_ms"
              << std::setw(10) << "RecWin_ms" << std::setw(10) << "RecPre_ms"
              << "\n";
    for (const StepDynamicsResult &res : results) {
        std::cout << "  " << std::left << std::setw(22) << res.Label << std::right << std::fixed << std::setprecision(2)
                  << std::setw(8) << res.PreGainDecibels << std::setw(8) << res.HighGainDecibels << std::setw(8)
                  << res.RecoveryEndGainDecibels << std::setw(9) << (res.PreGainDecibels - res.HighGainDecibels);
        PrintOptionalMs(res.AttackMs, 9);
        PrintOptionalMs(res.RecoveryMs, 10);
        PrintOptionalMs(res.RecoveryToPreMs, 10);
        std::cout << "\n";
    }
    std::cout << "\n  ENV boundary samples (V): t_high / t_rec / t_stop\n";
    for (const StepDynamicsResult &res : results) {
        std::cout << "  " << std::left << std::setw(22) << res.Label << std::right << std::fixed << std::setprecision(4)
                  << std::setw(9) << res.EnvAtHighStartVolts << " / " << std::setw(7) << res.EnvAtRecoveryStartVolts
                  << " / " << std::setw(7) << res.EnvAtStopVolts << "\n";
    }
    std::cout << "\n  Phase summaries (ENV V / RECT V / IABC uA):\n";
    std::cout << "  " << std::left << std::setw(22) << "Config" << std::right << std::setw(26) << "Pre" << std::setw(26)
              << "Attack" << std::setw(26) << "High" << std::setw(26) << "Recovery"
              << "\n";
    auto print_phase = [](const PhaseSummary &p) {
        std::cout << std::fixed << std::setw(8) << std::setprecision(3) << p.EnvMeanVolts << "/" << std::setw(6)
                  << std::setprecision(3) << p.RectMeanVolts << "/" << std::setw(7) << std::setprecision(1)
                  << p.IabcMeanAmps * 1.0e6 << "   ";
    };
    for (const StepDynamicsResult &res : results) {
        std::cout << "  " << std::left << std::setw(22) << res.Label << std::right;
        print_phase(res.PrePhase);
        print_phase(res.AttackPhase);
        print_phase(res.HighPhase);
        print_phase(res.RecoveryPhase);
        std::cout << "\n";
    }
}

BlendSweepSummary
SummarizeAcBlendSweep(const Core::ACSweep &sweep, const double blend_wiper, const double load_resistance_ohms) {
    using N = TestSupport::DynaCompNodes;
    const std::span<const double> freqs = sweep.Frequencies;
    const std::span<const double> dry_mag = sweep.NodeMagnitudesDecibels[N::DRY];
    const std::span<const double> dry_phase = sweep.NodePhasesDegrees[N::DRY];
    const std::span<const double> wet_mag = sweep.NodeMagnitudesDecibels[N::WET];
    const std::span<const double> wet_phase = sweep.NodePhasesDegrees[N::WET];
    const std::span<const double> out_mag = sweep.NodeMagnitudesDecibels[N::FX_OUT];

    REQUIRE(!freqs.empty());
    std::size_t idx_1k = 0;
    double best_1k_dist = std::numeric_limits<double>::infinity();
    BlendSweepSummary summary{.BlendWiper = blend_wiper,
                              .LoadResistanceOhms = load_resistance_ohms,
                              .FxOutMinDb = std::numeric_limits<double>::infinity(),
                              .FxOutMaxDb = -std::numeric_limits<double>::infinity(),
                              .PhaseDiffMinDeg = std::numeric_limits<double>::infinity(),
                              .PhaseDiffMaxDeg = -std::numeric_limits<double>::infinity(),
                              .MaxCancellationNotchDb = 0.0};

    for (std::size_t i = 0; i < freqs.size(); ++i) {
        const double dist = std::abs(std::log10(freqs[i] / TONE_FREQUENCY_HZ));
        if (dist < best_1k_dist) {
            best_1k_dist = dist;
            idx_1k = i;
        }
        if (out_mag[i] < summary.FxOutMinDb) {
            summary.FxOutMinDb = out_mag[i];
            summary.FxOutMinFreqHz = freqs[i];
        }
        summary.FxOutMaxDb = std::max(summary.FxOutMaxDb, out_mag[i]);

        const double phase_diff = WrapDegrees(wet_phase[i] - dry_phase[i]);
        summary.PhaseDiffMinDeg = std::min(summary.PhaseDiffMinDeg, phase_diff);
        summary.PhaseDiffMaxDeg = std::max(summary.PhaseDiffMaxDeg, phase_diff);

        const double ref_db = std::max(dry_mag[i], wet_mag[i]);
        const double dip_db = ref_db - out_mag[i];
        if (dip_db > summary.MaxCancellationNotchDb) {
            summary.MaxCancellationNotchDb = dip_db;
            summary.NotchFrequencyHz = freqs[i];
        }
    }

    summary.DryAt1kHzDb = dry_mag[idx_1k];
    summary.WetAt1kHzDb = wet_mag[idx_1k];
    summary.FxOutAt1kHzDb = out_mag[idx_1k];
    summary.PhaseDiffAt1kHzDeg = WrapDegrees(wet_phase[idx_1k] - dry_phase[idx_1k]);
    return summary;
}

void PrintBlendSweepTable(const std::span<const BlendSweepSummary> rows) {
    std::cout << "\n=== AC Small-Signal Blend & Loading Sweep (CA3080, 9 V, 80 Hz..8 kHz, 20 pts/dec) ===\n";
    std::cout << "  Note: R30 (1 MOhm) sits in parallel with Rload on FX_OUT.\n";
    std::cout << "  " << std::setw(6) << "RV7" << std::setw(10) << "Rload" << std::setw(10) << "DRY@1k" << std::setw(10)
              << "WET@1k" << std::setw(10) << "OUT@1k" << std::setw(10) << "OUT_min" << std::setw(10) << "f_min"
              << std::setw(10) << "OUT_max" << std::setw(10) << "dPh@1k" << std::setw(10) << "dPh_min" << std::setw(10)
              << "dPh_max" << std::setw(11) << "Dip_max" << std::setw(9) << "f_dip"
              << "\n";
    for (const BlendSweepSummary &s : rows) {
        std::cout << "  " << std::fixed << std::setw(6) << std::setprecision(2) << s.BlendWiper << std::setw(10)
                  << std::setprecision(0) << s.LoadResistanceOhms << std::setw(10) << std::setprecision(2)
                  << s.DryAt1kHzDb << std::setw(10) << s.WetAt1kHzDb << std::setw(10) << s.FxOutAt1kHzDb
                  << std::setw(10) << s.FxOutMinDb << std::setw(10) << std::setprecision(1) << s.FxOutMinFreqHz
                  << std::setw(10) << std::setprecision(2) << s.FxOutMaxDb << std::setw(10) << std::setprecision(1)
                  << s.PhaseDiffAt1kHzDeg << std::setw(10) << s.PhaseDiffMinDeg << std::setw(10) << s.PhaseDiffMaxDeg
                  << std::setw(11) << std::setprecision(2) << s.MaxCancellationNotchDb << std::setw(9)
                  << std::setprecision(1) << s.NotchFrequencyHz << "\n";
    }
}

} // namespace

TEST_CASE("Dyna Comp fast dynamics check verifies compression, attack/recovery, and blend/loading response",
          "[dyna_comp][dynamics]") {
    const auto ms_since = [](const std::chrono::steady_clock::time_point t0) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    };
    const auto start_clock = std::chrono::steady_clock::now();

    // A. Representative compression check (20 mV vs 200 mV pk at 1 kHz)
    const auto t_a = std::chrono::steady_clock::now();
    const SettledLevelRow low_row = MeasureSettledLevel(0.020, 0.015, 50.0e-6, nullptr);
    const SettledLevelRow high_row = MeasureSettledLevel(0.200, 0.015, 50.0e-6, &low_row);
    const auto elapsed_a_ms = ms_since(t_a);
    const std::array<SettledLevelRow, 2> fast_rows = {low_row, high_row};
    PrintSettledTable("Fast CI Settled Compression Subset", 0.015, 50.0e-6, fast_rows);

    CHECK(std::isfinite(low_row.GainDecibels));
    CHECK(std::isfinite(high_row.GainDecibels));
    CHECK(std::isfinite(low_row.FxOutDriftPercent));
    CHECK(std::isfinite(high_row.FxOutDriftPercent));
    CHECK(std::isfinite(low_row.EnvDriftMillivolts));
    CHECK(std::isfinite(high_row.EnvDriftMillivolts));
    CHECK(high_row.GainDecibels < low_row.GainDecibels - 1.0);
    CHECK(high_row.EnvMeanVolts < low_row.EnvMeanVolts);
    CHECK(high_row.IabcMeanAmps < low_row.IabcMeanAmps);
    REQUIRE(high_row.LocalCompressionRatio.has_value());
    CHECK(*high_row.LocalCompressionRatio > 1.0);

    // B. Fast stepped-envelope attack/recovery check with RV4 comparison (50 us PWL grid for fast CI)
    const auto t_b = std::chrono::steady_clock::now();
    const SteppedEnvelopeConfig fast_env{
        .LowAmplitudeVolts = 0.020,
        .HighAmplitudeVolts = 0.200,
        .HighStartS = 0.004,
        .RecoveryStartS = 0.019,
        .StopTimeS = 0.032,
        .TimeStepS = 50.0e-6,
        .PwlStepS = PWL_FAST_SAMPLE_STEP_S,
        .AvgWindowS = 0.002,
    };
    TestSupport::DynaCompFixtureConfig atk_fast_cfg{};
    atk_fast_cfg.AttackWiper = 0.05;
    TestSupport::DynaCompFixtureConfig atk_slow_cfg{};
    atk_slow_cfg.AttackWiper = 0.95;

    const std::array<StepDynamicsResult, 2> fast_step_results = {
        MeasureStepDynamics("RV4=0.05 (fast atk)", atk_fast_cfg, fast_env),
        MeasureStepDynamics("RV4=0.95 (slow atk)", atk_slow_cfg, fast_env),
    };
    const auto elapsed_b_ms = ms_since(t_b);
    PrintStepDynamicsTable("Fast CI Attack/Recovery Check", fast_env, fast_step_results);

    for (const StepDynamicsResult &res : fast_step_results) {
        CHECK(std::isfinite(res.PreGainDecibels));
        CHECK(std::isfinite(res.HighGainDecibels));
        CHECK(std::isfinite(res.RecoveryEndGainDecibels));
        CHECK(res.HighGainDecibels < res.PreGainDecibels - 1.0);
        CHECK(res.RecoveryEndGainDecibels > res.HighGainDecibels + 0.2);
        CHECK(res.HighPhase.EnvMeanVolts < res.PrePhase.EnvMeanVolts);
        CHECK(res.HighPhase.IabcMeanAmps < res.PrePhase.IabcMeanAmps);
    }
    // Lower RV4 resistance discharges C8 faster, producing deeper compression and observable partial recovery.
    CHECK(fast_step_results[0].HighGainDecibels < fast_step_results[1].HighGainDecibels - 3.0);
    CHECK(fast_step_results[0].EnvAtRecoveryStartVolts < fast_step_results[1].EnvAtRecoveryStartVolts - 1.0);
    CHECK(fast_step_results[0].EnvAtStopVolts > fast_step_results[0].EnvAtRecoveryStartVolts);

    // C. Low-level frequency sweep (80 Hz..8 kHz) and blend phase / loading
    const auto t_c = std::chrono::steady_clock::now();
    std::vector<BlendSweepSummary> summaries;
    std::vector<Core::ACSweep> blend_sweeps;
    const std::array<double, 4> blend_wipers = {0.0, 0.5, 0.75, 1.0};
    for (const double wiper : blend_wipers) {
        TestSupport::DynaCompFixtureConfig ac_cfg{};
        ac_cfg.OtaModel = "CA3080";
        ac_cfg.BlendWiper = wiper;
        ac_cfg.LoadResistanceOhms = 1.0e6;
        const std::string label = "ac_rv7_" + std::to_string(wiper);
        Core::ACSweep sweep = RunAcSweepChecked(ac_cfg, label.c_str());
        summaries.push_back(SummarizeAcBlendSweep(sweep, wiper, ac_cfg.LoadResistanceOhms));
        blend_sweeps.push_back(std::move(sweep));
    }

    TestSupport::DynaCompFixtureConfig load_100k_cfg{};
    load_100k_cfg.OtaModel = "CA3080";
    load_100k_cfg.BlendWiper = 0.75;
    load_100k_cfg.LoadResistanceOhms = 100.0e3;
    const Core::ACSweep sweep_100k = RunAcSweepChecked(load_100k_cfg, "ac_rv7_0.75_rload_100k");
    const BlendSweepSummary load_100k_summary =
        SummarizeAcBlendSweep(sweep_100k, load_100k_cfg.BlendWiper, load_100k_cfg.LoadResistanceOhms);
    summaries.push_back(load_100k_summary);

    // True midpoint cancellation vs loading check against the in-phase linear average of RV7=0 and RV7=1 FX_OUT.
    // At RV7=0.5, the 12.5 kOhm Thevenin impedance of RV7 into RV2 (50 kOhm) already adds ~1.94 dB loading droop.
    double max_mid_dip_db = -std::numeric_limits<double>::infinity();
    double max_mid_dip_freq_hz = 0.0;
    double mid_dip_at_1k_db = 0.0;
    double best_mid_1k_dist = std::numeric_limits<double>::infinity();
    const auto &dry_out_db = blend_sweeps[0].NodeMagnitudesDecibels[TestSupport::DynaCompNodes::FX_OUT];
    const auto &mid_out_db = blend_sweeps[1].NodeMagnitudesDecibels[TestSupport::DynaCompNodes::FX_OUT];
    const auto &wet_out_db = blend_sweeps[3].NodeMagnitudesDecibels[TestSupport::DynaCompNodes::FX_OUT];
    const auto &freqs = blend_sweeps[1].Frequencies;
    for (std::size_t i = 0; i < freqs.size(); ++i) {
        const double lin_dry = std::pow(10.0, dry_out_db[i] / 20.0);
        const double lin_wet = std::pow(10.0, wet_out_db[i] / 20.0);
        const double in_phase_ref_db = 20.0 * std::log10(0.5 * (lin_dry + lin_wet));
        const double dip_db = in_phase_ref_db - mid_out_db[i];
        if (dip_db > max_mid_dip_db) {
            max_mid_dip_db = dip_db;
            max_mid_dip_freq_hz = freqs[i];
        }
        const double dist = std::abs(std::log10(freqs[i] / TONE_FREQUENCY_HZ));
        if (dist < best_mid_1k_dist) {
            best_mid_1k_dist = dist;
            mid_dip_at_1k_db = dip_db;
        }
    }
    const double mid_excess_phase_dip_db = max_mid_dip_db - mid_dip_at_1k_db;

    PrintBlendSweepTable(summaries);
    std::cout << "  Midpoint (RV7=0.50) dip vs in-phase 0.5*(|OUT_dry|+|OUT_wet|): " << std::fixed
              << std::setprecision(3) << mid_dip_at_1k_db << " dB @ 1 kHz | max=" << max_mid_dip_db << " dB @ "
              << std::setprecision(1) << max_mid_dip_freq_hz << " Hz | excess=" << std::setprecision(3)
              << mid_excess_phase_dip_db << " dB\n";

    // Loading check: DRY/WET nodes remain finite and FX_OUT shifts predictably across RV7 and Rload
    const BlendSweepSummary &dry_only = summaries[0];
    const BlendSweepSummary &mid_blend = summaries[1];
    const BlendSweepSummary &default_blend = summaries[2];
    const BlendSweepSummary &wet_only = summaries[3];

    for (const BlendSweepSummary &s : summaries) {
        CHECK(std::isfinite(s.DryAt1kHzDb));
        CHECK(std::isfinite(s.WetAt1kHzDb));
        CHECK(std::isfinite(s.FxOutAt1kHzDb));
        CHECK(std::isfinite(s.PhaseDiffAt1kHzDeg));
        CHECK(std::isfinite(s.MaxCancellationNotchDb));
    }
    // 470 Ohm output series resistor R29 vs 500 kOhm / 90.9 kOhm effective load causes negligible loading loss (< 0.2
    // dB)
    CHECK_THAT(load_100k_summary.FxOutAt1kHzDb, WithinAbs(default_blend.FxOutAt1kHzDb, 0.2));
    // DRY and WET nodes shift minimally across RV7 positions
    CHECK(std::abs(dry_only.DryAt1kHzDb - wet_only.DryAt1kHzDb) < 0.5);
    CHECK(std::abs(dry_only.WetAt1kHzDb - wet_only.WetAt1kHzDb) < 0.5);
    // Double inversion (U1 inverting x U2A inverting) keeps WET near 0 deg relative to DRY at 1 kHz (no deep notch).
    // The ~2.0 dB midpoint dip is dominated by RV7's 12.5 kOhm Thevenin impedance loading RV2 (50 kOhm).
    CHECK(std::abs(mid_blend.PhaseDiffAt1kHzDeg) < 15.0);
    CHECK(max_mid_dip_db < 3.0);
    CHECK(mid_excess_phase_dip_db < 1.0);
    CHECK(mid_blend.FxOutAt1kHzDb < std::max(dry_only.FxOutAt1kHzDb, wet_only.FxOutAt1kHzDb) + 0.5);

    // Cross-check AC small-signal gain at 1 kHz against low-level (5 mV pk) transient gain
    const SettledLevelRow small_signal_tran = MeasureSettledLevel(0.005, 0.010, 50.0e-6, nullptr);
    const double ac_tran_delta_db = small_signal_tran.GainDecibels - default_blend.FxOutAt1kHzDb;
    const auto elapsed_c_ms = ms_since(t_c);
    std::cout << "\n  AC vs 5 mV pk transient @ 1 kHz: AC=" << std::fixed << std::setprecision(2)
              << default_blend.FxOutAt1kHzDb << " dB | Tran(10ms)=" << small_signal_tran.GainDecibels
              << " dB | delta=" << ac_tran_delta_db << " dB (dENV=" << std::setprecision(4)
              << small_signal_tran.EnvDriftMillivolts << " mV)\n";
    CHECK(std::abs(ac_tran_delta_db) < 0.5);

    const auto elapsed_ms = ms_since(start_clock);
    std::cout << "  Fast [dyna_comp][dynamics] elapsed: total=" << elapsed_ms << " ms (A=" << elapsed_a_ms
              << " ms, B=" << elapsed_b_ms << " ms, C=" << elapsed_c_ms << " ms)\n";
}

TEST_CASE("Dyna Comp full settled gain and compression ratio sweep across 5 to 500 mV pk",
          "[dyna_comp_dynamics][.long]") {
    constexpr double STOP_TIME_S = 0.250;
    constexpr double TIME_STEP_S = 25.0e-6;
    const std::array<double, 7> amplitudes_v = {0.005, 0.010, 0.020, 0.050, 0.100, 0.200, 0.500};

    std::vector<SettledLevelRow> rows;
    rows.reserve(amplitudes_v.size());
    for (const double amplitude_v : amplitudes_v) {
        const SettledLevelRow *prev = rows.empty() ? nullptr : &rows.back();
        rows.push_back(MeasureSettledLevel(amplitude_v, STOP_TIME_S, TIME_STEP_S, prev));
    }

    PrintSettledTable("Full Settled Gain & Compression Ratio Sweep", STOP_TIME_S, TIME_STEP_S, rows);

    // Cross-check lowest-level settled transient gain (5 mV pk) against AC small-signal sweep at 1 kHz
    TestSupport::DynaCompFixtureConfig ac_cfg{};
    ac_cfg.OtaModel = "CA3080";
    ac_cfg.BlendWiper = 0.75;
    ac_cfg.LoadResistanceOhms = 1.0e6;
    const Core::ACSweep ac_sweep = RunAcSweepChecked(ac_cfg, "ac_default_cross_check");
    const BlendSweepSummary ac_summary = SummarizeAcBlendSweep(ac_sweep, 0.75, 1.0e6);
    std::cout << "\n  Settled 5 mV pk transient vs AC @ 1 kHz: AC=" << std::fixed << std::setprecision(2)
              << ac_summary.FxOutAt1kHzDb << " dB | Tran(250ms)=" << rows.front().GainDecibels
              << " dB | delta=" << (rows.front().GainDecibels - ac_summary.FxOutAt1kHzDb) << " dB\n";

    for (const SettledLevelRow &row : rows) {
        CHECK(std::isfinite(row.GainDecibels));
        CHECK(std::isfinite(row.EnvMeanVolts));
        CHECK(std::isfinite(row.IabcMeanAmps));
        CHECK(std::isfinite(row.FxOutDriftPercent));
        CHECK(std::isfinite(row.EnvDriftMillivolts));
    }
    CHECK(rows.back().GainDecibels < rows.front().GainDecibels - 6.0);
}

TEST_CASE("Dyna Comp full attack and recovery sweep across RV4, SW1, RV5, and RV1 extremes",
          "[dyna_comp_dynamics][.long]") {
    const SteppedEnvelopeConfig env_cfg{
        .LowAmplitudeVolts = 0.020,
        .HighAmplitudeVolts = 0.200,
        .HighStartS = 0.050,
        .RecoveryStartS = 0.150,
        .StopTimeS = 0.350,
        .TimeStepS = 25.0e-6,
        .AvgWindowS = 0.005,
    };

    std::vector<StepDynamicsResult> results;

    auto run_case = [&](const std::string &label, auto configure) {
        TestSupport::DynaCompFixtureConfig cfg{};
        configure(cfg);
        results.push_back(MeasureStepDynamics(label, cfg, env_cfg));
    };

    run_case("RV4=0.05 (atk min)", [](TestSupport::DynaCompFixtureConfig &c) { c.AttackWiper = 0.05; });
    run_case("RV4=0.30 (default)", [](TestSupport::DynaCompFixtureConfig &c) { c.AttackWiper = 0.30; });
    run_case("RV4=0.95 (atk max)", [](TestSupport::DynaCompFixtureConfig &c) { c.AttackWiper = 0.95; });
    run_case("SW1=ThrowB (atk)", [](TestSupport::DynaCompFixtureConfig &c) {
        c.AttackWiper = 0.30;
        c.IsAttackSwitchThrowB = true;
    });
    run_case("RV5=0.05 (rel min)", [](TestSupport::DynaCompFixtureConfig &c) { c.ReleaseWiper = 0.05; });
    run_case("RV5=0.50 (default)", [](TestSupport::DynaCompFixtureConfig &c) { c.ReleaseWiper = 0.50; });
    run_case("RV5=0.95 (rel max)", [](TestSupport::DynaCompFixtureConfig &c) { c.ReleaseWiper = 0.95; });
    run_case("RV1=0.10 (sus low)", [](TestSupport::DynaCompFixtureConfig &c) { c.SustainWiper = 0.10; });
    run_case("RV1=0.90 (sus high)", [](TestSupport::DynaCompFixtureConfig &c) { c.SustainWiper = 0.90; });

    PrintStepDynamicsTable("Full Attack/Recovery Control-Extreme Sweep", env_cfg, results);

    for (const StepDynamicsResult &res : results) {
        CHECK(std::isfinite(res.PreGainDecibels));
        CHECK(std::isfinite(res.HighGainDecibels));
        CHECK(std::isfinite(res.RecoveryEndGainDecibels));
        CHECK(std::isfinite(res.PrePhase.EnvMeanVolts));
        CHECK(std::isfinite(res.HighPhase.EnvMeanVolts));
        CHECK(std::isfinite(res.RecoveryPhase.EnvMeanVolts));
    }
}
