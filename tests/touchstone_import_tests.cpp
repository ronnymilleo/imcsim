/**
 * @file    touchstone_import_tests.cpp
 * @brief   Tests for reading the S-parameters of a one-port or two-port network from a Touchstone version 1 file.
 */

#include "simulation/touchstone_import.h"

#include "simulation/touchstone_export.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <complex>
#include <cstddef>
#include <numbers>
#include <string>
#include <utility>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double TOLERANCE = 1e-12;

void CheckClose(const std::complex<double> actual, const std::complex<double> expected, const double tolerance) {
    CHECK_THAT(actual.real(), WithinAbs(expected.real(), tolerance));
    CHECK_THAT(actual.imag(), WithinAbs(expected.imag(), tolerance));
}

std::complex<double> Polar(const double magnitude, const double degrees) {
    return std::polar(magnitude, degrees * std::numbers::pi / 180.0);
}

} // namespace

TEST_CASE("A one-port file in magnitude and angle reads with its unit and reference impedance", "[touchstone_import]") {
    const std::string text = "! Antenna measured on a VNA\n"
                             "# MHz S MA R 75\n"
                             "100 0.5 -90 ! first point\n"
                             "\n"
                             "200 0.25 45\n";
    const auto data = Core::ParseTouchstone(text, 1);
    REQUIRE(data.has_value());
    CHECK(data->ReferenceOhms == 75.0);
    REQUIRE(data->Points.size() == 2);
    CHECK(data->Points[0].FrequencyHz == 100e6);
    CHECK(data->Points[1].FrequencyHz == 200e6);
    CheckClose(data->Points[0].Matrix[0], Polar(0.5, -90.0), TOLERANCE);
    CheckClose(data->Points[1].Matrix[0], Polar(0.25, 45.0), TOLERANCE);
}

TEST_CASE("A two-port file lists S11 S21 S12 S22, which are stored row by row", "[touchstone_import]") {
    const std::string text = "# Hz S RI R 50\n"
                             "1e6 0.11 0 0.21 0 0.12 0 0.22 0\n";
    const auto data = Core::ParseTouchstone(text, 2);
    REQUIRE(data.has_value());
    REQUIRE(data->Points.size() == 1);
    const auto &matrix = data->Points[0].Matrix;
    REQUIRE(matrix.size() == 4);
    CHECK(matrix[0] == std::complex<double>(0.11, 0.0)); // S11
    CHECK(matrix[1] == std::complex<double>(0.12, 0.0)); // S12
    CHECK(matrix[2] == std::complex<double>(0.21, 0.0)); // S21
    CHECK(matrix[3] == std::complex<double>(0.22, 0.0)); // S22
}

TEST_CASE("Decibels, the defaults of a bare option line and lowercase keywords read as the format says",
          "[touchstone_import]") {
    SECTION("decibels and angle") {
        const auto data = Core::ParseTouchstone("# khz s db r 50\n1 -6.020599913 180\n", 1);
        REQUIRE(data.has_value());
        CHECK(data->Points[0].FrequencyHz == 1e3);
        CheckClose(data->Points[0].Matrix[0], {-0.5, 0.0}, 1e-9);
    }
    SECTION("gigahertz, magnitude and angle and 50 ohm when the option line says nothing") {
        const auto data = Core::ParseTouchstone("#\n2 0.1 0\n", 1);
        REQUIRE(data.has_value());
        CHECK(data->Points[0].FrequencyHz == 2e9);
        CHECK(data->ReferenceOhms == 50.0);
        CheckClose(data->Points[0].Matrix[0], {0.1, 0.0}, TOLERANCE);
    }
    SECTION("only the first option line counts") {
        const auto data = Core::ParseTouchstone("# Hz S RI R 50\n# GHz S MA R 75\n1 0.1 0.2\n", 1);
        REQUIRE(data.has_value());
        CHECK(data->Points[0].FrequencyHz == 1.0);
        CHECK(data->ReferenceOhms == 50.0);
    }
}

TEST_CASE("The noise parameters after the S-parameters of a two-port are skipped", "[touchstone_import]") {
    // The noise block starts again from a lower frequency, five numbers to a line
    const std::string text = "# GHz S MA R 50\n"
                             "1 0.1 0 0.9 -10 0.9 -10 0.1 0\n"
                             "2 0.2 0 0.8 -20 0.8 -20 0.2 0\n"
                             "! noise parameters\n"
                             "1 0.5 0.3 45 0.2\n"
                             "2 0.6 0.3 50 0.2\n";
    const auto data = Core::ParseTouchstone(text, 2);
    REQUIRE(data.has_value());
    CHECK(data->Points.size() == 2);
}

