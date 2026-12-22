/**
 * @file    clipboard.h
 * @brief   Copies parts and wires to text and back, and moves a group of them that is waiting to be pasted.
 */

#ifndef IMCSIM_CLIPBOARD_H
#define IMCSIM_CLIPBOARD_H

#include "base/helpers.h"
#include "schematic/schematic_file.h"
#include "schematic/selection.h"
#include "schematic/text_annotation.h"
#include "schematic/wire_editing.h"
#include "ui_elements/ui_element.h"
#include "ui_elements/ui_wire.h"
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @struct  PastedGroup
 * @brief   Parts and wires read from the clipboard or from a file, waiting to be placed.
 * @details Pivot is the point the group is held by: the middle of its box, which follows the cursor. Subcircuits holds
 *          the definitions referenced by its instances, without transforming their internal geometry, and Models the
 *          library models its parts use. Warnings lists
 *          what could not be read as it was, as the file loader reports it.
 */
struct PastedGroup {
    std::vector<std::unique_ptr<UIElement>> Elements;
    std::vector<UIWire> Wires;
    std::vector<TextAnnotation> Annotations;
    std::vector<SavedSubcircuit> Subcircuits;
    std::vector<Core::LibraryModel> Models;
    GridPoint Pivot;
    std::vector<std::string> Warnings;
};

std::string CopySelection(const std::vector<std::unique_ptr<UIElement>> &elements,
                          const std::vector<UIWire> &wires,
                          const Selection &selection,
                          std::span<const SavedSubcircuit> subcircuits = {},
                          std::span<const Core::LibraryModel> models = {},
                          const std::vector<TextAnnotation> &annotations = {});
bool LooksLikeCopiedSchematic(std::string_view text);
std::expected<PastedGroup, std::string> ParseCopiedSchematic(std::string_view text);
std::expected<PastedGroup, std::string> MakePastedGroup(LoadedSchematic loaded);
void MovePivotTo(PastedGroup &group, GridPoint target);
void TransformGroup(PastedGroup &group, const PointTransform &transform);

} // namespace GUI

#endif // IMCSIM_CLIPBOARD_H
