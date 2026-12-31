/**
 * @file    mn3005_compander_delay_study_tests.cpp
 * @brief   Synthetic evaluation comparing a bare MN3005 delay (DM-2-like topology) against a compander-equipped
 *          MN3005 variant (SA571 compressor/expander) across envelope tracking, repeat decay, between-notes noise
 *          suppression, and overload headroom.
 * @details The study is hidden from the default and CI runs; run it with imcsim-tests "[.study]".
 */

#include "circuit/circuit.h"
#include "circuit/components/bbd.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/compander.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <vector>

namespace {

constexpr double SUPPLY_VOLTS = 9.0;
constexpr double VREF_VOLTS = 4.5;
constexpr double BBD_CV_VOLTS = 3.55;
constexpr double SIGNAL_FREQ_HZ = 440.0;
constexpr double NOISE_FREQ_HZ = 2000.0;
constexpr double NOISE_PEAK_VOLTS = 0.020;
constexpr double TWO_PI = 2.0 * std::numbers::pi;

/**
 * @struct  DelayRigConfig
 * @brief   Stimulus, feedback, noise injection, and compander configuration for one synthetic MN3005 delay run.
 */
struct DelayRigConfig {
    bool UseCompander = false;
    bool UseBurst = false;
    double InputPeakVolts = 0.5;
    double NoisePeakVolts = 0.0;
    double FeedbackGain = 0.0;
};

/**
 * @struct  Mn3005DelayRig
 * @brief   Owns all components of a synthetic 9 V MN3005 delay rig with optional SA571 compressor/expander and noise.
 */
struct Mn3005DelayRig {
    Core::Ground Gnd;
    Core::VoltageSource Vdd;
    Core::VoltageSource Vref;
    Core::VoltageSource Vcv;
    Core::VoltageSource Vin;
    Core::Capacitor CIn;
    Core::Compander Comp;
    Core::Capacitor CRect1;
    Core::Capacitor CPre;
    Core::Resistor RSumIn;
    Core::Resistor RBias;
    Core::Capacitor CFeed;
    Core::Resistor RFeed;
    Core::Bbd Bbd;
    Core::Resistor ROut1;
    Core::Resistor ROut2;
    Core::Capacitor CMid;
    Core::VoltageSource VNoise;
    Core::Compander Exp;
    Core::Capacitor CRect2;
    Core::Capacitor COut;
    Core::Resistor RLoad;
    Core::Circuit Circuit;

    int InNode = 4;
    int BbdInNode = 17;
    int OutNode = 16;

    explicit Mn3005DelayRig(const DelayRigConfig &config) {
        // Nodes: 1=VDD, 2=VREF, 3=CV, 4=IN, 5=COMP_IN, 6=CRECT1, 7=COMP_OUT, 8=COMP_VREF,
        //        9=OUT1, 10=OUT2, 11=BBD_SUM, 12=NOISE_BOT, 13=CHAN_OUT, 14=CRECT2, 15=EXP_OUT,
        //        16=OUT, 17=BBD_IN, 18=EXP_VREF.
        Circuit.Add(Gnd, {0});
        Vdd.SetName("Vdd");
        Vdd.SetValue(SUPPLY_VOLTS);
        Circuit.Add(Vdd, {1, 0});
        Vref.SetName("Vref");
        Vref.SetValue(VREF_VOLTS);
        Circuit.Add(Vref, {2, 0});
        Vcv.SetName("Vcv");
        Vcv.SetValue(BBD_CV_VOLTS);
        Circuit.Add(Vcv, {3, 0});

        Vin.SetName("Vin");
        if (config.UseBurst) {
            std::vector<Core::PWLPoint> points;
            constexpr double STEP_S = 200.0e-6;
            constexpr double STOP_S = 0.16;
            constexpr double BURST_END_S = 0.020;
            const std::size_t count = static_cast<std::size_t>(std::floor(STOP_S / STEP_S)) + 1;
            points.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                const double t = static_cast<double>(i) * STEP_S;
                const double v =
                    (t <= BURST_END_S) ? config.InputPeakVolts * std::sin(TWO_PI * SIGNAL_FREQ_HZ * t) : 0.0;
                points.push_back({.Time = t, .Value = v});
            }
            Vin.SetSourceType(Core::Source::SourceType::PWL);
            Vin.SetPWL({.Points = points});
        } else {
            Vin.SetSourceType(Core::Source::SourceType::AC);
            Vin.SetAC(
                {.Amplitude = config.InputPeakVolts, .Frequency = SIGNAL_FREQ_HZ, .Offset = 0.0, .Magnitude = 1.0});
        }
        Circuit.Add(Vin, {InNode, 0});

