/**
 * @file    ota_linearizing_diode_tests.cpp
 * @brief   Tests for explicit LM13700 linearizing diode bias current (Option A on 6-terminal OTA) across validation,
 *          legacy preservation, stiff vs current-driven regimes, matched-gm THD reduction, supply accounting, AC/tran
 *          operation, KCL, and finite-difference Jacobians.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "devices/audio/ota_device.h"
#include "mna/mna_system.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <nodalys/nodalys.h>
#include <numbers>
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double TWO_PI = 2.0 * std::numbers::pi;
constexpr double SUPPLY_VOLTS = 15.0;
constexpr double LOAD_OHMS = 1.0e3;
constexpr double INPUT_RESISTANCE_OHMS = 100.0e3;
constexpr double GM_PER_AMP = 19.2;
constexpr int HARMONIC_SAMPLES = 128;

/**
 * @struct  HarmonicSummary
 * @brief   Fundamental amplitude and third-harmonic distortion measured across one periodic input sweep.
 */
struct HarmonicSummary {
    double FundamentalAmps = 0.0;
    double H3Decibels = 0.0;
    double ThdPercent = 0.0;
};

Nodalys::OtaParameters MakeLm13700(const double diode_bias_a = 0.0, const bool legacy_linearizing = false) {
    return {
        .TransconductancePerAmp = GM_PER_AMP,
        .BiasPinDrop = 1.2,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = INPUT_RESISTANCE_OHMS,
        .OutputResistance = 50.0e6,
        .Headroom = 1.2,
        .SupplyCurrent = 1.3e-3,
        .BiasPinDropTempco = -4.0e-3,
        .InputCapacitance = 0.0,
        .OutputCapacitance = 0.0,
        .DiodeBiasCurrent = diode_bias_a,
        .LinearizingDiodes = legacy_linearizing,
    };
}

Nodalys::OtaParameters MakeCa3080() {
    return {
        .TransconductancePerAmp = GM_PER_AMP,
        .BiasPinDrop = 0.65,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = INPUT_RESISTANCE_OHMS,
        .OutputResistance = 50.0e6,
        .Headroom = 1.0,
        .SupplyCurrent = 0.8e-3,
        .BiasPinDropTempco = -2.0e-3,
        .InputCapacitance = 0.0,
        .OutputCapacitance = 0.0,
        .DiodeBiasCurrent = 0.0,
        .LinearizingDiodes = false,
    };
}

double FindOpCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

double OpKclSum(const Nodalys::OperatingPointResult &op, const std::string &name) {
    return FindOpCurrent(op, name + ".INP") + FindOpCurrent(op, name + ".INN") + FindOpCurrent(op, name + ".IABC")
         + FindOpCurrent(op, name + ".VDD") + FindOpCurrent(op, name + ".VEE") + FindOpCurrent(op, name + ".OUT");
}

Nodalys::Circuit
BuildBench(const Nodalys::OtaParameters &params, const double i_abc, const double v_in, const double r_source = 0.0) {
    Nodalys::CircuitBuilder builder(7);
    builder.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS);
    builder.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS);
    builder.AddIdc("Ibias", 0, 3, i_abc);
    builder.AddVdc("Vinn", 2, 0, 0.0);
    const int src_node = r_source > 0.0 ? 7 : 1;
    builder.AddVdc("Vinp", src_node, 0, v_in, 1.0, 0.0);
    if (r_source > 0.0) {
        builder.AddResistor("Rs", 7, 1, r_source);
    }
    builder.AddResistor("Rload", 6, 0, LOAD_OHMS);
    builder.AddOta("U1", 1, 2, 3, 4, 5, 6, params);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

