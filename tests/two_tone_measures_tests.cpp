/**
 * @file    two_tone_measures_tests.cpp
 * @brief   Tests for single-point two-tone IM3, IIP3/OIP3, mixer conversion gain and two-tone backend sweeps.
 */

#include "circuit/circuit.h"
#include "circuit/components/behavioral_source.h"
#include "circuit/components/ground.h"
#include "circuit/components/source.h"
#include "nodalys_in_use.h"
#include "simulation/simulator.h"
#include "simulation/two_tone_measures.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <vector>

using Catch::Matchers::WithinAbs;

TEST_CASE("Trace IM3 computes lower and upper sidebands relative to the stronger carrier", "[hb][two_tone_measures]") {
    const std::vector<Core::MixingProduct> products = {{0, 0}, {2, -1}, {1, 0}, {0, 1}, {-1, 2}};
    const std::vector<std::complex<double>> phasors = {{0.0, 0.0}, {0.01, 0.0}, {1.0, 0.0}, {1.0, 0.0}, {0.005, 0.0}};

    const Core::TraceIm3 im3 = Core::ComputeTraceIm3(phasors, products);
    REQUIRE(im3.Im3LowDbc.has_value());
    REQUIRE(im3.Im3HighDbc.has_value());
    REQUIRE(im3.WorstIm3Dbc.has_value());
    CHECK_THAT(*im3.Im3LowDbc, WithinAbs(-40.0, 1e-9));
    CHECK_THAT(*im3.Im3HighDbc, WithinAbs(-46.0205999, 1e-5));
    CHECK_THAT(*im3.WorstIm3Dbc, WithinAbs(-40.0, 1e-9));

    // A missing order-3 bin leaves IM3 empty
    const std::vector<Core::MixingProduct> order1 = {{0, 0}, {1, 0}, {0, 1}};
    const std::vector<std::complex<double>> p1 = {{0.0, 0.0}, {1.0, 0.0}, {1.0, 0.0}};
    CHECK_FALSE(Core::ComputeTraceIm3(p1, order1).WorstIm3Dbc.has_value());
}

TEST_CASE("Single-point intercept handles symmetric ports and asymmetric reference impedances",
          "[hb][two_tone_measures]") {
    // Vin = 0.2 V peak into 50 Ohm => Pin = 0.2^2 / 100 = 0.4 mW (-3.9794 dBm) per tone
    // Vout = 1.0 V peak into 50 Ohm => Pout = 10 mW (+10 dBm) per tone (gain = 13.9794 dB)
    // Vim3 = 0.01 V peak => IM3 = -40 dBc => OIP3 = 10 + 20 = +30 dBm, IIP3 = -3.9794 + 20 = +16.0206 dBm
    const std::vector<Core::MixingProduct> products = {{0, 0}, {2, -1}, {1, 0}, {0, 1}, {-1, 2}};
    const std::vector<std::complex<double>> v_in = {{0.0, 0.0}, {0.0, 0.0}, {0.2, 0.0}, {0.2, 0.0}, {0.0, 0.0}};
    const std::vector<std::complex<double>> v_out = {{0.0, 0.0}, {0.01, 0.0}, {1.0, 0.0}, {1.0, 0.0}, {0.005, 0.0}};

    const auto single = Core::ComputeSinglePointIntercept(v_in, v_out, products, 50.0, 50.0);
    REQUIRE(single.has_value());
    CHECK_THAT(single->InputPowerDbm, WithinAbs(-3.97940009, 1e-5));
    CHECK_THAT(single->OutputPowerDbm, WithinAbs(10.0, 1e-9));
    CHECK_THAT(single->GainDecibels, WithinAbs(13.97940009, 1e-5));
    CHECK_THAT(single->WorstIm3Dbc, WithinAbs(-40.0, 1e-9));
    REQUIRE(single->InputInterceptDbm.has_value());
    REQUIRE(single->OutputInterceptDbm.has_value());
    CHECK_THAT(*single->InputInterceptDbm, WithinAbs(16.0205999, 1e-5));
    CHECK_THAT(*single->OutputInterceptDbm, WithinAbs(30.0, 1e-9));
}

