/**
 * @file    am_pm_table_csv.cpp
 * @brief   Writes the AM/AM-AM/PM table of a power sweep as a CSV file, the behavioral model of an amplifier that other
 *          programs read.
 * @details Pure functions with no ImGui, so the tests run them. The user guide describes the format.
 */

#include "results/am_pm_table_csv.h"

#include "base/csv_fields.h"
#include <format>
#include <string_view>

namespace GUI {

namespace {

/// Lets a reader tell this file from other CSV tables, and a later layout from this one.
constexpr std::string_view VERSION_LINE = "# imcsim AM/AM-AM/PM table v1";
constexpr std::string_view REFERENCE_PREFIX = "# reference_impedance_ohm=";
constexpr std::string_view COLUMNS_LINE = "input_power_dbm,output_power_dbm,phase_shift_deg";

} // namespace

/**
 * @brief   Writes an AM/AM-AM/PM table as the text of its file.
 * @details Numbers are unrounded, in the shortest form that reads back to the same double, so a model built from the
 *          file interpolates the very points the sweep found.
 * @param[in] table  The table, whose values are finite, as Core::BuildAmPmTable() makes it.
 * @return  The version line, the reference impedance line, the column names and one row per point, each line ended by
 *          a line feed.
 */
std::string FormatAmPmTableCsv(const Core::AmPmTable &table) {
    std::string text = std::format("{}\n{}{}\n{}\n",
                                   VERSION_LINE,
                                   REFERENCE_PREFIX,
                                   FormatCsvNumber(table.ReferenceOhms),
                                   COLUMNS_LINE);
    for (const Core::AmPmPoint &point : table.Points) {
        text += std::format("{},{},{}\n",
                            FormatCsvNumber(point.InputPowerDbm),
                            FormatCsvNumber(point.OutputPowerDbm),
                            FormatCsvNumber(point.PhaseShiftDegrees));
    }
    return text;
}

} // namespace GUI
