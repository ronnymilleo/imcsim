/**
 * @file    am_pm_table_csv_tests.cpp
 * @brief   Tests for the CSV file of the AM/AM-AM/PM table of a power sweep.
 */

#include "results/am_pm_table_csv.h"
#include <catch2/catch_test_macros.hpp>

namespace {

Core::AmPmTable MakeTable() {
    return {.ReferenceOhms = 50.0,
            .Points = {{.InputPowerDbm = -20.0, .OutputPowerDbm = -5.0, .PhaseShiftDegrees = 0.0},
                       {.InputPowerDbm = -10.0, .OutputPowerDbm = 4.5, .PhaseShiftDegrees = -3.5},
                       {.InputPowerDbm = 0.5, .OutputPowerDbm = 11.125, .PhaseShiftDegrees = -15.25}}};
}

} // namespace

TEST_CASE("An AM/AM-AM/PM table is written as its versioned CSV, line by line", "[am_pm_table_csv]") {
    CHECK(GUI::FormatAmPmTableCsv(MakeTable())
          == "# imcsim AM/AM-AM/PM table v1\n"
             "# reference_impedance_ohm=50\n"
             "input_power_dbm,output_power_dbm,phase_shift_deg\n"
             "-20,-5,0\n"
             "-10,4.5,-3.5\n"
             "0.5,11.125,-15.25\n");
}
