/**
 * @file    operating_point_view_tests.cpp
 * @brief   Tests of what the Output window shows of an operating point: the names of its nodes and its table of DC
 *          values.
 */

#include "results/operating_point_view.h"

#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>

TEST_CASE("A node is named by its number, after the name of its net label when it has one", "[operating_point_view]") {
    CHECK(GUI::FormatNodeName(0, std::nullopt) == "0 (ground)");
    // Ground keeps its own name, whatever label sits on it
    CHECK(GUI::FormatNodeName(0, "GND") == "0 (ground)");
    CHECK(GUI::FormatNodeName(3, "OUT") == "OUT (3)");
    CHECK(GUI::FormatNodeName(4, std::nullopt) == "4");
}

TEST_CASE("The operating point is one table of the node voltages, then the currents", "[operating_point_view]") {
    Core::OperatingPoint operating_point;
    operating_point.NodeVoltages = {0.0, 12.0, 4.7};
    operating_point.Currents = {{.Name = "R1", .Current = -1.5e-3}};
    const GUI::Connectivity connectivity({}, {});
    const GUI::ResultTable table = GUI::TabulateOperatingPoint(operating_point, connectivity);

    CHECK(table.Columns == std::vector<std::string>{"Name", "Quantity", "Value"});
    REQUIRE(table.Rows.size() == 4);
    CHECK(table.Rows[0]
          == std::vector<GUI::ResultCell>{GUI::MakeTextCell("0 (ground)"),
                                          GUI::MakeTextCell("Voltage"),
                                          {.Text = "0V", .Value = 0.0}});
    CHECK(table.Rows[2][0].Text == "2");
    CHECK(table.Rows[2][2] == GUI::ResultCell{.Text = "4.700V", .Value = 4.7});
    CHECK(table.Rows[3]
          == std::vector<GUI::ResultCell>{GUI::MakeTextCell("R1"),
                                          GUI::MakeTextCell("Current"),
                                          {.Text = "-1.500mA", .Value = -1.5e-3}});
}
