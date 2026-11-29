/**
 * @file    result_table_actions.cpp
 * @brief   The buttons above a table of the Output window that copy it as Markdown and export it as CSV.
 */

#include "windows/output_tabs/result_table_actions.h"

#include "imgui.h"

namespace GUI {

/**
 * @brief   Draws the two buttons side by side and does what the one clicked asks.
 * @param[in]     table           The table as the tab shows it.
 * @param[in,out] exporter        Exporter whose save dialog the CSV button opens.
 * @param[in]     schematic_path  File of the schematic, which names the CSV file, or none for a schematic not saved.
 * @param[in]     file_suffix     Suffix the CSV file takes after the name of the schematic, such as "operating-point".
 */
void DrawResultTableActions(const ResultTable &table,
                            PlotExporter &exporter,
                            const std::optional<std::filesystem::path> &schematic_path,
                            const std::string &file_suffix) {
    if (ImGui::Button("Copy as Markdown")) {
        ImGui::SetClipboardText(FormatResultTableMarkdown(table).c_str());
    }
    ImGui::SetItemTooltip("Put the table on the clipboard, to paste into notes or documents");
    ImGui::SameLine();
    if (ImGui::Button("Export CSV...")) {
        exporter.StartText(FormatResultTableCsv(table), schematic_path, file_suffix);
    }
    ImGui::SetItemTooltip("Save the table as a CSV file, with its numbers unrounded and in SI units");
}

} // namespace GUI
