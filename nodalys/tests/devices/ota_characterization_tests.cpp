/**
 * @file    ota_characterization_tests.cpp
 * @brief   Characterization tests separating OTA device transfer, finite output resistance, bias-pin vs active
 *          current behavior, supply-knee gating, and identical external bias networks on a 9 V single supply.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "devices/audio/ota_device.h"
#include <array>
#include <cmath>
#include <cstddef>
#include <nodalys/nodalys.h>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double SINGLE_SUPPLY_VOLTS = 9.0;
constexpr double MIDRAIL_VOLTS = 4.5;
constexpr double SMALL_SIGNAL_VD_VOLTS = 1.0e-3;
constexpr double LARGE_SIGNAL_VD_VOLTS = 1.0;
constexpr double SUPPLY_KNEE_VOLTS = 0.5;
constexpr double BIAS_KNEE_VOLTS = 0.02585;
constexpr double BIAS_LEAK_CONDUCTANCE = 1.0e-12;
constexpr double BIAS_SAT_LINEAR_FRACTION = 0.90;
constexpr double BIAS_SAT_WIDTH_FRACTION = 0.10;
constexpr double LINEARIZING_DIODE_FACTOR = 3.0;

constexpr std::array<double, 3> CHARACTERIZATION_BIAS_AMPS = {10.0e-6, 100.0e-6, 500.0e-6};

/**
 * @struct  OtaCase
 * @brief   Named OTA parameter preset evaluated across characterization sweeps.
 */
struct OtaCase {
    const char *Label;
    Nodalys::OtaParameters Params;
};

/**
 * @struct  CircuitNodes
 * @brief   Named node indices for the six-terminal single-supply OTA test bench.
 */
struct CircuitNodes {
    static constexpr int INP = 1;
    static constexpr int INN = 2;
    static constexpr int IABC = 3;
    static constexpr int VDD = 4;
    static constexpr int VEE = 5;
    static constexpr int OUT = 6;
};

/**
 * @brief   Returns catalog parameters matching the built-in CA3080 preset.
 */
Nodalys::OtaParameters MakeCa3080Parameters(const bool linearizing_diodes = false) {
    return {
        .TransconductancePerAmp = 19.2,
        .BiasPinDrop = 0.65,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = 100.0e3,
        .OutputResistance = 50.0e6,
        .Headroom = 1.0,
        .SupplyCurrent = 0.8e-3,
        .LinearizingDiodes = linearizing_diodes,
    };
}

/**
 * @brief   Returns catalog parameters matching the built-in LM13700 preset.
 */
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

double FindCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

double SumSixTerminalKcl(const Nodalys::OperatingPointResult &op, const std::string &name) {
    return FindCurrent(op, name + ".INP") + FindCurrent(op, name + ".INN") + FindCurrent(op, name + ".IABC")
         + FindCurrent(op, name + ".VDD") + FindCurrent(op, name + ".VEE") + FindCurrent(op, name + ".OUT");
}

double ComputeSoftplus(const double u, const double width) {
    const double z = u / width;
    if (z > 0.0) {
        return u + width * std::log1p(std::exp(-z));
    }
    return width * std::log1p(std::exp(z));
}

double ComputeBiasSaturation(const double i_pin_pos, const double i_max) {
    const double knee = BIAS_SAT_LINEAR_FRACTION * i_max;
    if (i_pin_pos <= knee) {
        return i_pin_pos;
    }
    const double span = BIAS_SAT_WIDTH_FRACTION * i_max;
    return knee + span * std::tanh((i_pin_pos - knee) / span);
}

double ComputeExpectedPinCurrent(const double v_bias, const Nodalys::OtaParameters &params) {
    const double i_pin_pos = ComputeSoftplus(v_bias - params.BiasPinDrop, BIAS_KNEE_VOLTS) / params.BiasPinResistance;
    return i_pin_pos + BIAS_LEAK_CONDUCTANCE * v_bias;
}

