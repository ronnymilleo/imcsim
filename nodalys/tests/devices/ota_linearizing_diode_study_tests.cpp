/**
 * @file    ota_linearizing_diode_study_tests.cpp
 * @brief   Comparative study tests evaluating explicit LM13700 linearizing diode bias current against the existing
 *          factor-of-three compact approximation and disabled CA3080/LM13700 operating points.
 * @details The study is hidden from the default and CI runs; run it with nodalys-tests "[.study]".
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <nodalys/nodalys.h>
#include <numbers>
#include <string>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double THERMAL_VOLTAGE_VOLTS = 0.02585;
constexpr double DATASHEET_GM_PER_AMP = 19.2;
constexpr double COMPACT_LINEARIZING_FACTOR = 3.0;
constexpr double SUPPLY_VDD_VOLTS = 15.0;
constexpr double SUPPLY_VEE_VOLTS = -15.0;
constexpr double INPUT_RESISTANCE_OHMS = 100.0e3;
constexpr double OUTPUT_RESISTANCE_OHMS = 50.0e6;
constexpr double LOAD_RESISTANCE_OHMS = 1.0e3;
constexpr double TWO_PI = 2.0 * std::numbers::pi;
constexpr int HARMONIC_SAMPLES = 256;
constexpr int MAX_HARMONIC_ORDER = 9;
constexpr double MIN_POSITIVE_DB = 1.0e-18;
constexpr double ONE_DB_COMPRESSION = -1.0;
constexpr double ONE_PERCENT_THD = 1.0;
constexpr double SWEEP_MIN_VOLTS = 1.0e-5;
constexpr double SWEEP_MAX_VOLTS = 20.0;
constexpr int BISECTION_ITERATIONS = 48;
constexpr int NEWTON_MAX_ITERATIONS = 32;
constexpr double NEWTON_TOL_VOLTS = 1.0e-14;
constexpr double KCL_TOL_AMPS = 1.0e-12;

constexpr std::array<double, 3> BIAS_CURRENTS_AMPS = {10.0e-6, 100.0e-6, 500.0e-6};
constexpr std::array<double, 3> DIODE_CURRENTS_AMPS = {100.0e-6, 500.0e-6, 1000.0e-6};
constexpr std::array<double, 4> TEST_AMPLITUDES_VOLTS = {0.010, 0.030, 0.060, 0.100};

/**
 * @struct  CircuitNodes
 * @brief   Named node indices for the six-terminal Nodalys OTA DC transfer test bench.
 */
struct CircuitNodes {
    static constexpr int INP = 1;  ///< Non-inverting input node.
    static constexpr int INN = 2;  ///< Inverting input node held at ground.
    static constexpr int IABC = 3; ///< Amplifier bias current input node.
    static constexpr int VDD = 4;  ///< Positive supply rail node.
    static constexpr int VEE = 5;  ///< Negative supply rail node.
    static constexpr int OUT = 6;  ///< OTA current output node.
};

/**
 * @struct  DiodeBridgeCase
 * @brief   Operating point specifying the explicit translinear diode bias and series drive resistance.
 */
struct DiodeBridgeCase {
    const char *Label;           ///< Short label printed in study tables.
    double IabcAmps;             ///< Active amplifier bias current in Amperes.
    double DiodeBiasAmps;        ///< Quiescent bias current per diode (`I_D`, pin draws `2 * I_D`) in Amperes.
    double SeriesResistanceOhms; ///< Series source resistance converting input voltage to current in Ohms.
    double InputResistanceOhms;  ///< Internal differential input resistance in parallel with the bridge in Ohms.
};

/**
 * @struct  HarmonicMetrics
 * @brief   Fundamental, third-harmonic, and total harmonic distortion summary for a periodic transfer sweep.
 */
struct HarmonicMetrics {
    double FundamentalAmps; ///< Peak fundamental output current in Amperes.
    double H3Percent;       ///< Third-harmonic ratio relative to fundamental in percent.
    double H3Decibels;      ///< Third-harmonic ratio relative to fundamental in dBc.
    double ThdPercent;      ///< Total harmonic distortion across harmonics 2..9 in percent.
    double ThdDecibels;     ///< Total harmonic distortion relative to fundamental in dBc.
};

/**
 * @struct  LinearitySummary
 * @brief   Small-signal slope and input swing limits for a transfer curve.
 */
