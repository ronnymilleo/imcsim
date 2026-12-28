/**
 * @file    ota_tests.cpp
 * @brief   Tests for the smooth differentiable operational transconductance amplifier (LM13700 / CA3080 / CA3094)
 *          device across validation, small-signal DC/AC transconductance, tanh saturation, linearizing diodes, rail
 *          headroom clamping, exact 6-terminal KCL, finite-difference Jacobian verification, and single/split supply
 *          operation.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "devices/audio/ota_device.h"
#include "mna/mna_system.h"
#include <algorithm>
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

Nodalys::OtaParameters MakeLm13700Parameters(const bool linearizing_diodes = false) {
    return {
        .TransconductancePerAmp = 19.2,
        .BiasPinDrop = 1.2,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = 100.0e3,
        .OutputResistance = 50.0e6,
        .Headroom = 1.2,
        .SupplyCurrent = 1.3e-3,
        .LinearizingDiodes = linearizing_diodes,
    };
}

double CheckKclSum(const Nodalys::OperatingPointResult &op, const std::string &name) {
    return FindCurrent(op, name + ".INP") + FindCurrent(op, name + ".INN") + FindCurrent(op, name + ".IABC")
         + FindCurrent(op, name + ".VDD") + FindCurrent(op, name + ".VEE") + FindCurrent(op, name + ".OUT");
}

void VerifyJacobianAtState(const Nodalys::OtaParameters &params, const std::vector<double> &x) {
    constexpr int NUM_NODES = 6;
    constexpr double EPS = 1.0e-6;
    Nodalys::OtaDevice ota(0, 1, 2, 3, 4, 5, params);

    Nodalys::MnaSystem sys(NUM_NODES, 0);
    Nodalys::TimeContext dc_time{};
    ota.Stamp(sys, x, dc_time);

    // Check DC Jacobian columns via central finite differences of TerminalCurrent
    for (int col = 0; col < NUM_NODES; ++col) {
        std::vector<double> x_plus = x;
        std::vector<double> x_minus = x;
        x_plus[static_cast<std::size_t>(col)] += EPS;
        x_minus[static_cast<std::size_t>(col)] -= EPS;

        std::vector<std::complex<double>> unit_ac(NUM_NODES, {0.0, 0.0});
        unit_ac[static_cast<std::size_t>(col)] = {1.0, 0.0};

        std::complex<double> ac_sum{0.0, 0.0};
        for (int row = 0; row < NUM_NODES; ++row) {
            const double i_plus = ota.TerminalCurrent(row, x_plus);
            const double i_minus = ota.TerminalCurrent(row, x_minus);
            const double fd = (i_plus - i_minus) / (2.0 * EPS);
            const double stamped = sys.Entry(row, col);
            const std::complex<double> ac_entry = ota.AcTerminalCurrent(row, x, unit_ac, 2.0 * std::numbers::pi * 1e3);
            ac_sum += ac_entry;

            const double tol = 1.0e-7 + 1.0e-5 * std::abs(fd);
            CAPTURE(row, col, fd, stamped, ac_entry.real(), ac_entry.imag());
            CHECK_THAT(stamped, WithinAbs(fd, tol));
            CHECK_THAT(ac_entry.real(), WithinAbs(fd, tol));
            CHECK_THAT(ac_entry.imag(), WithinAbs(0.0, 1.0e-12));
        }
        CHECK_THAT(std::abs(ac_sum), WithinAbs(0.0, 1.0e-12));
    }

    // Check exact KCL on raw TerminalCurrent
    double dc_sum = 0.0;
    for (int term = 0; term < NUM_NODES; ++term) {
        dc_sum += ota.TerminalCurrent(term, x);
    }
    CHECK_THAT(dc_sum, WithinAbs(0.0, 1.0e-12));
}

} // namespace

TEST_CASE("OTA compiler rejects out-of-range parameters", "[ota][validation]") {
    auto expect_error = [](const Nodalys::OtaParameters &params, const std::string &expected) {
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", 4, 0, 15.0);
        builder.AddVdc("Vee", 5, 0, -15.0);
        builder.AddOta("Ubad", 1, 2, 3, 4, 5, 6, params);
        const auto circuit = builder.Build();
        REQUIRE_FALSE(circuit.has_value());
        CHECK_THAT(circuit.error(), ContainsSubstring(expected));
    };

    Nodalys::OtaParameters bad = MakeLm13700Parameters();
    bad.TransconductancePerAmp = 0.0;
    expect_error(bad, "transconductance");

    bad = MakeLm13700Parameters();
    bad.BiasPinResistance = -1.0;
    expect_error(bad, "resistances");

    bad = MakeLm13700Parameters();
    bad.MaxBiasCurrent = 0.0;
    expect_error(bad, "max bias current");

    bad = MakeLm13700Parameters();
    bad.InputResistance = std::numeric_limits<double>::infinity();
    expect_error(bad, "resistances");

    bad = MakeLm13700Parameters();
    bad.OutputResistance = 0.0;
    expect_error(bad, "resistances");

    bad = MakeLm13700Parameters();
    bad.BiasPinDrop = -0.1;
    expect_error(bad, "bias pin drop");

    bad = MakeLm13700Parameters();
    bad.Headroom = -0.5;
    expect_error(bad, "headroom");

    bad = MakeLm13700Parameters();
    bad.SupplyCurrent = -1.0e-3;
    expect_error(bad, "supply current");
}

TEST_CASE("OTA small-signal DC and AC transconductance matches gm = 19.2 * I_abc across bias currents", "[ota][gm]") {
    constexpr int INP = 1;
    constexpr int INN = 2;
    constexpr int IABC = 3;
    constexpr int VDD = 4;
    constexpr int VEE = 5;
    constexpr int OUT = 6;
    constexpr double RLOAD = 10.0e3;
    constexpr double VD_SMALL = 1.0e-3;

    const Nodalys::OtaParameters params = MakeLm13700Parameters(false);

    // Current-source driven I_ABC across multiple currents on split +/-15 V supplies
    for (const double i_abc : {50.0e-6, 200.0e-6, 1.0e-3}) {
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", VDD, 0, 15.0);
        builder.AddVdc("Vee", VEE, 0, -15.0);
        builder.AddIdc("Ibias", 0, IABC, i_abc);
        builder.AddVdc("Vin", INP, 0, VD_SMALL, 1.0, 0.0);
        builder.AddVdc("Vinn", INN, 0, 0.0);
        builder.AddResistor("Rload", OUT, 0, RLOAD);
        builder.AddOta("U1", INP, INN, IABC, VDD, VEE, OUT, params);
        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        // Tighter RelTol prevents early stop on the 25.85 mV bias-pin knee sitting on a -15 V rail.
        const Nodalys::ConvergenceOptions tight{.RelTol = 1.0e-6};
        const auto op = Nodalys::ComputeOperatingPoint(*circuit, tight);
        if (!op.has_value()) {
            FAIL("OP failed: " << op.error());
        }
        const double expected_gm = params.TransconductancePerAmp * i_abc;
        const double measured_dc_gm = (op->NodeVoltages[OUT] / RLOAD) / VD_SMALL;
        CAPTURE(i_abc, expected_gm, measured_dc_gm);
        CHECK_THAT(measured_dc_gm, WithinRel(expected_gm, 0.01));
        CHECK_THAT(FindCurrent(*op, "U1.IABC"), WithinRel(i_abc, 1.0e-4));
        CHECK_THAT(CheckKclSum(*op, "U1"), WithinAbs(0.0, 1.0e-12));

        const auto ac =
            Nodalys::ComputeACSweep(*circuit,
                                    {.StartFrequency = 1000.0, .StopFrequency = 1000.0, .PointsPerDecade = 1},
                                    tight);
        REQUIRE(ac.has_value());
        const double out_mag = std::pow(10.0, ac->NodeMagnitudesDecibels[OUT][0] / 20.0);
        const double measured_ac_gm = out_mag / RLOAD;
        CHECK_THAT(measured_ac_gm, WithinRel(expected_gm, 0.005));

        const std::complex<double> ac_sum = FindAcCurrent(*ac, "U1.INP") + FindAcCurrent(*ac, "U1.INN")
                                          + FindAcCurrent(*ac, "U1.IABC") + FindAcCurrent(*ac, "U1.VDD")
                                          + FindAcCurrent(*ac, "U1.VEE") + FindAcCurrent(*ac, "U1.OUT");
        CHECK_THAT(std::abs(ac_sum), WithinAbs(0.0, 1.0e-12));
    }

    // Resistor-driven I_ABC from +15 V VDD to I_ABC (LM13700 V_bias ~ 1.2 V above -15 V VEE)
    {
        constexpr double R_BIAS = 28.8e3;
        const double expected_iabc = (15.0 - (-15.0 + params.BiasPinDrop)) / (R_BIAS + params.BiasPinResistance);
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", VDD, 0, 15.0);
        builder.AddVdc("Vee", VEE, 0, -15.0);
        builder.AddResistor("Rbias", VDD, IABC, R_BIAS);
        builder.AddVdc("Vin", INP, 0, VD_SMALL, 1.0, 0.0);
        builder.AddVdc("Vinn", INN, 0, 0.0);
        builder.AddResistor("Rload", OUT, 0, RLOAD);
        builder.AddOta("U1", INP, INN, IABC, VDD, VEE, OUT, params);
        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        if (!op.has_value()) {
            FAIL("OP failed: " << op.error());
        }
        const double measured_iabc = FindCurrent(*op, "U1.IABC");
        CHECK_THAT(measured_iabc, WithinRel(expected_iabc, 0.02));
        const double measured_dc_gm = (op->NodeVoltages[OUT] / RLOAD) / VD_SMALL;
        CHECK_THAT(measured_dc_gm, WithinRel(params.TransconductancePerAmp * measured_iabc, 0.01));
        CHECK_THAT(CheckKclSum(*op, "U1"), WithinAbs(0.0, 1.0e-12));
    }
}

TEST_CASE("OTA follows tanh saturation and linearizing diodes widen linear range by ~3x", "[ota][saturation]") {
    constexpr int INP = 1;
    constexpr int INN = 2;
    constexpr int IABC = 3;
    constexpr int VDD = 4;
    constexpr int VEE = 5;
    constexpr int OUT = 6;
    constexpr double I_BIAS = 500.0e-6;
    constexpr double RLOAD = 1.0e3;

    auto run_vd = [&](const bool with_diodes, const double vd) {
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", VDD, 0, 15.0);
        builder.AddVdc("Vee", VEE, 0, -15.0);
        builder.AddIdc("Ibias", 0, IABC, I_BIAS);
        builder.AddVdc("Vin", INP, 0, vd);
        builder.AddVdc("Vinn", INN, 0, 0.0);
        builder.AddResistor("Rload", OUT, 0, RLOAD);
        builder.AddOta("U1", INP, INN, IABC, VDD, VEE, OUT, MakeLm13700Parameters(with_diodes));
        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        if (!op.has_value()) {
            FAIL("OP failed: " << op.error());
        }
        return -FindCurrent(*op, "U1.OUT");
    };

    // Large differential input saturates output current to +/- I_ABC
    CHECK_THAT(run_vd(false, 1.0), WithinRel(I_BIAS, 1.0e-3));
    CHECK_THAT(run_vd(false, -1.0), WithinRel(-I_BIAS, 1.0e-3));

    // At Vd = 1 / 19.2 (~52.1 mV), raw OTA reaches I_ABC * tanh(1); linearized OTA reaches the same fraction at 3x Vd
    const double vd_unit = 1.0 / 19.2;
    const double expected_tanh1 = I_BIAS * std::tanh(1.0);
    CHECK_THAT(run_vd(false, vd_unit), WithinRel(expected_tanh1, 0.01));
    CHECK_THAT(run_vd(true, 3.0 * vd_unit), WithinRel(expected_tanh1, 0.01));

    // Small-signal slope with linearizing diodes is reduced by 3x
    const double i_small_raw = run_vd(false, 1.0e-3);
    const double i_small_lin = run_vd(true, 1.0e-3);
    CHECK_THAT(i_small_raw / i_small_lin, WithinRel(3.0, 0.01));
}

TEST_CASE("OTA rail headroom clamps output within [VEE + Headroom, VDD - Headroom] on single and split supplies",
          "[ota][clamp]") {
    constexpr int INP = 1;
    constexpr int INN = 2;
    constexpr int IABC = 3;
    constexpr int VDD = 4;
    constexpr int VEE = 5;
    constexpr int OUT = 6;

    const Nodalys::OtaParameters params = MakeLm13700Parameters(false);

    auto run_clamped = [&](const double vdd, const double vee, const double vd) {
        const double mid = 0.5 * (vdd + vee);
        constexpr int MID = 7;
        Nodalys::CircuitBuilder builder(7);
        builder.AddVdc("Vdd", VDD, 0, vdd);
        builder.AddVdc("Vee", VEE, 0, vee);
        builder.AddVdc("Vmid", MID, 0, mid);
        builder.AddIdc("Ibias", 0, IABC, 1.0e-3);
        builder.AddVdc("Vin", INP, 0, mid + vd);
        builder.AddVdc("Vinn", INN, 0, mid);
        builder.AddResistor("Rload", OUT, MID, 100.0e3);
        builder.AddOta("U1", INP, INN, IABC, VDD, VEE, OUT, params);
        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        if (!op.has_value()) {
            FAIL("OP failed: " << op.error());
        }
        CHECK_THAT(CheckKclSum(*op, "U1"), WithinAbs(0.0, 1.0e-12));
        return op->NodeVoltages[OUT];
    };

    // Split supply (+15 V / -15 V)
    const double v_hi_split = run_clamped(15.0, -15.0, 1.0);
    const double v_lo_split = run_clamped(15.0, -15.0, -1.0);
    CHECK_THAT(v_hi_split, WithinAbs(15.0 - params.Headroom, 0.15));
    CHECK_THAT(v_lo_split, WithinAbs(-15.0 + params.Headroom, 0.15));

    // Single supply (9 V / 0 V)
    const double v_hi_single = run_clamped(9.0, 0.0, 1.0);
    const double v_lo_single = run_clamped(9.0, 0.0, -1.0);
    CHECK_THAT(v_hi_single, WithinAbs(9.0 - params.Headroom, 0.15));
    CHECK_THAT(v_lo_single, WithinAbs(0.0 + params.Headroom, 0.15));

    // Single supply mid-bias linear operation
    const double v_mid_single = run_clamped(9.0, 0.0, 0.0);
    CHECK_THAT(v_mid_single, WithinAbs(4.5, 1.0e-6));
}

TEST_CASE("OTA analytic DC and AC Jacobians match central finite differences across operating regions",
          "[ota][jacobian]") {
    const Nodalys::OtaParameters raw = MakeLm13700Parameters(false);
    const Nodalys::OtaParameters lin = MakeLm13700Parameters(true);

    // Linear region (split supply)
    VerifyJacobianAtState(raw, {0.01, 0.0, -13.75, 15.0, -15.0, 0.5});
    // Linearizing diodes enabled
    VerifyJacobianAtState(lin, {0.08, -0.02, -13.70, 15.0, -15.0, -2.0});
    // Positive differential saturation + upper rail clamp active
    VerifyJacobianAtState(raw, {0.5, 0.0, -13.72, 15.0, -15.0, 13.75});
    // Negative differential saturation + lower rail clamp active
    VerifyJacobianAtState(raw, {-0.4, 0.1, -13.72, 15.0, -15.0, -13.75});
    // Bias saturation knee (> 0.9 * MaxBiasCurrent) on single supply
    VerifyJacobianAtState(raw, {0.02, 0.01, 1.39, 9.0, 0.0, 4.5});
}
