/**
 * @file    phase90_jfet_matching_study_tests.cpp
 * @brief   Synthetic four-stage Phase 90 study comparing matched and mismatched 2N5952 JFET quads across VTO/BETA
 *          spread, bias trim width, notch depth, and LFO phase tracking.
 * @details The study is hidden from the default and CI runs; run it with imcsim-tests "[.study]".
 */

#include "circuit/circuit.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/jfet.h"
#include "circuit/components/op_amp.h"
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
#include <string>
#include <vector>

namespace {

constexpr double SUPPLY_VOLTS = 9.0;
constexpr double VREF_VOLTS = 4.5;
constexpr double STAGE_RESISTOR_OHMS = 10.0e3;
constexpr double STAGE_CAP_F = 47.0e-9;
constexpr double MIX_RESISTOR_OHMS = 10.0e3;
constexpr double AC_START_HZ = 20.0;
constexpr double AC_STOP_HZ = 20.0e3;
constexpr int AC_POINTS_PER_DECADE = 25;
constexpr double MIN_USABLE_NOTCH_DB = 15.0;

/**
 * @struct  JfetQuad
 * @brief   Per-stage VTO and BETA parameter arrays for a four-JFET Phase 90 matched or mismatched set.
 */
struct JfetQuad {
    const char *Label;
    std::array<double, 4> Vto;
    std::array<double, 4> Beta;
};

/**
 * @struct  NotchPair
 * @brief   Frequencies and depths of the two primary Phase 90 comb-filter notches.
 */
struct NotchPair {
    double Freq1Hz = 0.0;
    double Depth1Db = 0.0;
    double Freq2Hz = 0.0;
    double Depth2Db = 0.0;
    double MinDepthDb = 0.0;
};

/**
 * @struct  Phase90Fixture
 * @brief   Owns all parts of a synthetic four-stage Phase 90 all-pass phaser with 50/50 dry/wet mixing.
 */
struct Phase90Fixture {
    Core::VoltageSource Vdd;
    Core::VoltageSource Vref;
    Core::VoltageSource Vin;
    Core::VoltageSource Vctrl;
    Core::Ground Gnd;
    std::array<Core::OpAmp, 4> Stages;
    std::array<Core::Resistor, 4> RIn;
    std::array<Core::Resistor, 4> RFb;
    std::array<Core::Capacitor, 4> CPhase;
    std::array<Core::JFET, 4> Fet;
    Core::Resistor RDry;
    Core::Resistor RWet;
    Core::Circuit Circuit;
    int OutNode = 0;