struct LinearitySummary {
    double SmallSignalGm;  ///< Small-signal transconductance `dI_out / dV_in` near zero in A/V.
    double OneDbCompVolts; ///< Peak input voltage causing `-1 dB` gain compression in Volts.
    double OnePctThdVolts; ///< Peak input voltage reaching `1%` THD in Volts.
};

/**
 * @struct  SevenTerminalCurrents
 * @brief   Instantaneous currents entering all seven terminals of an explicit diode-biased LM13700.
 */
struct SevenTerminalCurrents {
    double InPos;  ///< Current entering `IN+` in Amperes.
    double InNeg;  ///< Current entering `IN-` in Amperes.
    double Iabc;   ///< Current entering `I_ABC` in Amperes.
    double DiodeD; ///< Current entering the common-anode diode bias pin (`2 * I_D`) in Amperes.
    double Vdd;    ///< Current entering `VDD` in Amperes.
    double Vee;    ///< Current entering `VEE` in Amperes.
    double Out;    ///< Current entering `OUT` in Amperes.
};

Nodalys::OtaParameters MakeLm13700Parameters(const bool linearizing_diodes) {
    return {
        .TransconductancePerAmp = DATASHEET_GM_PER_AMP,
        .BiasPinDrop = 1.2,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = INPUT_RESISTANCE_OHMS,
        .OutputResistance = OUTPUT_RESISTANCE_OHMS,
        .Headroom = 1.2,
        .SupplyCurrent = 1.3e-3,
        .LinearizingDiodes = linearizing_diodes,
    };
}

Nodalys::OtaParameters MakeCa3080Parameters(const bool linearizing_diodes) {
    return {
        .TransconductancePerAmp = DATASHEET_GM_PER_AMP,
        .BiasPinDrop = 0.65,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = INPUT_RESISTANCE_OHMS,
        .OutputResistance = OUTPUT_RESISTANCE_OHMS,
        .Headroom = 1.0,
        .SupplyCurrent = 0.8e-3,
        .LinearizingDiodes = linearizing_diodes,
    };
}

double FindCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    FAIL("Missing current entry: " << name);
    return 0.0;
}

double RunNodalysOutputCurrent(const Nodalys::OtaParameters &params, const double i_abc, const double v_diff) {
    Nodalys::CircuitBuilder builder(6);
    builder.AddVdc("Vdd", CircuitNodes::VDD, 0, SUPPLY_VDD_VOLTS);
    builder.AddVdc("Vee", CircuitNodes::VEE, 0, SUPPLY_VEE_VOLTS);
    builder.AddIdc("Ibias", 0, CircuitNodes::IABC, i_abc);
    builder.AddVdc("Vinp", CircuitNodes::INP, 0, v_diff);
    builder.AddVdc("Vinn", CircuitNodes::INN, 0, 0.0);
    builder.AddResistor("Rload", CircuitNodes::OUT, 0, LOAD_RESISTANCE_OHMS);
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
    const Nodalys::ConvergenceOptions tight{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-10};
    const auto op = Nodalys::ComputeOperatingPoint(*circuit, tight);
    REQUIRE(op.has_value());
    return -FindCurrent(*op, "U1.OUT");
}

double EvaluateCompactOtaCurrent(const double i_abc, const double v_diff, const bool linearizing_diodes) {
    const double k_gm = linearizing_diodes ? (DATASHEET_GM_PER_AMP / COMPACT_LINEARIZING_FACTOR) : DATASHEET_GM_PER_AMP;
    return i_abc * std::tanh(k_gm * v_diff);
}

double ComputeDiodeBridgeSmallSignalResistance(const double i_d) {
    return (2.0 * THERMAL_VOLTAGE_VOLTS) / i_d;
}

double ComputeDiodeBridgeSmallSignalGm(const DiodeBridgeCase &bridge) {
    const double r_d = ComputeDiodeBridgeSmallSignalResistance(bridge.DiodeBiasAmps);
    const double r_scale = 1.0 + (bridge.SeriesResistanceOhms / bridge.InputResistanceOhms);
    return (bridge.IabcAmps / bridge.DiodeBiasAmps) / (bridge.SeriesResistanceOhms + r_d * r_scale);
}

double ComputeMatchedSeriesResistance(const double i_d) {
    const double target_r_eff = COMPACT_LINEARIZING_FACTOR / (DATASHEET_GM_PER_AMP * i_d);
    return target_r_eff - ComputeDiodeBridgeSmallSignalResistance(i_d);
}