HarmonicSummary MeasureHarmonics(const Nodalys::OtaParameters &params,
                                 const double i_abc,
                                 const double r_source,
                                 const double amp_volts) {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-8, .VoltageAbsTol = 1.0e-11};
    std::array<double, HARMONIC_SAMPLES> samples{};
    for (int k = 0; k < HARMONIC_SAMPLES; ++k) {
        const double angle = TWO_PI * (static_cast<double>(k) / static_cast<double>(HARMONIC_SAMPLES));
        const double v_in = amp_volts * std::sin(angle);
        const Nodalys::Circuit circuit = BuildBench(params, i_abc, v_in, r_source);
        const auto op = Nodalys::ComputeOperatingPoint(circuit, options);
        REQUIRE(op.has_value());
        samples[static_cast<std::size_t>(k)] = -FindOpCurrent(*op, "U1.OUT");
    }

    auto bin_amp = [&](const int order) {
        double re = 0.0;
        double im = 0.0;
        for (int k = 0; k < HARMONIC_SAMPLES; ++k) {
            const double angle =
                TWO_PI * static_cast<double>(order) * (static_cast<double>(k) / static_cast<double>(HARMONIC_SAMPLES));
            re += samples[static_cast<std::size_t>(k)] * std::cos(angle);
            im -= samples[static_cast<std::size_t>(k)] * std::sin(angle);
        }
        return 2.0 * std::hypot(re, im) / static_cast<double>(HARMONIC_SAMPLES);
    };

    const double h1 = bin_amp(1);
    const double h3 = bin_amp(3);
    double sum_sq = 0.0;
    for (int order = 2; order <= 7; ++order) {
        const double hk = bin_amp(order);
        sum_sq += hk * hk;
    }
    const double h3_db = 20.0 * std::log10(std::max(h3, 1.0e-18) / std::max(h1, 1.0e-18));
    return {.FundamentalAmps = h1, .H3Decibels = h3_db, .ThdPercent = 100.0 * std::sqrt(sum_sq) / h1};
}

void VerifyJacobianAtState(const Nodalys::OtaParameters &params, const std::vector<double> &x) {
    constexpr int NUM_NODES = 6;
    constexpr double EPS = 1.0e-6;
    Nodalys::OtaDevice ota(0, 1, 2, 3, 4, 5, params);

    Nodalys::MnaSystem sys(NUM_NODES, 0);
    Nodalys::TimeContext dc_time{};
    ota.Stamp(sys, x, dc_time);

    for (int col = 0; col < NUM_NODES; ++col) {
        std::vector<double> x_plus = x;
        std::vector<double> x_minus = x;
        x_plus[static_cast<std::size_t>(col)] += EPS;
        x_minus[static_cast<std::size_t>(col)] -= EPS;

        std::vector<std::complex<double>> unit_ac(NUM_NODES, {0.0, 0.0});
        unit_ac[static_cast<std::size_t>(col)] = {1.0, 0.0};

        std::complex<double> ac_sum{0.0, 0.0};
        for (int row = 0; row < NUM_NODES; ++row) {
            const double fd = (ota.TerminalCurrent(row, x_plus) - ota.TerminalCurrent(row, x_minus)) / (2.0 * EPS);
            const double stamped = sys.Entry(row, col);
            const std::complex<double> ac_entry = ota.AcTerminalCurrent(row, x, unit_ac, TWO_PI * 1.0e3);
            ac_sum += ac_entry;

            const double tol = 1.0e-7 + 1.0e-5 * std::abs(fd);
            CAPTURE(row, col, fd, stamped, ac_entry.real(), ac_entry.imag());
            CHECK_THAT(stamped, WithinAbs(fd, tol));
            CHECK_THAT(ac_entry.real(), WithinAbs(fd, tol));
            CHECK_THAT(ac_entry.imag(), WithinAbs(0.0, 1.0e-12));
        }
        CHECK_THAT(std::abs(ac_sum), WithinAbs(0.0, 1.0e-12));
    }

    double dc_sum = 0.0;
    for (int term = 0; term < NUM_NODES; ++term) {
        dc_sum += ota.TerminalCurrent(term, x);
    }
    CHECK_THAT(dc_sum, WithinAbs(0.0, 1.0e-12));
}

} // namespace

