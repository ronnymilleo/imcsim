/**
 * @file    transfer_function_view_tests.cpp
 * @brief   Tests of what the Output window shows of a transfer function: its table of gain and impedances.
 */

#include "results/transfer_function_view.h"

#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <limits>

TEST_CASE("The transfer function is a table of the gain and the two impedances, with their units",
          "[transfer_function_view]") {
    const Core::TransferFunction transfer = {.OutputNode = 2,
                                             .InputSource = "I1",
                                             .InputUnit = "A",
                                             .Gain = 1000.0,
                                             .InputImpedance = 50.0,
                                             .OutputImpedance = 2.2e3};
    const GUI::ResultTable table = GUI::TabulateTransferFunction(transfer);
    CHECK(table.Columns == std::vector<std::string>{"Quantity", "Value", "Unit"});
    REQUIRE(table.Rows.size() == 3);
    // A current source makes the gain a transimpedance
    CHECK(table.Rows[0]
          == std::vector<GUI::ResultCell>{GUI::MakeTextCell("Gain"),
                                          {.Text = "1.000k", .Value = 1000.0},
                                          GUI::MakeTextCell("V/A")});
    CHECK(table.Rows[1][0].Text == "Input impedance");
    CHECK(table.Rows[1][1] == GUI::ResultCell{.Text = "50.00", .Value = 50.0});
    CHECK(table.Rows[2][1] == GUI::ResultCell{.Text = "2.200k", .Value = 2.2e3});
    CHECK(table.Rows[2][2].Text == "Ohm");
}

TEST_CASE("An impedance that is practically infinite reads open, with no number and no unit",
          "[transfer_function_view]") {
    const Core::TransferFunction transfer = {.OutputNode = 2,
                                             .InputSource = "V1",
                                             .InputUnit = "V",
                                             .Gain = 0.5,
                                             .InputImpedance = std::numeric_limits<double>::infinity(),
                                             .OutputImpedance = 1e20};
    const GUI::ResultTable table = GUI::TabulateTransferFunction(transfer);
    REQUIRE(table.Rows.size() == 3);
    CHECK(table.Rows[0][2].Text == "V/V");
    CHECK(table.Rows[1][1] == GUI::MakeTextCell("open"));
    CHECK(table.Rows[1][2].Text.empty());
    CHECK(table.Rows[2][1] == GUI::MakeTextCell("open"));
}
