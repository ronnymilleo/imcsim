/**
 * @file    step_measure_widgets.cpp
 * @brief   Trend plot, per-step summary table and CSV export of MeasureKind readings across parameter steps.
 */

#include "windows/output_tabs/step_measure_widgets.h"

#include "base/node_colors.h"
#include "base/theme.h"
#include "imgui.h"
#include "implot.h"
#include "plots/statistics_table.h"
#include "schematic/probing.h"
#include "spice/spice_value.h"
#include "windows/output_tabs/plot_widgets.h"
#include "windows/output_tabs/statistics_widgets.h"
#include <algorithm>
#include <cmath>
#include <format>

namespace GUI {

namespace {

constexpr float SECTION_HEIGHT = 11.5f;
constexpr float PLOT_WIDTH_SHARE = 0.52f;
constexpr float MIN_PLOT_WIDTH = 16.0f;
constexpr float TRACE_COMBO_WIDTH = 8.0f;
constexpr float KIND_COMBO_WIDTH = 12.0f;
constexpr float MARKER_SIZE = 3.5f;
constexpr float SELECTED_RING_SIZE = 6.5f;

int PickReferenceNode(const std::size_t node_count, Schematic &schematic) {
    const std::vector<int> measured = ListMeasuredNodes(node_count, schematic);
    return measured.empty() ? 1 : measured.front();
}

std::string LabelTrace(const MeasureColumn &column, Schematic &schematic) {
    if (!column.Current.empty()) {
        return std::format("I({})", column.Current);
    }
    return GetVoltageLabel(schematic.GetConnectivity(), column.Node);
}

std::string LabelColumn(const MeasureColumn &column, Schematic &schematic) {
    if (column.ReferenceNode > 0) {
        return std::format("{} vs {} {}",
                           LabelTrace(column, schematic),
                           GetVoltageLabel(schematic.GetConnectivity(), column.ReferenceNode),
                           GetMeasureName(column.Kind));
    }
    return std::format("{} {}", LabelTrace(column, schematic), GetMeasureName(column.Kind));
}

std::string LabelKind(const MeasureColumn &column, Schematic &schematic) {
    if (column.ReferenceNode > 0) {
        return std::format("{} (vs {})",
                           GetMeasureName(column.Kind),
                           GetVoltageLabel(schematic.GetConnectivity(), column.ReferenceNode));
    }
    return GetMeasureName(column.Kind);
}

std::string FormatCell(const std::optional<double> value, const char *unit) {
    if (!value) {
        return std::string(NO_VALUE);
    }
    return IsFixedMeasureUnit(unit) ? FormatFixed(*value, unit) : FormatQuantity(*value, unit);
}

ImU32 ColorForColumn(const MeasureColumn &column, const StepMeasureTable &table) {
    if (column.Current.empty()) {
        return GetNodeColor(column.Node);
    }
    const std::vector<std::string> currents = ListStepMeasureCurrents(table);
    const auto found = std::ranges::find(currents, column.Current);
    const std::size_t index = found == currents.end() ? 0 : static_cast<std::size_t>(found - currents.begin());
    return GetCurrentColor(index);
}

} // namespace

/**
 * @brief   Draws the step-trend plot, table and CSV export for a parameter-stepped transient run.
 * @param[in]     steps           Stepped transient family.
 * @param[in]     result_version  Version counter of the transient result store.
 * @param[in,out] schematic       Schematic providing net names, probed traces and export file path.
 * @param[in,out] exporter        Plot exporter for CSV export, or null when export is unavailable.
 * @return  Index of the step clicked in the summary table, or `std::nullopt`.
 */
std::optional<std::size_t> StepMeasurePanel::DrawTransient(const StepFamily<Core::Transient> &steps,
                                                           const std::size_t result_version,
                                                           Schematic &schematic,
                                                           PlotExporter *exporter) {
    if (steps.Parameter == MONTE_CARLO_PARAMETER || steps.Results.size() < 2) {
        return std::nullopt;
    }
    const int reference_node = PickReferenceNode(steps.Results.front().NodeVoltages.size(), schematic);
    if (!m_Table || m_CachedVersion != result_version || m_CachedReferenceNode != reference_node) {
        m_Table = MeasureTransientSteps(steps, reference_node);
        m_CachedVersion = result_version;
        m_CachedReferenceNode = reference_node;
    }
    return DrawTableAndTrend(steps.Selected, result_version, schematic, exporter, "transient-steps");
}

/**
 * @brief   Draws the step-trend plot, table and CSV export for a parameter-stepped AC sweep run.
 * @param[in]     steps           Stepped AC sweep family.
 * @param[in]     result_version  Version counter of the AC sweep result store.
 * @param[in,out] schematic       Schematic providing net names, probed traces and export file path.
 * @param[in,out] exporter        Plot exporter for CSV export, or null when export is unavailable.
 * @return  Index of the step clicked in the summary table, or `std::nullopt`.
 */
std::optional<std::size_t> StepMeasurePanel::DrawACSweep(const StepFamily<Core::ACSweep> &steps,
                                                         const std::size_t result_version,
                                                         Schematic &schematic,
                                                         PlotExporter *exporter) {
    if (steps.Parameter == MONTE_CARLO_PARAMETER || steps.Results.size() < 2) {
        return std::nullopt;
    }
    if (!m_Table || m_CachedVersion != result_version || m_CachedReferenceNode != 0) {
        m_Table = MeasureACSweepSteps(steps);
        m_CachedVersion = result_version;
        m_CachedReferenceNode = 0;
    }
    return DrawTableAndTrend(steps.Selected, result_version, schematic, exporter, "ac-sweep-steps");
}

std::optional<std::size_t> StepMeasurePanel::DrawTableAndTrend(const std::size_t selected_step,
                                                               const std::size_t result_version,
                                                               Schematic &schematic,
                                                               PlotExporter *exporter,
                                                               const char *file_suffix) {
    if (!m_Table || m_Table->Columns.empty()) {
        return std::nullopt;
    }
    const StepMeasureTable &table = *m_Table;
    std::size_t column = ResolveColumn(table, schematic);
    ImGui::Spacing();
    ImGui::Separator();
    DrawControls(table, column, schematic, exporter, file_suffix);

    const float total_width = ImGui::GetContentRegionAvail().x;
    const float height = ImGui::GetFontSize() * SECTION_HEIGHT;
    const float min_plot = ImGui::GetFontSize() * MIN_PLOT_WIDTH;
    const bool is_side_by_side = total_width >= min_plot * 2.0f;
    const float plot_width = is_side_by_side ? total_width * PLOT_WIDTH_SHARE : -1.0f;

    DrawTrendPlot(table, column, selected_step, result_version, schematic, plot_width, height);
    if (is_side_by_side) {
        ImGui::SameLine();
    }
    return DrawStepTable(table, column, selected_step, height);
}

std::size_t StepMeasurePanel::ResolveColumn(const StepMeasureTable &table, Schematic &schematic) {
    const std::vector<std::size_t> candidates =
        m_Current ? ListStepTraceColumns(table, 0, *m_Current)
                  : (m_Node ? ListStepTraceColumns(table, *m_Node, {}) : std::vector<std::size_t>{});
    for (const std::size_t index : candidates) {
        if (table.Columns[index].Kind == m_Kind) {
            return index;
        }
    }
    const std::vector<int> nodes = ListStepMeasureNodes(table);
    const std::vector<int> preferred =
        nodes.empty() ? std::vector<int>{} : ListMeasuredNodes(static_cast<std::size_t>(nodes.back()) + 1, schematic);
    const std::size_t fallback = FindDefaultStepColumn(table, preferred);
    RememberPick(table.Columns[fallback]);
    return fallback;
}

void StepMeasurePanel::RememberPick(const MeasureColumn &column) {
    m_Node = column.Current.empty() ? std::optional<int>(column.Node) : std::nullopt;
    m_Current = column.Current.empty() ? std::nullopt : std::optional<std::string>(column.Current);
    m_Kind = column.Kind;
}

void StepMeasurePanel::DrawControls(const StepMeasureTable &table,
                                    std::size_t &column,
                                    Schematic &schematic,
                                    PlotExporter *exporter,
                                    const char *file_suffix) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", std::format("Across {} steps", table.Parameter).c_str());
    ImGui::SameLine();
    const MeasureColumn &shown = table.Columns[column];
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * TRACE_COMBO_WIDTH);
    if (ImGui::BeginCombo("##step_measure_trace", LabelTrace(shown, schematic).c_str())) {
        for (const int node : ListStepMeasureNodes(table)) {
            const bool is_selected = shown.Current.empty() && shown.Node == node;
            if (ImGui::Selectable(GetVoltageLabel(schematic.GetConnectivity(), node).c_str(), is_selected)) {
                const std::vector<std::size_t> node_cols = ListStepTraceColumns(table, node, {});
                const auto matching = std::ranges::find_if(node_cols, [&](const std::size_t idx) {
                    return table.Columns[idx].Kind == m_Kind;
                });
                column = matching != node_cols.end() ? *matching : node_cols.front();
                RememberPick(table.Columns[column]);
            }
        }
        for (const std::string &current : ListStepMeasureCurrents(table)) {
            const bool is_selected = shown.Current == current;
            if (ImGui::Selectable(std::format("I({})", current).c_str(), is_selected)) {
                const std::vector<std::size_t> cur_cols = ListStepTraceColumns(table, 0, current);
                const auto matching = std::ranges::find_if(cur_cols, [&](const std::size_t idx) {
                    return table.Columns[idx].Kind == m_Kind;
                });
                column = matching != cur_cols.end() ? *matching : cur_cols.front();
                RememberPick(table.Columns[column]);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    const MeasureColumn &active = table.Columns[column];
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * KIND_COMBO_WIDTH);
    if (ImGui::BeginCombo("##step_measure_kind", LabelKind(active, schematic).c_str())) {
        const std::vector<std::size_t> choices = ListStepTraceColumns(table, active.Node, active.Current);
        for (const std::size_t candidate : choices) {
            const MeasureColumn &item = table.Columns[candidate];
            if (ImGui::Selectable(LabelKind(item, schematic).c_str(), candidate == column)) {
                column = candidate;
                RememberPick(item);
            }
        }
        ImGui::EndCombo();
    }
    if (exporter != nullptr) {
        ImGui::SameLine();
        if (ImGui::Button("Export steps...")) {
            exporter->StartText(BuildCsv(table, schematic), schematic.GetFilePath(), file_suffix);
        }
        ImGui::SetItemTooltip("Save every step and all measured quantities as a CSV table");
    }
}

void StepMeasurePanel::DrawTrendPlot(const StepMeasureTable &table,
                                     const std::size_t column,
                                     const std::size_t selected_step,
                                     const std::size_t result_version,
                                     Schematic &schematic,
                                     const float width,
                                     const float height) {
    std::vector<double> xs;
    std::vector<double> ys;
    const std::size_t step_count = std::min(table.StepValues.size(), table.StepMeasures.size());
    for (std::size_t step = 0; step < step_count; ++step) {
        const std::optional<double> value =
            column < table.StepMeasures[step].size() ? table.StepMeasures[step][column] : std::nullopt;
        if (value) {
            xs.push_back(table.StepValues[step]);
            ys.push_back(*value);
        }
    }
    if (m_FittedVersion != result_version || m_FittedColumn != column) {
        ImPlot::SetNextAxesToFit();
        m_FittedVersion = result_version;
        m_FittedColumn = column;
    }
    if (!BeginTracePlot("##step_measure_trend", ImVec2(width, height))) {
        return;
    }
    const MeasureColumn &picked = table.Columns[column];
    const char *y_unit = GetColumnUnit(picked);
    ImPlot::SetupAxes(table.Parameter.c_str(), GetMeasureName(picked.Kind), ImPlotAxisFlags_None, ImPlotAxisFlags_None);
    ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisValue, const_cast<char *>(table.ParameterUnit.c_str()));
    ImPlot::SetupAxisFormat(ImAxis_Y1, FormatAxisValue, const_cast<char *>(y_unit));

    if (!xs.empty()) {
        const ImVec4 color = ImGui::ColorConvertU32ToFloat4(AdaptToBackground(ColorForColumn(picked, table)));
        ImPlotSpec line_spec;
        line_spec.LineColor = color;
        ImPlot::PlotLine(LabelColumn(picked, schematic).c_str(),
                         xs.data(),
                         ys.data(),
                         static_cast<int>(xs.size()),
                         line_spec);

        ImPlotSpec dot_spec;
        dot_spec.Marker = ImPlotMarker_Circle;
        dot_spec.MarkerSize = MARKER_SIZE;
        dot_spec.MarkerFillColor = color;
        dot_spec.MarkerLineColor = color;
        ImPlot::PlotScatter("##step_measure_dots", xs.data(), ys.data(), static_cast<int>(xs.size()), dot_spec);

        const std::optional<double> selected_value =
            selected_step < step_count && column < table.StepMeasures[selected_step].size()
                ? table.StepMeasures[selected_step][column]
                : std::nullopt;
        if (selected_value) {
            const double sel_x = table.StepValues[selected_step];
            const double sel_y = *selected_value;
            ImPlotSpec ring_spec;
            ring_spec.Marker = ImPlotMarker_Circle;
            ring_spec.MarkerSize = SELECTED_RING_SIZE;
            ring_spec.MarkerFillColor = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
            ring_spec.MarkerLineColor = ImGui::GetStyleColorVec4(ImGuiCol_Text);
            ring_spec.LineWeight = 1.5f;
            ImPlot::PlotScatter("##step_measure_selected", &sel_x, &sel_y, 1, ring_spec);
        }
    }
    ImPlot::EndPlot();
}

