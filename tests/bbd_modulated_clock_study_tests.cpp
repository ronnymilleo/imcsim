/**
 * @file    bbd_modulated_clock_study_tests.cpp
 * @brief   Synthetic study extending BBD characterization to modulated clock rates up to 400 and 600 kHz (CE-2, BF-2,
 *          Electric Mistress regimes) across time-step refinement, residual clock leakage, feedback stability, and
 *          direct vs filtered WAV export decimation.
 * @details Exploratory cases are hidden from the default and CI runs; run them with imcsim-tests "[.study]".
 */

#include "circuit/circuit.h"
#include "circuit/components/bbd.h"
#include "circuit/components/ground.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "results/result_store.h"
#include "simulation/simulator.h"
#include "simulation/wav_export.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr double TWO_PI = 2.0 * std::numbers::pi;
constexpr double BBD_VDD_VOLTS = 15.0;
constexpr double AUDIO_SAMPLE_RATE_HZ = 44'100.0;

/**
 * @struct  BbdRegime
 * @brief   Synthetic pedal-inspired BBD clock-rate and stage-count regime.
 */
struct BbdRegime {
    const char *Label;
    const char *ModelName;
    double MinClockHz = 0.0;
    double MaxClockHz = 0.0;
    double FeedbackGain = 0.0;
};

/**
 * @struct  WindowStats
 * @brief   Peak-to-peak, AC RMS, and finite status measured on a transient trace window.
 */
struct WindowStats {
    double Mean = 0.0;
    double Rms = 0.0;
    double PeakToPeak = 0.0;
    double MaxAbsAc = 0.0;
    std::size_t Samples = 0;
};

/**
 * @struct  ToneSpectrum
 * @brief   DFT tone magnitude and out-of-band energy measured on a uniform audio buffer.
 */
struct ToneSpectrum {
    double FundamentalRms = 0.0;
    double SidebandRms = 0.0;
    double ResidualRms = 0.0;
    double ThdOrSpurDb = 0.0;
};

Core::BbdParameters MakeBbdParams(const std::string_view model_name,
                                  const double min_clock_hz,
                                  const double max_clock_hz,
                                  const double clock_feedthrough_v) {
    const Core::BbdModel *model = Core::FindBbdModel(Core::ComponentType::BBD, model_name);
    REQUIRE(model != nullptr);
    Core::BbdParameters params = model->Parameters;
    params.ClockMode = Core::BbdClockMode::INTERNAL_VCO;
    params.MinClockHz = min_clock_hz;
    params.MaxClockHz = max_clock_hz;
    params.ControlMinVoltage = 0.0;
    params.ControlMaxVoltage = 5.0;
    params.ClockFeedthroughVolts = clock_feedthrough_v;
    params.NoiseDensityVPerSqrtHz = 0.0;
    return params;
}

double SampleAt(const Core::Transient &tr, const int node, const double t) {
    const auto &times = tr.Times;
    const auto &vals = tr.NodeVoltages[static_cast<std::size_t>(node)];
    const auto upper = std::lower_bound(times.begin(), times.end(), t);
    if (upper == times.begin()) {
        return vals.front();
    }
    if (upper == times.end()) {
        return vals.back();
    }
    const auto idx = static_cast<std::size_t>(upper - times.begin());
    const double dt = times[idx] - times[idx - 1];
    const double alpha = dt > 0.0 ? (t - times[idx - 1]) / dt : 0.0;
    return vals[idx - 1] + alpha * (vals[idx] - vals[idx - 1]);
}

