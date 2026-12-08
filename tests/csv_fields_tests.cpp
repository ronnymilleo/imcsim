/**
 * @file    csv_fields_tests.cpp
 * @brief   Tests for writing the fields of a CSV table: text quoted when it needs to be, and numbers that read back
 *          unchanged.
 */

#include "base/csv_fields.h"

#include <catch2/catch_test_macros.hpp>
#include <limits>

TEST_CASE("A field is quoted only when it holds a comma, a quote or a line break", "[csv_fields]") {
    CHECK(GUI::QuoteCsvField("R1") == "R1");
    CHECK(GUI::QuoteCsvField("V(OUT), V(IN)") == "\"V(OUT), V(IN)\"");
    // A quote inside the field is doubled
    CHECK(GUI::QuoteCsvField("say \"hi\"") == "\"say \"\"hi\"\"\"");
    CHECK(GUI::QuoteCsvField("two\nlines") == "\"two\nlines\"");
    CHECK(GUI::QuoteCsvField("carriage\rreturn") == "\"carriage\rreturn\"");
}

TEST_CASE("A number is written in full, with no scale suffix, and a missing one stays empty", "[csv_fields]") {
    CHECK(GUI::FormatCsvNumber(4700.0) == "4700");
    CHECK(GUI::FormatCsvNumber(-1e-6) == "-1e-06");
    // The shortest text that reads back as the same number, however many digits that takes
    CHECK(GUI::FormatCsvNumber(1.0 / 3.0) == "0.3333333333333333");
    CHECK(GUI::FormatCsvNumber(std::numeric_limits<double>::quiet_NaN()).empty());
    CHECK(GUI::FormatCsvNumber(std::numeric_limits<double>::infinity()).empty());
}
