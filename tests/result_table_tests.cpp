/**
 * @file    result_table_tests.cpp
 * @brief   Tests for a table of a result as the Output window shows it, written as a Markdown or a CSV table.
 */

#include "results/result_table.h"

#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <limits>

namespace {

/**
 * @brief   Two parts with a value each, one of whose names holds a comma and a quote, and an open impedance.
 */
GUI::ResultTable MakeTable() {
    return {.Columns = {"Part", "Value"},
            .Rows = {{GUI::MakeTextCell("R1"), GUI::MakeMeasurementCell(4700.0, "Ohm")},
                     {GUI::MakeTextCell("X1, \"amp\""), GUI::MakeMeasurementCell(1.5e-6, "F")},
                     {GUI::MakeTextCell("Input"), GUI::MakeTextCell("open")}}};
}

} // namespace

TEST_CASE("A measured cell shows its value rounded with its unit and keeps the number unrounded", "[result_table]") {
    CHECK(GUI::MakeMeasurementCell(4712.34, "V") == GUI::ResultCell{.Text = "4.712kV", .Value = 4712.34});
    CHECK(GUI::MakeMeasurementCell(0.0, "") == GUI::ResultCell{.Text = "0", .Value = 0.0});
    CHECK_FALSE(GUI::MakeTextCell("open").Value.has_value());
}

TEST_CASE("The CSV holds the numbers unrounded rather than the text the screen shows", "[result_table]") {
    CHECK(GUI::FormatResultTableCsv(MakeTable())
          == "Part,Value\n"
             "R1,4700\n"
             "\"X1, \"\"amp\"\"\",1.5e-06\n"
             "Input,open\n");
}

TEST_CASE("The CSV quotes headers and text that hold commas, quotes or line breaks", "[result_table]") {
    const GUI::ResultTable table = {.Columns = {"Gain, V/V", "Note"},
                                    .Rows = {{GUI::MakeTextCell("a\nb"), GUI::MakeTextCell("\"x\"")}}};
    CHECK(GUI::FormatResultTableCsv(table)
          == "\"Gain, V/V\",Note\n"
             "\"a\nb\",\"\"\"x\"\"\"\n");
}

TEST_CASE("A number the CSV cannot hold, and a cell a row lacks, are written as text and empty", "[result_table]") {
    const GUI::ResultTable table = {
        .Columns = {"Name", "Value", "Unit"},
        .Rows = {{GUI::MakeTextCell("Q"), {.Text = "inf", .Value = std::numeric_limits<double>::infinity()}}}};
    CHECK(GUI::FormatResultTableCsv(table)
          == "Name,Value,Unit\n"
             "Q,inf,\n");
    CHECK(GUI::FormatResultTableMarkdown(table)
          == "| Name | Value | Unit |\n"
             "| --- | --- | --- |\n"
             "| Q | inf |  |\n");
}

TEST_CASE("The Markdown shows the texts of the screen, each cell between pipes under a separator per column",
          "[result_table]") {
    CHECK(GUI::FormatResultTableMarkdown(MakeTable())
          == "| Part | Value |\n"
             "| --- | --- |\n"
             "| R1 | 4.700kOhm |\n"
             "| X1, \"amp\" | 1.500uF |\n"
             "| Input | open |\n");
}

TEST_CASE("A pipe inside a Markdown cell is escaped, so it does not split the cell", "[result_table]") {
    const GUI::ResultTable table = {.Columns = {"A|B"}, .Rows = {{GUI::MakeTextCell("x|y")}}};
    CHECK(GUI::FormatResultTableMarkdown(table)
          == "| A\\|B |\n"
             "| --- |\n"
             "| x\\|y |\n");
}