double SolveDiodeBridgeVoltage(const DiodeBridgeCase &bridge, const double v_in) {
    const double r_scale = 1.0 + (bridge.SeriesResistanceOhms / bridge.InputResistanceOhms);
    const double two_vt = 2.0 * THERMAL_VOLTAGE_VOLTS;
    const double initial_slope = r_scale + (bridge.DiodeBiasAmps * bridge.SeriesResistanceOhms) / two_vt;
    double v_d = v_in / initial_slope;

    for (int iter = 0; iter < NEWTON_MAX_ITERATIONS; ++iter) {
        const double th = std::tanh(v_d / two_vt);
        const double residual = bridge.DiodeBiasAmps * bridge.SeriesResistanceOhms * th + r_scale * v_d - v_in;
        const double deriv =
            ((bridge.DiodeBiasAmps * bridge.SeriesResistanceOhms) / two_vt) * (1.0 - th * th) + r_scale;
        const double step = residual / deriv;
        v_d -= step;
        if (std::abs(step) < NEWTON_TOL_VOLTS) {
            break;
        }
    }
    return v_d;
}

double EvaluateDiodeBridgeCurrent(const DiodeBridgeCase &bridge, const double v_in) {
    const double v_d = SolveDiodeBridgeVoltage(bridge, v_in);
    return bridge.IabcAmps * std::tanh(v_d / (2.0 * THERMAL_VOLTAGE_VOLTS));
}

double EvaluateCurrentDrivenDiodeVoltage(const double i_d, const double i_in) {
    return THERMAL_VOLTAGE_VOLTS * std::log((i_d + i_in) / (i_d - i_in));
}

SevenTerminalCurrents EvaluateSevenTerminalCurrents(const DiodeBridgeCase &bridge,
                                                    const double v_in,
                                                    const double v_out,
                                                    const double supply_current) {
    const double v_d = SolveDiodeBridgeVoltage(bridge, v_in);
    const double i_in = bridge.DiodeBiasAmps * std::tanh(v_d / (2.0 * THERMAL_VOLTAGE_VOLTS));
    const double i_rin = v_d / bridge.InputResistanceOhms;
    const double i_gm = bridge.IabcAmps * std::tanh(v_d / (2.0 * THERMAL_VOLTAGE_VOLTS));
    const double i_src = i_gm > 0.0 ? i_gm : 0.0;
    const double i_snk = i_gm < 0.0 ? -i_gm : 0.0;
    const double i_ro_pos = (v_out - SUPPLY_VDD_VOLTS) / (2.0 * OUTPUT_RESISTANCE_OHMS);
    const double i_ro_neg = (v_out - SUPPLY_VEE_VOLTS) / (2.0 * OUTPUT_RESISTANCE_OHMS);

    return {
        .InPos = -bridge.DiodeBiasAmps + i_in + i_rin,
        .InNeg = -bridge.DiodeBiasAmps - i_in - i_rin,
        .Iabc = bridge.IabcAmps,
        .DiodeD = 2.0 * bridge.DiodeBiasAmps,
        .Vdd = supply_current + i_src - i_ro_pos,
        .Vee = -supply_current - bridge.IabcAmps - i_snk - i_ro_neg,
        .Out = -i_src + i_snk + i_ro_pos + i_ro_neg,
    };
}

double SumSevenTerminals(const SevenTerminalCurrents &currents) {
    return currents.InPos + currents.InNeg + currents.Iabc + currents.DiodeD + currents.Vdd + currents.Vee
         + currents.Out;
}