double ComputeExpectedActiveCurrent(const double v_sup, const double v_bias, const Nodalys::OtaParameters &params) {
    const double supply_gate = v_sup > 0.0 ? std::tanh(v_sup / SUPPLY_KNEE_VOLTS) : 0.0;
    const double i_pin_pos = ComputeSoftplus(v_bias - params.BiasPinDrop, BIAS_KNEE_VOLTS) / params.BiasPinResistance;
    return supply_gate * ComputeBiasSaturation(i_pin_pos, params.MaxBiasCurrent);
}

Nodalys::OperatingPointResult SolveHeldOutputOp(const Nodalys::OtaParameters &params,
                                                const double vdd,
                                                const double v_out,
                                                const double v_d,
                                                const double i_bias) {
    Nodalys::CircuitBuilder builder(6);
    builder.AddVdc("Vdd", CircuitNodes::VDD, 0, vdd);
    builder.AddVdc("Vee", CircuitNodes::VEE, 0, 0.0);
    builder.AddIdc("Ibias", 0, CircuitNodes::IABC, i_bias);
    builder.AddVdc("Vinp", CircuitNodes::INP, 0, 0.5 * vdd + v_d);
    builder.AddVdc("Vinn", CircuitNodes::INN, 0, 0.5 * vdd);
    builder.AddVdc("Vout", CircuitNodes::OUT, 0, v_out);
    builder.AddOta("U1",
                   CircuitNodes::INP,
                   CircuitNodes::INN,
                   CircuitNodes::IABC,
                   CircuitNodes::VDD,
                   CircuitNodes::VEE,
                   CircuitNodes::OUT,
                   params);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-7};
    const auto op = Nodalys::ComputeOperatingPoint(*circuit, options);
    if (!op.has_value()) {
        FAIL("Operating point failed: " << op.error());
    }
    return *op;
}

} // namespace