        const Core::CompanderModel *sa571 = Core::FindCompanderModel(Core::ComponentType::COMPANDER, "SA571");
        REQUIRE(sa571 != nullptr);
        const Core::BbdModel *mn3005 = Core::FindBbdModel(Core::ComponentType::BBD, "MN3005");
        REQUIRE(mn3005 != nullptr);

        int feed_src_node = InNode;
        if (config.UseCompander) {
            CIn.SetName("Cin");
            CIn.SetValue(4.7e-6);
            Circuit.Add(CIn, {InNode, 5});
            Comp.SetName("U1");
            Comp.SetModel(*sa571);
            Comp.SetMode(Core::CompanderMode::COMPRESSOR);
            Circuit.Add(Comp, {5, 6, 1, 0, 7, 8});
            CRect1.SetName("Crect1");
            CRect1.SetValue(1.0e-6);
            Circuit.Add(CRect1, {6, 0});
            feed_src_node = 7;
        }

        // AC-couple and bias MN3005 near 0.45 * VDD = 4.05 V (11 kOhm to 4.5 V vs 100 kOhm Rin -> 4.054 V).
        CPre.SetName("Cpre");
        CPre.SetValue(4.7e-6);
        if (config.FeedbackGain > 0.0) {
            Circuit.Add(CPre, {feed_src_node, 19});
            RSumIn.SetName("RsumIn");
            RSumIn.SetValue(10.0e3);
            Circuit.Add(RSumIn, {19, BbdInNode});
        } else {
            Circuit.Add(CPre, {feed_src_node, BbdInNode});
        }
        RBias.SetName("Rbias");
        RBias.SetValue(11.0e3);
        Circuit.Add(RBias, {2, BbdInNode});

        Bbd.SetName("U2");
        Bbd.SetModel(*mn3005);
        Circuit.Add(Bbd, {BbdInNode, 3, 1, 0, 9, 10});
        ROut1.SetName("Rout1");
        ROut1.SetValue(1.0e3);
        Circuit.Add(ROut1, {9, 11});
        ROut2.SetName("Rout2");
        ROut2.SetValue(1.0e3);
        Circuit.Add(ROut2, {10, 11});

        if (config.FeedbackGain > 0.0) {
            // AC-coupled feedback into BBD_IN summing against RsumIn (10 kOhm) || Rbias (11 kOhm) || Rin (100 kOhm).
            constexpr double R_SHUNT = 1.0 / (1.0 / 10.0e3 + 1.0 / 11.0e3 + 1.0 / 100.0e3);
            const double r_fb = R_SHUNT * (1.0 - config.FeedbackGain) / config.FeedbackGain;
            CFeed.SetName("Cfb");
            CFeed.SetValue(4.7e-6);
            Circuit.Add(CFeed, {11, 20});
            RFeed.SetName("Rfb");
            RFeed.SetValue(r_fb);
            Circuit.Add(RFeed, {20, BbdInNode});
        }

        CMid.SetName("Cmid");
        CMid.SetValue(4.7e-6);
        Circuit.Add(CMid, {11, 12});
        VNoise.SetName("Vnoise");
        VNoise.SetSourceType(Core::Source::SourceType::AC);
        VNoise.SetAC({.Amplitude = config.NoisePeakVolts, .Frequency = NOISE_FREQ_HZ, .Offset = 0.0, .Magnitude = 1.0});
        Circuit.Add(VNoise, {13, 12});

        int out_src_node = 13;
        if (config.UseCompander) {
            Exp.SetName("U3");
            Exp.SetModel(*sa571);
            Exp.SetMode(Core::CompanderMode::EXPANDER);
            Circuit.Add(Exp, {13, 14, 1, 0, 15, 18});
            CRect2.SetName("Crect2");
            CRect2.SetValue(1.0e-6);
            Circuit.Add(CRect2, {14, 0});
            out_src_node = 15;
        }

        COut.SetName("Cout");
        COut.SetValue(4.7e-6);
        Circuit.Add(COut, {out_src_node, OutNode});
        RLoad.SetName("Rload");
        RLoad.SetValue(100.0e3);
        Circuit.Add(RLoad, {OutNode, 0});
    }
};

double WindowMean(const std::vector<double> &times,
                  const std::vector<double> &values,
                  const double t_start,
                  const double t_end) {
    double sum = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= t_start && times[i] <= t_end) {
            sum += values[i];
            ++count;
        }
    }
    REQUIRE(count > 0);
    return sum / static_cast<double>(count);
}

double WindowAcRms(const std::vector<double> &times,
                   const std::vector<double> &values,
                   const double t_start,
                   const double t_end) {
    const double mean = WindowMean(times, values, t_start, t_end);
    double sum_sq = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= t_start && times[i] <= t_end) {
            const double ac = values[i] - mean;
            sum_sq += ac * ac;
            ++count;
        }
    }
    REQUIRE(count > 0);
    return std::sqrt(sum_sq / static_cast<double>(count));
}