std::optional<std::size_t> StepMeasurePanel::DrawStepTable(const StepMeasureTable &table,
                                                           const std::size_t column,
                                                           const std::size_t selected_step,
                                                           const float height) const {
    const MeasureColumn &picked = table.Columns[column];
    std::vector<std::size_t> shown_columns = {column};
    for (const std::size_t candidate : ListStepTraceColumns(table, picked.Node, picked.Current)) {
        if (candidate != column && !CollectStepColumnSamples(table, candidate).empty()) {
            shown_columns.push_back(candidate);
        }
    }
    const ImGuiTableFlags flags =
        ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders;
    if (!ImGui::BeginTable("##step_measure_table",
                           static_cast<int>(shown_columns.size() + 1),
                           flags,
                           ImVec2(0.0f, height))) {
        return std::nullopt;
    }
    ImGui::TableSetupScrollFreeze(1, 1);
    ImGui::TableSetupColumn(table.Parameter.c_str(), ImGuiTableColumnFlags_WidthFixed);
    for (const std::size_t col_idx : shown_columns) {
        ImGui::TableSetupColumn(GetMeasureName(table.Columns[col_idx].Kind), ImGuiTableColumnFlags_WidthFixed);
    }
    ImGui::TableHeadersRow();

    std::optional<std::size_t> clicked_step;
    const std::size_t step_count = std::min(table.StepValues.size(), table.StepMeasures.size());
    for (std::size_t step = 0; step < step_count; ++step) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const std::string step_label = FormatQuantity(table.StepValues[step], table.ParameterUnit.c_str());
        if (ImGui::Selectable(step_label.c_str(), step == selected_step, ImGuiSelectableFlags_SpanAllColumns)) {
            clicked_step = step;
        }
        for (const std::size_t col_idx : shown_columns) {
            ImGui::TableNextColumn();
            const std::optional<double> val =
                col_idx < table.StepMeasures[step].size() ? table.StepMeasures[step][col_idx] : std::nullopt;
            const std::string text = FormatCell(val, GetColumnUnit(table.Columns[col_idx]));
            if (text == NO_VALUE) {
                ImGui::TextDisabled("%s", text.c_str());
            } else {
                ImGui::TextUnformatted(text.c_str());
            }
        }
    }
    ImGui::EndTable();
    return clicked_step;
}

std::string StepMeasurePanel::BuildCsv(const StepMeasureTable &table, Schematic &schematic) const {
    std::vector<std::string> labels;
    labels.reserve(table.Columns.size());
    for (const MeasureColumn &column : table.Columns) {
        const char *unit = GetColumnUnit(column);
        labels.push_back(std::string_view(unit).empty() ? LabelColumn(column, schematic)
                                                        : std::format("{} ({})", LabelColumn(column, schematic), unit));
    }
    return WriteStepMeasuresCsv(table, labels);
}

} // namespace GUI
