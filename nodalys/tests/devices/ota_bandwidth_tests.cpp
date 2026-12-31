/**
 * @file    ota_bandwidth_tests.cpp
 * @brief   Frequency-response characterization tests comparing CA3080 and LM13700 compact OTA models across AC sweeps,
 *          external RC loading, and settled TRAPEZOIDAL transient runs.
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
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

constexpr double SINGLE_SUPPLY_VDD_VOLTS = 9.0;
constexpr double SINGLE_SUPPLY_VEE_VOLTS = 0.0;
constexpr double SPLIT_SUPPLY_VDD_VOLTS = 15.0;
constexpr double SPLIT_SUPPLY_VEE_VOLTS = -15.0;
constexpr double AC_START_HZ = 20.0;
constexpr double AC_STOP_HZ = 10.0e6;
constexpr int AC_POINTS_PER_DECADE = 10;
constexpr double LINEARIZING_DIODE_FACTOR = 3.0;
constexpr double SMALL_SIGNAL_AMP_VOLTS = 100.0e-6;
constexpr double RAD_TO_DEG = 180.0 / std::numbers::pi;
constexpr double TWO_PI = 2.0 * std::numbers::pi;
constexpr double THREE_DB_DROP_DB = -3.010299956639812;
constexpr double MINUS_45_DEG = -45.0;
constexpr double RESISTIVE_GAIN_TOL_DB = 1.0e-4;
constexpr double RESISTIVE_PHASE_TOL_DEG = 1.0e-4;
constexpr double RC_GAIN_TOL_DB = 1.0e-3;
constexpr double RC_PHASE_TOL_DEG = 2.0e-3;
constexpr double MATCH_TOL_DB = 1.0e-5;
constexpr double MATCH_TOL_DEG = 1.0e-5;
constexpr double TRAN_SETTLE_TIME_CONSTANTS = 12.0;
constexpr double TRAN_MIN_RESISTIVE_CYCLES = 2.0;
constexpr double TRAN_FIT_CYCLES = 2.0;

constexpr std::array<double, 3> BIAS_CURRENTS_AMPS = {10.0e-6, 100.0e-6, 500.0e-6};
constexpr std::array<double, 5> TRAN_FREQUENCIES_HZ = {100.0, 1.0e3, 10.0e3, 20.0e3, 100.0e3};
constexpr std::array<int, 4> REFINEMENT_STEPS_PER_PERIOD = {16, 32, 64, 128};

/**
 * @struct  CircuitNodes
 * @brief   Named node indices for the six-terminal OTA AC/transient test bench.
 */
struct CircuitNodes {
    static constexpr int INP = 1;  ///< Non-inverting input node.
    static constexpr int INN = 2;  ///< Inverting input node held at midrail.
    static constexpr int IABC = 3; ///< Amplifier bias current input node.
    static constexpr int VDD = 4;  ///< Positive supply rail node.
    static constexpr int VEE = 5;  ///< Negative supply rail node.
    static constexpr int OUT = 6;  ///< OTA current output node.
    static constexpr int MID = 7;  ///< Midrail reference node for differential input and load return.
};

/**
 * @struct  OtaModelCase
 * @brief   Named OTA parameter preset evaluated across frequency sweeps.
 */
struct OtaModelCase {
    const char *Label;             ///< Short label printed in summary tables.
    Nodalys::OtaParameters Params; ///< Compact model parameters for this case.
};

/**
 * @struct  SupplyConfig
 * @brief   Positive and negative supply rails defining an OTA test bench operating point.
 */
struct SupplyConfig {
    const char *Label; ///< Short label describing the supply topology.
    double Vdd;        ///< Positive supply voltage in Volts.
    double Vee;        ///< Negative supply voltage in Volts.
};

/**
 * @struct  LoadConfig
 * @brief   Parallel RC output load connected between `OUT` and the midrail reference node.
 */
struct LoadConfig {
    const char *Label;        ///< Short label printed in summary tables.
    double ResistanceOhms;    ///< Load resistance in Ohms.
    double CapacitanceFarads; ///< Parallel load capacitance in Farads (zero for purely resistive).
};

/**
 * @struct  PhasorResponse
 * @brief   Small-signal transfer magnitude in decibels and phase in degrees.
 */
struct PhasorResponse {
    double GainDb;   ///< Transfer magnitude `20 * log10(|Vout / Vin|)` in decibels.
    double PhaseDeg; ///< Transfer phase angle in degrees.
};

/**
 * @struct  SweepErrorSummary
 * @brief   Maximum magnitude and phase deviations observed across an AC frequency sweep.
 */