TEST_CASE("A file that cannot be read says why and on which line", "[touchstone_import]") {
    SECTION("other network parameters") {
        const auto data = Core::ParseTouchstone("# GHz Y RI R 50\n1 0.1 0\n", 1);
        REQUIRE_FALSE(data.has_value());
        CHECK_THAT(data.error(), ContainsSubstring("Y-parameters"));
    }
    SECTION("a word that is not a number") {
        const auto data = Core::ParseTouchstone("# GHz S MA R 50\n1 0.1 abc\n", 1);
        REQUIRE_FALSE(data.has_value());
        CHECK_THAT(data.error(), ContainsSubstring("Line 2"));
        CHECK_THAT(data.error(), ContainsSubstring("\"abc\""));
    }
    SECTION("frequencies that go back") {
        const auto data = Core::ParseTouchstone("# GHz S MA R 50\n2 0.1 0\n1 0.2 0\n", 1);
        REQUIRE_FALSE(data.has_value());
        CHECK_THAT(data.error(), ContainsSubstring("Line 3: the frequencies do not increase"));
    }
    SECTION("a last frequency with numbers missing") {
        const auto data = Core::ParseTouchstone("# GHz S MA R 50\n1 0.1 0 0.9 0 0.9 0\n", 2);
        REQUIRE_FALSE(data.has_value());
        CHECK_THAT(data.error(), ContainsSubstring("has 7 numbers, and a 2-port needs 9"));
    }
    SECTION("a reference impedance that is not positive") {
        const auto data = Core::ParseTouchstone("# GHz S MA R 0\n1 0.1 0\n", 1);
        REQUIRE_FALSE(data.has_value());
        CHECK_THAT(data.error(), ContainsSubstring("reference impedance"));
    }
    SECTION("a Touchstone 2.0 keyword") {
        const auto data = Core::ParseTouchstone("[Version] 2.0\n# GHz S MA R 50\n", 1);
        REQUIRE_FALSE(data.has_value());
        CHECK_THAT(data.error(), ContainsSubstring("Touchstone 2.0"));
    }
    SECTION("no data at all") {
        const auto data = Core::ParseTouchstone("! only a comment\n# GHz S MA R 50\n", 1);
        REQUIRE_FALSE(data.has_value());
        CHECK_THAT(data.error(), ContainsSubstring("no S-parameters"));
    }
}

TEST_CASE("A file written by the S-parameter export reads back to the same matrices in every unit and format",
          "[touchstone_import]") {
    Core::SParameters result;
    result.Frequencies = {1e9, 2e9};
    result.ReferenceOhms = {50.0, 50.0};
    result.Values = {{0.1, 0.0}, {0.2, 0.3}, {0.3, -0.1}, {0.4, 0.0}, {0.5, 0.1}, {0.6, 0.0}, {0.7, 0.2}, {0.8, 0.0}};

    // Ten significant digits are written, so the values come back within the precision of the last digit
    for (const Core::TouchstoneFrequencyUnit unit : Core::TOUCHSTONE_UNITS) {
        for (const Core::TouchstoneFormat format : Core::TOUCHSTONE_FORMATS) {
            INFO(Core::GetTouchstoneUnitName(unit) << " " << Core::GetTouchstoneFormatName(format));
            const auto text = Core::FormatTouchstone(result, {.Unit = unit, .Format = format});
            REQUIRE(text.has_value());
            const auto data = Core::ParseTouchstone(*text, 2);
            REQUIRE(data.has_value());
            CHECK(data->ReferenceOhms == 50.0);
            REQUIRE(data->Points.size() == 2);
            for (std::size_t frequency = 0; frequency < 2; ++frequency) {
                CHECK_THAT(data->Points[frequency].FrequencyHz, WithinRel(result.Frequencies[frequency], 1e-9));
                for (int position = 0; position < 4; ++position) {
                    const auto [row, column] = std::pair{position / 2 + 1, position % 2 + 1};
                    CheckClose(data->Points[frequency].Matrix[static_cast<std::size_t>(position)],
                               result.Get(frequency, row, column),
                               1e-8);
                }
            }
        }
    }
}