template <typename TransferFn>
HarmonicMetrics ComputeHarmonics(const TransferFn &transfer, const double amp_volts) {
    std::array<double, HARMONIC_SAMPLES> samples{};
    for (int k = 0; k < HARMONIC_SAMPLES; ++k) {
        const double theta = (TWO_PI * static_cast<double>(k)) / static_cast<double>(HARMONIC_SAMPLES);
        samples[static_cast<std::size_t>(k)] = transfer(amp_volts * std::sin(theta));
    }

    const double scale = 2.0 / static_cast<double>(HARMONIC_SAMPLES);
    std::array<double, MAX_HARMONIC_ORDER + 1> mags{};
    for (int order = 1; order <= MAX_HARMONIC_ORDER; ++order) {
        double cos_sum = 0.0;
        double sin_sum = 0.0;
        for (int k = 0; k < HARMONIC_SAMPLES; ++k) {
            const double angle = (TWO_PI * static_cast<double>(order * k)) / static_cast<double>(HARMONIC_SAMPLES);
            const double val = samples[static_cast<std::size_t>(k)];
            cos_sum += val * std::cos(angle);
            sin_sum += val * std::sin(angle);
        }
        mags[static_cast<std::size_t>(order)] = scale * std::hypot(cos_sum, sin_sum);
    }

    const double h1 = std::max(mags[1], MIN_POSITIVE_DB);
    const double h3 = mags[3];
    double dist_sq = 0.0;
    for (int order = 2; order <= MAX_HARMONIC_ORDER; ++order) {
        const double h = mags[static_cast<std::size_t>(order)];
        dist_sq += h * h;
    }
    const double thd_ratio = std::sqrt(dist_sq) / h1;
    const double h3_ratio = h3 / h1;
    return {
        .FundamentalAmps = h1,
        .H3Percent = 100.0 * h3_ratio,
        .H3Decibels = 20.0 * std::log10(std::max(h3_ratio, MIN_POSITIVE_DB)),
        .ThdPercent = 100.0 * thd_ratio,
        .ThdDecibels = 20.0 * std::log10(std::max(thd_ratio, MIN_POSITIVE_DB)),
    };
}

