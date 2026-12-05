/**
 * @file    hb_power_measures_tests.cpp
 * @brief   Tests of the figures of a power sweep: power units, the list of powers, PAE, phase and 1 dB compression.
 */

#include "analyses/hb/hb_power_measures.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

Nodalys::PowerSweepPoint MakePoint(const double input_dbm, const double gain_db) {
    return {.InputPowerDbm = input_dbm, .OutputPowerDbm = input_dbm + gain_db, .GainDecibels = gain_db};
}

} // namespace

TEST_CASE("Powers convert between dBm and watts, and a dead output reads as a floor", "[nodalys][hb][power_sweep]") {
    CHECK_THAT(Nodalys::DbmToWatts(0.0), WithinRel(1e-3, 1e-12));
    CHECK_THAT(Nodalys::DbmToWatts(30.0), WithinRel(1.0, 1e-12));
    CHECK_THAT(Nodalys::WattsToDbm(1e-6), WithinAbs(-30.0, 1e-9));
    CHECK(Nodalys::WattsToDbm(0.0) < -200.0);
    // 1 mW available is a peak wave of sqrt(2 mW)
    CHECK_THAT(Nodalys::FindIncidentWave(1e-3), WithinRel(std::sqrt(2e-3), 1e-12));
}

TEST_CASE("A power sweep lists its powers from start to stop and refuses a range it cannot take",
          "[nodalys][hb][power_sweep]") {
    const auto powers = Nodalys::ListSweepPowers(-10.0, -7.0, 0.5);
    REQUIRE(powers.has_value());
    REQUIRE(powers->size() == 7);
    CHECK_THAT(powers->back(), WithinAbs(-7.0, 1e-12));
    // A stop off the grid ends the list at the power before it
    CHECK(Nodalys::ListSweepPowers(0.0, 1.9, 1.0)->size() == 2);
    CHECK(Nodalys::ListSweepPowers(0.0, 0.0, 1.0)->size() == 1);
    CHECK_FALSE(Nodalys::ListSweepPowers(0.0, 10.0, 0.0).has_value());
    CHECK_FALSE(Nodalys::ListSweepPowers(10.0, 0.0, 1.0).has_value());
    CHECK_FALSE(Nodalys::ListSweepPowers(0.0, 100.0, 0.01).has_value());
}

TEST_CASE("The power-added efficiency needs a supply, and a loss makes it negative", "[nodalys][hb][power_sweep]") {
    CHECK_FALSE(Nodalys::ComputePowerAddedEfficiencyPercent(1e-3, 2e-3, 0.0).has_value());
    CHECK_THAT(*Nodalys::ComputePowerAddedEfficiencyPercent(1e-3, 11e-3, 0.1), WithinRel(10.0, 1e-12));
    CHECK(*Nodalys::ComputePowerAddedEfficiencyPercent(2e-3, 1e-3, 0.1) < 0.0);
}

TEST_CASE("A point reads its powers, gain and S21 from the waves, with the phase unwrapped from the one before",
          "[nodalys][hb][power_sweep]") {
    // a1 = 0.1 is 5 mW available, or 7 dBm; b2 = -0.2j is four times the power, 6 dB up, 90 degrees behind
    const Nodalys::PowerSweepPoint point = Nodalys::MeasurePowerSweepPoint(
        {.Incident = 0.1, .Transmitted = {0.0, -0.2}, .SupplyPowerWatts = 0.1, .PreviousPhaseDegrees = 260.0});
    CHECK_THAT(point.InputPowerDbm, WithinAbs(6.9897, 1e-4));
    CHECK_THAT(point.OutputPowerDbm - point.InputPowerDbm, WithinAbs(6.0206, 1e-4));
    CHECK_THAT(point.GainDecibels, WithinAbs(6.0206, 1e-4));
    CHECK_THAT(std::abs(point.TransmissionS21 - std::complex<double>(0.0, -2.0)), WithinAbs(0.0, 1e-12));
    // -90 degrees is 270 degrees next to 260
    CHECK_THAT(point.PhaseDegrees, WithinAbs(270.0, 1e-9));
    REQUIRE(point.PowerAddedEfficiencyPercent.has_value());
    CHECK_THAT(*point.PowerAddedEfficiencyPercent, WithinRel(100.0 * (20e-3 - 5e-3) / 0.1, 1e-9));
}

TEST_CASE("The 1 dB compression point is interpolated between the points around it", "[nodalys][hb][power_sweep]") {
    // The gain falls by 0.5 dB at 0 dBm and by 1.5 dB at 2 dBm, so 1 dB is halfway, at 1 dBm
    const std::vector<Nodalys::PowerSweepPoint> points = {MakePoint(-10.0, 20.0),
                                                          MakePoint(-2.0, 20.0),
                                                          MakePoint(0.0, 19.5),
                                                          MakePoint(2.0, 18.5),
                                                          MakePoint(4.0, 16.0)};
    const auto compression = Nodalys::FindOneDecibelCompression(points);
    REQUIRE(compression.has_value());
    CHECK_THAT(compression->InputPowerDbm, WithinAbs(1.0, 1e-12));
    CHECK_THAT(compression->OutputPowerDbm, WithinAbs(1.0 + 19.0, 1e-12));
    CHECK(Nodalys::ListCompressionWarnings(points, true, true).empty());
}

