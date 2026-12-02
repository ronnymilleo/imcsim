/**
 * @file    am_pm_table_tests.cpp
 * @brief   Tests for the AM/AM-AM/PM table of a harmonic balance power sweep.
 */

#include "simulation/am_pm_table.h"
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {

Core::PowerSweepPoint MakePoint(const double input_dbm, const double output_dbm, const double phase_degrees) {
    return {.InputPowerDbm = input_dbm,
            .OutputPowerDbm = output_dbm,
            .GainDecibels = output_dbm - input_dbm,
            .TransmissionS21 = {},
            .PhaseDegrees = phase_degrees,
            .SupplyPowerWatts = 0.0,
            .PowerAddedEfficiencyPercent = std::nullopt};
}

/**
 * @brief   A compressing amplifier whose phase lags more as it compresses, past -180 degrees thanks to the unwrapping.
 */
Core::PowerSweep MakeSweep() {
    return {.FundamentalFrequency = 1e9,
            .InputReferenceOhms = 50.0,
            .OutputReferenceOhms = 75.0,
            .Points = {MakePoint(-20.0, -5.0, -175.0), MakePoint(-10.0, 4.5, -178.5), MakePoint(0.0, 11.0, -190.25)},
            .OneDecibelCompression = std::nullopt,
            .Warnings = {},
            .IsComplete = true};
}

} // namespace

TEST_CASE("The AM/PM of a power sweep is the phase of S21 less the one at the first point", "[am_pm_table]") {
    CHECK(Core::ListPhaseShiftsDegrees(MakeSweep()) == std::vector<double>{0.0, -3.5, -15.25});
    CHECK(Core::GetPhaseShiftDegrees(MakeSweep(), 2) == -15.25);
    CHECK(Core::ListPhaseShiftsDegrees(Core::PowerSweep{}).empty());
}

TEST_CASE("A finished power sweep makes a table of output power and phase shift in the impedance of port 1",
          "[am_pm_table]") {
    const std::expected<Core::AmPmTable, std::string> table = Core::BuildAmPmTable(MakeSweep());
    REQUIRE(table.has_value());
    // The input reference, not the load, is the one the available input power is taken in
    CHECK(table->ReferenceOhms == 50.0);
    CHECK(table->Points
          == std::vector<Core::AmPmPoint>{{.InputPowerDbm = -20.0, .OutputPowerDbm = -5.0, .PhaseShiftDegrees = 0.0},
                                          {.InputPowerDbm = -10.0, .OutputPowerDbm = 4.5, .PhaseShiftDegrees = -3.5},
                                          {.InputPowerDbm = 0.0, .OutputPowerDbm = 11.0, .PhaseShiftDegrees = -15.25}});
}

TEST_CASE("A power sweep makes no table while it is not complete, short, or holds values a file cannot",
          "[am_pm_table]") {
    CHECK_FALSE(Core::CheckAmPmTable(MakeSweep()).has_value());

    Core::PowerSweep running = MakeSweep();
    running.IsComplete = false;
    CHECK(Core::CheckAmPmTable(running)->contains("not complete"));
    CHECK(Core::BuildAmPmTable(running).error() == Core::CheckAmPmTable(running));

    Core::PowerSweep single = MakeSweep();
    single.Points.resize(1);
    CHECK(Core::CheckAmPmTable(single)->contains("at least 2 points, and the power sweep has 1"));

    Core::PowerSweep no_reference = MakeSweep();
    no_reference.InputReferenceOhms = 0.0;
    CHECK(Core::CheckAmPmTable(no_reference)->contains("reference impedance"));

    Core::PowerSweep not_a_number = MakeSweep();
    not_a_number.Points[1].PhaseDegrees = std::numeric_limits<double>::quiet_NaN();
    CHECK(Core::CheckAmPmTable(not_a_number)->contains("Point 2"));

    Core::PowerSweep falling = MakeSweep();
    falling.Points[2].InputPowerDbm = -10.0;
    CHECK(Core::CheckAmPmTable(falling)->contains("does not rise at point 3"));
}