WindowStats ComputeWindowStats(const std::vector<double> &times,
                               const std::vector<double> &values,
                               const double t_start,
                               const double t_end) {
    double sum = 0.0;
    double min_v = 1.0e9;
    double max_v = -1.0e9;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] < t_start || times[i] > t_end) {
            continue;
        }
        sum += values[i];
        min_v = std::min(min_v, values[i]);
        max_v = std::max(max_v, values[i]);
        ++count;
    }
    REQUIRE(count > 4);
    const double mean = sum / static_cast<double>(count);
    double sum_sq = 0.0;
    double max_abs_ac = 0.0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] < t_start || times[i] > t_end) {
            continue;
        }
        const double ac = values[i] - mean;
        sum_sq += ac * ac;
        max_abs_ac = std::max(max_abs_ac, std::abs(ac));
    }
    return {
        .Mean = mean,
        .Rms = std::sqrt(sum_sq / static_cast<double>(count)),
        .PeakToPeak = max_v - min_v,
        .MaxAbsAc = max_abs_ac,
        .Samples = count,
    };
}

ToneSpectrum MeasureToneSpectrum(const std::vector<float> &samples,
                                 const double sample_rate_hz,
                                 const double carrier_hz,
                                 const double lfo_hz) {
    const std::size_t n = samples.size();
    REQUIRE(n >= 64);
    double mean = 0.0;
    for (const float s : samples) {
        mean += static_cast<double>(s);
    }
    mean /= static_cast<double>(n);

    double total_var = 0.0;
    for (const float s : samples) {
        const double ac = static_cast<double>(s) - mean;
        total_var += ac * ac;
    }
    total_var /= static_cast<double>(n);

    auto bin_power = [&](const double freq_hz) {
        double re = 0.0;
        double im = 0.0;
        for (std::size_t k = 0; k < n; ++k) {
            const double w = static_cast<double>(samples[k]) - mean;
            const double angle = TWO_PI * freq_hz * (static_cast<double>(k) / sample_rate_hz);
            re += w * std::cos(angle);
            im -= w * std::sin(angle);
        }
        const double amp = 2.0 * std::hypot(re, im) / static_cast<double>(n);
        return 0.5 * amp * amp;
    };

    const double p_fund = bin_power(carrier_hz);
    double p_sidebands = 0.0;
    for (const int order : {-4, -3, -2, -1, 1, 2, 3, 4}) {
        const double f = carrier_hz + static_cast<double>(order) * lfo_hz;
        if (f > 20.0 && f < 0.5 * sample_rate_hz - 20.0) {
            p_sidebands += bin_power(f);
        }
    }
    const double p_resid = std::max(0.0, total_var - p_fund - p_sidebands);
    const double spur_db = p_fund > 1.0e-20 ? 10.0 * std::log10(std::max(p_resid, 1.0e-20) / p_fund) : -200.0;
    return {
        .FundamentalRms = std::sqrt(p_fund),
        .SidebandRms = std::sqrt(p_sidebands),
        .ResidualRms = std::sqrt(p_resid),
        .ThdOrSpurDb = spur_db,
    };
}

/**
 * @struct  BbdRunData
 * @brief   Captured time grid and tap traces from one synthetic BBD transient run.
 */
struct BbdRunData {
    std::vector<double> Times;
    std::vector<double> Out1;
    std::vector<double> Out2;
    std::vector<double> SumBalanced;
    std::vector<double> SumMismatch5;
    std::vector<std::string> Warnings;
};