TEST_CASE("OTA 9 V midrail transfer separates device gm, saturation, linearization, and KCL",
          "[ota][characterization]") {
    const std::array cases = {
        OtaCase{.Label = "CA3080 (raw)", .Params = MakeCa3080Parameters(false)},
        OtaCase{.Label = "CA3080 (linearized)", .Params = MakeCa3080Parameters(true)},
        OtaCase{.Label = "LM13700 (raw)", .Params = MakeLm13700Parameters(false)},
        OtaCase{.Label = "LM13700 (linearized)", .Params = MakeLm13700Parameters(true)},
    };

    for (const OtaCase &entry : cases) {
        const double factor = entry.Params.LinearizingDiodes ? LINEARIZING_DIODE_FACTOR : 1.0;
        const double expected_gm_per_amp = entry.Params.TransconductancePerAmp / factor;

        for (const double i_bias : CHARACTERIZATION_BIAS_AMPS) {
            const Nodalys::OperatingPointResult op_zero =
                SolveHeldOutputOp(entry.Params, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, 0.0, i_bias);
            const Nodalys::OperatingPointResult op_small =
                SolveHeldOutputOp(entry.Params, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, SMALL_SIGNAL_VD_VOLTS, i_bias);
            const Nodalys::OperatingPointResult op_pos_sat =
                SolveHeldOutputOp(entry.Params, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, LARGE_SIGNAL_VD_VOLTS, i_bias);
            const Nodalys::OperatingPointResult op_neg_sat =
                SolveHeldOutputOp(entry.Params, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, -LARGE_SIGNAL_VD_VOLTS, i_bias);

            const double i_active = ComputeExpectedActiveCurrent(SINGLE_SUPPLY_VOLTS,
                                                                 op_zero.NodeVoltages[CircuitNodes::IABC],
                                                                 entry.Params);
            const double expected_i_out_small = i_active * std::tanh(expected_gm_per_amp * SMALL_SIGNAL_VD_VOLTS);
            // At midrail, the symmetric rail-referenced output-resistance branches cancel exactly.
            const double measured_i_out_zero = -FindCurrent(op_zero, "U1.OUT");
            const double measured_i_out_small = -FindCurrent(op_small, "U1.OUT");
            const double measured_i_out_pos = -FindCurrent(op_pos_sat, "U1.OUT");
            const double measured_i_out_neg = -FindCurrent(op_neg_sat, "U1.OUT");

            CAPTURE(entry.Label, i_bias, i_active);
            CHECK_THAT(measured_i_out_zero, WithinAbs(0.0, 1.0e-12));
            CHECK_THAT(measured_i_out_small / SMALL_SIGNAL_VD_VOLTS,
                       WithinRel(expected_i_out_small / SMALL_SIGNAL_VD_VOLTS, 1.0e-4));
            CHECK_THAT(measured_i_out_pos, WithinRel(i_active, 1.0e-4));
            CHECK_THAT(measured_i_out_neg, WithinRel(-i_active, 1.0e-4));
            CHECK_THAT(FindCurrent(op_zero, "U1.IABC"), WithinRel(i_bias, 1.0e-6));
            CHECK_THAT(SumSixTerminalKcl(op_zero, "U1"), WithinAbs(0.0, 1.0e-12));
            CHECK_THAT(SumSixTerminalKcl(op_small, "U1"), WithinAbs(0.0, 1.0e-12));
            CHECK_THAT(SumSixTerminalKcl(op_pos_sat, "U1"), WithinAbs(0.0, 1.0e-12));
            CHECK_THAT(SumSixTerminalKcl(op_neg_sat, "U1"), WithinAbs(0.0, 1.0e-12));
        }
    }

    // Verify 3x wider linear range, 1/3 small-signal slope, and preserved saturation current for LM13700.
    constexpr double TEST_BIAS = 100.0e-6;
    const double vd_unit = 1.0 / 19.2;
    const Nodalys::OtaParameters raw = MakeLm13700Parameters(false);
    const Nodalys::OtaParameters lin = MakeLm13700Parameters(true);

    const double i_raw_small =
        -FindCurrent(SolveHeldOutputOp(raw, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, SMALL_SIGNAL_VD_VOLTS, TEST_BIAS),
                     "U1.OUT");
    const double i_lin_small =
        -FindCurrent(SolveHeldOutputOp(lin, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, SMALL_SIGNAL_VD_VOLTS, TEST_BIAS),
                     "U1.OUT");
    CHECK_THAT(i_raw_small / i_lin_small, WithinRel(LINEARIZING_DIODE_FACTOR, 1.0e-3));

    const double i_raw_unit =
        -FindCurrent(SolveHeldOutputOp(raw, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, vd_unit, TEST_BIAS), "U1.OUT");
    const double i_lin_3x =
        -FindCurrent(SolveHeldOutputOp(lin, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, 3.0 * vd_unit, TEST_BIAS), "U1.OUT");
    CHECK_THAT(i_lin_3x, WithinRel(i_raw_unit, 1.0e-4));

    const double i_raw_sat =
        -FindCurrent(SolveHeldOutputOp(raw, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, LARGE_SIGNAL_VD_VOLTS, TEST_BIAS),
                     "U1.OUT");
    const double i_lin_sat =
        -FindCurrent(SolveHeldOutputOp(lin, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, LARGE_SIGNAL_VD_VOLTS, TEST_BIAS),
                     "U1.OUT");
    CHECK_THAT(i_lin_sat, WithinRel(i_raw_sat, 1.0e-4));
}

