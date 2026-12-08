/**
 * @file    result_tables.cpp
 * @brief   The tabs of the Output window that are tables: the transfer function, the sensitivity and the truth table.
 */

#include "windows/output_tabs/result_tables.h"

#include "base/theme.h"
#include "circuit/components/logic_input.h"
#include "imgui.h"
#include "results/logic_trace.h"
#include "results/sensitivity_view.h"
#include "results/transfer_function_view.h"
#include "results/truth_table.h"
#include "schematic/probing.h"
#include "windows/output_tabs/plot_tab.h"
#include "windows/output_tabs/result_table_actions.h"
#include <algorithm>
#include <cfloat>
#include <optional>
#include <string>
#include <vector>

namespace GUI {

namespace {

/**
 * @brief   Whether each input of the table is high in the schematic as it is now, in the order of the table's inputs;
 *          an input that left the circuit reads low.
 */
std::vector<bool> ReadCurrentInputs(const Core::TruthTable &table, const Core::Circuit &circuit) {
    std::vector<bool> inputs_high;
    for (const std::string &name : table.InputNames) {
        const auto entry = std::ranges::find_if(circuit.GetEntries(), [&name](const Core::CircuitEntry &candidate) {
            return candidate.Part->GetType() == Core::ComponentType::LOGIC_INPUT && candidate.Part->GetName() == name;
        });
        inputs_high.push_back(entry != circuit.GetEntries().end()
                              && static_cast<const Core::LogicInput &>(*entry->Part).IsHigh());
    }
    return inputs_high;
}

/**
 * @brief   Draws the transfer function as a table of three small-signal DC values, under the buttons that copy and
 *          export it.
 * @param[in]     transfer   The result.
 * @param[in]     schematic  The names of nets, for the output node, and the file the export is named after.
 * @param[in,out] exporter   Exporter whose save dialog the CSV button opens.
 */
void DrawTransferFunction(const Core::TransferFunction &transfer, Schematic &schematic, PlotExporter &exporter) {
    const ResultTable table = TabulateTransferFunction(transfer);
    DrawResultTableActions(table, exporter, schematic.GetFilePath(), GetTabFileSuffix(PlotTab::TRANSFER_FUNCTION));
    constexpr ImGuiTableFlags TABLE_FLAGS =
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("transfer_function", static_cast<int>(table.Columns.size()), TABLE_FLAGS)) {
        for (const std::string &column : table.Columns) {
            ImGui::TableSetupColumn(column.c_str());
        }
        ImGui::TableHeadersRow();
        for (const std::vector<ResultCell> &row : table.Rows) {
            ImGui::TableNextRow();
            // The first cell names the quantity, dimmed, so the values stand out
            for (std::size_t column = 0; column < row.size(); ++column) {
                ImGui::TableNextColumn();
                if (column == 0) {
                    ImGui::TextDisabled("%s", row[column].Text.c_str());
                } else {
                    ImGui::TextUnformatted(row[column].Text.c_str());
                }
            }
        }
        ImGui::EndTable();
    }
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Small-signal DC gain from %s to %s",
                        transfer.InputSource.c_str(),
                        GetVoltageLabel(schematic.GetConnectivity(), transfer.OutputNode).c_str());
    ImGui::PopTextWrapPos();
}

/**
 * @brief   Draws the sensitivity as a table of parts, the most influential first, under the buttons that copy and
 *          export it; a click on a row selects the part.
 * @param[in]     sensitivity  The result.
 * @param[in]     schematic    The names of nets, for the output node, the parts a click selects and the file the
 *                             export is named after.
 * @param[in,out] exporter     Exporter whose save dialog the CSV button opens.
 */