TEST_CASE("OTA compiler rejects invalid DiodeBiasCurrent and incompatible legacy flag",
          "[ota][linearization][diode_bias]") {
    auto expect_err = [](const Nodalys::OtaParameters &params, const std::string &substr) {
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS);
        builder.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS);
        builder.AddOta("Ubad", 1, 2, 3, 4, 5, 6, params);
        const auto circuit = builder.Build();
        REQUIRE_FALSE(circuit.has_value());
        CHECK_THAT(circuit.error(), ContainsSubstring(substr));
    };

    expect_err(MakeLm13700(-1.0e-6), "diode bias current");
    expect_err(MakeLm13700(1.5e-3), "diode bias current");
    expect_err(MakeLm13700(std::numeric_limits<double>::quiet_NaN()), "diode bias current");
    expect_err(MakeLm13700(500.0e-6, true), "cannot combine");
}

TEST_CASE("OTA explicit diode bias reproduces legacy zero-bias, stiff collapse, and supply KCL",
          "[ota][linearization][diode_bias]") {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-8, .VoltageAbsTol = 1.0e-10};

    // CA3080 remains completely unaffected with DiodeBiasCurrent = 0.
    const Nodalys::Circuit ca = BuildBench(MakeCa3080(), 100.0e-6, 0.010);
    const auto op_ca = Nodalys::ComputeOperatingPoint(ca, options);
    REQUIRE(op_ca.has_value());
    CHECK_THAT(OpKclSum(*op_ca, "U1"), WithinAbs(0.0, 1.0e-12));

    // Stiff voltage drive (Rs = 0) with I_D = 500 uA collapses back to raw tanh output current.
    const Nodalys::Circuit raw = BuildBench(MakeLm13700(0.0, false), 100.0e-6, 0.020, 0.0);
    const Nodalys::Circuit stiff = BuildBench(MakeLm13700(500.0e-6, false), 100.0e-6, 0.020, 0.0);
    const auto op_raw = Nodalys::ComputeOperatingPoint(raw, options);
    const auto op_stiff = Nodalys::ComputeOperatingPoint(stiff, options);
    REQUIRE(op_raw.has_value());
    REQUIRE(op_stiff.has_value());
    CHECK_THAT(FindOpCurrent(*op_stiff, "U1.OUT"), WithinRel(FindOpCurrent(*op_raw, "U1.OUT"), 1.0e-6));
    CHECK_THAT(OpKclSum(*op_stiff, "U1"), WithinAbs(0.0, 1.0e-12));

    // Supply current increases by 2 * I_D (1.0 mA for I_D = 500 uA).
    CHECK_THAT(FindOpCurrent(*op_stiff, "U1.VDD") - FindOpCurrent(*op_raw, "U1.VDD"), WithinAbs(1.0e-3, 1.0e-6));

    // Small-signal input impedance matches r_d || R_in where r_d = 1 / (k_gm * I_D).
    const double expected_rd = 1.0 / (GM_PER_AMP * 500.0e-6);
    const double expected_rin_eff = 1.0 / (1.0 / expected_rd + 1.0 / INPUT_RESISTANCE_OHMS);
    const Nodalys::Circuit ac_bench = BuildBench(MakeLm13700(500.0e-6, false), 100.0e-6, 0.0, 0.0);
    const auto ac = Nodalys::ComputeACSweep(ac_bench,
                                            {.StartFrequency = 1000.0, .StopFrequency = 1000.0, .PointsPerDecade = 1},
                                            options);
    REQUIRE(ac.has_value());
    double i_in_mag = 0.0;
    for (std::size_t i = 0; i < ac->CurrentMagnitudesDecibels.size(); ++i) {
        if (ac->CurrentMagnitudesDecibels[i].Name == "U1.INP") {
            i_in_mag = std::pow(10.0, ac->CurrentMagnitudesDecibels[i].Values[0] / 20.0);
            break;
        }
    }
    REQUIRE(i_in_mag > 0.0);
    CHECK_THAT(1.0 / i_in_mag, WithinRel(expected_rin_eff, 1.0e-3));
}

