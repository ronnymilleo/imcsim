/**
 * @file    transfer_function_view.cpp
 * @brief   What the Output window shows of a transfer function: its table of gain and impedances.
 */

#include "results/transfer_function_view.h"

#include "results/trace_statistics.h"
#include <cmath>
#include <format>
#include <string>
#include <vector>

namespace GUI {

namespace {

/**
 * @brief   The row of an impedance; one that ngspice reports as practically infinite, such as an input path held open,
 *          reads as an open circuit instead of a giant number.
 */
std::vector<ResultCell> MakeImpedanceRow(const char *name, const double ohms) {
    if (!std::isfinite(ohms) || std::abs(ohms) >= OPEN_RESISTANCE) {
        return {MakeTextCell(name), MakeTextCell("open"), MakeTextCell("")};
    }
    return {MakeTextCell(name), MakeMeasurementCell(ohms, ""), MakeTextCell("Ohm")};
}

} // namespace

/**
 * @brief   Lays the transfer function out as a table of its three small-signal DC values.
 * @param[in] transfer  The result.
 * @return  The columns Quantity, Value and Unit, and a row each for the gain, the input impedance and the output
 *          impedance; an open impedance has no number and no unit.
 */
ResultTable TabulateTransferFunction(const Core::TransferFunction &transfer) {
    // The gain is a ratio of like units for a voltage source and a transimpedance for a current source
    const std::vector<ResultCell> gain = {MakeTextCell("Gain"),
                                          MakeMeasurementCell(transfer.Gain, ""),
                                          MakeTextCell(std::format("V/{}", transfer.InputUnit))};
    return {.Columns = {"Quantity", "Value", "Unit"},
            .Rows = {gain,
                     MakeImpedanceRow("Input impedance", transfer.InputImpedance),
                     MakeImpedanceRow("Output impedance", transfer.OutputImpedance)}};
}

} // namespace GUI