void DrawSensitivity(const Core::Sensitivity &sensitivity, Schematic &schematic, PlotExporter &exporter) {
    DrawResultTableActions(TabulateSensitivity(sensitivity),
                           exporter,
                           schematic.GetFilePath(),
                           GetTabFileSuffix(PlotTab::SENSITIVITY));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("How the DC voltage of %s changes with the value of each part, around the operating point",
                        GetVoltageLabel(schematic.GetConnectivity(), sensitivity.OutputNode).c_str());
    if (const std::optional<std::string> summary = FormatWorstCaseSummary(sensitivity)) {
        ImGui::TextUnformatted(summary->c_str());
        ImGui::SetItemTooltip("Extreme adds every toleranced part's worst corner together; RSS takes the root sum of "
                              "squares for independent tolerances");
    } else {
        ImGui::TextDisabled(
            "Set tolerances on resistors, capacitors, inductors or DC voltage sources to bound the worst-case "
            "output change here without Monte Carlo sampling");
    }
    ImGui::PopTextWrapPos();
    constexpr ImGuiTableFlags TABLE_FLAGS =
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY;
    // Leaves a line below the table for the notes
    const ImVec2 table_size = {0.0f,
                               std::max(ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.0f,
                                        ImGui::GetFontSize() * 6.0f)};
    if (ImGui::BeginTable("sensitivity", static_cast<int>(SENSITIVITY_COLUMNS.size()), TABLE_FLAGS, table_size)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        for (const char *column : SENSITIVITY_COLUMNS) {
            ImGui::TableSetupColumn(column);
        }
        ImGui::TableHeadersRow();
        for (const SensitivityRow &row : MakeSensitivityRows(sensitivity)) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::Selectable(row.Part.c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) {
                SelectPart(schematic, row.PartName);
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.Value.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.Absolute.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.Normalized.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.Tolerance.c_str());
            ImGui::TableNextColumn();
            ImGui::ProgressBar(static_cast<float>(row.Share), {-FLT_MIN, 0.0f}, row.ShareText.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::PushTextWrapPos(0.0f);
    // The text holds percent signs, so it goes in as an argument and never as the format
    ImGui::TextDisabled("%s",
                        "Per 1 % is the change of the voltage for a 1 % higher value, which compares parts of "
                        "different kinds. Model parameters of diodes and transistors are not shown, and a "
                        "circuit driven only by AC sources reads zero");
    ImGui::PopTextWrapPos();
}

/**
 * @brief   Draws one row per combination of the inputs, in counting order: 0 dimmed, 1 bright and X, which no operating
 *          point or a voltage between the logic levels gives, in the warning color; the row the inputs are in now is
 *          highlighted. The buttons that copy and export the table are above it.
 * @param[in]     table      The result.
 * @param[in]     schematic  The circuit as it is now, for the logic levels and the current inputs, and the file the
 *                           export is named after.
 * @param[in,out] exporter   Exporter whose save dialog the CSV button opens.
 */
void DrawTruthTable(const Core::TruthTable &table, Schematic &schematic, PlotExporter &exporter) {
    const Core::Circuit &circuit = schematic.GetCircuit();
    const std::vector<LogicNode> logic_nodes = FindLogicNodes(circuit);
    std::vector<std::string> output_labels;
    for (const int node : table.OutputNodes) {
        output_labels.push_back(GetVoltageLabel(schematic.GetConnectivity(), node));
    }
    DrawResultTableActions(TabulateTruthTable(table, output_labels, logic_nodes),
                           exporter,
                           schematic.GetFilePath(),
                           GetTabFileSuffix(PlotTab::TRUTH_TABLE));
    ImGui::SameLine();
    ImGui::TextDisabled("%zu combinations; X is a voltage between the logic levels, or no operating point",
                        table.Rows.size());
    for (const std::string &warning : table.Warnings) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(GetWarningTextColor(), "%s", warning.c_str());
        ImGui::PopTextWrapPos();
    }

    const std::optional<std::size_t> current = FindTruthTableRow(table, ReadCurrentInputs(table, circuit));
    constexpr ImGuiTableFlags TABLE_FLAGS = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
    const int column_count = static_cast<int>(table.InputNames.size() + output_labels.size());
    if (!ImGui::BeginTable("truth_table", column_count, TABLE_FLAGS)) {
        return;
    }
    for (const std::string &name : table.InputNames) {
        ImGui::TableSetupColumn(name.c_str());
    }
    for (const std::string &label : output_labels) {
        ImGui::TableSetupColumn(label.c_str());
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    for (std::size_t row = 0; row < table.Rows.size(); ++row) {
        ImGui::TableNextRow();
        if (current == row) {
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImGuiCol_TextSelectedBg));
        }
        for (const bool is_high : table.Rows[row].InputsHigh) {
            ImGui::TableNextColumn();
            if (is_high) {
                ImGui::TextUnformatted("1");
            } else {
                ImGui::TextDisabled("0");
            }
        }
        for (const LogicState state : ReadTruthTableOutputs(table, row, logic_nodes)) {
            ImGui::TableNextColumn();
            if (state == LogicState::UNKNOWN) {
                ImGui::TextColored(GetWarningTextColor(), "X");
            } else {
                ImGui::TextUnformatted(GetLogicStateName(state));
            }
        }
    }
    ImGui::EndTable();
}

} // namespace