TEST_CASE("Mixer conversion gain measures both difference and sum IF products with optional impedance scaling",
          "[hb][two_tone_measures]") {
    const std::vector<double> freqs = {0.0, 100e3, 1e6, 1.1e6, 2.1e6};
    // Difference IF stored with flipped signs {-1, 1} as Nodalys orients 1.1 MHz - 1 MHz = +100 kHz
    const std::vector<Core::MixingProduct> products = {{0, 0}, {-1, 1}, {1, 0}, {0, 1}, {1, 1}};
    const std::vector<std::complex<double>> rf = {{0.0, 0.0}, {0.0, 0.0}, {1.0, 0.0}, {0.1, 0.0}, {0.0, 0.0}};
    const std::vector<std::complex<double>> if_node = {{0.2, 0.0},
                                                       {0.025, 0.0},
                                                       {0.01, 0.0},
                                                       {0.01, 0.0},
                                                       {0.005, 0.0}};

    const auto diff_gain = Core::ComputeMixerConversionGain(rf,
                                                            if_node,
                                                            freqs,
                                                            products,
                                                            1,
                                                            Core::ConversionSideband::DIFFERENCE,
                                                            50.0,
                                                            500.0);
    REQUIRE(diff_gain.has_value());
    CHECK_THAT(diff_gain->InputFrequencyHertz, WithinAbs(1.1e6, 1e-9));
    CHECK_THAT(diff_gain->OutputFrequencyHertz, WithinAbs(100e3, 1e-9));
    CHECK_THAT(diff_gain->VoltageGainDecibels, WithinAbs(20.0 * std::log10(0.025 / 0.1), 1e-9));
    REQUIRE(diff_gain->PowerGainDecibels.has_value());
    CHECK_THAT(*diff_gain->PowerGainDecibels,
               WithinAbs(diff_gain->VoltageGainDecibels + 10.0 * std::log10(50.0 / 500.0), 1e-9));

    const auto sum_gain =
        Core::ComputeMixerConversionGain(rf, if_node, freqs, products, 1, Core::ConversionSideband::SUM);
    REQUIRE(sum_gain.has_value());
    CHECK_THAT(sum_gain->OutputFrequencyHertz, WithinAbs(2.1e6, 1e-9));
    CHECK_THAT(sum_gain->VoltageGainDecibels, WithinAbs(20.0 * std::log10(0.005 / 0.1), 1e-9));
    CHECK_FALSE(sum_gain->PowerGainDecibels.has_value());
}

TEST_CASE("Two-tone power sweep through Nodalys backend maps IM3 and extrapolated IP3",
          "[nodalys][hb][two_tone_measures]") {
    const TestSupport::NodalysInUse nodalys;
    Core::BehavioralSource amp(Core::ComponentType::BEHAVIORAL_VOLTAGE);
    amp.SetName("B1");
    amp.SetExpression("V(IN) - 0.1 * V(IN) * V(IN) * V(IN)");
    Core::Ground gnd;

    Core::Circuit circuit;
    circuit.ReserveNode(2);
    circuit.Add(amp, {2, 0});
    circuit.Add(gnd, {0});
    circuit.NameNet("IN", 1);
    circuit.AddPort({.Number = 1, .Node = 1, .ReferenceOhms = 50.0});
    circuit.AddPort({.Number = 2, .Node = 2, .ReferenceOhms = 50.0});

    const Core::HarmonicBalanceSettings settings{
        .FundamentalFrequency = 1e6,
        .Harmonics = 3,
        .Samples = 0,
        .SecondTone = {.IsEnabled = true, .Frequency = 1.05e6, .Truncation = Core::MixingTruncation::DIAMOND},
        .PowerSweep = {.IsEnabled = true, .StartPowerDbm = -30.0, .StopPowerDbm = 0.0, .StepPowerDbm = 5.0}};
    const Core::PowerSweepRun run = Core::RunHarmonicBalancePowerSweep(circuit, settings);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::PowerSweep &sweep = *run.Result;
    REQUIRE(sweep.SecondToneFrequency.has_value());
    CHECK_THAT(*sweep.SecondToneFrequency, WithinAbs(1.05e6, 1e-6));
    REQUIRE(sweep.ThirdOrderIntercept.has_value());
    const double expected_iip3 = 10.0 * std::log10(100.0 / 3.0);
    const double expected_oip3 = expected_iip3 + 20.0 * std::log10(2.0);
    CHECK_THAT(sweep.ThirdOrderIntercept->InputPowerDbm, WithinAbs(expected_iip3, 0.05));
    CHECK_THAT(sweep.ThirdOrderIntercept->OutputPowerDbm, WithinAbs(expected_oip3, 0.05));
    REQUIRE(sweep.Points.front().TwoTone.has_value());
    CHECK(sweep.Points.front().TwoTone->Im3LowDbc < -60.0);
}
