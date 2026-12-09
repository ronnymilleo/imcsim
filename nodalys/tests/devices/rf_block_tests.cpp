/**
 * @file    rf_block_tests.cpp
 * @brief   Tests for RfBlockDevice: S-parameters, two-port noise figure, single-tone HB P1dB, two-tone HB IIP3,
 *          transient compression, and Build() parameter validation.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <nodalys/nodalys.h>

#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double REFERENCE_OHMS = 50.0;
constexpr double NOISE_REFERENCE_CELSIUS = 16.85;

Nodalys::Circuit BuildTwoPortRfCircuit(const Nodalys::RfBlockParameters &params) {
    Nodalys::CircuitBuilder builder(3);
    builder.AddRfBlock("RF1", 1, 2, 0, params);
    builder.AddPort(1, 1, params.InputImpedanceOhms);
    builder.AddPort(2, 2, params.OutputImpedanceOhms);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

Nodalys::PowerSweepConfig MakeSingleToneSweep(const double start_dbm, const double stop_dbm, const double step_dbm) {
    return {.Balance = {.FundamentalFrequency = 1e9, .Harmonics = 9},
            .StartPowerDbm = start_dbm,
            .StopPowerDbm = stop_dbm,
            .StepPowerDbm = step_dbm};
}

Nodalys::PowerSweepConfig MakeTwoToneSweep(const double start_dbm, const double stop_dbm, const double step_dbm) {
    return {.Balance = {.FundamentalFrequency = 1.0e9,
                        .Harmonics = 3,
                        .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.01e9,
                                                                   .Harmonics = 3,
                                                                   .Truncation = Nodalys::MixingTruncation::BOX}},
            .StartPowerDbm = start_dbm,
            .StopPowerDbm = stop_dbm,
            .StepPowerDbm = step_dbm};
}

} // namespace

TEST_CASE("An RF block matches its ports, delivers non-inverting gain, and isolates reverse signals in AC and SP",
          "[nodalys][rf_block][sp]") {
    const Nodalys::RfBlockParameters params{
        .GainDecibels = 14.0,
        .NoiseFigureDecibels = 2.5,
        .InputP1dBDbm = -10.0,
        .InputIip3Dbm = 0.0,
        .InputImpedanceOhms = 75.0,
        .OutputImpedanceOhms = 25.0,
    };
    const Nodalys::Circuit sp_circuit = BuildTwoPortRfCircuit(params);
    const auto sp = Nodalys::ComputeSParameters(
        sp_circuit,
        {.SweepType = Nodalys::FrequencySweepType::LINEAR, .StartFrequency = 100e6, .StopFrequency = 1e9, .Points = 3});
    REQUIRE(sp.has_value());
    const double expected_s21 = std::pow(10.0, params.GainDecibels / 20.0);
    for (std::size_t k = 0; k < sp->Frequencies.size(); ++k) {
        CHECK(std::abs(sp->Get(k, 1, 1)) < 1e-9);
        CHECK(std::abs(sp->Get(k, 2, 2)) < 1e-9);
        CHECK(std::abs(sp->Get(k, 1, 2)) < 1e-9);
        CHECK_THAT(sp->Get(k, 2, 1).real(), WithinRel(expected_s21, 1e-9));
        CHECK_THAT(sp->Get(k, 2, 1).imag(), WithinAbs(0.0, 1e-9));
    }

    // AC voltage gain across matched 75 -> 25 Ohm terminations with Thevenin source Vth = 2 V (1 V at input node)
    Nodalys::CircuitBuilder ac_builder(4);
    ac_builder.AddVdc("Vin", 1, 0, 0.0, 2.0, 0.0);
    ac_builder.AddResistor("Rs", 1, 2, 75.0);
    ac_builder.AddRfBlock("RF1", 2, 3, 0, params);
    ac_builder.AddResistor("Rl", 3, 0, 25.0);
    const auto ac_circuit = ac_builder.Build();
    REQUIRE(ac_circuit.has_value());
    const auto ac = Nodalys::ComputeACSweep(*ac_circuit,
                                            {.StartFrequency = 100e6,
                                             .StopFrequency = 200e6,
                                             .PointsPerDecade = 2,
                                             .SweepType = Nodalys::FrequencySweepType::LINEAR});
    REQUIRE(ac.has_value());
    const double expected_vout_db = 20.0 * std::log10(expected_s21 * std::sqrt(25.0 / 75.0));
    CHECK_THAT(ac->NodeMagnitudesDecibels[2][0], WithinAbs(0.0, 1e-8));
    CHECK_THAT(ac->NodeMagnitudesDecibels[3][0], WithinAbs(expected_vout_db, 1e-8));
    CHECK_THAT(ac->NodePhasesDegrees[3][0], WithinAbs(0.0, 1e-8));
}

TEST_CASE("An RF block reproduces its configured noise figure across 1 dB, 3 dB, and 6 dB in SP and noise analyses",
          "[nodalys][rf_block][noise][sp]") {
    for (const double nf_db : {1.0, 3.0, 6.0}) {
        const Nodalys::RfBlockParameters params{
            .GainDecibels = 16.0,
            .NoiseFigureDecibels = nf_db,
            .InputP1dBDbm = std::nullopt,
            .InputIip3Dbm = std::nullopt,
            .InputImpedanceOhms = REFERENCE_OHMS,
            .OutputImpedanceOhms = REFERENCE_OHMS,
        };
        const Nodalys::Circuit sp_circuit = BuildTwoPortRfCircuit(params);
        const auto sp = Nodalys::ComputeSParameters(sp_circuit,
                                                    {.SweepType = Nodalys::FrequencySweepType::LINEAR,
                                                     .StartFrequency = 100e6,
                                                     .StopFrequency = 200e6,
                                                     .Points = 2});
        REQUIRE(sp.has_value());
        REQUIRE(sp->NoiseParameters.size() == 2);
        const double noise_factor = std::pow(10.0, nf_db / 10.0);
        for (const std::optional<Nodalys::TwoPortNoise> &noise : sp->NoiseParameters) {
            REQUIRE(noise.has_value());
            CHECK_THAT(noise->NoiseFigureDecibels, WithinAbs(nf_db, 1e-9));
            CHECK_THAT(noise->MinimumNoiseFigureDecibels, WithinAbs(nf_db, 1e-9));
            CHECK_THAT(noise->NoiseResistanceOhms, WithinRel((noise_factor - 1.0) * REFERENCE_OHMS / 4.0, 1e-9));
            CHECK(std::abs(noise->OptimumReflection) < 1e-9);
        }

        // Cross-check against .noise at T0 = 290 K (16.85 C)
        Nodalys::CircuitBuilder noise_builder(4);
        noise_builder.SetTemperature(NOISE_REFERENCE_CELSIUS);
        noise_builder.AddVdc("Vin", 1, 0, 0.0, 1.0, 0.0);
        noise_builder.AddResistor("Rs", 1, 2, REFERENCE_OHMS);
        noise_builder.AddRfBlock("RF1", 2, 3, 0, params);
        noise_builder.AddResistor("Rl", 3, 0, REFERENCE_OHMS);
        const auto noise_circuit = noise_builder.Build();
        REQUIRE(noise_circuit.has_value());
        const auto noise = Nodalys::ComputeNoise(*noise_circuit,
                                                 {.OutputPositiveNode = 3,
                                                  .InputSource = "Vin",
                                                  .StartFrequency = 100e6,
                                                  .StopFrequency = 200e6,
                                                  .PointsPerDecade = 2,
                                                  .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(noise.has_value());
        double source_psd = 0.0;
        double load_psd = 0.0;
        for (const Nodalys::NoiseContribution &c : noise->Contributions) {
            if (c.Name == "Rs") {
                source_psd = std::pow(c.OutputDensities[0], 2.0);
            } else if (c.Name == "Rl") {
                load_psd = std::pow(c.OutputDensities[0], 2.0);
            }
        }
        const double total_psd = std::pow(noise->OutputDensities[0], 2.0);
        const double measured_factor = (total_psd - load_psd) / source_psd;
        CHECK_THAT(measured_factor, WithinRel(noise_factor, 1e-9));
    }
}

TEST_CASE("An RF block recovers its configured input P1dB in single-tone harmonic balance power sweeps",
          "[nodalys][rf_block][hb][power_sweep]") {
    const struct Case {
        std::optional<double> P1dB;
        std::optional<double> Iip3;
        double StartDbm;
        double StopDbm;
    } cases[] = {
        {.P1dB = -10.0, .Iip3 = std::nullopt, .StartDbm = -45.0, .StopDbm = -5.0},
        {.P1dB = -10.0, .Iip3 = 0.0, .StartDbm = -45.0, .StopDbm = -5.0},
        {.P1dB = -10.0, .Iip3 = 5.0, .StartDbm = -45.0, .StopDbm = -5.0},
        {.P1dB = -10.0, .Iip3 = -4.0, .StartDbm = -45.0, .StopDbm = -5.0},
    };

    for (const Case &c : cases) {
        const Nodalys::RfBlockParameters params{
            .GainDecibels = 15.0,
            .NoiseFigureDecibels = 3.0,
            .InputP1dBDbm = c.P1dB,
            .InputIip3Dbm = c.Iip3,
            .InputImpedanceOhms = REFERENCE_OHMS,
            .OutputImpedanceOhms = REFERENCE_OHMS,
        };
        const Nodalys::Circuit circuit = BuildTwoPortRfCircuit(params);
        const auto sweep =
            Nodalys::ComputeHarmonicBalancePowerSweep(circuit, MakeSingleToneSweep(c.StartDbm, c.StopDbm, 0.5));
        REQUIRE(sweep.has_value());
        CHECK_THAT(sweep->Points.front().GainDecibels, WithinAbs(15.0, 0.02));
        REQUIRE(sweep->OneDecibelCompression.has_value());
        CHECK_THAT(sweep->OneDecibelCompression->InputPowerDbm, WithinAbs(*c.P1dB, 0.05));
    }

    // With neither P1dB nor IIP3 set, the block stays purely linear across high drive powers
    const Nodalys::RfBlockParameters linear_params{
        .GainDecibels = 12.0,
        .NoiseFigureDecibels = 2.0,
        .InputP1dBDbm = std::nullopt,
        .InputIip3Dbm = std::nullopt,
    };
    const auto linear_sweep = Nodalys::ComputeHarmonicBalancePowerSweep(BuildTwoPortRfCircuit(linear_params),
                                                                        MakeSingleToneSweep(-20.0, 20.0, 10.0));
    REQUIRE(linear_sweep.has_value());
    CHECK_FALSE(linear_sweep->OneDecibelCompression.has_value());
    for (const Nodalys::PowerSweepPoint &pt : linear_sweep->Points) {
        CHECK_THAT(pt.GainDecibels, WithinAbs(12.0, 1e-9));
    }
}

TEST_CASE("An RF block recovers its configured input IIP3 in two-tone harmonic balance power sweeps",
          "[nodalys][rf_block][hb][power_sweep]") {
    const struct Case {
        std::optional<double> P1dB;
        std::optional<double> Iip3;
        double StartDbm;
        double StopDbm;
    } cases[] = {
        {.P1dB = std::nullopt, .Iip3 = 0.0, .StartDbm = -45.0, .StopDbm = -35.0},
        {.P1dB = -10.0, .Iip3 = 0.0, .StartDbm = -45.0, .StopDbm = -35.0},
        {.P1dB = -10.0, .Iip3 = 5.0, .StartDbm = -45.0, .StopDbm = -35.0},
        {.P1dB = -10.0, .Iip3 = -4.0, .StartDbm = -45.0, .StopDbm = -35.0},
    };

    for (const Case &c : cases) {
        const Nodalys::RfBlockParameters params{
            .GainDecibels = 15.0,
            .NoiseFigureDecibels = 3.0,
            .InputP1dBDbm = c.P1dB,
            .InputIip3Dbm = c.Iip3,
            .InputImpedanceOhms = REFERENCE_OHMS,
            .OutputImpedanceOhms = REFERENCE_OHMS,
        };
        const Nodalys::Circuit circuit = BuildTwoPortRfCircuit(params);
        const auto sweep =
            Nodalys::ComputeHarmonicBalancePowerSweep(circuit, MakeTwoToneSweep(c.StartDbm, c.StopDbm, 5.0));
        REQUIRE(sweep.has_value());
        REQUIRE(sweep->ThirdOrderIntercept.has_value());
        CHECK_THAT(sweep->ThirdOrderIntercept->InputPowerDbm, WithinAbs(*c.Iip3, 0.15));
        CHECK_THAT(sweep->ThirdOrderIntercept->OutputPowerDbm, WithinAbs(*c.Iip3 + 15.0, 0.15));
    }
}

TEST_CASE("An RF block exhibits smooth compression in time-domain transient simulation",
          "[nodalys][rf_block][transient]") {
    const Nodalys::RfBlockParameters params{
        .GainDecibels = 20.0,
        .NoiseFigureDecibels = 3.0,
        .InputP1dBDbm = -10.0,
        .InputIip3Dbm = 0.0,
        .InputImpedanceOhms = REFERENCE_OHMS,
        .OutputImpedanceOhms = REFERENCE_OHMS,
    };
    // Small-signal 1 mV peak at input (2 mV Thevenin) -> 10 mV peak output (10x voltage gain = 20 dB)
    // Large-signal 1 V peak at input (2 V Thevenin, +10 dBm -> well above -10 dBm P1dB) -> heavily compressed (< 10 V)
    const auto run_peak = [&](const double source_amplitude) {
        Nodalys::CircuitBuilder builder(4);
        builder.AddVsine("Vin", 1, 0, {.Amplitude = source_amplitude, .Frequency = 1e6});
        builder.AddResistor("Rs", 1, 2, REFERENCE_OHMS);
        builder.AddRfBlock("RF1", 2, 3, 0, params);
        builder.AddResistor("Rl", 3, 0, REFERENCE_OHMS);
        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 2e-6, .TimeStep = 10e-9});
        REQUIRE(tran.has_value());
        double max_v = 0.0;
        for (const double v : tran->NodeVoltages[3]) {
            max_v = std::max(max_v, std::abs(v));
        }
        return max_v;
    };

    const double small_peak = run_peak(2e-3);
    CHECK_THAT(small_peak, WithinRel(10e-3, 1e-2));
    const double large_peak = run_peak(2.0);
    CHECK(large_peak < 2.0);
}

TEST_CASE("CircuitBuilder::Build refuses invalid RF block parameters", "[nodalys][rf_block]") {
    const auto expect_error = [](const Nodalys::RfBlockParameters &bad) {
        Nodalys::CircuitBuilder builder(3);
        builder.AddRfBlock("RF1", 1, 2, 0, bad);
        CHECK_FALSE(builder.Build().has_value());
    };
    {
        Nodalys::RfBlockParameters bad;
        bad.NoiseFigureDecibels = -0.1;
        expect_error(bad);
    }
    {
        Nodalys::RfBlockParameters bad;
        bad.InputImpedanceOhms = 0.0;
        expect_error(bad);
    }
    {
        Nodalys::RfBlockParameters bad;
        bad.OutputImpedanceOhms = -50.0;
        expect_error(bad);
    }
    {
        Nodalys::RfBlockParameters bad;
        bad.LoPhaseNoiseOffsetHz = 0.0;
        expect_error(bad);
    }
    {
        Nodalys::RfBlockParameters bad;
        bad.SupplyCurrentAmps = -0.01;
        expect_error(bad);
    }
    {
        Nodalys::RfBlockParameters bad;
        bad.GainDecibels = std::numeric_limits<double>::quiet_NaN();
        expect_error(bad);
    }
}