/**
 * @brief   Selects the part with this name in the editor, which a click on its row asks for.
 * @param[in,out] schematic  Schematic whose matching element is selected when found.
 * @param[in]     name       Component name to match.
 */
void SelectPart(Schematic &schematic, const std::string &name) {
    const auto &elements = schematic.GetElements();
    for (std::size_t index = 0; index < elements.size(); ++index) {
        if (elements[index]->GetComponent().GetName() == name) {
            schematic.SelectElement(index);
            return;
        }
    }
}

/**
 * @brief   Draws the Transfer function tab: the table of the last transfer function, or how to get one.
 * @param[in]     results    The results, whose transfer function is shown.
 * @param[in]     schematic  The schematic, for the names of nets and the file the export is named after.
 * @param[in,out] exporter   Exporter whose save dialog the CSV button opens.
 */
void DrawTransferFunctionTab(const ResultStore &results, Schematic &schematic, PlotExporter &exporter) {
    if (const auto &transfer = results.GetTransferFunction()) {
        DrawTransferFunction(*transfer, schematic, exporter);
    } else {
        ImGui::TextDisabled("No transfer function for the current circuit; pick it beside Run in the editor");
    }
}

/**
 * @brief   Draws the Sensitivity tab: the table of the last sensitivity, or how to get one.
 * @param[in]     results      The results, whose sensitivity is shown.
 * @param[in]     schematic    The schematic, for the names of nets, the parts a click selects and the file the export
 *                             is named after.
 * @param[in,out] preferences  Whose wire coloring the checkbox at the top sets to Sensitivity, or back to Plain.
 * @param[in,out] exporter     Exporter whose save dialog the CSV button opens.
 */
void DrawSensitivityTab(const ResultStore &results,
                        Schematic &schematic,
                        Preferences &preferences,
                        PlotExporter &exporter) {
    if (const auto &sensitivity = results.GetSensitivity()) {
        bool is_colored = preferences.WireColors == WireColoring::SENSITIVITY;
        if (ImGui::Checkbox("Color the schematic", &is_colored)) {
            preferences.WireColors = is_colored ? WireColoring::SENSITIVITY : WireColoring::PLAIN;
        }
        ImGui::SetItemTooltip(
            "Color the parts by their influence on the output, as View > Wire Colors > Sensitivity does");
        DrawSensitivity(*sensitivity, schematic, exporter);
    } else {
        ImGui::TextDisabled("No sensitivity for the current circuit; pick it beside Run in the editor");
    }
}

/**
 * @brief   Draws the Truth table tab: the last truth table, or how to get one.
 * @param[in]     results    The results, whose truth table is shown.
 * @param[in]     schematic  The circuit as it is now, for the logic levels, the names of nets and the file the export
 *                           is named after.
 * @param[in,out] exporter   Exporter whose save dialog the CSV button opens.
 */
void DrawTruthTableTab(const ResultStore &results, Schematic &schematic, PlotExporter &exporter) {
    if (const auto &truth_table = results.GetTruthTable()) {
        DrawTruthTable(*truth_table, schematic, exporter);
    } else {
        ImGui::TextDisabled("No truth table for the current circuit; pick it beside Run in the editor");
    }
}

} // namespace GUI