    Phase90Fixture(const JfetQuad &quad, const double v_gs_volts)
        : Fet({Core::JFET(Core::ComponentType::NJF),
               Core::JFET(Core::ComponentType::NJF),
               Core::JFET(Core::ComponentType::NJF),
               Core::JFET(Core::ComponentType::NJF)}) {
        const Core::JFETModel *base_model = Core::FindJFETModel(Core::ComponentType::NJF, "2N5952");
        REQUIRE(base_model != nullptr);

        // Nodes: 1=VDD, 2=VREF, 3=VCTRL, 4=VIN, 5=OUT, stage nodes allocated from 6 upward.
        Vdd.SetName("Vdd");
        Vdd.SetValue(SUPPLY_VOLTS);
        Vref.SetName("Vref");
        Vref.SetValue(VREF_VOLTS);
        Vin.SetName("Vin");
        Vin.SetSourceType(Core::Source::SourceType::AC);
        Vin.SetAC({.Amplitude = 0.05, .Frequency = 440.0, .Offset = VREF_VOLTS, .Magnitude = 1.0});
        Vctrl.SetName("Vctrl");
        Vctrl.SetValue(VREF_VOLTS + v_gs_volts);

        Circuit.Add(Vdd, {1, 0});
        Circuit.Add(Vref, {2, 0});
        Circuit.Add(Vctrl, {3, 0});
        Circuit.Add(Vin, {4, 0});
        Circuit.Add(Gnd, {0});

        int prev_node = 4;
        int next_node = 6;
        for (std::size_t s = 0; s < 4; ++s) {
            const int n_neg = next_node++;
            const int n_pos = next_node++;
            const int n_out = next_node++;
            const std::string suffix = std::to_string(s + 1);

            Stages[s].SetName("U" + suffix);
            RIn[s].SetName("Rin" + suffix);
            RIn[s].SetValue(STAGE_RESISTOR_OHMS);
            RFb[s].SetName("Rfb" + suffix);
            RFb[s].SetValue(STAGE_RESISTOR_OHMS);
            CPhase[s].SetName("Cp" + suffix);
            CPhase[s].SetValue(STAGE_CAP_F);

            Core::JFETParameters p = base_model->Parameters;
            p.ThresholdVoltage = quad.Vto[s];
            p.Beta = quad.Beta[s];
            Fet[s].SetName("J" + suffix);
            Fet[s].SetCustomParameters(p);

            Circuit.Add(RIn[s], {prev_node, n_neg});
            Circuit.Add(RFb[s], {n_neg, n_out});
            Circuit.Add(CPhase[s], {prev_node, n_pos});
            Circuit.Add(Fet[s], {n_pos, 3, 2});
            Circuit.Add(Stages[s], {n_out, n_pos, n_neg, 1, 0});
            prev_node = n_out;
        }

        OutNode = 5;
        RDry.SetName("Rdry");
        RDry.SetValue(MIX_RESISTOR_OHMS);
        RWet.SetName("Rwet");
        RWet.SetValue(MIX_RESISTOR_OHMS);
        Circuit.Add(RDry, {4, OutNode});
        Circuit.Add(RWet, {prev_node, OutNode});
    }
};

NotchPair FindNotches(const std::vector<double> &freqs, const std::vector<double> &mags_db) {
    struct LocalMin {
        double FreqHz = 0.0;
        double DepthDb = 0.0;
    };

    std::vector<LocalMin> mins;
    for (std::size_t i = 1; i + 1 < mags_db.size(); ++i) {
        if (mags_db[i] < mags_db[i - 1] && mags_db[i] <= mags_db[i + 1]) {
            mins.push_back({.FreqHz = freqs[i], .DepthDb = -mags_db[i]});
        }
    }
    if (mins.empty()) {
        return {};
    }
    std::sort(mins.begin(), mins.end(), [](const LocalMin &a, const LocalMin &b) { return a.FreqHz < b.FreqHz; });
    NotchPair pair;
    pair.Freq1Hz = mins.front().FreqHz;
    pair.Depth1Db = mins.front().DepthDb;
    if (mins.size() >= 2) {
        pair.Freq2Hz = mins.back().FreqHz;
        pair.Depth2Db = mins.back().DepthDb;
        pair.MinDepthDb = std::min(pair.Depth1Db, pair.Depth2Db);
    }
    return pair;
}

NotchPair EvaluateQuadAtVgs(const JfetQuad &quad, const double v_gs_volts) {
    const Phase90Fixture fixture(quad, v_gs_volts);
    const Core::ACSweepRun ac = Core::RunACSweep(
        fixture.Circuit,
        {.StartFrequency = AC_START_HZ, .StopFrequency = AC_STOP_HZ, .PointsPerDecade = AC_POINTS_PER_DECADE});
    if (!ac.Result.has_value()) {
        FAIL("Phase 90 AC sweep failed for " << quad.Label << " at Vgs=" << v_gs_volts << ": " << ac.Result.error());
    }
    return FindNotches(ac.Result->Frequencies, ac.Result->NodeMagnitudesDecibels[fixture.OutNode]);
}

constexpr std::array<JfetQuad, 4> QUADS = {{
    {"Matched_nom", {-2.30, -2.30, -2.30, -2.30}, {9.45e-4, 9.45e-4, 9.45e-4, 9.45e-4}},
    {"Tight_25mV", {-2.275, -2.290, -2.310, -2.325}, {9.92e-4, 9.64e-4, 9.26e-4, 8.98e-4}},
    {"Moderate_150mV", {-2.15, -2.25, -2.35, -2.45}, {1.087e-3, 9.92e-4, 8.98e-4, 8.03e-4}},
    {"Unmatched_ds", {-1.80, -2.10, -2.50, -2.90}, {1.543e-3, 1.134e-3, 8.00e-4, 5.95e-4}},
}};

} // namespace

