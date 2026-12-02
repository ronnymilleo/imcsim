/**
 * @file    am_pm_export_control_tests.cpp
 * @brief   Tests for the button of the power sweep view that saves its AM/AM-AM/PM table.
 */

#include "windows/output_tabs/am_pm_export_control.h"
#include <catch2/catch_test_macros.hpp>

namespace {

Core::PowerSweepPoint MakePoint(const double input_dbm, const double output_dbm) {
    return {.InputPowerDbm = input_dbm,
            .OutputPowerDbm = output_dbm,
            .GainDecibels = output_dbm - input_dbm,
            .TransmissionS21 = {},
            .PhaseDegrees = -170.0,
            .SupplyPowerWatts = 0.0,
            .PowerAddedEfficiencyPercent = std::nullopt};
}

Core::PowerSweep MakeSweep() {
    return {.FundamentalFrequency = 1e6,
            .InputReferenceOhms = 50.0,
            .OutputReferenceOhms = 50.0,
            .Points = {MakePoint(-10.0, 5.0), MakePoint(0.0, 13.0)},
            .OneDecibelCompression = std::nullopt,
            .Warnings = {},
            .IsComplete = true};
}

} // namespace

TEST_CASE("The AM/AM-AM/PM export tells what it saves, or why a sweep has no table yet", "[am_pm_export_control]") {
    CHECK(GUI::GetAmPmExportTooltip(MakeSweep()).contains("AM/AM-AM/PM"));

    // While disabled, the tooltip gives the reason the table checks found
    Core::PowerSweep running = MakeSweep();
    running.IsComplete = false;
    CHECK(GUI::GetAmPmExportTooltip(running).contains("not complete"));
    Core::PowerSweep single = MakeSweep();
    single.Points.resize(1);
    CHECK(GUI::GetAmPmExportTooltip(single).contains("at least 2 points"));
}
