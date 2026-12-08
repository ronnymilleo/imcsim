/**
 * @file    part_editor_touchstone.cpp
 * @brief   The properties of a Touchstone block: the file its S-parameters come from and what the file holds.
 */

#include "windows/part_editor_touchstone.h"

#include "base/theme.h"
#include "base/value_field.h"
#include "imgui.h"
#include "schematic/schematic_file.h"
#include "simulation/touchstone_format.h"
#include "simulation/touchstone_import.h"
#include "spice/spice_value.h"
#include <array>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace GUI {

namespace {

constexpr std::array<SDL_DialogFileFilter, 2> ONE_PORT_FILTERS = {{{"Touchstone one-port", "s1p"}, {"All files", "*"}}};
constexpr std::array<SDL_DialogFileFilter, 2> TWO_PORT_FILTERS = {{{"Touchstone two-port", "s2p"}, {"All files", "*"}}};

/**
 * @brief   What the block holds: its file, the frequencies of the file and the reference impedance.
 */
void DrawNetworkSummary(const Core::TouchstoneBlock &block) {
    if (!block.HasData()) {
        ImGui::TextColored(GetWarningTextColor(), "No file loaded: the block cannot be simulated yet");
        return;
    }
    const Core::TouchstoneData &data = block.GetData();
    DrawFieldLabel("File");
    ImGui::TextUnformatted(block.GetFileName().c_str());
    ImGui::TextDisabled("%s",
                        std::format("{} points, {}Hz to {}Hz, Z0 {} Ohm",
                                    data.Points.size(),
                                    Core::FormatValue(data.Points.front().FrequencyHz),
                                    Core::FormatValue(data.Points.back().FrequencyHz),
                                    Core::FormatValue(data.ReferenceOhms))
                            .c_str());
}

/**
 * @brief   How the block reads between, below and above the points of its file, and where it runs.
 */
void DrawNotes() {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Between the points of the file the S-parameters are interpolated in magnitude and phase; "
                        "below the first point and above the last one the edge values hold");
    ImGui::TextDisabled("The operating point takes the real part of the first point; a transient cannot run the "
                        "block, and ngspice cannot run it at all");
    ImGui::PopTextWrapPos();
}

} // namespace

/**
 * @brief   Forgets the problem of the last file picked, when another part is selected.
 * @param[in,out] fields  Fields of the block.
 */
void LoadTouchstoneFields(TouchstoneFields &fields) {
    fields.Error.clear();
}

/**
 * @brief   Reads a Touchstone file into a block.
 * @param[in,out] block  Block that receives the S-parameters; it keeps the ones it had when the file cannot be read.
 * @param[in]     path   File to read, whose extension must count the ports of the block.
 * @return  Nothing on success, or why the file cannot be used, naming it.
 */
std::expected<void, std::string> LoadTouchstoneFile(Core::TouchstoneBlock &block, const std::filesystem::path &path) {
    const std::string file_name = path.filename().string();
    const std::optional<int> file_ports = Core::GetTouchstoneFilePortCount(file_name);
    if (file_ports != block.GetPortCount()) {
        return std::unexpected(std::format("{}: this block reads .s{}p files", file_name, block.GetPortCount()));
    }
    const std::expected<std::string, std::string> text = ReadTextFile(path);
    if (!text) {
        return std::unexpected(text.error());
    }
    std::expected<Core::TouchstoneData, std::string> data = Core::ParseTouchstone(*text, block.GetPortCount());
    if (!data) {
        return std::unexpected(std::format("{}: {}", file_name, data.error()));
    }
    if (!block.IsValidData(*data)) {
        return std::unexpected(std::format("{}: the S-parameters cannot be simulated", file_name));
    }
    block.SetNetwork(file_name, std::move(*data));
    return {};
}

/**
 * @brief   Draws what the block holds and the button that loads a file into it.
 * @param[in,out] block      The selected block.
 * @param[in,out] fields     Its dialog and the problem of the last file.
 * @param[in,out] schematic  Schematic marked modified when a file is loaded.
 */
void DrawTouchstoneBlock(Core::TouchstoneBlock &block, TouchstoneFields &fields, Schematic &schematic) {
    if (const std::optional<std::optional<std::filesystem::path>> chosen = fields.Dialog.TakeResult()) {
        const bool is_same_selection = fields.PendingSelection == schematic.GetSelectionVersion();
        fields.PendingSelection.reset();
        if (is_same_selection && *chosen) {
            if (const auto loaded = LoadTouchstoneFile(block, **chosen); loaded) {
                schematic.MarkModified();
            } else {
                fields.Error = loaded.error();
            }
        }
    }

    DrawNetworkSummary(block);
    const auto &file_path = schematic.GetFilePath();
    ImGui::BeginDisabled(fields.Dialog.IsPending());
    if (ImGui::Button(std::format("Load .s{}p file...", block.GetPortCount()).c_str())) {
        fields.PendingSelection = schematic.GetSelectionVersion();
        fields.Error.clear();
        fields.Dialog.ShowOpen(block.GetPortCount() == 1 ? std::span(ONE_PORT_FILTERS) : std::span(TWO_PORT_FILTERS),
                               file_path ? file_path->parent_path().string() : "");
    }
    ImGui::EndDisabled();
    if (!fields.Error.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(GetErrorTextColor(), "%s", fields.Error.c_str());
        ImGui::PopTextWrapPos();
    }
    DrawNotes();
}

} // namespace GUI
