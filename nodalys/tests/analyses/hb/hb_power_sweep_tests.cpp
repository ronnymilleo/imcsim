/**
 * @file    hb_power_sweep_tests.cpp
 * @brief   Tests of the harmonic balance power sweep against closed forms, past compression and when stopped.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <nodalys/nodalys.h>

#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double REFERENCE_OHMS = 50.0;
constexpr double CUBIC_TERM = 0.1;
constexpr double SUPPLY_VOLTS = 5.0;
constexpr double SUPPLY_LOAD_OHMS = 100.0;

/**
 * @brief   A memoryless cubic stage between two 50 Ohm ports, v2 = v1 - 0.1 v1^3, with a 5 V supply into 100 Ohm beside
 *          it that only draws DC power.
 * @details Port 1 sees nothing but its own termination, so v1 is the open-circuit voltage of the source, 2 a1
 *          sqrt(Z0); the fundamental of v2 is A - 0.075 A^3 for v1 = A cos(wt), so S21 = 2 (1 - 0.075 A^2).
 */
Nodalys::Circuit MakeCubicStage() {
    Nodalys::CircuitBuilder builder;
    builder.AddBehavioralVoltage("B1", 2, 0, "v(1) - 0.1 * v(1) * v(1) * v(1)");
    builder.AddVdc("VDD", 3, 0, SUPPLY_VOLTS);
    builder.AddResistor("RL", 3, 0, SUPPLY_LOAD_OHMS);
    builder.AddPort(1, 1, REFERENCE_OHMS);
    builder.AddPort(2, 2, REFERENCE_OHMS);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

/**
 * @brief   The transmission of the cubic stage at an available input power.
 */
double CubicTransmission(const double input_dbm) {
    const double input_watts = 1e-3 * std::pow(10.0, input_dbm / 10.0);
    // Pin = A^2 / (8 Z0) for the open-circuit peak A of the source
    const double amplitude_squared = 8.0 * REFERENCE_OHMS * input_watts;
    return 2.0 * (1.0 - 0.75 * CUBIC_TERM * amplitude_squared);
}

Nodalys::PowerSweepConfig MakeConfig(const double start_dbm, const double stop_dbm, const double step_dbm) {
    return {.Balance = {.FundamentalFrequency = 1e6, .Harmonics = 3},
            .StartPowerDbm = start_dbm,
            .StopPowerDbm = stop_dbm,
            .StepPowerDbm = step_dbm};
}

} // namespace