struct SweepErrorSummary {
    double MidbandGainDb;    ///< Measured gain at the lowest sweep frequency in decibels.
    double MaxGainErrorDb;   ///< Maximum absolute magnitude error against the analytical model in decibels.
    double MaxPhaseErrorDeg; ///< Maximum absolute phase error against the analytical model in degrees.
};

/**
 * @struct  RefinementCase
 * @brief   RC load and frequency pair evaluated across TRAPEZOIDAL step-size refinement.
 */
struct RefinementCase {
    LoadConfig Load; ///< External parallel RC load under test.
    double FreqHz;   ///< Sinusoidal stimulus frequency in Hertz.
};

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

double ComputeEffectiveLoadOhms(const LoadConfig &load, const Nodalys::OtaParameters &params) {
    return 1.0 / (1.0 / load.ResistanceOhms + 1.0 / params.OutputResistance);
}

double ComputeCornerFrequencyHz(const double resistance_ohms, const double capacitance_farads) {
    return 1.0 / (TWO_PI * resistance_ohms * capacitance_farads);
}

PhasorResponse ComputeAnalyticalResponse(const Nodalys::OtaParameters &params,
                                         const LoadConfig &load,
                                         const double i_bias,
                                         const double freq_hz) {
    const double diode_factor = params.LinearizingDiodes ? LINEARIZING_DIODE_FACTOR : 1.0;
    const double gm = (params.TransconductancePerAmp / diode_factor) * i_bias;
    const double r_eff = ComputeEffectiveLoadOhms(load, params);
    const double ratio =
        load.CapacitanceFarads > 0.0 ? freq_hz / ComputeCornerFrequencyHz(r_eff, load.CapacitanceFarads) : 0.0;
    const double mag = (gm * r_eff) / std::hypot(1.0, ratio);
    const double phase_deg = -std::atan(ratio) * RAD_TO_DEG;
    return {.GainDb = 20.0 * std::log10(mag), .PhaseDeg = phase_deg};
}

