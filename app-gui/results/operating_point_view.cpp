/**
 * @file    operating_point_view.cpp
 * @brief   What the Output window shows of an operating point: the names of its nodes and its table of DC values.
 */

#include "results/operating_point_view.h"

#include <format>

namespace GUI {

/**
 * @brief   Names a node as the tables of the operating point show it: a node a net label named shows its name before
 *          its number.
 * @param[in] node  Number of the node.
 * @param[in] net   Name of the net label on the node, or none.
 * @return  Such as "0 (ground)", "OUT (3)" or "4".
 */
std::string FormatNodeName(const std::size_t node, const std::optional<std::string> &net) {
    if (node == 0) {
        return "0 (ground)";
    }
    return net ? std::format("{} ({})", *net, node) : std::format("{}", node);
}

/**
 * @brief   Lays the operating point out as one table, to copy or export: the node voltages, then the currents.
 * @param[in] operating_point  The result.
 * @param[in] connectivity     The names of nets, which a node shows before its number.
 * @return  The columns Name, Quantity and Value, and a row per node and per current, with the texts of the screen,
 *          such as "4.700V", and the values in volts and amperes.
 */
ResultTable TabulateOperatingPoint(const Core::OperatingPoint &operating_point, const Connectivity &connectivity) {
    ResultTable table{.Columns = {"Name", "Quantity", "Value"}, .Rows = {}};
    for (std::size_t node = 0; node < operating_point.NodeVoltages.size(); ++node) {
        const std::optional<std::string> net = connectivity.GetNetName(static_cast<int>(node));
        table.Rows.push_back({MakeTextCell(FormatNodeName(node, net)),
                              MakeTextCell("Voltage"),
                              MakeMeasurementCell(operating_point.NodeVoltages[node], "V")});
    }
    for (const Core::ComponentCurrent &current : operating_point.Currents) {
        table.Rows.push_back(
            {MakeTextCell(current.Name), MakeTextCell("Current"), MakeMeasurementCell(current.Current, "A")});
    }
    return table;
}

} // namespace GUI
