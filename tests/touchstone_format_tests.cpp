/**
 * @file    touchstone_format_tests.cpp
 * @brief   Tests of what the Touchstone version 1 format says, shared by its reader and its writer.
 */

#include "simulation/touchstone_format.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <complex>
#include <string>

using Catch::Matchers::WithinAbs;

TEST_CASE("Each unit and format has one name, written as tools write it and read in any case", "[touchstone_format]") {
    for (const Core::TouchstoneFrequencyUnit unit : Core::TOUCHSTONE_UNITS) {
        CHECK(Core::ParseTouchstoneUnit(Core::GetTouchstoneUnitName(unit)) == unit);
    }
    for (const Core::TouchstoneFormat format : Core::TOUCHSTONE_FORMATS) {
        CHECK(Core::ParseTouchstoneFormat(Core::GetTouchstoneFormatName(format)) == format);
    }
    CHECK(std::string(Core::GetTouchstoneUnitName(Core::TouchstoneFrequencyUnit::KHZ)) == "kHz");
    CHECK(Core::GetTouchstoneHertzPerUnit(Core::TouchstoneFrequencyUnit::MHZ) == 1e6);
    CHECK(Core::ParseTouchstoneUnit("GHZ") == Core::TouchstoneFrequencyUnit::GHZ);
    CHECK(Core::ParseTouchstoneUnit("mhz") == Core::TouchstoneFrequencyUnit::MHZ);
    CHECK_FALSE(Core::ParseTouchstoneUnit("THz").has_value());
    CHECK(std::string(Core::GetTouchstoneFormatName(Core::TouchstoneFormat::DECIBEL_ANGLE)) == "DB");
    CHECK(Core::ParseTouchstoneFormat("ri") == Core::TouchstoneFormat::REAL_IMAGINARY);
    CHECK_FALSE(Core::ParseTouchstoneFormat("S").has_value());
}

TEST_CASE("A value is written as two numbers of its format and read back from them", "[touchstone_format]") {
    const std::complex<double> value(0.3, -0.4);
    for (const Core::TouchstoneFormat format : Core::TOUCHSTONE_FORMATS) {
        const auto [first, second] = Core::ToTouchstonePair(value, format);
        const std::complex<double> read = Core::FromTouchstonePair(first, second, format);
        CHECK_THAT(read.real(), WithinAbs(value.real(), 1e-12));
        CHECK_THAT(read.imag(), WithinAbs(value.imag(), 1e-12));
    }
    // 0.5 is -6.02 dB; the angle is in degrees
    const auto [decibels, degrees] = Core::ToTouchstonePair({-0.5, 0.0}, Core::TouchstoneFormat::DECIBEL_ANGLE);
    CHECK_THAT(decibels, WithinAbs(-6.0206, 1e-4));
    CHECK_THAT(degrees, WithinAbs(180.0, 1e-12));
}

TEST_CASE("A two-port line is S11 S21 S12 S22, and any other matrix goes row by row", "[touchstone_format]") {
    CHECK(Core::GetTouchstoneEntry(2, 0) == Core::TouchstoneEntry{.Row = 1, .Column = 1});
    CHECK(Core::GetTouchstoneEntry(2, 1) == Core::TouchstoneEntry{.Row = 2, .Column = 1});
    CHECK(Core::GetTouchstoneEntry(2, 2) == Core::TouchstoneEntry{.Row = 1, .Column = 2});
    CHECK(Core::GetTouchstoneEntry(2, 3) == Core::TouchstoneEntry{.Row = 2, .Column = 2});
    CHECK(Core::GetTouchstoneEntry(3, 1) == Core::TouchstoneEntry{.Row = 1, .Column = 2});
    CHECK(Core::GetTouchstoneEntry(3, 3) == Core::TouchstoneEntry{.Row = 2, .Column = 1});
    CHECK(Core::GetTouchstoneEntry(1, 0) == Core::TouchstoneEntry{.Row = 1, .Column = 1});
}

TEST_CASE("The extension counts the ports, and the ports are read back from it in either case", "[touchstone_format]") {
    CHECK(Core::GetTouchstoneExtension(1) == ".s1p");
    CHECK(Core::GetTouchstoneExtension(2) == ".s2p");
    CHECK(Core::GetTouchstoneExtension(12) == ".s12p");
    CHECK(Core::GetTouchstoneFilePortCount("filter.s2p") == 2);
    CHECK(Core::GetTouchstoneFilePortCount("/data/ANTENNA.S1P") == 1);
    CHECK(Core::GetTouchstoneFilePortCount("coupler.s4p") == 4);
    CHECK_FALSE(Core::GetTouchstoneFilePortCount("filter.csv").has_value());
    CHECK_FALSE(Core::GetTouchstoneFilePortCount("filter.sp").has_value());
    CHECK_FALSE(Core::GetTouchstoneFilePortCount("filter.s0p").has_value());
    CHECK_FALSE(Core::GetTouchstoneFilePortCount("s2p").has_value());
}