Nodalys::Circuit BuildOtaBenchCircuit(const Nodalys::OtaParameters &params,
                                      const SupplyConfig &supply,
                                      const LoadConfig &load,
                                      const double i_bias,
                                      const bool is_transient = false,
                                      const double sine_freq_hz = 1.0e3,
                                      const double sine_amp_volts = SMALL_SIGNAL_AMP_VOLTS) {
    const double v_mid = 0.5 * (supply.Vdd + supply.Vee);
    Nodalys::CircuitBuilder builder(7);
    builder.AddVdc("Vdd", CircuitNodes::VDD, 0, supply.Vdd);
    builder.AddVdc("Vee", CircuitNodes::VEE, 0, supply.Vee);
    builder.AddVdc("Vmid", CircuitNodes::MID, 0, v_mid);
    builder.AddIdc("Ibias", 0, CircuitNodes::IABC, i_bias);
    builder.AddVdc("Vinn", CircuitNodes::INN, 0, v_mid);
    if (is_transient) {
        const Nodalys::SineParameters sine{
            .Amplitude = sine_amp_volts,
            .Frequency = sine_freq_hz,
            .Offset = v_mid,
            .Magnitude = 1.0,
            .PhaseDegrees = 0.0,
        };
        builder.AddVsine("Vinp", CircuitNodes::INP, 0, sine, 1.0, 0.0);
    } else {
        builder.AddVdc("Vinp", CircuitNodes::INP, 0, v_mid, 1.0, 0.0);
    }
    builder.AddResistor("Rload", CircuitNodes::OUT, CircuitNodes::MID, load.ResistanceOhms);
    if (load.CapacitanceFarads > 0.0) {
        builder.AddCapacitor("Cload", CircuitNodes::OUT, CircuitNodes::MID, load.CapacitanceFarads, 0.0);
    }
    builder.AddOta("U1",
                   CircuitNodes::INP,
                   CircuitNodes::INN,
                   CircuitNodes::IABC,
                   CircuitNodes::VDD,
                   CircuitNodes::VEE,
                   CircuitNodes::OUT,
                   params);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

Nodalys::AcSweepResult RunAcSweep(const Nodalys::Circuit &circuit,
                                  const double start_hz,
                                  const double stop_hz,
                                  const int points_per_decade,
                                  const Nodalys::ConvergenceOptions &options) {
    const auto ac = Nodalys::ComputeACSweep(circuit,
                                            {.StartFrequency = start_hz,
                                             .StopFrequency = stop_hz,
                                             .PointsPerDecade = points_per_decade,
                                             .SweepType = Nodalys::FrequencySweepType::DECADE},
                                            options);
    if (!ac.has_value()) {
        FAIL("AC sweep failed: " << ac.error());
    }
    return *ac;
}

SweepErrorSummary EvaluateAcSweep(const Nodalys::AcSweepResult &ac,
                                  const Nodalys::OtaParameters &params,
                                  const LoadConfig &load,
                                  const double i_bias) {
    SweepErrorSummary summary{};
    summary.MidbandGainDb = ac.NodeMagnitudesDecibels[CircuitNodes::OUT][0];
    for (std::size_t idx = 0; idx < ac.Frequencies.size(); ++idx) {
        const PhasorResponse expected = ComputeAnalyticalResponse(params, load, i_bias, ac.Frequencies[idx]);
        const double gain_err = std::abs(ac.NodeMagnitudesDecibels[CircuitNodes::OUT][idx] - expected.GainDb);
        const double phase_err = std::abs(ac.NodePhasesDegrees[CircuitNodes::OUT][idx] - expected.PhaseDeg);
        summary.MaxGainErrorDb = std::max(summary.MaxGainErrorDb, gain_err);
        summary.MaxPhaseErrorDeg = std::max(summary.MaxPhaseErrorDeg, phase_err);
    }
    return summary;
}

std::array<double, 3> SolveLinear3x3(std::array<std::array<double, 3>, 3> matrix, std::array<double, 3> rhs) {
    for (std::size_t col = 0; col < 3; ++col) {
        std::size_t pivot = col;
        for (std::size_t row = col + 1; row < 3; ++row) {
            if (std::abs(matrix[row][col]) > std::abs(matrix[pivot][col])) {
                pivot = row;
            }
        }
        std::swap(matrix[col], matrix[pivot]);
        std::swap(rhs[col], rhs[pivot]);
        const double diag = matrix[col][col];
        REQUIRE(std::abs(diag) > 1.0e-18);
        for (std::size_t row = col + 1; row < 3; ++row) {
            const double factor = matrix[row][col] / diag;
            for (std::size_t k = col; k < 3; ++k) {
                matrix[row][k] -= factor * matrix[col][k];
            }
            rhs[row] -= factor * rhs[col];
        }
    }
    std::array<double, 3> x{};
    for (int row = 2; row >= 0; --row) {
        const auto r = static_cast<std::size_t>(row);
        double sum = rhs[r];
        for (std::size_t col = r + 1; col < 3; ++col) {
            sum -= matrix[r][col] * x[col];
        }
        x[r] = sum / matrix[r][r];
    }
    return x;
}

PhasorResponse FitSettledSinusoid(const Nodalys::TransientResult &tran,
                                  const int node,
                                  const double v_mid,
                                  const double freq_hz,
                                  const double fit_start_sec,
                                  const double input_amp_volts) {
    const double omega = TWO_PI * freq_hz;
    std::array<std::array<double, 3>, 3> ata{};
    std::array<double, 3> atb{};
    std::size_t samples = 0;

    for (std::size_t idx = 0; idx < tran.Times.size(); ++idx) {
        const double t = tran.Times[idx];
        if (t < fit_start_sec) {
            continue;
        }
        const double y = tran.NodeVoltages[static_cast<std::size_t>(node)][idx] - v_mid;
        const std::array<double, 3> basis = {1.0, std::sin(omega * t), std::cos(omega * t)};
        for (std::size_t r = 0; r < 3; ++r) {
            atb[r] += basis[r] * y;
            for (std::size_t c = 0; c < 3; ++c) {
                ata[r][c] += basis[r] * basis[c];
            }
        }
        ++samples;
    }

    REQUIRE(samples >= 16);
    const std::array<double, 3> coeffs = SolveLinear3x3(ata, atb);
    const double mag = std::hypot(coeffs[1], coeffs[2]) / input_amp_volts;
    const double phase_deg = std::atan2(coeffs[2], coeffs[1]) * RAD_TO_DEG;
    return {.GainDb = 20.0 * std::log10(mag), .PhaseDeg = phase_deg};
}

double WrapPhaseDiffDeg(const double a, const double b) {
    double diff = a - b;
    while (diff > 180.0) {
        diff -= 360.0;
    }
    while (diff < -180.0) {
        diff += 360.0;
    }
    return diff;
}

PhasorResponse RunSettledTransient(const Nodalys::OtaParameters &params,
                                   const SupplyConfig &supply,
                                   const LoadConfig &load,
                                   const double i_bias,
                                   const double freq_hz,
                                   const int steps_per_period,
                                   const double settle_time_constants = TRAN_SETTLE_TIME_CONSTANTS) {
    const double period = 1.0 / freq_hz;
    const double r_eff = ComputeEffectiveLoadOhms(load, params);
    const double settle_cycles = load.CapacitanceFarads > 0.0
                                   ? std::ceil((settle_time_constants * r_eff * load.CapacitanceFarads) / period)
                                   : TRAN_MIN_RESISTIVE_CYCLES;
    const double total_cycles = settle_cycles + TRAN_FIT_CYCLES;
    const double stop_time = total_cycles * period;
    const double fit_start_time = settle_cycles * period;
    const double dt = period / static_cast<double>(steps_per_period);

    const Nodalys::Circuit circuit =
        BuildOtaBenchCircuit(params, supply, load, i_bias, true, freq_hz, SMALL_SIGNAL_AMP_VOLTS);
    const Nodalys::ConvergenceOptions options{
        .RelTol = 1.0e-7,
        .VoltageAbsTol = 1.0e-10,
        .CurrentAbsTol = 1.0e-15,
    };
    const Nodalys::TransientConfig tran_cfg{
        .StopTime = stop_time,
        .TimeStep = dt,
        .MaxStep = dt,
        .UseInitialConditions = false,
        .Method = Nodalys::IntegrationMethod::TRAPEZOIDAL,
    };
    const auto tran = Nodalys::ComputeTransient(circuit, tran_cfg, false, {}, options);
    if (!tran.has_value()) {
        FAIL("Transient failed: " << tran.error());
    }
    const double v_mid = 0.5 * (supply.Vdd + supply.Vee);
    return FitSettledSinusoid(*tran, CircuitNodes::OUT, v_mid, freq_hz, fit_start_time, SMALL_SIGNAL_AMP_VOLTS);
}

void CheckSettledTransientPoint(const Nodalys::OtaParameters &params,
                                const SupplyConfig &supply,
                                const LoadConfig &load,
                                const double i_bias,
                                const double freq_hz,
                                const Nodalys::Circuit &ac_circuit,
                                const Nodalys::ConvergenceOptions &ac_options) {
    constexpr int FINE_STEPS_PER_PERIOD = 128;
    // Reduce steps/period at high RC oversampling ratios so even Debug runs finish in < 2 s.
    const bool is_fast_rc = load.CapacitanceFarads > 0.0 && freq_hz >= 100.0e3;
    const double settle_tc = is_fast_rc ? 10.0 : TRAN_SETTLE_TIME_CONSTANTS;
    int steps_per_period = FINE_STEPS_PER_PERIOD;
    if (is_fast_rc) {
        steps_per_period = 32;
    } else if (load.CapacitanceFarads > 0.0 && freq_hz >= 20.0e3) {
        steps_per_period = 64;
    }

    const Nodalys::AcSweepResult ac = RunAcSweep(ac_circuit, freq_hz, freq_hz, 1, ac_options);
    const double ac_gain_db = ac.NodeMagnitudesDecibels[CircuitNodes::OUT][0];
    const double ac_phase_deg = ac.NodePhasesDegrees[CircuitNodes::OUT][0];
    const PhasorResponse tran = RunSettledTransient(params, supply, load, i_bias, freq_hz, steps_per_period, settle_tc);

    const double gain_diff = tran.GainDb - ac_gain_db;
    const double phase_diff = WrapPhaseDiffDeg(tran.PhaseDeg, ac_phase_deg);

    CAPTURE(load.Label, i_bias, freq_hz, ac_gain_db, tran.GainDb, ac_phase_deg, tran.PhaseDeg);
    if (load.CapacitanceFarads == 0.0) {
        CHECK(std::abs(gain_diff) < 5.0e-4);
        CHECK(std::abs(phase_diff) < 5.0e-4);
    } else if (freq_hz <= 20.0e3) {
        CHECK(std::abs(gain_diff) < 0.01);
        CHECK(std::abs(phase_diff) < 0.05);
    } else {
        // At 100 kHz on 150k||1nF, f/fc ≈ 94 and residual reflects 10*tau settling plus trapezoidal dt.
        CHECK(std::abs(gain_diff) < 0.05);
        CHECK(std::abs(phase_diff) < 0.5);
    }

    std::cout << std::left << std::setw(11) << load.Label << std::setw(8)
              << (std::to_string(static_cast<int>(i_bias * 1.0e6)) + " uA") << std::right << std::fixed
              << std::setprecision(0) << std::setw(9) << freq_hz << std::setw(6) << steps_per_period
              << std::setprecision(3) << std::setw(10) << ac_gain_db << std::setw(10) << tran.GainDb
              << std::setprecision(5) << std::setw(10) << gain_diff << std::setprecision(3) << std::setw(10)
              << ac_phase_deg << std::setw(10) << tran.PhaseDeg << std::setprecision(5) << std::setw(10) << phase_diff
              << "\n";
}

void CheckRefinementCase(const Nodalys::OtaParameters &params,
                         const SupplyConfig &supply,
                         const RefinementCase &ref_case,
                         const Nodalys::ConvergenceOptions &ac_options) {
    const Nodalys::Circuit ac_circuit = BuildOtaBenchCircuit(params, supply, ref_case.Load, 100.0e-6);
    const Nodalys::AcSweepResult ac = RunAcSweep(ac_circuit, ref_case.FreqHz, ref_case.FreqHz, 1, ac_options);
    const double ac_gain_db = ac.NodeMagnitudesDecibels[CircuitNodes::OUT][0];
    const double ac_phase_deg = ac.NodePhasesDegrees[CircuitNodes::OUT][0];

    double prev_gain_err = 0.0;
    double prev_phase_err = 0.0;
    for (const int n_steps : REFINEMENT_STEPS_PER_PERIOD) {
        const double period = 1.0 / ref_case.FreqHz;
        const double r_eff = ComputeEffectiveLoadOhms(ref_case.Load, params);
        const double settle_cycles = std::ceil((12.0 * r_eff * ref_case.Load.CapacitanceFarads) / period);
        const double total_cycles = settle_cycles + TRAN_FIT_CYCLES;
        const double dt = period / static_cast<double>(n_steps);
        const double dt_ns = dt * 1.0e9;

        const Nodalys::Circuit tran_circuit =
            BuildOtaBenchCircuit(params, supply, ref_case.Load, 100.0e-6, true, ref_case.FreqHz);
        const Nodalys::ConvergenceOptions tran_options{
            .RelTol = 1.0e-7,
            .VoltageAbsTol = 1.0e-10,
            .CurrentAbsTol = 1.0e-15,
        };
        const auto tran_res = Nodalys::ComputeTransient(tran_circuit,
                                                        {.StopTime = total_cycles * period,
                                                         .TimeStep = dt,
                                                         .MaxStep = dt,
                                                         .UseInitialConditions = false,
                                                         .Method = Nodalys::IntegrationMethod::TRAPEZOIDAL},
                                                        false,
                                                        {},
                                                        tran_options);
        REQUIRE(tran_res.has_value());
        const PhasorResponse tran = FitSettledSinusoid(*tran_res,
                                                       CircuitNodes::OUT,
                                                       0.5 * (supply.Vdd + supply.Vee),
                                                       ref_case.FreqHz,
                                                       settle_cycles * period,
                                                       SMALL_SIGNAL_AMP_VOLTS);
        const double gain_err = std::abs(tran.GainDb - ac_gain_db);
        const double phase_err = std::abs(WrapPhaseDiffDeg(tran.PhaseDeg, ac_phase_deg));

        CAPTURE(ref_case.Load.Label, ref_case.FreqHz, n_steps, tran_res->Times.size(), gain_err, phase_err);
        // At N >= 64, MaxStep dominates over LTE cutbacks and TRAPEZOIDAL shows strict O(dt^2) reduction.
        if (n_steps >= 64 && phase_err > 1.0e-3) {
            CHECK(phase_err < prev_phase_err);
        }
        if (n_steps >= 64 && gain_err > 1.0e-4) {
            CHECK(gain_err < prev_gain_err);
        }
        prev_gain_err = gain_err;
        prev_phase_err = phase_err;

        std::cout << std::left << std::setw(11) << ref_case.Load.Label << std::right << std::fixed
                  << std::setprecision(0) << std::setw(10) << ref_case.FreqHz << std::setw(7) << n_steps
                  << std::setprecision(2) << std::setw(12) << dt_ns << std::setw(9) << tran_res->Times.size()
                  << std::scientific << std::setprecision(2) << std::setw(13) << gain_err << std::setw(13) << phase_err
                  << "\n";
    }
}

} // namespace