double WindowPeakAc(const std::vector<double> &times,
                    const std::vector<double> &values,
                    const double t_start,
                    const double t_end) {
    const double mean = WindowMean(times, values, t_start, t_end);
    double peak = 0.0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= t_start && times[i] <= t_end) {
            peak = std::max(peak, std::abs(values[i] - mean));
        }
    }
    return peak;
}

double ComputeThdPercent(const std::vector<double> &times,
                         const std::vector<double> &values,
                         const double t_start,
                         const double t_end) {
    // Orthogonal DFT over an integer number of 440 Hz cycles (25 ms = 11 cycles).
    const double mean = WindowMean(times, values, t_start, t_end);
    auto harm_mag = [&](const int h) {
        double re = 0.0;
        double im = 0.0;
        std::size_t count = 0;
        for (std::size_t i = 0; i < times.size(); ++i) {
            if (times[i] >= t_start && times[i] < t_end) {
                const double ac = values[i] - mean;
                const double phase = TWO_PI * static_cast<double>(h) * SIGNAL_FREQ_HZ * (times[i] - t_start);
                re += ac * std::cos(phase);
                im += ac * std::sin(phase);
                ++count;
            }
        }
        REQUIRE(count > 0);
        return (2.0 / static_cast<double>(count)) * std::hypot(re, im);
    };
    const double h1 = harm_mag(1);
    double harm_sq = 0.0;
    for (int h = 2; h <= 5; ++h) {
        const double m = harm_mag(h);
        harm_sq += m * m;
    }
    return (h1 > 1.0e-9) ? (100.0 * std::sqrt(harm_sq) / h1) : 0.0;
}

} // namespace

TEST_CASE("MN3005 study compares envelope tracking and level restoration against bare DM-2 path",
          "[bbd][compander][.study]") {
    const TestSupport::NodalysInUse guard;
    constexpr std::array<double, 3> LEVELS_DB = {{-20.0, -10.0, 0.0}};
    constexpr double REF_PEAK_V = 0.5;
    const Core::TransientSettings settings{.StopTime = 0.14, .TimeStep = 50.0e-6};

    std::cout << "\n=== MN3005 Envelope Tracking & Level Restoration (9 V, 440 Hz, open-loop) ===\n"
              << std::left << std::setw(18) << "Variant" << std::right << std::setw(9) << "Lvl_dB" << std::setw(11)
              << "In_mVrms" << std::setw(12) << "BbdIn_mV" << std::setw(11) << "Out_mVrms" << std::setw(10) << "Gain_dB"
              << "\n";

    std::array<double, 3> comp_bbd_in_mv{};
    std::array<double, 3> direct_bbd_in_mv{};

    for (std::size_t idx = 0; idx < LEVELS_DB.size(); ++idx) {
        const double v_pk = REF_PEAK_V * std::pow(10.0, LEVELS_DB[idx] / 20.0);
        for (const bool use_compander : {false, true}) {
            const Mn3005DelayRig rig({.UseCompander = use_compander, .InputPeakVolts = v_pk});
            const Core::TransientRun run = Core::RunTransient(rig.Circuit, settings);
            REQUIRE(run.Result.has_value());
            const double in_rms = WindowAcRms(run.Result->Times, run.Result->NodeVoltages[rig.InNode], 0.08, 0.13);
            const double bbd_rms = WindowAcRms(run.Result->Times, run.Result->NodeVoltages[rig.BbdInNode], 0.08, 0.13);
            const double out_rms = WindowAcRms(run.Result->Times, run.Result->NodeVoltages[rig.OutNode], 0.08, 0.13);
            const double gain_db = 20.0 * std::log10(out_rms / in_rms);
            if (use_compander) {
                comp_bbd_in_mv[idx] = bbd_rms * 1.0e3;
            } else {
                direct_bbd_in_mv[idx] = bbd_rms * 1.0e3;
            }
            CHECK(std::isfinite(gain_db));
            std::cout << std::left << std::setw(18) << (use_compander ? "Companded_MN3005" : "Direct_MN3005")
                      << std::right << std::fixed << std::setprecision(1) << std::setw(9) << LEVELS_DB[idx]
                      << std::setprecision(2) << std::setw(11) << in_rms * 1.0e3 << std::setw(12) << bbd_rms * 1.0e3
                      << std::setw(11) << out_rms * 1.0e3 << std::setw(10) << gain_db << "\n";
        }
    }

    // 2:1 compressor lifts quiet signals higher into the BBD than the bare DM-2 path.
    CHECK(comp_bbd_in_mv[0] > direct_bbd_in_mv[0] * 1.5);
}