TEST_CASE("OTA finite output resistance splits symmetrically to VDD and VEE", "[ota][characterization][rout]") {
    constexpr double I_BIAS = 100.0e-6;
    constexpr double V_OUT_LOW = 2.5;
    constexpr double V_OUT_HIGH = 6.5;

    for (const Nodalys::OtaParameters &params : {MakeCa3080Parameters(false), MakeLm13700Parameters(false)}) {
        const Nodalys::OperatingPointResult op_mid =
            SolveHeldOutputOp(params, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, 0.0, I_BIAS);
        const Nodalys::OperatingPointResult op_low =
            SolveHeldOutputOp(params, SINGLE_SUPPLY_VOLTS, V_OUT_LOW, 0.0, I_BIAS);
        const Nodalys::OperatingPointResult op_high =
            SolveHeldOutputOp(params, SINGLE_SUPPLY_VOLTS, V_OUT_HIGH, 0.0, I_BIAS);

        const double half_g = 0.5 / params.OutputResistance;
        const auto expected_out_current = [&](const double v_out) {
            // Exact passive rail-referenced output current entering OUT when Vd = 0.
            return half_g * (v_out - SINGLE_SUPPLY_VOLTS) + half_g * v_out;
        };

        const double i_mid = FindCurrent(op_mid, "U1.OUT");
        const double i_low = FindCurrent(op_low, "U1.OUT");
        const double i_high = FindCurrent(op_high, "U1.OUT");

        CHECK_THAT(i_mid, WithinAbs(0.0, 1.0e-12));
        CHECK_THAT(i_low, WithinRel(expected_out_current(V_OUT_LOW), 1.0e-6));
        CHECK_THAT(i_high, WithinRel(expected_out_current(V_OUT_HIGH), 1.0e-6));
        CHECK_THAT((i_high - i_low) / (V_OUT_HIGH - V_OUT_LOW), WithinRel(1.0 / params.OutputResistance, 1.0e-6));
        CHECK_THAT(SumSixTerminalKcl(op_low, "U1"), WithinAbs(0.0, 1.0e-12));
        CHECK_THAT(SumSixTerminalKcl(op_high, "U1"), WithinAbs(0.0, 1.0e-12));
    }
}

TEST_CASE("OTA distinguishes unclamped I_ABC pin current from saturated and supply-gated active current",
          "[ota][characterization][bias]") {
    const Nodalys::OtaParameters ca3080 = MakeCa3080Parameters(false);

    // Above 0.9 * MaxBiasCurrent, pin current continues past MaxBiasCurrent while active current saturates smoothly.
    constexpr double OVERDRIVE_BIAS_AMPS = 2.5e-3;
    const Nodalys::OperatingPointResult op_sat =
        SolveHeldOutputOp(ca3080, SINGLE_SUPPLY_VOLTS, MIDRAIL_VOLTS, LARGE_SIGNAL_VD_VOLTS, OVERDRIVE_BIAS_AMPS);
    const double v_bias_sat = op_sat.NodeVoltages[CircuitNodes::IABC];
    const double i_pin_sat = FindCurrent(op_sat, "U1.IABC");
    const double i_active_sat = ComputeExpectedActiveCurrent(SINGLE_SUPPLY_VOLTS, v_bias_sat, ca3080);

    CHECK_THAT(i_pin_sat, WithinRel(ComputeExpectedPinCurrent(v_bias_sat, ca3080), 1.0e-6));
    CHECK(i_pin_sat > ca3080.MaxBiasCurrent);
    CHECK(i_active_sat < ca3080.MaxBiasCurrent);
    CHECK(i_active_sat > BIAS_SAT_LINEAR_FRACTION * ca3080.MaxBiasCurrent);
    CHECK_THAT(-FindCurrent(op_sat, "U1.OUT"), WithinRel(i_active_sat, 1.0e-4));

    // At V_sup = SUPPLY_KNEE_VOLTS, bias pin current remains unclamped while supply_gate = tanh(1) scales I_active
    // and quiescent supply current.
    constexpr double LOW_TEST_BIAS = 100.0e-6;
    const double expected_gate = std::tanh(1.0);
    const Nodalys::OperatingPointResult op_low_sup =
        SolveHeldOutputOp(ca3080, SUPPLY_KNEE_VOLTS, 0.5 * SUPPLY_KNEE_VOLTS, LARGE_SIGNAL_VD_VOLTS, LOW_TEST_BIAS);
    const double v_bias_low = op_low_sup.NodeVoltages[CircuitNodes::IABC];
    const double i_pin_low = FindCurrent(op_low_sup, "U1.IABC");
    CHECK_THAT(i_pin_low, WithinRel(LOW_TEST_BIAS, 1.0e-6));
    CHECK_THAT(i_pin_low, WithinRel(ComputeExpectedPinCurrent(v_bias_low, ca3080), 1.0e-6));
    CHECK_THAT(FindCurrent(op_low_sup, "U1.VDD"), WithinRel(ca3080.SupplyCurrent * expected_gate, 1.0e-3));

    // Isolate the supply gate from the output headroom clamp by setting Headroom = 0 V.
    Nodalys::OtaParameters zero_headroom = ca3080;
    zero_headroom.Headroom = 0.0;
    const Nodalys::OperatingPointResult op_gated = SolveHeldOutputOp(zero_headroom,
                                                                     SUPPLY_KNEE_VOLTS,
                                                                     0.5 * SUPPLY_KNEE_VOLTS,
                                                                     LARGE_SIGNAL_VD_VOLTS,
                                                                     LOW_TEST_BIAS);
    const double expected_gated_active =
        ComputeExpectedActiveCurrent(SUPPLY_KNEE_VOLTS, op_gated.NodeVoltages[CircuitNodes::IABC], zero_headroom);
    CHECK_THAT(expected_gated_active, WithinRel(LOW_TEST_BIAS * expected_gate, 1.0e-4));
    // Clamp at 0.25 V headroom still applies EvaluateClamp(0.25 - 0.10 = 0.15 V), so check directly via
    // OtaDevice::TerminalCurrent and held OP match.
    Nodalys::OtaDevice device(0, 1, 2, 3, 4, 5, zero_headroom);
    const std::vector<double> state = {0.5 * SUPPLY_KNEE_VOLTS + LARGE_SIGNAL_VD_VOLTS,
                                       0.5 * SUPPLY_KNEE_VOLTS,
                                       op_gated.NodeVoltages[CircuitNodes::IABC],
                                       SUPPLY_KNEE_VOLTS,
                                       0.0,
                                       0.5 * SUPPLY_KNEE_VOLTS};
    const double expected_clamp = 0.5 * (1.0 + std::tanh((0.5 * SUPPLY_KNEE_VOLTS - 0.10) / 0.03));
    CHECK_THAT(-device.TerminalCurrent(5, state), WithinRel(expected_gated_active * expected_clamp, 1.0e-4));
    CHECK_THAT(-FindCurrent(op_gated, "U1.OUT"), WithinRel(expected_gated_active * expected_clamp, 1.0e-4));
}