TEST_CASE("OTA resistive-load AC response is flat from 20 Hz to 10 MHz across models, supplies, and bias currents",
          "[ota][bandwidth][ac]") {
    const std::array models = {
        OtaModelCase{.Label = "CA3080 (raw)", .Params = MakeCa3080Parameters(false)},
        OtaModelCase{.Label = "CA3080 (lin)", .Params = MakeCa3080Parameters(true)},
        OtaModelCase{.Label = "LM13700 (raw)", .Params = MakeLm13700Parameters(false)},
        OtaModelCase{.Label = "LM13700 (lin)", .Params = MakeLm13700Parameters(true)},
    };
    const std::array supplies = {
        SupplyConfig{.Label = "9 V", .Vdd = SINGLE_SUPPLY_VDD_VOLTS, .Vee = SINGLE_SUPPLY_VEE_VOLTS},
        SupplyConfig{.Label = "+/-15 V", .Vdd = SPLIT_SUPPLY_VDD_VOLTS, .Vee = SPLIT_SUPPLY_VEE_VOLTS},
    };
    const std::array loads = {
        LoadConfig{.Label = "1 kOhm", .ResistanceOhms = 1.0e3, .CapacitanceFarads = 0.0},
        LoadConfig{.Label = "10 kOhm", .ResistanceOhms = 10.0e3, .CapacitanceFarads = 0.0},
    };
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-9};
    const double expected_lin_drop_db = 20.0 * std::log10(1.0 / LINEARIZING_DIODE_FACTOR);

    std::cout << "\n=== OTA Resistive-Load AC Sweep (20 Hz - 10 MHz, 10 pts/dec) ===\n"
              << std::left << std::setw(15) << "Model" << std::setw(9) << "Supply" << std::setw(9) << "I_ABC"
              << std::setw(9) << "R_load" << std::right << std::setw(11) << "Gain (dB)" << std::setw(13)
              << "FlatErr(dB)" << std::setw(14) << "PhaseErr(deg)" << "\n"
              << std::string(80, '-') << "\n";

    for (const SupplyConfig &supply : supplies) {
        for (const LoadConfig &load : loads) {
            for (const double i_bias : BIAS_CURRENTS_AMPS) {
                std::array<SweepErrorSummary, 4> summaries{};
                for (std::size_t m = 0; m < models.size(); ++m) {
                    const Nodalys::Circuit circuit = BuildOtaBenchCircuit(models[m].Params, supply, load, i_bias);
                    const Nodalys::AcSweepResult ac =
                        RunAcSweep(circuit, AC_START_HZ, AC_STOP_HZ, AC_POINTS_PER_DECADE, options);
                    summaries[m] = EvaluateAcSweep(ac, models[m].Params, load, i_bias);

                    // Verify flatness across the full band relative to the 20 Hz reference point.
                    const double gain_20hz = ac.NodeMagnitudesDecibels[CircuitNodes::OUT].front();
                    double max_flatness_err = 0.0;
                    for (const double g : ac.NodeMagnitudesDecibels[CircuitNodes::OUT]) {
                        max_flatness_err = std::max(max_flatness_err, std::abs(g - gain_20hz));
                    }

                    CAPTURE(models[m].Label, supply.Label, load.Label, i_bias);
                    CHECK(max_flatness_err < RESISTIVE_GAIN_TOL_DB);
                    CHECK(summaries[m].MaxGainErrorDb < RESISTIVE_GAIN_TOL_DB);
                    CHECK(summaries[m].MaxPhaseErrorDeg < RESISTIVE_PHASE_TOL_DEG);

                    std::cout << std::left << std::setw(15) << models[m].Label << std::setw(9) << supply.Label
                              << std::setw(9) << (std::to_string(static_cast<int>(i_bias * 1.0e6)) + " uA")
                              << std::setw(9) << load.Label << std::right << std::fixed << std::setprecision(4)
                              << std::setw(11) << summaries[m].MidbandGainDb << std::scientific << std::setprecision(2)
                              << std::setw(13) << summaries[m].MaxGainErrorDb << std::setw(14)
                              << summaries[m].MaxPhaseErrorDeg << "\n";
                }

                // CA3080 and LM13700 must match identically at equal active I_ABC.
                CHECK_THAT(summaries[0].MidbandGainDb, WithinAbs(summaries[2].MidbandGainDb, MATCH_TOL_DB));
                CHECK_THAT(summaries[1].MidbandGainDb, WithinAbs(summaries[3].MidbandGainDb, MATCH_TOL_DB));
                // Linearizing diodes divide small-signal gain by exactly 3.
                CHECK_THAT(summaries[1].MidbandGainDb - summaries[0].MidbandGainDb,
                           WithinAbs(expected_lin_drop_db, MATCH_TOL_DB));
                CHECK_THAT(summaries[3].MidbandGainDb - summaries[2].MidbandGainDb,
                           WithinAbs(expected_lin_drop_db, MATCH_TOL_DB));
            }
        }
    }
    std::cout << std::defaultfloat;
}

