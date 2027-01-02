/**
 * @file    ota_noise_tests.cpp
 * @brief   Tests for calibrated opt-in intrinsic OTA broadband noise in Nodalys small-signal noise analysis across
 *          disabled defaults, reference bias density, band integration, 1/sqrt(I_ABC) bias scaling, load/RC scaling,
 *          unpowered/clamped zero contribution, validation, and unchanged deterministic transients.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <nodalys/nodalys.h>
#include <numbers>
#include <string>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double BOLTZMANN_J_PER_K = 1.380649e-23;
constexpr double NOMINAL_TEMP_K = 300.15;
constexpr double SUPPLY_VOLTS = 15.0;
constexpr double GM_PER_AMP = 19.2;
constexpr double NOISE_REF_BIAS_AMPS = 500.0e-6;
constexpr double NOISE_REF_DENSITY = 20.0e-9;

Nodalys::OtaParameters MakeCa3080(const double noise_density = 0.0) {
    return {
        .TransconductancePerAmp = GM_PER_AMP,
        .BiasPinDrop = 0.65,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = 100.0e3,
        .OutputResistance = 50.0e6,
        .Headroom = 1.0,
        .SupplyCurrent = 0.8e-3,
        .BiasPinDropTempco = -2.0e-3,
        .InputCapacitance = 0.0,
        .OutputCapacitance = 0.0,
        .DiodeBiasCurrent = 0.0,
        .InputOffsetVoltage = 0.0,
        .InputBiasCurrent = 0.0,
        .InputOffsetCurrent = 0.0,
        .NoiseDensityVPerSqrtHz = noise_density,
        .LinearizingDiodes = false,
    };
}

Nodalys::Circuit BuildNoiseBench(const Nodalys::OtaParameters &params,
                                 const double i_abc,
                                 const double r_load,
                                 const double c_load = 0.0,
                                 const double supply_volts = SUPPLY_VOLTS,
                                 const double v_in = 0.0) {
    Nodalys::CircuitBuilder builder(8);
    builder.AddVdc("Vdd", 4, 0, supply_volts * 0.5);
    builder.AddVdc("Vee", 5, 0, -supply_volts * 0.5);
    builder.AddIdc("Iabc", 4, 3, i_abc);
    builder.AddVdc("Vinp", 1, 0, v_in, 1.0, 0.0);
    builder.AddVdc("Vinn", 2, 0, 0.0);
    builder.AddResistor("Rload", 6, 0, r_load);
    if (c_load > 0.0) {
        builder.AddCapacitor("Cload", 6, 0, c_load);
    }
    builder.AddOta("U1", 1, 2, 3, 4, 5, 6, params);
    builder.AddVcvs("Ehalf", 7, 0, 6, 0, 0.5);
    builder.AddVcvs("Ecopy", 8, 0, 6, 0, 1.0);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

const Nodalys::NoiseContribution *FindContribution(const Nodalys::NoiseResult &noise, const std::string &name) {
    const auto it = std::ranges::find(noise.Contributions, name, &Nodalys::NoiseContribution::Name);
    return (it == noise.Contributions.end()) ? nullptr : &(*it);
}

} // namespace

TEST_CASE("OTA noise defaults to zero and keeps resistor-only thermal noise unchanged", "[ota][noise]") {
    constexpr double R_LOAD = 10.0e3;
    const Nodalys::Circuit circuit = BuildNoiseBench(MakeCa3080(0.0), NOISE_REF_BIAS_AMPS, R_LOAD);
    const Nodalys::NoiseConfig cfg{
        .OutputPositiveNode = 6,
        .InputSource = "Vinp",
        .StartFrequency = 20.0,
        .StopFrequency = 20.0e3,
        .PointsPerDecade = 10,
    };
    const auto noise = Nodalys::ComputeNoise(circuit, cfg);
    REQUIRE(noise.has_value());
    CHECK(FindContribution(*noise, "U1") == nullptr);
    const double expected_spot = std::sqrt(4.0 * BOLTZMANN_J_PER_K * NOMINAL_TEMP_K * R_LOAD);
    CHECK_THAT(noise->OutputDensities.front(), WithinRel(expected_spot, 1.0e-3));
}

TEST_CASE("OTA intrinsic noise matches reference spot density, integrated band, and separate resistor accounting",
          "[ota][noise]") {
    constexpr double R_LOAD = 10.0e3;
    const double gm = GM_PER_AMP * NOISE_REF_BIAS_AMPS;
    const Nodalys::Circuit circuit = BuildNoiseBench(MakeCa3080(NOISE_REF_DENSITY), NOISE_REF_BIAS_AMPS, R_LOAD);
    const Nodalys::NoiseConfig cfg{
        .OutputPositiveNode = 6,
        .InputSource = "Vinp",
        .StartFrequency = 20.0,
        .StopFrequency = 20.0e3,
        .PointsPerDecade = 20,
    };
    const auto noise = Nodalys::ComputeNoise(circuit, cfg);
    REQUIRE(noise.has_value());

    const Nodalys::NoiseContribution *ota_c = FindContribution(*noise, "U1");
    const Nodalys::NoiseContribution *res_c = FindContribution(*noise, "Rload");
    REQUIRE(ota_c != nullptr);
    REQUIRE(res_c != nullptr);

    const double expected_ota_spot = NOISE_REF_DENSITY * gm * R_LOAD;
    const double expected_res_spot = std::sqrt(4.0 * BOLTZMANN_J_PER_K * NOMINAL_TEMP_K * R_LOAD);
    const double expected_total_spot = std::hypot(expected_ota_spot, expected_res_spot);
    const double bw_hz = 20.0e3 - 20.0;

    CHECK_THAT(ota_c->OutputDensities.front(), WithinRel(expected_ota_spot, 0.01));
    CHECK_THAT(res_c->OutputDensities.front(), WithinRel(expected_res_spot, 0.01));
    CHECK_THAT(noise->OutputDensities.front(), WithinRel(expected_total_spot, 0.01));
    CHECK_THAT(noise->InputDensities.front(), WithinRel(expected_total_spot / (gm * R_LOAD), 0.01));
    CHECK_THAT(ota_c->OutputTotal, WithinRel(expected_ota_spot * std::sqrt(bw_hz), 0.01));
    CHECK_THAT(noise->OutputTotal, WithinRel(expected_total_spot * std::sqrt(bw_hz), 0.01));
}

TEST_CASE("Differential observation scales or cancels the calibrated OTA noise", "[nodalys][ota][noise]") {
    constexpr double R_LOAD = 10.0e3;
    constexpr double START_FREQUENCY = 20.0;
    constexpr double STOP_FREQUENCY = 20.0e3;
    constexpr double DIFFERENTIAL_SCALE = 0.5;
    const auto circuit = BuildNoiseBench(MakeCa3080(NOISE_REF_DENSITY), NOISE_REF_BIAS_AMPS, R_LOAD);
    Nodalys::NoiseConfig config{
        .OutputPositiveNode = 6,
        .OutputNegativeNode = 7,
        .InputSource = "Vinp",
        .StartFrequency = START_FREQUENCY,
        .StopFrequency = STOP_FREQUENCY,
        .PointsPerDecade = 10,
    };
    const double gm = GM_PER_AMP * NOISE_REF_BIAS_AMPS;
    const double expected_gain = DIFFERENTIAL_SCALE * gm * R_LOAD;
    const double ota_density = NOISE_REF_DENSITY * expected_gain;
    const double resistor_density = DIFFERENTIAL_SCALE * std::sqrt(4.0 * BOLTZMANN_J_PER_K * NOMINAL_TEMP_K * R_LOAD);
    const double expected_density = std::hypot(ota_density, resistor_density);
    const double root_bandwidth = std::sqrt(STOP_FREQUENCY - START_FREQUENCY);

    const auto noise = Nodalys::ComputeNoise(circuit, config);
    REQUIRE(noise.has_value());
    const auto *ota = FindContribution(*noise, "U1");
    REQUIRE(ota != nullptr);
    CHECK_THAT(ota->OutputDensities.front(), WithinRel(ota_density, 0.01));
    CHECK_THAT(ota->OutputTotal, WithinRel(ota_density * root_bandwidth, 0.01));
    const auto *resistor = FindContribution(*noise, "Rload");
    REQUIRE(resistor != nullptr);
    CHECK_THAT(resistor->OutputDensities.front(), WithinRel(resistor_density, 0.01));
    CHECK_THAT(noise->OutputTotal, WithinRel(expected_density * root_bandwidth, 0.01));
    CHECK_THAT(noise->InputDensities.front(), WithinRel(expected_density / expected_gain, 0.01));
    CHECK_THAT(noise->InputTotal, WithinRel(expected_density * root_bandwidth / expected_gain, 0.01));

    config.OutputNegativeNode = 8;
    const auto cancelled = Nodalys::ComputeNoise(circuit, config);
    REQUIRE(cancelled.has_value());
    CHECK_THAT(cancelled->OutputTotal, WithinAbs(0.0, 1e-19));
    CHECK(FindContribution(*cancelled, "U1") == nullptr);
}

TEST_CASE("OTA intrinsic noise scales with bias current, load resistance, and RC bandwidth", "[ota][noise]") {
    constexpr double R_LOAD = 10.0e3;
    const Nodalys::NoiseConfig cfg{
        .OutputPositiveNode = 6,
        .InputSource = "Vinp",
        .StartFrequency = 500.0,
        .StopFrequency = 2000.0,
        .PointsPerDecade = 10,
    };

    const auto n_500 = Nodalys::ComputeNoise(BuildNoiseBench(MakeCa3080(NOISE_REF_DENSITY), 500.0e-6, R_LOAD), cfg);
    const auto n_50 = Nodalys::ComputeNoise(BuildNoiseBench(MakeCa3080(NOISE_REF_DENSITY), 50.0e-6, R_LOAD), cfg);
    REQUIRE(n_500.has_value());
    REQUIRE(n_50.has_value());

    const Nodalys::NoiseContribution *c_50 = FindContribution(*n_50, "U1");
    const Nodalys::NoiseContribution *c_500 = FindContribution(*n_500, "U1");
    REQUIRE(c_50 != nullptr);
    REQUIRE(c_500 != nullptr);

    // Input-referred density scales as 1 / sqrt(I_ABC); output density scales as sqrt(I_ABC).
    const double in_ratio = c_50->OutputDensities.front() / c_500->OutputDensities.front();
    CHECK_THAT(in_ratio, WithinRel(std::sqrt(0.1), 0.01));
    CHECK_THAT(n_50->InputDensities.front() / n_500->InputDensities.front(), WithinRel(std::sqrt(10.0), 0.01));

    // Resistive load scaling: 20 kOhm produces 10x the OTA output noise of 2 kOhm.
    const auto n_2k = Nodalys::ComputeNoise(BuildNoiseBench(MakeCa3080(NOISE_REF_DENSITY), 500.0e-6, 2.0e3), cfg);
    const auto n_20k = Nodalys::ComputeNoise(BuildNoiseBench(MakeCa3080(NOISE_REF_DENSITY), 500.0e-6, 20.0e3), cfg);
    REQUIRE(n_2k.has_value());
    REQUIRE(n_20k.has_value());
    const Nodalys::NoiseContribution *c_2k = FindContribution(*n_2k, "U1");
    const Nodalys::NoiseContribution *c_20k = FindContribution(*n_20k, "U1");
    REQUIRE(c_2k != nullptr);
    REQUIRE(c_20k != nullptr);
    const double load_ratio = c_20k->OutputDensities.front() / c_2k->OutputDensities.front();
    CHECK_THAT(load_ratio, WithinRel(10.0, 0.01));

    // Single-pole RC load (150 kOhm || 1 nF): integrated OTA noise matches en * gm * R * sqrt(pi/2 * fc).
    constexpr double RC_R = 150.0e3;
    constexpr double RC_C = 1.0e-9;
    const double fc_hz = 1.0 / (2.0 * std::numbers::pi * RC_R * RC_C);
    const double gm = GM_PER_AMP * 100.0e-6;
    const double en_100 = NOISE_REF_DENSITY * std::sqrt(NOISE_REF_BIAS_AMPS / 100.0e-6);
    const double expected_int = en_100 * gm * RC_R * std::sqrt(0.5 * std::numbers::pi * fc_hz);
    const Nodalys::NoiseConfig rc_cfg{
        .OutputPositiveNode = 6,
        .InputSource = "Vinp",
        .StartFrequency = 1.0,
        .StopFrequency = 1.0e6,
        .PointsPerDecade = 25,
    };
    const auto n_rc =
        Nodalys::ComputeNoise(BuildNoiseBench(MakeCa3080(NOISE_REF_DENSITY), 100.0e-6, RC_R, RC_C), rc_cfg);
    REQUIRE(n_rc.has_value());
    const Nodalys::NoiseContribution *rc_ota = FindContribution(*n_rc, "U1");
    REQUIRE(rc_ota != nullptr);
    CHECK_THAT(rc_ota->OutputTotal, WithinRel(expected_int, 0.03));
}

TEST_CASE("OTA noise vanishes when unpowered or rail-clamped, validates inputs, and leaves transients deterministic",
          "[ota][noise]") {
    const Nodalys::NoiseConfig cfg{
        .OutputPositiveNode = 6,
        .InputSource = "Vinp",
        .StartFrequency = 500.0,
        .StopFrequency = 2000.0,
        .PointsPerDecade = 10,
    };

    const auto n_off =
        Nodalys::ComputeNoise(BuildNoiseBench(MakeCa3080(NOISE_REF_DENSITY), 500.0e-6, 10.0e3, 0.0, 0.0), cfg);
    REQUIRE(n_off.has_value());
    CHECK(FindContribution(*n_off, "U1") == nullptr);

    // Negative, NaN, and Inf noise densities are rejected explicitly.
    const std::array<double, 3> bad_values = {
        -1.0e-9,
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
    };
    for (const double bad : bad_values) {
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS * 0.5);
        builder.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS * 0.5);
        builder.AddIdc("Iabc", 4, 3, 200.0e-6);
        builder.AddVdc("Vinp", 1, 0, 0.0);
        builder.AddVdc("Vinn", 2, 0, 0.0);
        builder.AddResistor("Rload", 6, 0, 10.0e3);
        builder.AddOta("U1", 1, 2, 3, 4, 5, 6, MakeCa3080(bad));
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("noise density"));
    }

    // Transient output is bit-for-bit identical whether NoiseDensityVPerSqrtHz is 0 or 20 nV/rtHz.
    const Nodalys::TransientConfig tran_cfg{
        .StopTime = 1.0e-3,
        .TimeStep = 50.0e-6,
        .MaxStep = 50.0e-6,
        .UseInitialConditions = false,
        .Method = Nodalys::IntegrationMethod::TRAPEZOIDAL,
    };
    const auto tran_zero =
        Nodalys::ComputeTransient(BuildNoiseBench(MakeCa3080(0.0), 200.0e-6, 10.0e3, 0.0, 15.0, 0.01), tran_cfg);
    const auto tran_noisy =
        Nodalys::ComputeTransient(BuildNoiseBench(MakeCa3080(NOISE_REF_DENSITY), 200.0e-6, 10.0e3, 0.0, 15.0, 0.01),
                                  tran_cfg);
    REQUIRE(tran_zero.has_value());
    REQUIRE(tran_noisy.has_value());
    REQUIRE(tran_zero->NodeVoltages[6].size() == tran_noisy->NodeVoltages[6].size());
    for (std::size_t i = 0; i < tran_zero->NodeVoltages[6].size(); ++i) {
        CHECK_THAT(tran_noisy->NodeVoltages[6][i], WithinAbs(tran_zero->NodeVoltages[6][i], 0.0));
    }
}