BbdRunData RunModulatedBbd(const Core::BbdParameters &params,
                           const double tone_hz,
                           const double tone_amp_v,
                           const double lfo_hz,
                           const double stop_time_s,
                           const double time_step_s,
                           const double feedback_gain,
                           const Core::RunMonitor &monitor = {}) {
    const double v_bias = params.BiasRatio * BBD_VDD_VOLTS;
    Core::Circuit circuit;
    Core::VoltageSource vdd;
    vdd.SetName("VDD1");
    vdd.SetValue(BBD_VDD_VOLTS);
    Core::VoltageSource vin;
    vin.SetName("Vin");
    vin.SetSourceType(Core::Source::SourceType::AC);
    vin.SetAC({.Amplitude = tone_amp_v, .Frequency = tone_hz, .Offset = v_bias, .Magnitude = 0.0});
    Core::VoltageSource vctrl;
    vctrl.SetName("Vctrl");
    if (lfo_hz > 0.0) {
        vctrl.SetSourceType(Core::Source::SourceType::AC);
        vctrl.SetAC({.Amplitude = 2.0, .Frequency = lfo_hz, .Offset = 2.5, .Magnitude = 0.0});
    } else {
        vctrl.SetValue(5.0);
    }
    Core::Bbd bbd;
    bbd.SetName("U1");
    bbd.SetCustomParameters(params);
    Core::Ground gnd;

    // Nodes: 1=IN, 2=CTRL, 3=VDD, 4=OUT1, 5=OUT2, 6=SUM_IN, 7=SUM_OUT, 8=V+_OP, 9=V-_OP
    circuit.Add(vdd, {3, 0});
    circuit.Add(vctrl, {2, 0});
    circuit.Add(gnd, {0});

    Core::VoltageSource vp_op;
    Core::VoltageSource vn_op;
    Core::OpAmp opamp;
    Core::Resistor r_in;
    Core::Resistor r_fb;
    Core::Resistor r_sum;
    if (feedback_gain > 0.0) {
        vp_op.SetName("Vpop");
        vp_op.SetValue(BBD_VDD_VOLTS);
        vn_op.SetName("Vnop");
        vn_op.SetValue(-BBD_VDD_VOLTS);
        opamp.SetName("Uop");
        r_in.SetName("Rin_fb");
        r_in.SetValue(10.0e3);
        r_fb.SetName("Rfb");
        r_fb.SetValue(10.0e3 * feedback_gain);
        r_sum.SetName("Rsum");
        r_sum.SetValue(10.0e3);

        // Simple weighted non-inverting summer: Vin -> BBD.IN with feedback from OUT1 scaled by feedback_gain.
        // Use a resistor divider between Vin (low Z) and OUT1 to keep DC centered around v_bias safely.
        const double r_src = 10.0e3 * (1.0 - feedback_gain);
        const double r_tap = 10.0e3 * feedback_gain;
        r_in.SetValue(std::max(r_src, 1.0e3));
        r_fb.SetValue(std::max(10.0e3 - r_in.GetValue(), 1.0e3));
        r_sum.SetValue(10.0e3);
        // Scale divider directly so V(1) = (1 - k) * Vin + k * OUT1 without op-amp rails affecting stability.
        const double r_sig = 10.0e3 / std::max(1.0 - feedback_gain, 0.05);
        const double r_back = 10.0e3 / std::max(feedback_gain, 0.05);
        r_in.SetValue(r_sig);
        r_fb.SetValue(r_back);
        circuit.Add(vin, {6, 0});
        circuit.Add(r_in, {6, 1});
        circuit.Add(r_fb, {4, 1});
        circuit.Add(bbd, {1, 2, 3, 0, 4, 5});
        (void)r_tap;
    } else {
        circuit.Add(vin, {1, 0});
        circuit.Add(bbd, {1, 2, 3, 0, 4, 5});
    }

    const Core::TransientSettings settings{.StopTime = stop_time_s, .TimeStep = time_step_s};
    const Core::TransientRun run = Core::RunTransient(circuit, settings, std::nullopt, monitor);
    if (!run.Result.has_value()) {
        FAIL("BBD transient failed: " << run.Result.error());
    }
    const Core::Transient &tr = *run.Result;
    BbdRunData data;
    data.Times = tr.Times;
    data.Out1 = tr.NodeVoltages[4];
    data.Out2 = tr.NodeVoltages[5];
    data.Warnings = tr.Warnings;
    data.SumBalanced.resize(data.Times.size());
    data.SumMismatch5.resize(data.Times.size());
    for (std::size_t i = 0; i < data.Times.size(); ++i) {
        data.SumBalanced[i] = 0.5 * (data.Out1[i] + data.Out2[i]);
        data.SumMismatch5[i] = 0.525 * data.Out1[i] + 0.475 * data.Out2[i];
    }
    return data;
}

