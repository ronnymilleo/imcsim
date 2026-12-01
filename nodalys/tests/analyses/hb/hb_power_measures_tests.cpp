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
