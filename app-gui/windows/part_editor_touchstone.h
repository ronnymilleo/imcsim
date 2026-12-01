/**
 * @file    part_editor_touchstone.h
 * @brief   The properties of a Touchstone block: the file its S-parameters come from and what the file holds.
 */

#ifndef IMCSIM_PART_EDITOR_TOUCHSTONE_H
#define IMCSIM_PART_EDITOR_TOUCHSTONE_H

#include "base/file_dialog.h"
#include "circuit/components/touchstone_block.h"
#include "schematic/schematic.h"
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace GUI {

/**
 * @struct  TouchstoneFields
 * @brief   The dialog that picks the file of a Touchstone block, and what went wrong with the last file picked.
 */
struct TouchstoneFields {
    FileDialog Dialog;
    std::optional<std::size_t> PendingSelection; ///< Selection the dialog was opened for, so its answer goes to it.
    std::string Error;
};

// Loading
void LoadTouchstoneFields(TouchstoneFields &fields);
[[nodiscard]] std::expected<void, std::string> LoadTouchstoneFile(Core::TouchstoneBlock &block,
                                                                  const std::filesystem::path &path);

// Drawing
void DrawTouchstoneBlock(Core::TouchstoneBlock &block, TouchstoneFields &fields, Schematic &schematic);

} // namespace GUI

#endif // IMCSIM_PART_EDITOR_TOUCHSTONE_H
