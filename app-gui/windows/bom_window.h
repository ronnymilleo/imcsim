/**
 * @file    bom_window.h
 * @brief   Window that shows a grouped Bill of Materials for the schematic with Markdown copy and CSV export.
 */

#ifndef IMCSIM_BOM_WINDOW_H
#define IMCSIM_BOM_WINDOW_H

#include "base/file_dialog.h"
#include "schematic/bom.h"
#include "windows/app_window.h"
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace GUI {

class Schematic;

/**
 * @class   BomWindow
 * @brief   Displays the grouped Bill of Materials of the active schematic, updating live as the circuit changes.
 * @details Starts closed and opens from Tools > Bill of Materials.
 */
class BomWindow : public AppWindow {
public:
    explicit BomWindow(Schematic &schematic);
    ~BomWindow() override = default;

    std::span<const BomRow> GetRows() const;
    void Refresh();

private:
    Schematic &m_Schematic;
    std::optional<std::pair<std::size_t, std::size_t>> m_CachedVersion;
    std::vector<BomRow> m_Rows;
    FileDialog m_FileDialog;
    std::string m_PendingCsv;
    std::string m_ExportError;

    void Draw() override;
    void ProcessDialogResult();
    void StartCsvExport();
};

} // namespace GUI

#endif // IMCSIM_BOM_WINDOW_H