TEST_CASE("The power sweep of a cubic stage matches its closed-form gain, P1dB and power-added efficiency",
          "[nodalys][hb][power_sweep]") {
    const Nodalys::Circuit circuit = MakeCubicStage();
    std::vector<Nodalys::DiagnosticMessage> messages;
    const auto sweep = Nodalys::ComputeHarmonicBalancePowerSweep(circuit, MakeConfig(-20.0, 10.0, 1.0), {}, &messages);
    REQUIRE(sweep.has_value());
    REQUIRE(sweep->Points.size() == 31);
    CHECK(sweep->IsComplete);
    CHECK(sweep->Warnings.empty());
    CHECK(sweep->InputReferenceOhms == REFERENCE_OHMS);
    CHECK_FALSE(messages.empty());

    const double supply_watts = SUPPLY_VOLTS * SUPPLY_VOLTS / SUPPLY_LOAD_OHMS;
    for (const Nodalys::PowerSweepPoint &point : sweep->Points) {
        INFO(point.InputPowerDbm);
        const double transmission = CubicTransmission(point.InputPowerDbm);
        CHECK_THAT(point.TransmissionS21.real(), WithinRel(transmission, 1e-6));
        CHECK_THAT(point.TransmissionS21.imag(), WithinAbs(0.0, 1e-9));
        CHECK_THAT(point.GainDecibels, WithinAbs(20.0 * std::log10(transmission), 1e-6));
        CHECK_THAT(point.OutputPowerDbm, WithinAbs(point.InputPowerDbm + point.GainDecibels, 1e-9));
        CHECK_THAT(point.PhaseDegrees, WithinAbs(0.0, 1e-6));
        // The supply is the only source of DC power, and the stage itself takes none from it
        CHECK_THAT(point.SupplyPowerWatts, WithinRel(supply_watts, 1e-9));
        const double input_watts = 1e-3 * std::pow(10.0, point.InputPowerDbm / 10.0);
        const double output_watts = 1e-3 * std::pow(10.0, point.OutputPowerDbm / 10.0);
        REQUIRE(point.PowerAddedEfficiencyPercent.has_value());
        CHECK_THAT(*point.PowerAddedEfficiencyPercent,
                   WithinAbs(100.0 * (output_watts - input_watts) / supply_watts, 1e-9));
    }

    // 1 - 0.075 A^2 = 10^(-1/20) at the compression point, with Pin = A^2 / (8 Z0); a 1 dB grid interpolates it to
    // within a few hundredths of a dB
    const double amplitude_squared = (1.0 - std::pow(10.0, -1.0 / 20.0)) / (0.75 * CUBIC_TERM);
    const double compression_dbm = 10.0 * std::log10(amplitude_squared / (8.0 * REFERENCE_OHMS) / 1e-3);
    REQUIRE(sweep->OneDecibelCompression.has_value());
    CHECK_THAT(sweep->OneDecibelCompression->InputPowerDbm, WithinAbs(compression_dbm, 0.05));
    CHECK_THAT(sweep->OneDecibelCompression->OutputPowerDbm,
               WithinAbs(sweep->OneDecibelCompression->InputPowerDbm + sweep->Points.front().GainDecibels - 1.0, 1e-9));
}

TEST_CASE("The power sweep of a diode limiter converges point by point far past compression",
          "[nodalys][hb][power_sweep]") {
    // A 100 Ohm series resistor into anti-parallel diodes across the 50 Ohm load: the output clamps near 0.7 V while
    // the drive rises by 40 dB
    Nodalys::CircuitBuilder builder;
    builder.AddResistor("RS", 1, 2, 100.0);
    builder.AddDiode("D1", 2, 0, {});
    builder.AddDiode("D2", 0, 2, {});
    builder.AddPort(1, 1, REFERENCE_OHMS);
    builder.AddPort(2, 2, REFERENCE_OHMS);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    std::vector<Nodalys::PowerSweepPoint> streamed;
    Nodalys::PowerSweepConfig config = MakeConfig(-20.0, 25.0, 3.0);
    config.Balance.Harmonics = 9;
    config.OnPoint = [&streamed](const Nodalys::PowerSweepPoint &point) { streamed.push_back(point); };
    const auto sweep = Nodalys::ComputeHarmonicBalancePowerSweep(*circuit, config);
    REQUIRE(sweep.has_value());
    REQUIRE(sweep->Points.size() == 16);
    CHECK(sweep->IsComplete);
    CHECK(streamed.size() == sweep->Points.size());

    // Small signal, the diodes are off: a divider of 100 Ohm into 50 Ohm, S21 = 2 * 50 / 200
    CHECK_THAT(sweep->Points.front().GainDecibels, WithinAbs(20.0 * std::log10(0.5), 0.01));
    // Far past compression the output hardly rises: the drive has risen by 45 dB, the gain fallen by about 10
    CHECK(sweep->Points.front().GainDecibels - sweep->Points.back().GainDecibels > 8.0);
    CHECK(sweep->Points.back().OutputPowerDbm < 10.0);
    // Each power starts Newton from the solution of the one before, which is close, so each takes a few iterations
    for (std::size_t index = 1; index < sweep->Points.size(); ++index) {
        CHECK(sweep->Points[index].Iterations <= 10);
        CHECK(sweep->Points[index].GainDecibels <= sweep->Points[index - 1].GainDecibels + 1e-9);
    }
    REQUIRE(sweep->OneDecibelCompression.has_value());
    // A passive limiter has no supply, so it has no power-added efficiency
    CHECK_FALSE(sweep->Points.back().PowerAddedEfficiencyPercent.has_value());
}