TEST_CASE("OTA explicit diode bias reduces H3 at matched gm and matches analytic Jacobians",
          "[ota][linearization][diode_bias]") {
    constexpr double I_ABC = 100.0e-6;
    constexpr double I_D = 500.0e-6;
    const double r_d = 1.0 / (GM_PER_AMP * I_D);
    // Match compact /3 small-signal transconductance: Rs = 3/(19.2*I_D) - r_d.
    const double r_s_match = 3.0 / (GM_PER_AMP * I_D) - r_d;

    const HarmonicSummary compact_h = MeasureHarmonics(MakeLm13700(0.0, true), I_ABC, 0.0, 0.010);
    const HarmonicSummary bridge_h = MeasureHarmonics(MakeLm13700(I_D, false), I_ABC, r_s_match, 0.010);
    CAPTURE(compact_h.FundamentalAmps,
            bridge_h.FundamentalAmps,
            compact_h.H3Decibels,
            bridge_h.H3Decibels,
            compact_h.ThdPercent,
            bridge_h.ThdPercent);
    CHECK_THAT(bridge_h.FundamentalAmps, WithinRel(compact_h.FundamentalAmps, 0.02));
    // Translinear diode degeneration cancels the cubic term, reducing small-signal H3 by ~9.5 dB.
    CHECK(bridge_h.H3Decibels < compact_h.H3Decibels - 8.0);
    CHECK(bridge_h.ThdPercent < compact_h.ThdPercent);

    VerifyJacobianAtState(MakeLm13700(500.0e-6, false), {0.02, -0.01, 1.35, 15.0, -15.0, 1.0});
    VerifyJacobianAtState(MakeLm13700(1000.0e-6, false), {0.08, 0.0, 1.25, 9.0, 0.0, 4.5});
    // Exercise active supply turn-on gate derivative (InputGmSup).
    VerifyJacobianAtState(MakeLm13700(500.0e-6, false), {0.05, 0.0, 0.40, 0.6, 0.0, 0.3});
}

TEST_CASE("OTA explicit diode bias runs cleanly in transient analysis", "[ota][linearization][diode_bias]") {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-9};
    Nodalys::CircuitBuilder builder(7);
    builder.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS);
    builder.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS);
    builder.AddIdc("Ibias", 0, 3, 100.0e-6);
    builder.AddVdc("Vinn", 2, 0, 0.0);
    builder.AddVsine("Vinp", 7, 0, {.Amplitude = 0.05, .Frequency = 1000.0, .Offset = 0.0}, 1.0, 0.0);
    builder.AddResistor("Rs", 7, 1, 1000.0);
    builder.AddResistor("Rload", 6, 0, 10.0e3);
    builder.AddOta("U1", 1, 2, 3, 4, 5, 6, MakeLm13700(500.0e-6, false));
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto tran = Nodalys::ComputeTransient(*circuit,
                                                {.StopTime = 2.0e-3,
                                                 .TimeStep = 20.0e-6,
                                                 .MaxStep = 20.0e-6,
                                                 .UseInitialConditions = false,
                                                 .Method = Nodalys::IntegrationMethod::TRAPEZOIDAL},
                                                false,
                                                {},
                                                options);
    REQUIRE(tran.has_value());
    CHECK(tran->Times.size() > 50);
    double peak = 0.0;
    for (const double v : tran->NodeVoltages[6]) {
        CHECK(std::isfinite(v));
        peak = std::max(peak, std::abs(v));
    }
    // Expected small-signal gain: Iabc/Id * Rload / (Rs + rd) ~ 0.181 mA/V * 10 kOhm * 0.05 V = 0.0905 V.
    CHECK_THAT(peak, WithinRel(0.0905, 0.05));
}
