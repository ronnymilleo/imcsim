/**
 * @file    measurements_tab.cpp
 * @brief   The Measurements tab of the Output window: the quantities the user picked, read on the last results as a
 *          table.
 */

#include "windows/output_tabs/measurements_tab.h"

#include "imgui.h"
#include "results/measure_labels.h"
#include "schematic/probing.h"
#include "windows/output_tabs/plot_tab.h"
#include "windows/output_tabs/result_table_actions.h"
#include <string>
#include <utility>

namespace GUI {

namespace {

/// Width of the pickers of a node or current, in font sizes.
constexpr float TARGET_PICKER_WIDTH = 8.0f;
/// Width of the picker of a quantity, in font sizes, so "Upper -3 dB frequency" fits.
constexpr float KIND_PICKER_WIDTH = 12.0f;
constexpr const char *NO_RESULT =
    "Run a transient, an AC sweep, a DC sweep or an operating point (F5) to read the measurements";
constexpr const char *NO_READINGS = "No measurements yet; pick a trace and a quantity below and press Add";

/**
 * @brief   Draws the readings as a table, with a button after each row that removes it.
 * @return  The row whose button was pressed, or none.
 */
std::optional<std::size_t> DrawReadingTable(const ResultTable &table) {
    constexpr ImGuiTableFlags TABLE_FLAGS =
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
    std::optional<std::size_t> removed;
    if (!ImGui::BeginTable("readings", static_cast<int>(table.Columns.size()) + 1, TABLE_FLAGS)) {
        return removed;
    }
    for (const std::string &column : table.Columns) {
        ImGui::TableSetupColumn(column.c_str());
    }
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (std::size_t row = 0; row < table.Rows.size(); ++row) {
        ImGui::TableNextRow();
        for (const ResultCell &cell : table.Rows[row]) {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(cell.Text.c_str());
        }
        ImGui::TableSetColumnIndex(static_cast<int>(table.Columns.size()));
        ImGui::PushID(static_cast<int>(row));
        if (ImGui::SmallButton("Remove")) {
            removed = row;
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
    return removed;
}

} // namespace

/**
 * @brief   Creates the tab for a schematic.
 * @param[in] schematic  Schematic that keeps the readings and the names of nets; it must outlive the tab.
 * @param[in] results    Results the readings are read in; they must outlive the tab.
 */
MeasurementsTab::MeasurementsTab(Schematic &schematic, ResultStore &results)
    : m_Schematic(schematic), m_Results(results) {
}

/**
 * @brief   Draws the tab: the buttons that copy and export the table, the table with a button to remove each reading,
 *          and the pickers of a new reading below it.
 * @param[in,out] exporter  Exporter whose save dialog the CSV button opens.
 */
void MeasurementsTab::Draw(PlotExporter &exporter) {
    // The connectivity moves the nodes of the readings when they were numbered again, so it comes first
    const Connectivity &connectivity = m_Schematic.GetConnectivity();
    const std::vector<MeasureColumn> readings = m_Schematic.GetMeasurements().ListReadings();
    UpdateMeasured(readings);
    if (!HasReadingSource(GetSources())) {
        ImGui::TextDisabled("%s", NO_RESULT);
    }
    if (readings.empty()) {
        ImGui::TextDisabled("%s", NO_READINGS);
    } else {
        const ResultTable table = TabulateReadings(readings, m_Measured, connectivity);
        DrawResultTableActions(table, exporter, m_Schematic.GetFilePath(), GetTabFileSuffix(PlotTab::MEASUREMENTS));
        if (const std::optional<std::size_t> removed = DrawReadingTable(table)) {
            m_Schematic.GetMeasurements().RemoveReading(*removed);
        }
    }
    DrawAddRow(connectivity);
}

/**
 * @brief   Tells whether the tab has something to show, which puts it on the tab bar.
 * @return  True when there is a reading and some analysis it can be read in has a result.
 */
bool MeasurementsTab::HasResult() const {
    return CanShowReadings(m_Schematic.GetMeasurements().ListReadings(), GetSources());
}

ReadingSources MeasurementsTab::GetSources() const {
    const auto &transient = m_Results.GetTransient();
    const auto &ac_sweep = m_Results.GetACSweep();
    const auto &dc_sweep = m_Results.GetDCSweep();
    const auto &operating_point = m_Results.GetOperatingPoint();
    return {.Transient = transient ? &*transient : nullptr,
            .ACSweep = ac_sweep ? &*ac_sweep : nullptr,
            .DCSweep = dc_sweep ? &*dc_sweep : nullptr,
            .OperatingPoint = operating_point ? &*operating_point : nullptr};
}

/**
 * @brief   Measures the results again when one of them or the readings changed, since a long transient takes a while
 *          to measure.
 */
void MeasurementsTab::UpdateMeasured(const std::vector<MeasureColumn> &readings) {
    MeasuredFrom from{.TransientVersion = m_Results.GetTransientDataVersion(),
                      .ACSweepVersion = m_Results.GetACSweepVersion(),
                      .DCSweepVersion = m_Results.GetDCSweepVersion(),
                      .OperatingPointVersion = m_Results.GetOperatingPointVersion(),
                      .Readings = readings};
    if (m_MeasuredFrom == from) {
        return;
    }
    m_Measured = MeasureReadingSources(GetSources(), readings);
    m_MeasuredFrom = std::move(from);
}

/**
 * @brief   Draws the pickers of a new reading and the button that adds it, once a result offers something to read.
 */
void MeasurementsTab::DrawAddRow(const Connectivity &connectivity) {
    const std::optional<MeasureColumn> draft = FitReadingDraft(m_Measured, m_Draft);
    if (!draft) {
        return;
    }
    m_Draft = *draft;
    ImGui::Spacing();
    DrawTargetPicker(connectivity);
    ImGui::SameLine();
    DrawKindPicker();
    if (IsComparedMeasure(m_Draft.Kind)) {
        ImGui::SameLine();
        DrawReferencePicker(connectivity);
    }
    ImGui::SameLine();
    if (ImGui::Button("Add")) {
        m_Schematic.GetMeasurements().AddReading(m_Draft, connectivity);
    }
    ImGui::SetItemTooltip("Read this quantity after every run, and keep it with the schematic");
}

void MeasurementsTab::DrawTargetPicker(const Connectivity &connectivity) {
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * TARGET_PICKER_WIDTH);
    if (!ImGui::BeginCombo("##reading_target", LabelMeasureTrace(m_Draft, connectivity).c_str())) {
        return;
    }
    const MeasurementTarget shown = GetColumnTarget(m_Draft);
    for (const MeasurementTarget &target : ListReadingTargets(m_Measured)) {
        if (ImGui::Selectable(GetMeasurementLabel(target, connectivity).c_str(), target == shown)) {
            m_Draft.Node = target.Node.value_or(0);
            m_Draft.Current = target.Current;
        }
    }
    ImGui::EndCombo();
}

void MeasurementsTab::DrawKindPicker() {
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * KIND_PICKER_WIDTH);
    if (!ImGui::BeginCombo("##reading_kind", GetMeasureName(m_Draft.Kind))) {
        return;
    }
    for (const MeasureKind kind : ListReadingKinds(m_Measured, GetColumnTarget(m_Draft))) {
        if (ImGui::Selectable(GetMeasureName(kind), kind == m_Draft.Kind)) {
            m_Draft.Kind = kind;
        }
    }
    ImGui::EndCombo();
}

/**
 * @brief   The node a delay or an amplitude ratio compares against, such as the input of a filter.
 */
void MeasurementsTab::DrawReferencePicker(const Connectivity &connectivity) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("vs");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * TARGET_PICKER_WIDTH);
    if (!ImGui::BeginCombo("##reading_reference", GetVoltageLabel(connectivity, m_Draft.ReferenceNode).c_str())) {
        return;
    }
    for (const int node : ListReferenceNodes(m_Measured, m_Draft.Node)) {
        if (ImGui::Selectable(GetVoltageLabel(connectivity, node).c_str(), node == m_Draft.ReferenceNode)) {
            m_Draft.ReferenceNode = node;
        }
    }
    ImGui::EndCombo();
}

} // namespace GUI