TEST_CASE("OTA external RC load separates intrinsic flat response from first-order pole", "[ota][bandwidth][rc_load]") {
    const std::array models = {
        OtaModelCase{.Label = "CA3080 (raw)", .Params = MakeCa3080Parameters(false)},
        OtaModelCase{.Label = "LM13700 (raw)", .Params = MakeLm13700Parameters(false)},
    };
    const std::array supplies = {
        SupplyConfig{.Label = "9 V", .Vdd = SINGLE_SUPPLY_VDD_VOLTS, .Vee = SINGLE_SUPPLY_VEE_VOLTS},
        SupplyConfig{.Label = "+/-15 V", .Vdd = SPLIT_SUPPLY_VDD_VOLTS, .Vee = SPLIT_SUPPLY_VEE_VOLTS},
    };
    const std::array rc_loads = {
        LoadConfig{.Label = "150k||1nF", .ResistanceOhms = 150.0e3, .CapacitanceFarads = 1.0e-9},
        LoadConfig{.Label = "10k||10pF", .ResistanceOhms = 10.0e3, .CapacitanceFarads = 10.0e-12},
    };
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-9};

    std::cout << "\n=== OTA External RC-Load Separation (20 Hz - 10 MHz, 10 pts/dec) ===\n"
              << std::left << std::setw(15) << "Model" << std::setw(9) << "Supply" << std::setw(9) << "I_ABC"
              << std::setw(11) << "Load" << std::right << std::setw(12) << "fc_ideal(Hz)" << std::setw(12)
              << "fc_eff(Hz)" << std::setw(13) << "MaxErr(dB)" << std::setw(14) << "MaxErr(deg)" << "\n"
              << std::string(95, '-') << "\n";

    for (const LoadConfig &load : rc_loads) {
        for (const SupplyConfig &supply : supplies) {
            for (const double i_bias : BIAS_CURRENTS_AMPS) {
                std::array<SweepErrorSummary, 2> summaries{};
                for (std::size_t m = 0; m < models.size(); ++m) {
                    const double fc_ideal = ComputeCornerFrequencyHz(load.ResistanceOhms, load.CapacitanceFarads);
                    const double r_eff = ComputeEffectiveLoadOhms(load, models[m].Params);
                    const double fc_eff = ComputeCornerFrequencyHz(r_eff, load.CapacitanceFarads);
                    const Nodalys::Circuit circuit = BuildOtaBenchCircuit(models[m].Params, supply, load, i_bias);
                    const Nodalys::AcSweepResult ac =
                        RunAcSweep(circuit, AC_START_HZ, AC_STOP_HZ, AC_POINTS_PER_DECADE, options);
                    summaries[m] = EvaluateAcSweep(ac, models[m].Params, load, i_bias);

                    // Verify exact -3.0103 dB and -45 deg point at f = fc_eff.
                    const Nodalys::AcSweepResult ac_fc = RunAcSweep(circuit, fc_eff, fc_eff, 1, options);
                    const PhasorResponse dc_ref = ComputeAnalyticalResponse(models[m].Params, load, i_bias, 0.0);
                    const double gain_drop_fc = ac_fc.NodeMagnitudesDecibels[CircuitNodes::OUT][0] - dc_ref.GainDb;
                    const double phase_fc = ac_fc.NodePhasesDegrees[CircuitNodes::OUT][0];

                    CAPTURE(models[m].Label, supply.Label, load.Label, i_bias, fc_ideal, fc_eff);
                    CHECK(summaries[m].MaxGainErrorDb < RC_GAIN_TOL_DB);
                    CHECK(summaries[m].MaxPhaseErrorDeg < RC_PHASE_TOL_DEG);
                    CHECK_THAT(gain_drop_fc, WithinAbs(THREE_DB_DROP_DB, RC_GAIN_TOL_DB));
                    CHECK_THAT(phase_fc, WithinAbs(MINUS_45_DEG, RC_PHASE_TOL_DEG));

                    std::cout << std::left << std::setw(15) << models[m].Label << std::setw(9) << supply.Label
                              << std::setw(9) << (std::to_string(static_cast<int>(i_bias * 1.0e6)) + " uA")
                              << std::setw(11) << load.Label << std::right << std::fixed << std::setprecision(1)
                              << std::setw(12) << fc_ideal << std::setw(12) << fc_eff << std::scientific
                              << std::setprecision(2) << std::setw(13) << summaries[m].MaxGainErrorDb << std::setw(14)
                              << summaries[m].MaxPhaseErrorDeg << "\n";
                }
                CHECK_THAT(summaries[0].MidbandGainDb, WithinAbs(summaries[1].MidbandGainDb, MATCH_TOL_DB));
            }
        }
    }
    std::cout << std::defaultfloat;
}

