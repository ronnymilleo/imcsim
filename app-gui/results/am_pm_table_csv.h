/**
 * @file    am_pm_table_csv.h
 * @brief   Writes the AM/AM-AM/PM table of a power sweep as a CSV file, the behavioral model of an amplifier that other
 *          programs read.
 * @details Pure functions with no ImGui, so the tests run them. The user guide describes the format.
 */

#ifndef IMCSIM_AM_PM_TABLE_CSV_H
#define IMCSIM_AM_PM_TABLE_CSV_H

#include "simulation/am_pm_table.h"
#include <string>

namespace GUI {

// Writing
std::string FormatAmPmTableCsv(const Core::AmPmTable &table);

} // namespace GUI

#endif // IMCSIM_AM_PM_TABLE_CSV_H