TEST_CASE("A sweep that never compresses, or starts compressed, says so", "[nodalys][hb][power_sweep]") {
    const std::vector<Nodalys::PowerSweepPoint> flat = {MakePoint(-10.0, 20.0), MakePoint(0.0, 19.9)};
    CHECK_FALSE(Nodalys::FindOneDecibelCompression(flat).has_value());
    const std::vector<std::string> warnings = Nodalys::ListCompressionWarnings(flat, false, true);
    REQUIRE(warnings.size() == 2);
    CHECK(warnings[0].contains("not small signal"));
    CHECK(warnings[1].contains("no 1 dB compression point"));
    // A sweep that ended early may not have reached the compression yet
    CHECK(Nodalys::ListCompressionWarnings(flat, false, false).size() == 1);
    CHECK_FALSE(Nodalys::FindOneDecibelCompression(std::vector{MakePoint(0.0, 10.0)}).has_value());
}

TEST_CASE("A two-tone sweep point computes IM3 in dBc, pointwise IP3 and dual-tone PAE", "[nodalys][hb][power_sweep]") {
    // Pin = -10 dBm per tone (0.1 mW => a1 = sqrt(0.2 mW)); Gain = 10 dB => Pout = 0 dBm (1 mW => |b2| = sqrt(2 mW))
    // IM3 = -50 dBc => Pim3 = -50 dBm (10 nW => |b_im3| = sqrt(20 nW)) => OIP3 = 25 dBm, IIP3 = 15 dBm
    const double a1 = Nodalys::FindIncidentWave(Nodalys::DbmToWatts(-10.0));
    const double b_fund = Nodalys::FindIncidentWave(Nodalys::DbmToWatts(0.0));
    const double b_im3 = Nodalys::FindIncidentWave(Nodalys::DbmToWatts(-50.0));
    const Nodalys::PowerSweepPoint point = Nodalys::MeasureTwoTonePowerSweepPoint({
        .Incident = a1,
        .Tone1Transmitted = {b_fund, 0.0},
        .Tone2Transmitted = {b_fund, 0.0},
        .Im3LowTransmitted = {b_im3, 0.0},
        .Im3HighTransmitted = {0.0, b_im3 * 0.5},
        .SupplyPowerWatts = 0.01,
    });
    CHECK_THAT(point.InputPowerDbm, WithinAbs(-10.0, 1e-9));
    CHECK_THAT(point.OutputPowerDbm, WithinAbs(0.0, 1e-9));
    CHECK_THAT(point.GainDecibels, WithinAbs(10.0, 1e-9));
    REQUIRE(point.TwoTone.has_value());
    CHECK_THAT(point.TwoTone->Im3LowDbc, WithinAbs(-50.0, 1e-9));
    CHECK_THAT(point.TwoTone->Im3HighDbc, WithinAbs(-50.0 + 20.0 * std::log10(0.5), 1e-9));
    REQUIRE(point.TwoTone->InputInterceptDbm.has_value());
    REQUIRE(point.TwoTone->OutputInterceptDbm.has_value());
    CHECK_THAT(*point.TwoTone->InputInterceptDbm, WithinAbs(15.0, 1e-9));
    CHECK_THAT(*point.TwoTone->OutputInterceptDbm, WithinAbs(25.0, 1e-9));
    REQUIRE(point.PowerAddedEfficiencyPercent.has_value());
    // Total RF out = 2 mW, total RF in = 0.2 mW, supply = 10 mW => PAE = 18%
    CHECK_THAT(*point.PowerAddedEfficiencyPercent, WithinAbs(18.0, 1e-9));
}

TEST_CASE("Two-tone IP3 extrapolation picks the small-signal 3:1 slope region and warns when absent",
          "[nodalys][hb][power_sweep]") {
    const auto make_two_tone = [](const double pin_dbm, const double pout_dbm, const double im3_dbm) {
        Nodalys::PowerSweepPoint p = MakePoint(pin_dbm, pout_dbm - pin_dbm);
        p.TwoTone = Nodalys::TwoTonePowerMetrics{.Tone1OutputPowerDbm = pout_dbm,
                                                 .Tone2OutputPowerDbm = pout_dbm,
                                                 .Im3LowOutputPowerDbm = im3_dbm,
                                                 .Im3HighOutputPowerDbm = im3_dbm,
                                                 .Im3LowDbc = im3_dbm - pout_dbm,
                                                 .Im3HighDbc = im3_dbm - pout_dbm,
                                                 .InputInterceptDbm = pin_dbm + (pout_dbm - im3_dbm) / 2.0,
                                                 .OutputInterceptDbm = pout_dbm + (pout_dbm - im3_dbm) / 2.0};
        return p;
    };
    // Small-signal 1:1 / 3:1 region (-30..-20 dBm => IIP3 = 15 dBm, OIP3 = 25 dBm) followed by compression
    const std::vector<Nodalys::PowerSweepPoint> swept = {make_two_tone(-30.0, -20.0, -110.0),
                                                         make_two_tone(-20.0, -10.0, -80.0),
                                                         make_two_tone(0.0, 8.0, -24.0)};
    const auto ip3 = Nodalys::FindThirdOrderIntercept(swept);
    REQUIRE(ip3.has_value());
    CHECK_THAT(ip3->InputPowerDbm, WithinAbs(15.0, 1e-9));
    CHECK_THAT(ip3->OutputPowerDbm, WithinAbs(25.0, 1e-9));
    CHECK(Nodalys::ListInterceptWarnings(swept, true, true).empty());

    const std::vector<Nodalys::PowerSweepPoint> floor_only = {make_two_tone(-30.0, -20.0, -300.0),
                                                              make_two_tone(-20.0, -10.0, -300.0)};
    CHECK_FALSE(Nodalys::FindThirdOrderIntercept(floor_only).has_value());
    const auto floor_warnings = Nodalys::ListInterceptWarnings(floor_only, false, true);
    REQUIRE(floor_warnings.size() == 1);
    CHECK(floor_warnings[0].contains("numerical floor"));
}
