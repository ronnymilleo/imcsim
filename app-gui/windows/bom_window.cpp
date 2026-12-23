/**
 * @file    bom_window.cpp
 * @brief   Window that shows a grouped Bill of Materials for the schematic with Markdown copy and CSV export.
 */

#include "windows/bom_window.h"

#include "base/theme.h"
#include "imgui.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include <array>
#include <expected>
#include <filesystem>
#include <format>
#include <utility>

namespace GUI {

namespace {

/// In font sizes, before imgui.ini remembers the size the user gave it.
constexpr ImVec2 INITIAL_SIZE = {48.0f, 30.0f};
constexpr float QTY_COLUMN_WIDTH_FONT_SIZES = 4.0f;
/// Must stay valid until the asynchronous SDL save dialog callback runs.
constexpr std::array<SDL_DialogFileFilter, 1> CSV_FILTERS = {{{"CSV table", "csv"}}};

} // namespace

/**
 * @brief   Creates the Bill of Materials window for a schematic.
 * @param[in] schematic  Schematic whose parts are summarized; it must outlive the window.
 * @note    It starts closed; Tools > Bill of Materials opens it.
 */
BomWindow::BomWindow(Schematic &schematic) : AppWindow("Bill of Materials", true), m_Schematic(schematic) {
    SetInitialSize(INITIAL_SIZE);
    SetOpen(false);
}

/**
 * @brief   Returns the currently cached Bill of Materials rows.
 * @return  Grouped rows as of the latest Refresh().
 */
std::span<const BomRow> BomWindow::GetRows() const {
    return m_Rows;
}

/**
 * @brief   Rebuilds the cached BOM rows if the schematic circuit or document version has changed.
 */
void BomWindow::Refresh() {
    const std::pair<std::size_t, std::size_t> version = {m_Schematic.GetCircuitVersion(),
                                                         m_Schematic.GetDocumentVersion()};
    if (m_CachedVersion && *m_CachedVersion == version) {
        return;
    }
    m_Rows = BuildBillOfMaterials(m_Schematic);
    m_CachedVersion = version;
}

void BomWindow::Draw() {
    Refresh();
    ProcessDialogResult();

    std::size_t total_parts = 0;
    for (const BomRow &row : m_Rows) {
        total_parts += row.Quantity;
    }

    if (ImGui::Button("Copy as Markdown")) {
        ImGui::SetClipboardText(FormatBomMarkdown(m_Rows).c_str());
        m_ExportError.clear();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(m_FileDialog.IsPending());
    if (ImGui::Button("Export CSV...")) {
        StartCsvExport();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%zu %s (%zu unique)", total_parts, total_parts == 1 ? "part" : "parts", m_Rows.size());
    if (!m_ExportError.empty()) {
        ImGui::TextColored(GetErrorTextColor(), "%s", m_ExportError.c_str());
    }
    ImGui::Separator();

    if (m_Rows.empty()) {
        ImGui::TextDisabled("No parts in the schematic");
        return;
    }

    constexpr ImGuiTableFlags TABLE_FLAGS = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable
                                          | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("##bom_table", 4, TABLE_FLAGS)) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Value / Model", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Qty",
                            ImGuiTableColumnFlags_WidthFixed,
                            ImGui::GetFontSize() * QTY_COLUMN_WIDTH_FONT_SIZES);
    ImGui::TableSetupColumn("Designators", ImGuiTableColumnFlags_WidthStretch, 1.5f);
    ImGui::TableHeadersRow();
    for (const BomRow &row : m_Rows) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(row.Type.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(row.ValueOrModel.c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%zu", row.Quantity);
        ImGui::TableNextColumn();
        const std::string designators = JoinBomDesignators(row.Designators);
        ImGui::TextUnformatted(designators.c_str());
    }
    ImGui::EndTable();
}

void BomWindow::ProcessDialogResult() {
    const std::optional<std::optional<std::filesystem::path>> result = m_FileDialog.TakeResult();
    if (!result) {
        return;
    }
    std::string csv = std::exchange(m_PendingCsv, std::string());
    if (!*result) {
        return;
    }
    std::filesystem::path path = **result;
    if (path.extension() != ".csv") {
        path += ".csv";
    }
    if (const std::expected<void, std::string> written = WriteTextFile(path, csv); !written) {
        m_ExportError = written.error();
    } else {
        m_ExportError.clear();
    }
}

void BomWindow::StartCsvExport() {
    if (m_FileDialog.IsPending()) {
        return;
    }
    m_ExportError.clear();
    m_PendingCsv = FormatBomCsv(m_Rows);
    const std::optional<std::filesystem::path> &file_path = m_Schematic.GetFilePath();
    const std::string stem = file_path ? file_path->stem().string() : "circuit";
    const std::string file_name = std::format("{}-bom.csv", stem);
    const std::filesystem::path location =
        file_path ? file_path->parent_path() / file_name : std::filesystem::path(file_name);
    m_FileDialog.ShowSave(CSV_FILTERS, location.string());
}

} // namespace GUI