TEST_CASE("MN3005 study compares repeat decay and between-notes noise suppression", "[bbd][compander][.study]") {
    const TestSupport::NodalysInUse guard;
    const Core::TransientSettings settings{.StopTime = 0.16, .TimeStep = 50.0e-6};

    std::cout << "\n=== MN3005 Repeat Decay & Between-Notes Noise (20 mVpk 2 kHz noise, k_fb=0.55) ===\n"
              << std::left << std::setw(18) << "Variant" << std::right << std::setw(10) << "Gap_mV" << std::setw(10)
              << "E1_mV" << std::setw(10) << "E2_mV" << std::setw(10) << "E3_mV" << std::setw(10) << "E2/E1"
              << "\n";

    double direct_gap_mv = 0.0;
    double comp_gap_mv = 0.0;

    for (const bool use_compander : {false, true}) {
        const Mn3005DelayRig rig({.UseCompander = use_compander,
                                  .UseBurst = true,
                                  .InputPeakVolts = 0.5,
                                  .NoisePeakVolts = NOISE_PEAK_VOLTS,
                                  .FeedbackGain = 0.55});
        const Core::TransientRun run = Core::RunTransient(rig.Circuit, settings);
        REQUIRE(run.Result.has_value());
        const auto &t = run.Result->Times;
        const auto &out = run.Result->NodeVoltages[rig.OutNode];
        // T_d ≈ 27.7 ms at Vcv = 3.55 V -> Echo 1 ~32..48 ms, Echo 2 ~60..76 ms, Echo 3 ~88..104 ms, quiet gap
        // ~130..155 ms.
        const double e1 = WindowAcRms(t, out, 0.032, 0.048) * 1.0e3;
        const double e2 = WindowAcRms(t, out, 0.060, 0.076) * 1.0e3;
        const double e3 = WindowAcRms(t, out, 0.088, 0.104) * 1.0e3;
        const double gap = WindowAcRms(t, out, 0.130, 0.155) * 1.0e3;
        if (use_compander) {
            comp_gap_mv = gap;
        } else {
            direct_gap_mv = gap;
        }
        CHECK(e1 > gap);
        CHECK(e2 < e1);
        std::cout << std::left << std::setw(18) << (use_compander ? "Companded_MN3005" : "Direct_MN3005") << std::right
                  << std::fixed << std::setprecision(2) << std::setw(10) << gap << std::setw(10) << e1 << std::setw(10)
                  << e2 << std::setw(10) << e3 << std::setprecision(3) << std::setw(10) << (e2 / e1) << "\n";
    }

    const double noise_suppression_db = 20.0 * std::log10(direct_gap_mv / comp_gap_mv);
    std::cout << "Between-notes noise suppression (Companded vs Direct): " << std::fixed << std::setprecision(2)
              << noise_suppression_db << " dB\n";
    CHECK(noise_suppression_db > 12.0);
}

TEST_CASE("MN3005 study compares overload headroom and harmonic distortion", "[bbd][compander][.study]") {
    const TestSupport::NodalysInUse guard;
    constexpr std::array<double, 4> AMP_PEAKS_V = {{0.1, 0.5, 1.2, 2.0}};
    const Core::TransientSettings settings{.StopTime = 0.14, .TimeStep = 50.0e-6};

    std::cout << "\n=== MN3005 Overload & Headroom (9 V, 440 Hz, open-loop, 25 ms DFT window) ===\n"
              << std::left << std::setw(18) << "Variant" << std::right << std::setw(9) << "Vin_Vpk" << std::setw(12)
              << "BbdIn_Vpk" << std::setw(11) << "Out_mVrms" << std::setw(10) << "THD_%" << "\n";

    for (const double v_pk : AMP_PEAKS_V) {
        for (const bool use_compander : {false, true}) {
            const Mn3005DelayRig rig({.UseCompander = use_compander, .InputPeakVolts = v_pk});
            const Core::TransientRun run = Core::RunTransient(rig.Circuit, settings);
            REQUIRE(run.Result.has_value());
            const auto &t = run.Result->Times;
            const double bbd_pk = WindowPeakAc(t, run.Result->NodeVoltages[rig.BbdInNode], 0.105, 0.130);
            const double out_rms = WindowAcRms(t, run.Result->NodeVoltages[rig.OutNode], 0.105, 0.130);
            const double thd_pct = ComputeThdPercent(t, run.Result->NodeVoltages[rig.OutNode], 0.105, 0.130);
            CHECK(std::isfinite(bbd_pk));
            CHECK(std::isfinite(thd_pct));
            std::cout << std::left << std::setw(18) << (use_compander ? "Companded_MN3005" : "Direct_MN3005")
                      << std::right << std::fixed << std::setprecision(2) << std::setw(9) << v_pk
                      << std::setprecision(3) << std::setw(12) << bbd_pk << std::setprecision(2) << std::setw(11)
                      << out_rms * 1.0e3 << std::setw(10) << thd_pct << "\n";
        }
    }
}