TEST_CASE("Phase 90 study compares bias trim range and notch depth across 2N5952 quads", "[jfet][phase90][.study]") {
    const TestSupport::NodalysInUse guard;
    std::cout << "\n=== Phase 90 Bias Trim Summary (V_GS sweep -2.20..-1.40 V, 0.05 V steps) ===\n"
              << std::left << std::setw(16) << "Quad" << std::right << std::setw(10) << "BestVgs" << std::setw(10)
              << "f1_Hz" << std::setw(10) << "d1_dB" << std::setw(10) << "f2_Hz" << std::setw(10) << "d2_dB"
              << std::setw(12) << "TrimSpan_V" << "\n";

    std::array<double, 4> best_min_depths{};
    std::array<double, 4> trim_spans{};

    for (std::size_t q = 0; q < QUADS.size(); ++q) {
        double best_vgs = -1.8;
        NotchPair best{};
        int usable_points = 0;
        for (int step = 0; step <= 16; ++step) {
            const double v_gs = -2.20 + 0.05 * static_cast<double>(step);
            const NotchPair np = EvaluateQuadAtVgs(QUADS[q], v_gs);
            const bool has_two_notches = np.Freq2Hz > np.Freq1Hz;
            if (has_two_notches && np.MinDepthDb >= MIN_USABLE_NOTCH_DB) {
                ++usable_points;
            }
            if (has_two_notches && np.MinDepthDb > best.MinDepthDb) {
                best = np;
                best_vgs = v_gs;
            }
        }
        best_min_depths[q] = best.MinDepthDb;
        trim_spans[q] = usable_points > 0 ? 0.05 * static_cast<double>(usable_points - 1) : 0.0;
        CHECK(std::isfinite(best.MinDepthDb));
        CHECK(best.Freq1Hz > 0.0);
        CHECK(best.Freq2Hz > best.Freq1Hz);
        std::cout << std::left << std::setw(16) << QUADS[q].Label << std::right << std::fixed << std::setprecision(2)
                  << std::setw(10) << best_vgs << std::setprecision(1) << std::setw(10) << best.Freq1Hz
                  << std::setprecision(2) << std::setw(10) << best.Depth1Db << std::setprecision(1) << std::setw(10)
                  << best.Freq2Hz << std::setprecision(2) << std::setw(10) << best.Depth2Db << std::setw(12)
                  << trim_spans[q] << "\n";
    }

    // Matched quad achieves deep comb notches and stays usable across a wider bias range than an unmatched quad.
    CHECK(best_min_depths[0] > 25.0);
    CHECK(best_min_depths[0] >= best_min_depths[3]);
    CHECK(trim_spans[0] >= trim_spans[3]);
}

TEST_CASE("Phase 90 study tracks notch frequencies across LFO excursion and transient smoke check",
          "[jfet][phase90][.study]") {
    const TestSupport::NodalysInUse guard;
    constexpr double CENTER_VGS = -1.90;
    constexpr double LFO_SWING_V = 0.15;

    std::cout << "\n=== Phase 90 LFO Tracking (V_GS = -1.90 +/- 0.15 V) ===\n"
              << std::left << std::setw(16) << "Quad" << std::right << std::setw(11) << "f1_min_Hz" << std::setw(11)
              << "f1_max_Hz" << std::setw(9) << "Ratio1" << std::setw(11) << "f2_min_Hz" << std::setw(11) << "f2_max_Hz"
              << std::setw(11) << "MinD_dB" << "\n";

    for (const JfetQuad &quad : QUADS) {
        double f1_min = 1.0e9;
        double f1_max = 0.0;
        double f2_min = 1.0e9;
        double f2_max = 0.0;
        double worst_depth = 1.0e9;
        for (int k = 0; k < 9; ++k) {
            const double frac = -1.0 + 2.0 * (static_cast<double>(k) / 8.0);
            const NotchPair np = EvaluateQuadAtVgs(quad, CENTER_VGS + frac * LFO_SWING_V);
            if (np.Freq1Hz > 0.0) {
                f1_min = std::min(f1_min, np.Freq1Hz);
                f1_max = std::max(f1_max, np.Freq1Hz);
            }
            if (np.Freq2Hz > 0.0) {
                f2_min = std::min(f2_min, np.Freq2Hz);
                f2_max = std::max(f2_max, np.Freq2Hz);
            }
            worst_depth = std::min(worst_depth, np.MinDepthDb);
        }
        const double ratio1 = (f1_min > 0.0 && f1_max > f1_min) ? (f1_max / f1_min) : 0.0;
        CHECK(ratio1 > 1.2);
        std::cout << std::left << std::setw(16) << quad.Label << std::right << std::fixed << std::setprecision(1)
                  << std::setw(11) << f1_min << std::setw(11) << f1_max << std::setprecision(2) << std::setw(9)
                  << ratio1 << std::setprecision(1) << std::setw(11) << f2_min << std::setw(11) << f2_max
                  << std::setprecision(2) << std::setw(11) << worst_depth << "\n";
    }

    // Transient convergence smoke test on the matched quad.
    const Phase90Fixture fixture(QUADS[0], CENTER_VGS);
    const Core::TransientRun tran = Core::RunTransient(fixture.Circuit, {.StopTime = 5.0e-3, .TimeStep = 50.0e-6});
    REQUIRE(tran.Result.has_value());
    CHECK(tran.Result->Times.size() > 50);
    for (const double v : tran.Result->NodeVoltages[fixture.OutNode]) {
        CHECK(std::isfinite(v));
    }
}