TEST_CASE("A power sweep stops between points and keeps the ones it made", "[nodalys][hb][power_sweep]") {
    const Nodalys::Circuit circuit = MakeCubicStage();
    Nodalys::PowerSweepConfig config = MakeConfig(-20.0, 10.0, 1.0);
    int points_made = 0;
    config.OnPoint = [&points_made](const Nodalys::PowerSweepPoint &) { ++points_made; };
    config.Balance.ShouldStop = [&points_made] { return points_made >= 3; };
    const auto sweep = Nodalys::ComputeHarmonicBalancePowerSweep(circuit, config);
    REQUIRE(sweep.has_value());
    CHECK(sweep->Points.size() == 3);
    CHECK_FALSE(sweep->IsComplete);
    // Stopped short of compression, it says so, not that the stop power is too low
    REQUIRE(sweep->Warnings.size() == 1);
    CHECK(sweep->Warnings.front().contains("stopped"));

    config.Balance.ShouldStop = [] { return true; };
    CHECK_FALSE(Nodalys::ComputeHarmonicBalancePowerSweep(circuit, config).has_value());
}

TEST_CASE("A power sweep refuses a circuit without two ports and a range it cannot take",
          "[nodalys][hb][power_sweep]") {
    Nodalys::CircuitBuilder builder;
    builder.AddResistor("R1", 1, 0, 50.0);
    builder.AddPort(1, 1, REFERENCE_OHMS);
    auto one_port = builder.Build();
    REQUIRE(one_port.has_value());
    const auto refused = Nodalys::ComputeHarmonicBalancePowerSweep(*one_port, MakeConfig(-10.0, 0.0, 1.0));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().contains("two ports"));

    const Nodalys::Circuit circuit = MakeCubicStage();
    CHECK_FALSE(Nodalys::ComputeHarmonicBalancePowerSweep(circuit, MakeConfig(0.0, -10.0, 1.0)).has_value());
    CHECK_FALSE(Nodalys::ComputeHarmonicBalancePowerSweep(circuit, MakeConfig(-10.0, 0.0, -1.0)).has_value());

    Nodalys::PowerSweepConfig two_tone = MakeConfig(-10.0, 0.0, 5.0);
    two_tone.Balance.Harmonics = 2;
    two_tone.Balance.SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.1e3};
    const auto low_diamond = Nodalys::ComputeHarmonicBalancePowerSweep(circuit, two_tone);
    REQUIRE_FALSE(low_diamond.has_value());
    CHECK(low_diamond.error().contains("diamond order >= 3"));

    two_tone.Balance.Harmonics = 3;
    two_tone.Balance.SecondTone =
        Nodalys::HarmonicBalanceTone{.Frequency = 1.1e3, .Harmonics = 1, .Truncation = Nodalys::MixingTruncation::BOX};
    const auto low_box = Nodalys::ComputeHarmonicBalancePowerSweep(circuit, two_tone);
    REQUIRE_FALSE(low_box.has_value());
    CHECK(low_box.error().contains("box orders >= 2"));

    two_tone.Balance.SecondTone =
        Nodalys::HarmonicBalanceTone{.Frequency = 2.0 * two_tone.Balance.FundamentalFrequency};
    const auto dc_im3 = Nodalys::ComputeHarmonicBalancePowerSweep(circuit, two_tone);
    REQUIRE_FALSE(dc_im3.has_value());
    CHECK(dc_im3.error().contains("IM3 frequencies off DC"));
}

