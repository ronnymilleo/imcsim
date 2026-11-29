/**
 * @file    operating_point_view.h
 * @brief   What the Output window shows of an operating point: the names of its nodes and its table of DC values.
 * @details Pure functions with no ImGui, so the tests run them; the drawing is in the operating point tab.
 */

#ifndef IMCSIM_OPERATING_POINT_VIEW_H
#define IMCSIM_OPERATING_POINT_VIEW_H

#include "results/result_table.h"
#include "schematic/connectivity.h"
#include "simulation/simulation_results.h"
#include <cstddef>
#include <optional>
#include <string>

namespace GUI {

// Labels
std::string FormatNodeName(std::size_t node, const std::optional<std::string> &net);

// Table
ResultTable TabulateOperatingPoint(const Core::OperatingPoint &operating_point, const Connectivity &connectivity);

} // namespace GUI

#endif // IMCSIM_OPERATING_POINT_VIEW_H
