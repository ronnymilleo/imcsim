/**
 * @file    plot_exporter.h
 * @brief   Export of a plot of the Output window: its popup, its save dialog and the file it writes.
 */

#ifndef IMCSIM_PLOT_EXPORTER_H
#define IMCSIM_PLOT_EXPORTER_H

#include "base/file_dialog.h"
#include "plots/plot_export.h"
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace GUI {

/**
 * @enum    ExportFormat
 * @brief   File types a plot is exported to: an SVG image, a CSV table of its samples, or a WAV audio file.
 */
enum class ExportFormat {
    SVG,
    CSV,
    WAV
};

/**
 * @struct  ExportChoice
 * @brief   What the user asked the export popup to save: a format and, for a CSV table, whether it holds the whole run
 * or only the points in view.
 */
struct ExportChoice {
    ExportFormat Format = ExportFormat::SVG;
    bool IsWholeRun = false;
};

/**
 * @class   PlotExporter
 * @brief   Asks how to export a plot, captures its figure, and writes it once the user picks a file.
 * @details The figure is captured when the user asks, so the file holds what the plot showed then, whatever happens
 *          while the dialog is open. The dialog answers asynchronously; Update() picks its answer up on a later frame.
 */
class PlotExporter {
public:
    // Popup
    void OpenPopup();
    std::optional<ExportChoice>
    DrawPopup(const std::string &plot_name, bool can_export, bool has_longer_run, bool offers_wav = false);

    // Saving
    void Start(ExportFigure figure,
               ExportFormat format,
               const std::optional<std::filesystem::path> &schematic_path,
               const std::string &file_suffix);
    void StartText(std::string csv,
                   const std::optional<std::filesystem::path> &schematic_path,
                   const std::string &file_suffix);
    void StartTouchstone(std::string text,
                         int port_count,
                         const std::optional<std::filesystem::path> &schematic_path,
                         const std::string &file_suffix);
    void StartWav(std::vector<std::byte> bytes,
                  const std::optional<std::filesystem::path> &schematic_path,
                  const std::string &file_suffix,
                  std::optional<std::string> sidecar_report = std::nullopt);
    void Update();
    void DrawError();

private:
    ExportStyle m_Style;
    FileDialog m_Dialog;
    std::optional<ExportFigure> m_PendingFigure;
    std::optional<std::string> m_PendingText;              ///< A table written as it is, in place of a figure.
    std::optional<std::vector<std::byte>> m_PendingBinary; ///< Binary bytes written as-is, such as WAV audio.
    /// Optional sidecar JSON report written alongside a WAV file without altering WAV bytes.
    std::optional<std::string> m_PendingSidecarReport;
    ExportFormat m_PendingFormat = ExportFormat::SVG;
    std::string m_PendingExtension; ///< Extension the file takes when the dialog leaves it out.
    std::string m_Error;
};

// Sidecar helpers
std::filesystem::path GetWavSidecarReportPath(const std::filesystem::path &wav_path);
[[nodiscard]] std::expected<void, std::string>
WriteWavWithOptionalSidecar(const std::filesystem::path &wav_path,
                            std::span<const std::byte> wav_bytes,
                            const std::optional<std::string> &sidecar_report);

} // namespace GUI

#endif // IMCSIM_PLOT_EXPORTER_H