template <typename TransferFn>
double FindOneDbCompressionVolts(const TransferFn &transfer, const double gm_zero) {
    double lo = SWEEP_MIN_VOLTS;
    double hi = SWEEP_MAX_VOLTS;
    for (int iter = 0; iter < BISECTION_ITERATIONS; ++iter) {
        const double mid = 0.5 * (lo + hi);
        const double gain_db = 20.0 * std::log10(std::max(transfer(mid) / (gm_zero * mid), MIN_POSITIVE_DB));
        if (gain_db > ONE_DB_COMPRESSION) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return 0.5 * (lo + hi);
}

template <typename TransferFn>
double FindOnePercentThdVolts(const TransferFn &transfer) {
    double lo = SWEEP_MIN_VOLTS;
    double hi = SWEEP_MAX_VOLTS;
    for (int iter = 0; iter < BISECTION_ITERATIONS; ++iter) {
        const double mid = 0.5 * (lo + hi);
        if (ComputeHarmonics(transfer, mid).ThdPercent < ONE_PERCENT_THD) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return 0.5 * (lo + hi);
}

template <typename TransferFn>
LinearitySummary EvaluateLinearitySummary(const TransferFn &transfer, const double gm_zero) {
    return {
        .SmallSignalGm = gm_zero,
        .OneDbCompVolts = FindOneDbCompressionVolts(transfer, gm_zero),
        .OnePctThdVolts = FindOnePercentThdVolts(transfer),
    };
}

void PrintLinearityRow(const char *label, const double i_d_ua, const double r_s_ohms, const LinearitySummary &summary) {
    std::cout << std::left << std::setw(28) << label << std::right << std::fixed << std::setprecision(0) << std::setw(8)
              << i_d_ua << std::setw(9) << r_s_ohms << std::setprecision(4) << std::setw(12)
              << (summary.SmallSignalGm * 1.0e3) << std::setprecision(2) << std::setw(12)
              << (summary.OneDbCompVolts * 1.0e3) << std::setw(12) << (summary.OnePctThdVolts * 1.0e3) << "\n";
}

template <typename TransferFn>
void PrintHarmonicRow(const char *label, const TransferFn &transfer) {
    std::cout << std::left << std::setw(28) << label << std::right;
    for (const double amp_volts : TEST_AMPLITUDES_VOLTS) {
        const HarmonicMetrics metrics = ComputeHarmonics(transfer, amp_volts);
        std::cout << std::fixed << std::setprecision(3) << std::setw(8) << metrics.ThdPercent << "%("
                  << std::setprecision(1) << std::setw(6) << metrics.H3Decibels << "dB)";
    }
    std::cout << "\n";
}

} // namespace

TEST_CASE("Disabled linearization preserves CA3080 and exact tanh(19.2 * v_d) transfer",
          "[ota][linearization][.study]") {
    const Nodalys::OtaParameters lm_raw = MakeLm13700Parameters(false);
    const Nodalys::OtaParameters ca_raw = MakeCa3080Parameters(false);
    const std::array test_vd = {1.0e-3, 10.0e-3, 30.0e-3, 60.0e-3, 100.0e-3};

    for (const double i_abc : BIAS_CURRENTS_AMPS) {
        for (const double v_d : test_vd) {
            const double expected = EvaluateCompactOtaCurrent(i_abc, v_d, false);
            const double lm_meas = RunNodalysOutputCurrent(lm_raw, i_abc, v_d);
            const double ca_meas = RunNodalysOutputCurrent(ca_raw, i_abc, v_d);

            CAPTURE(i_abc, v_d, expected, lm_meas, ca_meas);
            // Tiny mismatch vs exact tanh reflects the 50 MOhm output resistance loading across 1 kOhm.
            CHECK_THAT(lm_meas, WithinRel(expected, 1.0e-3));
            CHECK_THAT(ca_meas, WithinRel(expected, 1.0e-3));
            CHECK_THAT(ca_meas, WithinRel(lm_meas, 1.0e-6));
        }
    }
}

TEST_CASE("Compact LM13700 linearization matches tanh(19.2 * v_d / 3) across operating points",
          "[ota][linearization][.study]") {
    const Nodalys::OtaParameters lm_lin = MakeLm13700Parameters(true);
    const std::array test_vd = {1.0e-3, 10.0e-3, 30.0e-3, 60.0e-3, 100.0e-3};

    for (const double i_abc : BIAS_CURRENTS_AMPS) {
        for (const double v_d : test_vd) {
            const double expected = EvaluateCompactOtaCurrent(i_abc, v_d, true);
            const double measured = RunNodalysOutputCurrent(lm_lin, i_abc, v_d);
            CAPTURE(i_abc, v_d, expected, measured);
            CHECK_THAT(measured, WithinRel(expected, 1.0e-3));
        }
    }
}

TEST_CASE("Explicit current-driven diode bridge satisfies translinear identity, r_d, and 7-terminal KCL",
          "[ota][linearization][.study]") {
    constexpr double I_ABC = 100.0e-6;
    constexpr double SUPPLY_I = 1.3e-3;
    constexpr double V_OUT = 0.25;

    for (const double i_d : DIODE_CURRENTS_AMPS) {
        const double expected_rd = (2.0 * THERMAL_VOLTAGE_VOLTS) / i_d;
        CHECK_THAT(ComputeDiodeBridgeSmallSignalResistance(i_d), WithinRel(expected_rd, 1.0e-12));

        // Exact translinear cancellation: v_d = V_T * ln((I_D + I_in)/(I_D - I_in)) => I_out = I_ABC * (I_in / I_D).
        for (const double frac : {-0.8, -0.4, 0.0, 0.25, 0.5, 0.9}) {
            const double i_in = frac * i_d;
            const double v_d = EvaluateCurrentDrivenDiodeVoltage(i_d, i_in);
            const double i_out = I_ABC * std::tanh(v_d / (2.0 * THERMAL_VOLTAGE_VOLTS));
            CHECK_THAT(i_out, WithinAbs(I_ABC * frac, 1.0e-14));
        }

        // Voltage-source drive with R_s = 0 collapses back to unlinearized tanh(v_d / (2 * V_T)).
        const DiodeBridgeCase stiff{.Label = "stiff",
                                    .IabcAmps = I_ABC,
                                    .DiodeBiasAmps = i_d,
                                    .SeriesResistanceOhms = 0.0,
                                    .InputResistanceOhms = INPUT_RESISTANCE_OHMS};
        const double v_d_test = 0.040;
        CHECK_THAT(EvaluateDiodeBridgeCurrent(stiff, v_d_test),
                   WithinRel(I_ABC * std::tanh(v_d_test / (2.0 * THERMAL_VOLTAGE_VOLTS)), 1.0e-12));

        // Seven-terminal KCL must vanish identically including the 2 * I_D bias current returning to VEE.
        const DiodeBridgeCase driven{.Label = "driven",
                                     .IabcAmps = I_ABC,
                                     .DiodeBiasAmps = i_d,
                                     .SeriesResistanceOhms = 1.0e3,
                                     .InputResistanceOhms = INPUT_RESISTANCE_OHMS};
        const SevenTerminalCurrents terms = EvaluateSevenTerminalCurrents(driven, 0.080, V_OUT, SUPPLY_I);
        CHECK_THAT(terms.DiodeD, WithinRel(2.0 * i_d, 1.0e-12));
        CHECK_THAT(terms.InPos + terms.InNeg + terms.DiodeD, WithinAbs(0.0, KCL_TOL_AMPS));
        CHECK_THAT(SumSevenTerminals(terms), WithinAbs(0.0, KCL_TOL_AMPS));
    }
}

TEST_CASE("Linearizing diode study prints small-signal slope, linear range, and THD tables",
          "[ota][linearization][.study]") {
    constexpr double I_ABC_REF = 100.0e-6;
    const auto raw_fn = [](const double v_d) { return EvaluateCompactOtaCurrent(I_ABC_REF, v_d, false); };
    const auto lin_fn = [](const double v_d) { return EvaluateCompactOtaCurrent(I_ABC_REF, v_d, true); };

    const double gm_raw = I_ABC_REF * DATASHEET_GM_PER_AMP;
    const double gm_lin = gm_raw / COMPACT_LINEARIZING_FACTOR;
    const LinearitySummary raw_sum = EvaluateLinearitySummary(raw_fn, gm_raw);
    const LinearitySummary lin_sum = EvaluateLinearitySummary(lin_fn, gm_lin);

    // Verify the compact approximation widens both 1 dB and 1% THD swing by exactly 3x.
    CHECK_THAT(lin_sum.OneDbCompVolts / raw_sum.OneDbCompVolts, WithinRel(COMPACT_LINEARIZING_FACTOR, 1.0e-4));
    CHECK_THAT(lin_sum.OnePctThdVolts / raw_sum.OnePctThdVolts, WithinRel(COMPACT_LINEARIZING_FACTOR, 1.0e-4));

    std::cout << "\n=== Linearizing Diode Feasibility: Slope & Linear Range (I_ABC = 100 uA) ===\n"
              << std::left << std::setw(28) << "Model / Case" << std::right << std::setw(8) << "I_D(uA)" << std::setw(9)
              << "R_s(Ohm)" << std::setw(12) << "gm (mA/V)" << std::setw(12) << "1dB (mVpk)" << std::setw(12)
              << "1%THD(mVpk)" << "\n"
              << std::string(81, '-') << "\n";
    PrintLinearityRow("CA3080/LM13700 raw", 0.0, 0.0, raw_sum);
    PrintLinearityRow("LM13700 compact /3", 0.0, 0.0, lin_sum);

    const std::array bridge_cases = {
        DiodeBridgeCase{.Label = "Bridge R_s=0 (stiff)",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 500.0e-6,
                        .SeriesResistanceOhms = 0.0,
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
        DiodeBridgeCase{.Label = "Bridge gm-matched",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 100.0e-6,
                        .SeriesResistanceOhms = ComputeMatchedSeriesResistance(100.0e-6),
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
        DiodeBridgeCase{.Label = "Bridge gm-matched",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 500.0e-6,
                        .SeriesResistanceOhms = ComputeMatchedSeriesResistance(500.0e-6),
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
        DiodeBridgeCase{.Label = "Bridge gm-matched",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 1000.0e-6,
                        .SeriesResistanceOhms = ComputeMatchedSeriesResistance(1000.0e-6),
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
        DiodeBridgeCase{.Label = "Bridge R_s=1k",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 100.0e-6,
                        .SeriesResistanceOhms = 1.0e3,
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
        DiodeBridgeCase{.Label = "Bridge R_s=1k",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 500.0e-6,
                        .SeriesResistanceOhms = 1.0e3,
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
        DiodeBridgeCase{.Label = "Bridge R_s=1k",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 1000.0e-6,
                        .SeriesResistanceOhms = 1.0e3,
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
        DiodeBridgeCase{.Label = "Bridge R_s=10k",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 100.0e-6,
                        .SeriesResistanceOhms = 10.0e3,
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
        DiodeBridgeCase{.Label = "Bridge R_s=10k",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 500.0e-6,
                        .SeriesResistanceOhms = 10.0e3,
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
        DiodeBridgeCase{.Label = "Bridge R_s=10k",
                        .IabcAmps = I_ABC_REF,
                        .DiodeBiasAmps = 1000.0e-6,
                        .SeriesResistanceOhms = 10.0e3,
                        .InputResistanceOhms = INPUT_RESISTANCE_OHMS},
    };

    for (const DiodeBridgeCase &bridge : bridge_cases) {
        const auto fn = [&bridge](const double v_in) { return EvaluateDiodeBridgeCurrent(bridge, v_in); };
        const LinearitySummary summary = EvaluateLinearitySummary(fn, ComputeDiodeBridgeSmallSignalGm(bridge));
        PrintLinearityRow(bridge.Label, bridge.DiodeBiasAmps * 1.0e6, bridge.SeriesResistanceOhms, summary);
    }

    // Verify THD drops sharply once R_s >> r_d (current-driven regime).
    const HarmonicMetrics stiff_thd = ComputeHarmonics(
        [&bridge_cases](const double v_in) { return EvaluateDiodeBridgeCurrent(bridge_cases[0], v_in); },
        0.060);
    const HarmonicMetrics current_thd = ComputeHarmonics(
        [&bridge_cases](const double v_in) { return EvaluateDiodeBridgeCurrent(bridge_cases[8], v_in); },
        0.060);
    CHECK(current_thd.ThdPercent < stiff_thd.ThdPercent / 100.0);

    std::cout << "\n=== Linearizing Diode Feasibility: THD% (H3 dBc) vs Input Amplitude ===\n"
              << std::left << std::setw(28) << "Model / Case" << std::right << std::setw(18) << "10 mVpk"
              << std::setw(18) << "30 mVpk" << std::setw(18) << "60 mVpk" << std::setw(18) << "100 mVpk" << "\n"
              << std::string(100, '-') << "\n";
    PrintHarmonicRow("CA3080/LM13700 raw", raw_fn);
    PrintHarmonicRow("LM13700 compact /3", lin_fn);
    for (const DiodeBridgeCase &bridge : bridge_cases) {
        const std::string label =
            std::string(bridge.Label) + " " + std::to_string(static_cast<int>(bridge.DiodeBiasAmps * 1.0e6)) + "uA";
        const auto fn = [&bridge](const double v_in) { return EvaluateDiodeBridgeCurrent(bridge, v_in); };
        PrintHarmonicRow(label.c_str(), fn);
    }
    std::cout << std::defaultfloat;
}

TEST_CASE("Linearizing diode small-signal resistance and gm scale across I_ABC and I_D matrix",
          "[ota][linearization][.study]") {
    std::cout << "\n=== Matrix Across I_ABC and I_D (R_s = 1 kOhm, R_in = 100 kOhm) ===\n"
              << std::left << std::setw(10) << "I_ABC(uA)" << std::right << std::setw(10) << "I_D(uA)" << std::setw(12)
              << "r_d (Ohm)" << std::setw(13) << "gm_raw(mA/V)" << std::setw(13) << "gm_/3(mA/V)" << std::setw(14)
              << "gm_brdg(mA/V)" << std::setw(13) << "1%THD(mVpk)" << "\n"
              << std::string(85, '-') << "\n";

    for (const double i_abc : BIAS_CURRENTS_AMPS) {
        for (const double i_d : DIODE_CURRENTS_AMPS) {
            const DiodeBridgeCase bridge{.Label = "matrix",
                                         .IabcAmps = i_abc,
                                         .DiodeBiasAmps = i_d,
                                         .SeriesResistanceOhms = 1.0e3,
                                         .InputResistanceOhms = INPUT_RESISTANCE_OHMS};
            const double r_d = ComputeDiodeBridgeSmallSignalResistance(i_d);
            const double gm_raw = i_abc * DATASHEET_GM_PER_AMP;
            const double gm_lin = gm_raw / COMPACT_LINEARIZING_FACTOR;
            const double gm_bridge = ComputeDiodeBridgeSmallSignalGm(bridge);
            const auto fn = [&bridge](const double v_in) { return EvaluateDiodeBridgeCurrent(bridge, v_in); };
            const double one_pct_thd = FindOnePercentThdVolts(fn);

            // gm scales linearly with I_ABC at fixed I_D and R_s.
            CHECK_THAT(gm_bridge / i_abc, WithinRel((1.0 / i_d) / (1.0e3 + r_d * 1.01), 1.0e-12));

            std::cout << std::fixed << std::setprecision(0) << std::setw(10) << (i_abc * 1.0e6) << std::setw(10)
                      << (i_d * 1.0e6) << std::setprecision(2) << std::setw(12) << r_d << std::setprecision(4)
                      << std::setw(13) << (gm_raw * 1.0e3) << std::setw(13) << (gm_lin * 1.0e3) << std::setw(14)
                      << (gm_bridge * 1.0e3) << std::setprecision(2) << std::setw(13) << (one_pct_thd * 1.0e3) << "\n";
        }
    }
    std::cout << std::defaultfloat;
}