TEST_CASE("OTA settled transient matches AC sweep across loads and bias currents", "[ota][bandwidth][transient]") {
    const SupplyConfig supply{
        .Label = "9 V",
        .Vdd = SINGLE_SUPPLY_VDD_VOLTS,
        .Vee = SINGLE_SUPPLY_VEE_VOLTS,
    };
    const Nodalys::OtaParameters lm13700 = MakeLm13700Parameters(false);
    const Nodalys::OtaParameters ca3080 = MakeCa3080Parameters(false);
    const Nodalys::ConvergenceOptions ac_options{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-9};
    const std::array bench_loads = {
        LoadConfig{.Label = "10 kOhm", .ResistanceOhms = 10.0e3, .CapacitanceFarads = 0.0},
        LoadConfig{.Label = "150k||1nF", .ResistanceOhms = 150.0e3, .CapacitanceFarads = 1.0e-9},
    };

    std::cout << "\n=== Settled Transient vs AC Sweep (LM13700 raw, 9 V, TRAPEZOIDAL) ===\n"
              << std::left << std::setw(11) << "Load" << std::setw(8) << "I_ABC" << std::right << std::setw(9)
              << "Freq(Hz)" << std::setw(6) << "N/p" << std::setw(10) << "AC (dB)" << std::setw(10) << "Tran(dB)"
              << std::setw(10) << "dG (dB)" << std::setw(10) << "AC (deg)" << std::setw(10) << "Tran(deg)"
              << std::setw(10) << "dPh(deg)" << "\n"
              << std::string(94, '-') << "\n";

    for (const LoadConfig &load : bench_loads) {
        for (const double i_bias : BIAS_CURRENTS_AMPS) {
            const Nodalys::Circuit ac_circuit = BuildOtaBenchCircuit(lm13700, supply, load, i_bias);
            for (const double freq_hz : TRAN_FREQUENCIES_HZ) {
                CheckSettledTransientPoint(lm13700, supply, load, i_bias, freq_hz, ac_circuit, ac_options);
            }
        }
    }

    // Spot-check CA3080 matches LM13700 in transient as well at matched active I_ABC = 100 uA.
    const LoadConfig pedal_load{.Label = "150k||1nF", .ResistanceOhms = 150.0e3, .CapacitanceFarads = 1.0e-9};
    const PhasorResponse tran_lm = RunSettledTransient(lm13700, supply, pedal_load, 100.0e-6, 1.0e3, 128);
    const PhasorResponse tran_ca = RunSettledTransient(ca3080, supply, pedal_load, 100.0e-6, 1.0e3, 128);
    CHECK_THAT(tran_ca.GainDb, WithinAbs(tran_lm.GainDb, MATCH_TOL_DB));
    CHECK_THAT(WrapPhaseDiffDeg(tran_ca.PhaseDeg, tran_lm.PhaseDeg), WithinAbs(0.0, MATCH_TOL_DEG));
    std::cout << std::defaultfloat;
}