double ComputeMidpointCrossCorrelationDelayMs(const Core::BbdParameters &params, const double ctrl_volts) {
    const double frac = (ctrl_volts - params.ControlMinVoltage) / (params.ControlMaxVoltage - params.ControlMinVoltage);
    const double f_clk = params.MinClockHz + std::clamp(frac, 0.0, 1.0) * (params.MaxClockHz - params.MinClockHz);
    return (static_cast<double>(params.StageCount) / (2.0 * f_clk)) * 1.0e3;
}

} // namespace

TEST_CASE("An internal BBD clock can disappear from coarse transient points while its bleed resolves at finer steps",
          "[bbd][clock]") {
    const TestSupport::NodalysInUse guard;
    constexpr double CLOCK_BLEED_VOLTS = 6e-3;
    constexpr double COARSE_STEP_SECONDS = 10e-6;
    constexpr double STOP_SECONDS = 0.5e-3;
    constexpr double MEASURE_FROM_SECONDS = 0.1e-3;
    constexpr double TOLERANCE_VOLTS = 1e-9;
    for (const double max_clock_hz : {100e3, 400e3}) {
        CAPTURE(max_clock_hz);
        const Core::BbdParameters parameters = MakeBbdParams("MN3207", 40e3, max_clock_hz, CLOCK_BLEED_VOLTS);
        const BbdRunData coarse = RunModulatedBbd(parameters, 1e3, 0, 0, STOP_SECONDS, COARSE_STEP_SECONDS, 0);
        REQUIRE(coarse.Warnings.size() == 1);
        CHECK(coarse.Warnings.front().contains("may miss"));
        CHECK(coarse.Warnings.front().contains("Export filtering cannot recover"));

        const double fine_step_seconds = 0.2 / max_clock_hz;
        const BbdRunData fine = RunModulatedBbd(parameters, 1e3, 0, 0, STOP_SECONDS, fine_step_seconds, 0);
        CHECK(fine.Warnings.empty());
        const auto peak_to_peak = [](const BbdRunData &data, const std::vector<double> &trace) {
            return ComputeWindowStats(data.Times, trace, MEASURE_FROM_SECONDS, STOP_SECONDS).PeakToPeak;
        };
        CHECK(peak_to_peak(coarse, coarse.Out1) < TOLERANCE_VOLTS);
        CHECK(peak_to_peak(coarse, coarse.SumBalanced) < TOLERANCE_VOLTS);
        CHECK(peak_to_peak(coarse, coarse.SumMismatch5) < TOLERANCE_VOLTS);
        CHECK(std::abs(peak_to_peak(fine, fine.Out1) - 2 * CLOCK_BLEED_VOLTS) < TOLERANCE_VOLTS);
        CHECK(peak_to_peak(fine, fine.SumBalanced) < TOLERANCE_VOLTS);
        CHECK(std::abs(peak_to_peak(fine, fine.SumMismatch5) - 0.05 * 2 * CLOCK_BLEED_VOLTS) < TOLERANCE_VOLTS);
    }
}