TEST_CASE("A two-tone power sweep of a cubic stage matches its closed-form IM3, single-point IP3 and intercept",
          "[nodalys][hb][power_sweep]") {
    const Nodalys::Circuit circuit = MakeCubicStage();
    Nodalys::PowerSweepConfig config = MakeConfig(-30.0, 0.0, 5.0);
    config.Balance.Harmonics = 3;
    config.Balance.SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.05e6};

    const auto sweep = Nodalys::ComputeHarmonicBalancePowerSweep(circuit, config);
    REQUIRE(sweep.has_value());
    REQUIRE(sweep->SecondToneFrequency.has_value());
    CHECK_THAT(*sweep->SecondToneFrequency, WithinAbs(1.05e6, 1e-6));
    REQUIRE(sweep->Points.size() == 7);

    // v2 = v1 - 0.1 v1^3 with v1 = A(cos w1 t + cos w2 t) => small-signal S21 = 2 (6.0206 dB) and
    // A_IP3^2 = 4 / (3 * 0.1) = 40/3 V^2 => IIP3 = 10 log10(100/3) = 15.228787 dBm, OIP3 = 21.249387 dBm
    const double expected_iip3 = 10.0 * std::log10(100.0 / 3.0);
    const double expected_gain = 20.0 * std::log10(2.0);
    const double expected_oip3 = expected_iip3 + expected_gain;

    const Nodalys::PowerSweepPoint &small_signal = sweep->Points.front();
    REQUIRE(small_signal.TwoTone.has_value());
    CHECK_THAT(small_signal.GainDecibels, WithinAbs(expected_gain, 1e-3));
    CHECK_THAT(small_signal.TwoTone->Im3LowDbc, WithinAbs(small_signal.TwoTone->Im3HighDbc, 1e-6));
    REQUIRE(small_signal.TwoTone->InputInterceptDbm.has_value());
    REQUIRE(small_signal.TwoTone->OutputInterceptDbm.has_value());
    CHECK_THAT(*small_signal.TwoTone->InputInterceptDbm, WithinAbs(expected_iip3, 0.02));
    CHECK_THAT(*small_signal.TwoTone->OutputInterceptDbm, WithinAbs(expected_oip3, 0.02));

    REQUIRE(sweep->ThirdOrderIntercept.has_value());
    CHECK_THAT(sweep->ThirdOrderIntercept->InputPowerDbm, WithinAbs(expected_iip3, 0.02));
    CHECK_THAT(sweep->ThirdOrderIntercept->OutputPowerDbm, WithinAbs(expected_oip3, 0.02));

    // A single-point two-tone power sweep yields IM3, IIP3 and OIP3 at that operating point with no extrapolation
    Nodalys::PowerSweepConfig single_point = config;
    single_point.StartPowerDbm = -20.0;
    single_point.StopPowerDbm = -20.0;
    const auto single = Nodalys::ComputeHarmonicBalancePowerSweep(circuit, single_point);
    REQUIRE(single.has_value());
    REQUIRE(single->Points.size() == 1);
    CHECK_FALSE(single->ThirdOrderIntercept.has_value());
    REQUIRE(single->Points[0].TwoTone.has_value());
    CHECK_THAT(*single->Points[0].TwoTone->InputInterceptDbm, WithinAbs(expected_iip3, 0.05));
    CHECK_THAT(*single->Points[0].TwoTone->OutputInterceptDbm, WithinAbs(expected_oip3, 0.05));
}

TEST_CASE("A two-tone power sweep of a linear two-port detects the IM3 floor and emits no intercept",
          "[nodalys][hb][power_sweep]") {
    Nodalys::CircuitBuilder builder;
    builder.AddResistor("R1", 1, 2, 50.0);
    builder.AddPort(1, 1, REFERENCE_OHMS);
    builder.AddPort(2, 2, REFERENCE_OHMS);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    Nodalys::PowerSweepConfig config = MakeConfig(-20.0, 0.0, 5.0);
    config.Balance.Harmonics = 3;
    config.Balance.SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.05e6};
    const auto sweep = Nodalys::ComputeHarmonicBalancePowerSweep(*circuit, config);
    REQUIRE(sweep.has_value());
    CHECK_FALSE(sweep->ThirdOrderIntercept.has_value());
    REQUIRE_FALSE(sweep->Warnings.empty());
}
