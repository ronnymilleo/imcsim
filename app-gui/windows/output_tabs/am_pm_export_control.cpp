/**
 * @file    am_pm_export_control.cpp
 * @brief   The button of the power sweep view that saves its AM/AM-AM/PM table, the CSV a behavioral model of the
 *          amplifier reads.
 */

#include "windows/output_tabs/am_pm_export_control.h"

#include "imgui.h"
#include "results/am_pm_table_csv.h"
#include "simulation/am_pm_table.h"
#include <expected>
#include <utility>

namespace GUI {

namespace {

/// Names the file after the schematic, as "amplifier-am-pm.csv".
constexpr const char *FILE_SUFFIX = "am-pm";

} // namespace

/**
 * @brief   Tells what the export button does, or why it is disabled.
 * @param[in] result  The power sweep shown.
 * @return  The reason the sweep makes no table, such as a sweep still running or with a single point; otherwise what
 *          the file holds.
 */
std::string GetAmPmExportTooltip(const Core::PowerSweep &result) {
    if (std::optional<std::string> blocker = Core::CheckAmPmTable(result)) {
        return std::move(*blocker);
    }
    return "Saves the output power and the phase shift of S21 against the input power as a CSV table, the AM/AM-AM/PM "
           "model of the amplifier";
}

/**
 * @brief   The button that asks where to save the AM/AM-AM/PM table, disabled while the sweep makes none, with the
 *          reason in its tooltip.
 * @param[in]     result          The power sweep shown.
 * @param[in,out] exporter        Asks where to save the file and writes it.
 * @param[in]     schematic_path  File of the schematic, which names the file, or no value for an unsaved schematic.
 */
void DrawAmPmExportButton(const Core::PowerSweep &result,
                          PlotExporter &exporter,
                          const std::optional<std::filesystem::path> &schematic_path) {
    const bool is_enabled = !Core::CheckAmPmTable(result).has_value();
    ImGui::BeginDisabled(!is_enabled);
    const bool is_clicked = ImGui::Button("Export AM/AM-AM/PM table...");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", GetAmPmExportTooltip(result).c_str());
    }
    if (!is_clicked || !is_enabled) {
        return;
    }
    if (const std::expected<Core::AmPmTable, std::string> table = Core::BuildAmPmTable(result)) {
        exporter.StartText(FormatAmPmTableCsv(*table), schematic_path, FILE_SUFFIX);
    }
}

} // namespace GUI