TEST_CASE("A chunked transient with changing BBD control reports one clock bleed advisory on completion",
          "[bbd][clock]") {
    const TestSupport::NodalysInUse guard;
    const Core::BbdParameters parameters = MakeBbdParams("MN3207", 40e3, 400e3, 6e-3);
    GUI::ResultStore results;
    std::size_t chunk_count = 0;
    Core::RunMonitor monitor;
    monitor.FixedChunkSeconds = 1e-3;
    monitor.OnChunk = [&](Core::Transient chunk) {
        ++chunk_count;
        results.AppendTransient(std::move(chunk));
        CHECK(results.GetWarnings(GUI::Analysis::TRANSIENT).empty());
    };
    const BbdRunData data = RunModulatedBbd(parameters, 1e3, 0.5, 50, 20e-3, 10e-6, 0, monitor);
    CHECK(chunk_count > 1);
    REQUIRE(data.Warnings.size() == 1);
    CHECK(data.Warnings.front().contains("40kHz to 400kHz"));
    const WindowStats balanced = ComputeWindowStats(data.Times, data.SumBalanced, 10e-3, 20e-3);
    CHECK(balanced.Rms > 0.1);
    Core::Transient finished;
    finished.Warnings = data.Warnings;
    results.SetTransient(std::move(finished));
    CHECK(results.GetWarnings(GUI::Analysis::TRANSIENT) == data.Warnings);
}

TEST_CASE("BBD study measures static and modulated clock leakage at 400 and 600 kHz across step refinement",
          "[bbd][clock][.study]") {
    const TestSupport::NodalysInUse guard;
    constexpr std::array<BbdRegime, 3> REGIMES = {{
        {"CE-2", "MN3007", 40.0e3, 100.0e3, 0.0},
        {"BF-2", "MN3207", 40.0e3, 400.0e3, 0.0},
        {"Mistress", "SAD1024", 50.0e3, 600.0e3, 0.0},
    }};
    constexpr std::array<double, 3> STEPS_S = {10.0e-6, 2.0e-6, 0.5e-6};

    std::cout << "\n=== BBD High-Rate Clock Leakage (Static MaxClock, zero audio input) ===\n"
              << std::left << std::setw(10) << "Regime" << std::right << std::setw(10) << "Fclk_kHz" << std::setw(9)
              << "dt_us" << std::setw(11) << "OUT1_mVpp" << std::setw(11) << "Bal_mVpp" << std::setw(12) << "Mis5%_mVpp"
              << std::setw(9) << "Samples" << "\n";

    for (const BbdRegime &r : REGIMES) {
        const Core::BbdParameters params = MakeBbdParams(r.ModelName, r.MinClockHz, r.MaxClockHz, 6.0e-3);
        for (const double dt : STEPS_S) {
            const BbdRunData data = RunModulatedBbd(params, 1000.0, 0.0, 0.0, 0.5e-3, dt, 0.0);
            const WindowStats s1 = ComputeWindowStats(data.Times, data.Out1, 0.1e-3, 0.5e-3);
            const WindowStats sb = ComputeWindowStats(data.Times, data.SumBalanced, 0.1e-3, 0.5e-3);
            const WindowStats sm = ComputeWindowStats(data.Times, data.SumMismatch5, 0.1e-3, 0.5e-3);

            CHECK(std::isfinite(s1.PeakToPeak));
            // Balanced opposite-phase sum must cancel clock bleed identically.
            CHECK(sb.PeakToPeak < 1.0e-9);
            // 5% tap mismatch leaves ~5% of single-tap bleed (<= 0.05 * 2 * bleed).
            CHECK(sm.PeakToPeak <= 0.06 * 2.0 * params.ClockFeedthroughVolts + 1.0e-6);

            std::cout << std::left << std::setw(10) << r.Label << std::right << std::fixed << std::setprecision(0)
                      << std::setw(10) << r.MaxClockHz * 1.0e-3 << std::setprecision(2) << std::setw(9) << dt * 1.0e6
                      << std::setprecision(3) << std::setw(11) << s1.PeakToPeak * 1.0e3 << std::setw(11)
                      << sb.PeakToPeak * 1.0e3 << std::setw(12) << sm.PeakToPeak * 1.0e3 << std::setw(9)
                      << data.Times.size() << "\n";
        }
    }
}

