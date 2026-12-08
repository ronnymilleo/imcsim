/**
 * @file    measure_format_tests.cpp
 * @brief   Tests for how a measured value is written: with a SPICE suffix, or with two fixed decimals for the units
 *          that read better that way.
 */

#include "results/measure_format.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Decibels, degrees and percentages take two fixed decimals, other units a SPICE suffix", "[measure_format]") {
    CHECK(GUI::FormatMeasureValue(-3.0103, "dB") == "-3.01dB");
    CHECK(GUI::FormatMeasureValue(45.0, "°") == "45.00°");
    CHECK(GUI::FormatMeasureValue(0.5, "%") == "0.50%");
    CHECK(GUI::FormatMeasureValue(4712.34, "V") == "4.712kV");
    // A millidecibel droop, which a suffix would write -1.000m, rounds to zero and never to "-0.00"
    CHECK(GUI::FormatMeasureValue(-0.001, "dB") == "0.00dB");
}

TEST_CASE("A value without a unit, such as a ratio, takes a SPICE suffix", "[measure_format]") {
    CHECK(GUI::FormatMeasureValue(1500.0, "") == "1.500k");
    CHECK(GUI::FormatQuantity(1500.0, "") == "1.500k");
    CHECK(GUI::FormatFixed(1.005, "") == "1.00");
}

TEST_CASE("The number alone is written the way its unit reads best, for a table with a column of units",
          "[measure_format]") {
    CHECK(GUI::FormatMeasureNumber(-3.0103, "dB") == "-3.01");
    CHECK(GUI::FormatMeasureNumber(4712.34, "V") == "4.712k");
    CHECK(GUI::FormatMeasureNumber(0.25, "") == "250.0m");
}
