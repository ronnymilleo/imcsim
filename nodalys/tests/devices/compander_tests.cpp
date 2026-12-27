/**
 * @file    compander_tests.cpp
 * @brief   Tests for the smooth differentiable dual compander (NE570 / SA571 / V571) device across parameter
 *          validation, DC operating point, AC KCL, 2:1 compression, 1:2 expansion, CRECT time constant, back-to-back
 *          noise-floor reduction, and soft rail limiting.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <nodalys/nodalys.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double V0_RMS = 0.775;
constexpr double VDD_VOLTS = 9.0;
constexpr double AUDIO_FREQ_HZ = 1000.0;

double FindCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

std::complex<double>
FindAcCurrent(const Nodalys::AcSweepResult &ac, const std::string &name, const std::size_t index = 0) {
    for (std::size_t i = 0; i < ac.CurrentMagnitudesDecibels.size(); ++i) {
        if (ac.CurrentMagnitudesDecibels[i].Name == name) {
            const double mag = std::pow(10.0, ac.CurrentMagnitudesDecibels[i].Values[index] / 20.0);
            const double phase_rad = ac.CurrentPhasesDegrees[i].Values[index] * (std::numbers::pi / 180.0);
            return std::polar(mag, phase_rad);
        }
    }
    REQUIRE(false);
    return {0.0, 0.0};
}

double ComputeWindowRms(const Nodalys::TransientResult &tr,
                        const int signal_node,
                        const int ref_node,
                        const double t_start,
                        const double t_end) {
    const auto &times = tr.Times;
    const auto &sig = tr.NodeVoltages[static_cast<std::size_t>(signal_node)];
    const auto &ref = tr.NodeVoltages[static_cast<std::size_t>(ref_node)];
    double integral = 0.0;
    double duration = 0.0;
    for (std::size_t i = 1; i < times.size(); ++i) {
        const double t0 = times[i - 1];
        const double t1 = times[i];
        if (t1 <= t_start || t0 >= t_end) {
            continue;
        }
        const double dt = t1 - t0;
        const double v0 = sig[i - 1] - (ref_node > 0 ? ref[i - 1] : 0.0);
        const double v1 = sig[i] - (ref_node > 0 ? ref[i] : 0.0);
        integral += 0.5 * (v0 * v0 + v1 * v1) * dt;
        duration += dt;
    }
    REQUIRE(duration > 0.0);
    return std::sqrt(integral / duration);
}

double ComputeWindowMean(const Nodalys::TransientResult &tr, const int node, const double t_start, const double t_end) {
    const auto &times = tr.Times;
    const auto &vals = tr.NodeVoltages[static_cast<std::size_t>(node)];
    double integral = 0.0;
    double duration = 0.0;
    for (std::size_t i = 1; i < times.size(); ++i) {
        const double t0 = times[i - 1];
        const double t1 = times[i];
        if (t1 <= t_start || t0 >= t_end) {
            continue;
        }
        const double dt = t1 - t0;
        integral += 0.5 * (vals[i - 1] + vals[i]) * dt;
        duration += dt;
    }
    REQUIRE(duration > 0.0);
    return integral / duration;
}

double DbFromRms(const double rms, const double ref_rms = V0_RMS) {
    return 20.0 * std::log10(rms / ref_rms);
}

Nodalys::TransientResult RunSingleCompanderTone(const Nodalys::CompanderMode mode,
                                                const double input_rms,
                                                const double crect_farads,
                                                const double stop_time,
                                                const double time_step) {
    constexpr int IN = 1;
    constexpr int CRECT = 2;
    constexpr int VDD = 3;
    constexpr int OUT = 4;
    constexpr int VREF = 5;
    constexpr int SRC = 6;

    Nodalys::CompanderParameters params;
    params.Mode = mode;

    Nodalys::CircuitBuilder builder(6);
    builder.AddVdc("Vdd", VDD, 0, VDD_VOLTS);
    builder.AddVsine("Vin",
                     SRC,
                     VREF,
                     {.Amplitude = input_rms * std::numbers::sqrt2, .Frequency = AUDIO_FREQ_HZ, .Offset = 0.0});
    builder.AddCapacitor("Cin", SRC, IN, 10e-6);
    builder.AddCapacitor("Crect", CRECT, 0, crect_farads);
    builder.AddCompander("U1", IN, CRECT, VDD, 0, OUT, VREF, params);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    auto tr = Nodalys::ComputeTransient(*circuit, {.StopTime = stop_time, .TimeStep = time_step, .MaxStep = time_step});
    REQUIRE(tr.has_value());
    return *tr;
}

} // namespace

TEST_CASE("Compander compiler rejects out-of-range parameters", "[compander][validation]") {
    auto expect_error = [](const Nodalys::CompanderParameters &params, const std::string &expected) {
        Nodalys::CircuitBuilder builder(5);
        builder.AddVdc("Vdd", 3, 0, VDD_VOLTS);
        builder.AddCompander("Ubad", 1, 2, 3, 0, 4, 5, params);
        const auto circuit = builder.Build();
        REQUIRE_FALSE(circuit.has_value());
        CHECK_THAT(circuit.error(), ContainsSubstring(expected));
    };

    Nodalys::CompanderParameters bad;
    bad.ReferenceVoltage = 0.0;
    expect_error(bad, "reference voltage");

    bad = {};
    bad.MaxGain = 0.5;
    expect_error(bad, "MaxGain");

    bad = {};
    bad.RectifierResistance = -1.0;
    expect_error(bad, "reference voltage and resistances");

    bad = {};
    bad.InputResistance = std::numeric_limits<double>::infinity();
    expect_error(bad, "reference voltage and resistances");

    bad = {};
    bad.OutputResistance = 0.0;
    expect_error(bad, "reference voltage and resistances");

    bad = {};
    bad.BiasRatio = 0.0;
    expect_error(bad, "BiasRatio");

    bad = {};
    bad.BiasRatio = 1.0;
    expect_error(bad, "BiasRatio");

    bad = {};
    bad.Headroom = -0.1;
    expect_error(bad, "headroom");

    bad = {};
    bad.SupplyCurrent = -1e-3;
    expect_error(bad, "supply current");

    bad = {};
    bad.Mode = static_cast<Nodalys::CompanderMode>(99);
    expect_error(bad, "mode");
}

TEST_CASE("Compander DC operating point sets VREF, keeps CRECT at zero, and satisfies KCL", "[compander][op]") {
    constexpr int IN = 1;
    constexpr int CRECT = 2;
    constexpr int VDD = 3;
    constexpr int OUT = 4;
    constexpr int VREF = 5;

    Nodalys::CompanderParameters params;
    params.BiasRatio = 0.5;
    params.SupplyCurrent = 1.6e-3;

    Nodalys::CircuitBuilder builder(5);
    builder.AddVdc("Vdd", VDD, 0, VDD_VOLTS);
    builder.AddCompander("U1", IN, CRECT, VDD, 0, OUT, VREF, params);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());

    const double expected_vref = params.BiasRatio * VDD_VOLTS;
    // Default Nodalys gmin (1e-12 S) draws ~4.5 pA from each 4.5 V node; at CRECT=0 the compressor has gain
    // MaxGain=100, turning the 90 nV drop on IN into a ~9 uV offset on OUT.
    CHECK_THAT(op->NodeVoltages[VREF], WithinAbs(expected_vref, 1e-5));
    CHECK_THAT(op->NodeVoltages[IN], WithinAbs(expected_vref, 1e-5));
    CHECK_THAT(op->NodeVoltages[OUT], WithinAbs(expected_vref, 2e-5));
    CHECK_THAT(op->NodeVoltages[CRECT], WithinAbs(0.0, 1e-6));

    const double i_in = FindCurrent(*op, "U1.IN");
    const double i_crect = FindCurrent(*op, "U1.CRECT");
    const double i_vdd = FindCurrent(*op, "U1.VDD");
    const double i_gnd = FindCurrent(*op, "U1.GND");
    const double i_out = FindCurrent(*op, "U1.OUT");
    const double i_vref = FindCurrent(*op, "U1.VREF");

    CHECK_THAT(i_vdd, WithinRel(params.SupplyCurrent, 1e-6));
    CHECK_THAT(i_in, WithinAbs(0.0, 1e-10));
    CHECK_THAT(i_crect, WithinAbs(0.0, 1e-10));
    CHECK_THAT(i_out, WithinAbs(0.0, 1e-10));
    CHECK_THAT(i_vref, WithinAbs(0.0, 1e-10));
    CHECK_THAT(i_in + i_crect + i_vdd + i_gnd + i_out + i_vref, WithinAbs(0.0, 1e-12));
}

TEST_CASE("Compander AC analysis matches small-signal gain and satisfies complex KCL", "[compander][ac]") {
    constexpr int IN = 1;
    constexpr int CRECT = 2;
    constexpr int VDD = 3;
    constexpr int OUT = 4;
    constexpr int VREF = 5;

    Nodalys::CompanderParameters params;
    params.Mode = Nodalys::CompanderMode::EXPANDER;
    params.MaxGain = 100.0;

    Nodalys::CircuitBuilder builder(5);
    builder.AddVdc("Vdd", VDD, 0, VDD_VOLTS);
    builder.AddVdc("Vin", IN, VREF, 0.0, 1.0, 0.0);
    builder.AddCompander("U1", IN, CRECT, VDD, 0, OUT, VREF, params);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto ac =
        Nodalys::ComputeACSweep(*circuit, {.StartFrequency = 100.0, .StopFrequency = 100.0, .PointsPerDecade = 1});
    REQUIRE(ac.has_value());
    REQUIRE(ac->Frequencies.size() == 1);

    // At CRECT = 0 V, expander envelope sits at floor = V0 / MaxGain, so small-signal gain is 1 / MaxGain
    const double out_mag = std::pow(10.0, ac->NodeMagnitudesDecibels[OUT][0] / 20.0);
    CHECK_THAT(out_mag, WithinRel(1.0 / params.MaxGain, 1e-3));

    const std::complex<double> sum = FindAcCurrent(*ac, "U1.IN") + FindAcCurrent(*ac, "U1.CRECT")
                                   + FindAcCurrent(*ac, "U1.VDD") + FindAcCurrent(*ac, "U1.GND")
                                   + FindAcCurrent(*ac, "U1.OUT") + FindAcCurrent(*ac, "U1.VREF");
    CHECK_THAT(std::abs(sum), WithinAbs(0.0, 1e-12));
}

TEST_CASE("Compressor follows the 2:1 transfer law and CRECT tracks compressed output RMS", "[compander][compressor]") {
    constexpr double CREC_F = 1.0e-6;
    constexpr double STOP_S = 0.080;
    constexpr double STEP_S = 25.0e-6;
    constexpr double WIN_START = 0.060;
    constexpr double WIN_END = 0.080;

    const double in_high_rms = V0_RMS * std::pow(10.0, -20.0 / 20.0);
    const double in_low_rms = V0_RMS * std::pow(10.0, -40.0 / 20.0);

    const auto tr_high =
        RunSingleCompanderTone(Nodalys::CompanderMode::COMPRESSOR, in_high_rms, CREC_F, STOP_S, STEP_S);
    const auto tr_low = RunSingleCompanderTone(Nodalys::CompanderMode::COMPRESSOR, in_low_rms, CREC_F, STOP_S, STEP_S);

    const double out_high_rms = ComputeWindowRms(tr_high, 4, 5, WIN_START, WIN_END);
    const double out_low_rms = ComputeWindowRms(tr_low, 4, 5, WIN_START, WIN_END);
    const double crect_high_v = ComputeWindowMean(tr_high, 2, WIN_START, WIN_END);
    const double crect_low_v = ComputeWindowMean(tr_low, 2, WIN_START, WIN_END);

    const double output_delta_db = DbFromRms(out_high_rms) - DbFromRms(out_low_rms);
    CAPTURE(DbFromRms(out_high_rms), DbFromRms(out_low_rms), output_delta_db, crect_high_v, out_high_rms);
    CHECK_THAT(output_delta_db, WithinAbs(10.0, 1.0));
    CHECK_THAT(crect_high_v, WithinRel(out_high_rms, 0.08));
    CHECK_THAT(crect_low_v, WithinRel(out_low_rms, 0.12));
}

TEST_CASE("Expander follows the 1:2 transfer law", "[compander][expander]") {
    constexpr double CREC_F = 1.0e-6;
    constexpr double STOP_S = 0.080;
    constexpr double STEP_S = 25.0e-6;
    constexpr double WIN_START = 0.060;
    constexpr double WIN_END = 0.080;

    const double in_high_rms = V0_RMS * std::pow(10.0, -10.0 / 20.0);
    const double in_low_rms = V0_RMS * std::pow(10.0, -20.0 / 20.0);

    const auto tr_high = RunSingleCompanderTone(Nodalys::CompanderMode::EXPANDER, in_high_rms, CREC_F, STOP_S, STEP_S);
    const auto tr_low = RunSingleCompanderTone(Nodalys::CompanderMode::EXPANDER, in_low_rms, CREC_F, STOP_S, STEP_S);

    const double out_high_rms = ComputeWindowRms(tr_high, 4, 5, WIN_START, WIN_END);
    const double out_low_rms = ComputeWindowRms(tr_low, 4, 5, WIN_START, WIN_END);

    const double output_delta_db = DbFromRms(out_high_rms) - DbFromRms(out_low_rms);
    CAPTURE(DbFromRms(out_high_rms), DbFromRms(out_low_rms), output_delta_db);
    CHECK_THAT(output_delta_db, WithinAbs(20.0, 1.0));
}

TEST_CASE("External CRECT capacitance sets the rectifier envelope time constant", "[compander][crect]") {
    constexpr double STOP_S = 0.030;
    constexpr double STEP_S = 25.0e-6;
    const double in_rms = V0_RMS * std::pow(10.0, -10.0 / 20.0);

    const auto tr_fast = RunSingleCompanderTone(Nodalys::CompanderMode::EXPANDER, in_rms, 0.47e-6, STOP_S, STEP_S);
    const auto tr_slow = RunSingleCompanderTone(Nodalys::CompanderMode::EXPANDER, in_rms, 4.7e-6, STOP_S, STEP_S);

    const double early_fast = ComputeWindowMean(tr_fast, 2, 0.008, 0.012);
    const double early_slow = ComputeWindowMean(tr_slow, 2, 0.008, 0.012);
    const double target = in_rms;

    CAPTURE(early_fast, early_slow, target);
    // After 10 ms: 0.47 uF (tau = 4.7 ms) is near steady state, while 4.7 uF (tau = 47 ms) is still rising
    CHECK(early_fast > 0.7 * target);
    CHECK(early_slow < 0.35 * target);
    CHECK(early_fast > 2.5 * early_slow);
}

TEST_CASE("Compressor and expander pair restores signal dynamics and suppresses channel noise", "[compander][pair]") {
    constexpr int VDD = 1;
    constexpr int IN = 2;
    constexpr int CRECT_C = 3;
    constexpr int COMP_OUT = 4;
    constexpr int VREF_C = 5;
    constexpr int EXP_IN = 6;
    constexpr int CRECT_E = 7;
    constexpr int OUT = 8;
    constexpr int VREF_E = 9;
    constexpr int SRC = 10;
    constexpr int NOISE = 11;

    constexpr double CREC_F = 1.0e-6;
    constexpr double SIGNAL_RMS = V0_RMS * 0.1; // -20 dB below 0.775 V
    constexpr double NOISE_RMS = 0.005;         // 5 mV RMS channel noise between compressor and expander

    Nodalys::CompanderParameters comp_params;
    comp_params.Mode = Nodalys::CompanderMode::COMPRESSOR;
    Nodalys::CompanderParameters exp_params;
    exp_params.Mode = Nodalys::CompanderMode::EXPANDER;

    auto run_pair = [&](const double signal_rms) {
        Nodalys::CircuitBuilder builder(11);
        builder.AddVdc("Vdd", VDD, 0, VDD_VOLTS);
        builder.AddVsine("Vin",
                         SRC,
                         VREF_C,
                         {.Amplitude = signal_rms * std::numbers::sqrt2, .Frequency = AUDIO_FREQ_HZ, .Offset = 0.0});
        builder.AddCapacitor("Cin", SRC, IN, 10e-6);
        builder.AddCapacitor("CrectC", CRECT_C, 0, CREC_F);
        builder.AddCompander("Ucomp", IN, CRECT_C, VDD, 0, COMP_OUT, VREF_C, comp_params);

        // Inject BBD-style channel noise between compressor output and expander input
        builder.AddVsine("Vnoise",
                         NOISE,
                         COMP_OUT,
                         {.Amplitude = NOISE_RMS * std::numbers::sqrt2, .Frequency = 3100.0, .Offset = 0.0});
        builder.AddCapacitor("Cmid", NOISE, EXP_IN, 10e-6);
        builder.AddCapacitor("CrectE", CRECT_E, 0, CREC_F);
        builder.AddCompander("Uexp", EXP_IN, CRECT_E, VDD, 0, OUT, VREF_E, exp_params);

        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto tr =
            Nodalys::ComputeTransient(*circuit, {.StopTime = 0.080, .TimeStep = 25.0e-6, .MaxStep = 25.0e-6});
        REQUIRE(tr.has_value());
        return ComputeWindowRms(*tr, OUT, VREF_E, 0.060, 0.080);
    };

    const double signal_out_rms = run_pair(SIGNAL_RMS);
    const double noise_only_out_rms = run_pair(0.0);

    const double restoration_error_db = std::abs(DbFromRms(signal_out_rms, SIGNAL_RMS));
    const double noise_reduction_db = -DbFromRms(noise_only_out_rms, NOISE_RMS);
    CAPTURE(signal_out_rms, SIGNAL_RMS, restoration_error_db, noise_only_out_rms, NOISE_RMS, noise_reduction_db);
    CHECK(restoration_error_db < 1.0);
    CHECK(noise_reduction_db > 20.0);
}

TEST_CASE("Compressor rail limiter stays strictly within supply rails on sudden loud attack", "[compander][limiter]") {
    constexpr int IN = 1;
    constexpr int CRECT = 2;
    constexpr int VDD = 3;
    constexpr int OUT = 4;
    constexpr int VREF = 5;
    constexpr int SRC = 6;

    Nodalys::CompanderParameters params;
    params.Mode = Nodalys::CompanderMode::COMPRESSOR;
    params.Headroom = 0.7;

    Nodalys::CircuitBuilder builder(6);
    builder.AddVdc("Vdd", VDD, 0, VDD_VOLTS);
    // Sudden 2 V peak sine hits the uncharged compressor (initial gain ~100 V/V) before CRECT charges
    builder.AddVsine("Vin", SRC, VREF, {.Amplitude = 2.0, .Frequency = AUDIO_FREQ_HZ, .Offset = 0.0});
    builder.AddCapacitor("Cin", SRC, IN, 10e-6);
    builder.AddCapacitor("Crect", CRECT, 0, 2.2e-6);
    builder.AddCompander("U1", IN, CRECT, VDD, 0, OUT, VREF, params);

    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    const auto tr = Nodalys::ComputeTransient(*circuit, {.StopTime = 0.015, .TimeStep = 10.0e-6, .MaxStep = 10.0e-6});
    REQUIRE(tr.has_value());

    const auto &out = tr->NodeVoltages[OUT];
    const auto [min_it, max_it] = std::ranges::minmax_element(out);
    CAPTURE(*min_it, *max_it);
    CHECK(*min_it >= params.Headroom - 0.05);
    CHECK(*max_it <= VDD_VOLTS - params.Headroom + 0.05);
}
