/**
 * @file    result_table_actions.h
 * @brief   The buttons above a table of the Output window that copy it as Markdown and export it as CSV.
 */

#ifndef IMCSIM_RESULT_TABLE_ACTIONS_H
#define IMCSIM_RESULT_TABLE_ACTIONS_H

#include "plots/plot_exporter.h"
#include "results/result_table.h"
#include <filesystem>
#include <optional>
#include <string>

namespace GUI {

// Actions
void DrawResultTableActions(const ResultTable &table,
                            PlotExporter &exporter,
                            const std::optional<std::filesystem::path> &schematic_path,
                            const std::string &file_suffix);

} // namespace GUI

#endif // IMCSIM_RESULT_TABLE_ACTIONS_H