TEST_CASE("OTA transient TRAPEZOIDAL error scales quadratically with step refinement", "[ota][bandwidth][transient]") {
    const SupplyConfig supply{
        .Label = "9 V",
        .Vdd = SINGLE_SUPPLY_VDD_VOLTS,
        .Vee = SINGLE_SUPPLY_VEE_VOLTS,
    };
    const Nodalys::OtaParameters lm13700 = MakeLm13700Parameters(false);
    const Nodalys::ConvergenceOptions ac_options{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-9};
    const LoadConfig pedal_load{.Label = "150k||1nF", .ResistanceOhms = 150.0e3, .CapacitanceFarads = 1.0e-9};
    const std::array refinement_cases = {
        RefinementCase{.Load = pedal_load, .FreqHz = 1.0e3},
        RefinementCase{.Load = pedal_load, .FreqHz = 10.0e3},
        RefinementCase{.Load = {.Label = "10k||10pF", .ResistanceOhms = 10.0e3, .CapacitanceFarads = 10.0e-12},
                       .FreqHz = 1.0e6},
    };

    std::cout << "\n=== TRAPEZOIDAL Step-Refinement Error vs AC (LM13700 raw, 9 V, I_ABC = 100 uA) ===\n"
              << std::left << std::setw(11) << "Load" << std::right << std::setw(10) << "Freq(Hz)" << std::setw(7)
              << "N/per" << std::setw(12) << "dt (ns)" << std::setw(9) << "Samples" << std::setw(13) << "|dG| (dB)"
              << std::setw(13) << "|dPh| (deg)" << "\n"
              << std::string(75, '-') << "\n";

    for (const RefinementCase &ref_case : refinement_cases) {
        CheckRefinementCase(lm13700, supply, ref_case, ac_options);
    }
    std::cout << std::defaultfloat;
}