TEST_CASE("Identical 9 V external bias networks produce exact I_ABC and V_IABC differences between CA3080 and LM13700",
          "[ota][characterization][external_bias]") {
    // 1. Direct resistor bias network from 9 V.
    constexpr double R_BIAS = 100.0e3;
    auto solve_resistor_bias = [&](const Nodalys::OtaParameters &params) {
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", CircuitNodes::VDD, 0, SINGLE_SUPPLY_VOLTS);
        builder.AddVdc("Vee", CircuitNodes::VEE, 0, 0.0);
        builder.AddResistor("Rbias", CircuitNodes::VDD, CircuitNodes::IABC, R_BIAS);
        builder.AddVdc("Vinp", CircuitNodes::INP, 0, MIDRAIL_VOLTS + SMALL_SIGNAL_VD_VOLTS);
        builder.AddVdc("Vinn", CircuitNodes::INN, 0, MIDRAIL_VOLTS);
        builder.AddVdc("Vout", CircuitNodes::OUT, 0, MIDRAIL_VOLTS);
        builder.AddOta("U1",
                       CircuitNodes::INP,
                       CircuitNodes::INN,
                       CircuitNodes::IABC,
                       CircuitNodes::VDD,
                       CircuitNodes::VEE,
                       CircuitNodes::OUT,
                       params);
        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(*circuit, {.RelTol = 1.0e-7});
        REQUIRE(op.has_value());
        return *op;
    };

    const Nodalys::OtaParameters ca3080 = MakeCa3080Parameters(false);
    const Nodalys::OtaParameters lm13700 = MakeLm13700Parameters(false);
    const Nodalys::OperatingPointResult op_r_ca = solve_resistor_bias(ca3080);
    const Nodalys::OperatingPointResult op_r_lm = solve_resistor_bias(lm13700);

    const double v_ca = op_r_ca.NodeVoltages[CircuitNodes::IABC];
    const double v_lm = op_r_lm.NodeVoltages[CircuitNodes::IABC];
    const double i_ca = FindCurrent(op_r_ca, "U1.IABC");
    const double i_lm = FindCurrent(op_r_lm, "U1.IABC");

    CHECK_THAT(v_lm - v_ca, WithinAbs(lm13700.BiasPinDrop - ca3080.BiasPinDrop, 0.02));
    CHECK_THAT(i_ca - i_lm, WithinRel((v_lm - v_ca) / R_BIAS, 1.0e-4));
    CHECK_THAT(i_ca, WithinRel((SINGLE_SUPPLY_VOLTS - v_ca) / R_BIAS, 1.0e-5));
    CHECK_THAT(i_lm, WithinRel((SINGLE_SUPPLY_VOLTS - v_lm) / R_BIAS, 1.0e-5));
    CHECK(i_ca > i_lm);

    // 2. Identical NPN emitter-follower bias network mirroring a compressor control path (2N5088-like, R_series =
    // 277 kOhm).
    constexpr double V_ENV = 4.5;
    constexpr double R_SERIES = 277.0e3;
    constexpr int Q_EMITTER = 7;
    constexpr int Q_BASE = 8;

    auto solve_follower_bias = [&](const Nodalys::OtaParameters &params) {
        Nodalys::CircuitBuilder builder(8);
        builder.AddVdc("Vdd", CircuitNodes::VDD, 0, SINGLE_SUPPLY_VOLTS);
        builder.AddVdc("Vee", CircuitNodes::VEE, 0, 0.0);
        builder.AddVdc("Venv", Q_BASE, 0, V_ENV);
        const Nodalys::BjtParameters npn_params{
            .SaturationCurrent = 5.91e-15,
            .ForwardBeta = 800.0,
            .ReverseBeta = 1.0,
            .EarlyVoltage = 100.0,
        };
        builder.AddBjt("Q5", CircuitNodes::VDD, Q_BASE, Q_EMITTER, true, npn_params);
        builder.AddResistor("Rsustain", Q_EMITTER, CircuitNodes::IABC, R_SERIES);
        builder.AddVdc("Vinp", CircuitNodes::INP, 0, MIDRAIL_VOLTS + SMALL_SIGNAL_VD_VOLTS);
        builder.AddVdc("Vinn", CircuitNodes::INN, 0, MIDRAIL_VOLTS);
        builder.AddVdc("Vout", CircuitNodes::OUT, 0, MIDRAIL_VOLTS);
        builder.AddOta("U1",
                       CircuitNodes::INP,
                       CircuitNodes::INN,
                       CircuitNodes::IABC,
                       CircuitNodes::VDD,
                       CircuitNodes::VEE,
                       CircuitNodes::OUT,
                       params);
        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(*circuit, {.RelTol = 1.0e-7});
        REQUIRE(op.has_value());
        return *op;
    };

    const Nodalys::OperatingPointResult op_f_ca = solve_follower_bias(ca3080);
    const Nodalys::OperatingPointResult op_f_lm = solve_follower_bias(lm13700);
    const double vf_ca = op_f_ca.NodeVoltages[CircuitNodes::IABC];
    const double vf_lm = op_f_lm.NodeVoltages[CircuitNodes::IABC];
    const double ve_ca = op_f_ca.NodeVoltages[Q_EMITTER];
    const double ve_lm = op_f_lm.NodeVoltages[Q_EMITTER];
    const double if_ca = FindCurrent(op_f_ca, "U1.IABC");
    const double if_lm = FindCurrent(op_f_lm, "U1.IABC");

    CHECK_THAT(vf_lm - vf_ca, WithinAbs(lm13700.BiasPinDrop - ca3080.BiasPinDrop, 0.02));
    CHECK_THAT(if_ca, WithinRel((ve_ca - vf_ca) / R_SERIES, 1.0e-5));
    CHECK_THAT(if_lm, WithinRel((ve_lm - vf_lm) / R_SERIES, 1.0e-5));
    CHECK_THAT(if_ca - if_lm, WithinRel(((ve_ca - vf_ca) - (ve_lm - vf_lm)) / R_SERIES, 1.0e-4));
    CHECK(if_ca > if_lm);
    CHECK_THAT(SumSixTerminalKcl(op_f_ca, "U1"), WithinAbs(0.0, 1.0e-12));
    CHECK_THAT(SumSixTerminalKcl(op_f_lm, "U1"), WithinAbs(0.0, 1.0e-12));
}