TEST_CASE("BBD study tracks modulated notch trajectories, Doppler sidebands, and step convergence",
          "[bbd][clock][.study]") {
    const TestSupport::NodalysInUse guard;
    constexpr std::array<BbdRegime, 3> REGIMES = {{
        {"CE-2", "MN3007", 40.0e3, 100.0e3, 0.0},
        {"BF-2", "MN3207", 40.0e3, 400.0e3, 0.0},
        {"Mistress", "SAD1024", 50.0e3, 600.0e3, 0.0},
    }};
    constexpr std::array<double, 2> STEPS_S = {10.0e-6, 2.0e-6};
    constexpr double TONE_HZ = 1000.0;
    constexpr double LFO_HZ = 50.0;
    constexpr double STOP_S = 20.0e-3;

    std::cout << "\n=== BBD Modulated Delay Endpoints & Sideband Spectrum (1 kHz tone, 50 Hz LFO) ===\n"
              << std::left << std::setw(10) << "Regime" << std::right << std::setw(8) << "dt_us" << std::setw(10)
              << "TdMin_ms" << std::setw(10) << "TdMax_ms" << std::setw(11) << "Fund_mV" << std::setw(11) << "Side_mV"
              << std::setw(11) << "Resid_mV" << std::setw(10) << "Spur_dB" << "\n";

    for (const BbdRegime &r : REGIMES) {
        const Core::BbdParameters params = MakeBbdParams(r.ModelName, r.MinClockHz, r.MaxClockHz, 6.0e-3);
        const double td_min = ComputeMidpointCrossCorrelationDelayMs(params, 4.5);
        const double td_max = ComputeMidpointCrossCorrelationDelayMs(params, 0.5);
        for (const double dt : STEPS_S) {
            const BbdRunData data = RunModulatedBbd(params, TONE_HZ, 0.5, LFO_HZ, STOP_S, dt, 0.0);
            const Core::WavExportOptions opts{
                .SampleRateHz = static_cast<int>(AUDIO_SAMPLE_RATE_HZ),
                .BitDepth = Core::WavBitDepth::FLOAT_32,
                .Interpolation = Core::WavInterpolation::LINEAR,
                .RemoveDcOffset = true,
                .AntiAliasFilter = true,
                .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
                .FullScaleVoltage = 1.0,
            };
            const auto audio = Core::ResampleTraceToAudio(data.Times, data.SumBalanced, 0.0, STOP_S, opts);
            REQUIRE(audio.has_value());
            const ToneSpectrum sp = MeasureToneSpectrum(audio->Samples, AUDIO_SAMPLE_RATE_HZ, TONE_HZ, LFO_HZ);
            CHECK(std::isfinite(sp.FundamentalRms));
            CHECK(std::isfinite(sp.ResidualRms));
            const double total_ac_rms = std::hypot(sp.FundamentalRms, sp.SidebandRms, sp.ResidualRms);
            CHECK(total_ac_rms > 0.1);

            std::cout << std::left << std::setw(10) << r.Label << std::right << std::fixed << std::setprecision(1)
                      << std::setw(8) << dt * 1.0e6 << std::setprecision(3) << std::setw(10) << td_min << std::setw(10)
                      << td_max << std::setw(11) << sp.FundamentalRms * 1.0e3 << std::setw(11) << sp.SidebandRms * 1.0e3
                      << std::setw(11) << sp.ResidualRms * 1.0e3 << std::setprecision(2) << std::setw(10)
                      << sp.ThdOrSpurDb << "\n";
        }
    }
}

TEST_CASE("BBD study evaluates feedback stability and direct vs filtered WAV export aliasing", "[bbd][clock][.study]") {
    const TestSupport::NodalysInUse guard;
    constexpr std::array<BbdRegime, 2> FLANGERS = {{
        {"BF-2", "MN3207", 40.0e3, 400.0e3, 0.0},
        {"Mistress", "SAD1024", 50.0e3, 600.0e3, 0.0},
    }};
    constexpr std::array<double, 3> FEEDBACK_GAINS = {0.3, 0.6, 0.85};

    std::cout << "\n=== BBD High-Rate Feedback Stability (50 Hz LFO, 1 kHz tone, dt = 2 us) ===\n"
              << std::left << std::setw(10) << "Regime" << std::right << std::setw(7) << "k_fb" << std::setw(11)
              << "MaxAC_V" << std::setw(11) << "RMS_V" << std::setw(10) << "Samples" << "\n";

    for (const BbdRegime &r : FLANGERS) {
        const Core::BbdParameters params = MakeBbdParams(r.ModelName, r.MinClockHz, r.MaxClockHz, 6.0e-3);
        for (const double k_fb : FEEDBACK_GAINS) {
            const BbdRunData data = RunModulatedBbd(params, 1000.0, 0.4, 50.0, 10.0e-3, 2.0e-6, k_fb);
            const WindowStats stats = ComputeWindowStats(data.Times, data.Out1, 2.0e-3, 10.0e-3);
            CHECK(std::isfinite(stats.MaxAbsAc));
            // Soft clipping limits steady-state excursion well below supply rail.
            CHECK(stats.MaxAbsAc < BBD_VDD_VOLTS);
            std::cout << std::left << std::setw(10) << r.Label << std::right << std::fixed << std::setprecision(2)
                      << std::setw(7) << k_fb << std::setprecision(3) << std::setw(11) << stats.MaxAbsAc
                      << std::setw(11) << stats.Rms << std::setw(10) << data.Times.size() << "\n";
        }
    }

    // Separate BBD sampling / clock-bleed aliasing from WAV export decimation error on Mistress single tap.
    // Use 20 ms (1 full 50 Hz LFO cycle and 20 full 1 kHz carrier cycles) so DFT bins stay orthogonal.
    const Core::BbdParameters mistress = MakeBbdParams("SAD1024", 50.0e3, 600.0e3, 20.0e-3);
    const BbdRunData data = RunModulatedBbd(mistress, 1000.0, 0.4, 50.0, 20.0e-3, 0.5e-6, 0.0);
    std::cout << "\n=== WAV Export Alias Separation (Mistress 50-600 kHz, OUT1 with 20 mV bleed, dt = 0.5 us) ===\n"
              << std::left << std::setw(12) << "Tap" << std::setw(10) << "Filter" << std::right << std::setw(11)
              << "Fund_mV" << std::setw(11) << "Resid_mV" << std::setw(10) << "Spur_dB" << "\n";

    for (const bool balanced : {false, true}) {
        const std::vector<double> &trace = balanced ? data.SumBalanced : data.Out1;
        for (const bool filtered : {false, true}) {
            const Core::WavExportOptions opts{
                .SampleRateHz = static_cast<int>(AUDIO_SAMPLE_RATE_HZ),
                .BitDepth = Core::WavBitDepth::FLOAT_32,
                .Interpolation = Core::WavInterpolation::LINEAR,
                .RemoveDcOffset = true,
                .AntiAliasFilter = filtered,
                .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
                .FullScaleVoltage = 1.0,
            };
            const auto audio = Core::ResampleTraceToAudio(data.Times, trace, 0.0, 20.0e-3, opts);
            REQUIRE(audio.has_value());
            const ToneSpectrum sp = MeasureToneSpectrum(audio->Samples, AUDIO_SAMPLE_RATE_HZ, 1000.0, 50.0);
            CHECK(std::isfinite(sp.ResidualRms));
            std::cout << std::left << std::setw(12) << (balanced ? "Balanced" : "SingleOUT1") << std::setw(10)
                      << (filtered ? "FIR_8x" : "Direct") << std::right << std::fixed << std::setprecision(3)
                      << std::setw(11) << sp.FundamentalRms * 1.0e3 << std::setw(11) << sp.ResidualRms * 1.0e3
                      << std::setprecision(2) << std::setw(10) << sp.ThdOrSpurDb << "\n";
        }
    }
    (void)SampleAt;
}
