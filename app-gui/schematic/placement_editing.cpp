/**
 * @file    placement_editing.cpp
 * @brief   Changing the mode of the editor, and placing what a mode holds in the schematic.
 */

#include "schematic/placement_editing.h"

#include "circuit/bus_net.h"
#include "circuit/components/bus_tap.h"
#include "circuit/components/net_label.h"
#include "circuit/components/subcircuit.h"
#include "schematic/block_nesting.h"
#include "schematic/element_factory.h"
#include "schematic/selection_editing.h"
#include "schematic/subcircuit_pins.h"
#include <algorithm>
#include <cstddef>
#include <format>
#include <ranges>
#include <set>
#include <utility>
#include <variant>

namespace GUI {

/**
 * @brief   Leaves the mode the editor is in for another, as the toolbar, the part picker, a key or the end of a mode
 *          asks.
 * @details Selecting keeps the selection, which a paste or a placed label has just made; every other mode starts with
 *          an empty selection, ending a drag in progress first. Wire mode asked again keeps the wire in progress, and
 *          placing starts over with the new part. A block cannot be placed where it would contain itself.
 * @param[in,out] current    Mode the editor is in.
 * @param[in]     next       Mode to start.
 * @param[in,out] schematic  Schematic on show, whose selection a mode other than selecting clears.
 * @param[in]     blocks     The open blocks, which say whether a block can be placed where the editor is.
 */
void SwitchMode(EditorMode &current, EditorMode next, Schematic &schematic, const BlockSession &blocks) {
    if (std::holds_alternative<SelectingMode>(next)) {
        if (!IsSelecting(current)) {
            current = SelectingMode{};
        }
        return;
    }
    if (const auto *placing = std::get_if<PlacingMode>(&next);
        placing != nullptr && !placing->Block.empty() && !blocks.CanPlaceBlock(placing->Block)) {
        return;
    }
    CancelSelection(schematic, current);
    if (std::holds_alternative<WiringMode>(next) && std::holds_alternative<WiringMode>(current)
        && std::get<WiringMode>(next).Kind == std::get<WiringMode>(current).Kind) {
        return;
    }
    current = std::move(next);
}

/**
 * @brief   Before the schematic is cleared or replaced: a drag or paste in progress would point at parts that are gone.
 * @details Probing measures whatever schematic is shown, so it goes on.
 * @param[in,out] schematic  Schematic about to be cleared or replaced.
 * @param[in,out] mode       Active editor mode, reset to selecting when holding transient state.
 */
void StopEditing(Schematic &schematic, EditorMode &mode) {
    EndDrag(schematic, mode);
    if (!IsSelecting(mode) && !std::holds_alternative<ProbingMode>(mode)) {
        mode = SelectingMode{};
    }
}

/**
 * @brief   The part a placing mode would put at a point, as it is drawn following the cursor.
 * @details A new label starts with the name of the last one, so the same net is a click away, and a block takes the
 *          pins of its definition.
 * @param[in] mode         The placing mode.
 * @param[in] position     Grid point the part sits at.
 * @param[in] schematic    Schematic on show, whose newest label names the new one.
 * @param[in] definitions  The blocks of the document.
 * @return  The part, or null when the block being placed is no longer defined.
 */
std::unique_ptr<UIElement> MakePlacementPreview(const PlacingMode &mode,
                                                const GridPoint position,
                                                const Schematic &schematic,
                                                const std::vector<SavedSubcircuit> &definitions) {
    auto preview = CreateElement(mode.Type, position, mode.Orientation);
    preview->SetMirrored(mode.IsMirrored);
    if (mode.Type == Core::ComponentType::NET_LABEL) {
        static_cast<Core::NetLabel &>(preview->GetComponent()).SetNet(FindLastNet(schematic));
    }
    if (mode.Type == Core::ComponentType::BUS_TAP) {
        static_cast<Core::BusTap &>(preview->GetComponent()).SetMember(FindNextBusTapMember(schematic));
    }
    if (!mode.Block.empty()) {
        const auto definition = std::ranges::find(definitions, mode.Block, &SavedSubcircuit::Name);
        if (definition == definitions.end()) {
            return nullptr;
        }
        ApplyDefinitionPins(static_cast<Core::SubcircuitInstance &>(preview->GetComponent()), *definition);
    }
    return preview;
}

/**
 * @brief   Adds the pasted group to the schematic shown and selects it, after its blocks and models join the document.
 * @details Inside an open block, a group that places a block containing the one being edited is refused, as it would
 *          make a block that contains itself.
 * @param[in,out] root    The document, which takes the blocks and models the group brings.
 * @param[in,out] blocks  The open blocks, whose copies of the definitions are refreshed; the group lands in the shown
 *                        schematic.
 * @param[in,out] group   The group, whose parts and wires are moved into the schematic.
 * @return  Why the group was refused, or none once it was placed.
 */
std::optional<std::string> PlacePastedGroup(Schematic &root, BlockSession &blocks, PastedGroup &group) {
    // The blocks and models a group brings belong to the document, wherever it is pasted. Models go first, so a
    // renamed one is renamed in the blocks too before they join
    root.MergeLibraryModels(std::move(group.Models), group.Elements, group.Subcircuits);
    root.MergeSubcircuits(std::move(group.Subcircuits), group.Elements);
    if (blocks.IsOpen()) {
        blocks.SyncDefinitions();
        for (const std::string &used : ListUsedBlocks(group.Elements)) {
            if (!blocks.CanPlaceBlock(used)) {
                return std::format("{} would contain itself, directly or through another block", used);
            }
        }
    }
    Schematic &schematic = blocks.GetShown();
    const std::size_t first_element = schematic.GetElements().size();
    const std::size_t first_wire = schematic.GetWires().size();
    const std::size_t first_annotation = schematic.GetAnnotations().size();
    for (auto &element : group.Elements) {
        schematic.AddElement(std::move(element));
    }
    for (const UIWire &wire : group.Wires) {
        schematic.AddWire(wire.GetStart(), wire.GetEnd(), wire.GetKind());
    }
    for (TextAnnotation &annotation : group.Annotations) {
        schematic.AddAnnotation(std::move(annotation));
    }
    // A wire of no length is not added, so the wires added are counted rather than taken from the group
    schematic.SetSelection(
        MakeRangeSelection({.First = first_element, .Count = schematic.GetElements().size() - first_element},
                           {.First = first_wire, .Count = schematic.GetWires().size() - first_wire},
                           {.First = first_annotation, .Count = schematic.GetAnnotations().size() - first_annotation}));
    return std::nullopt;
}

/**
 * @brief   The name of the newest label that has one, or none.
 * @param[in] schematic  Schematic whose net labels are searched from newest to oldest.
 * @return  Net name of the most recently added non-empty net label, or empty when none exists.
 */
std::string FindLastNet(const Schematic &schematic) {
    for (const auto &element : std::views::reverse(schematic.GetElements())) {
        if (element->GetComponent().GetType() != Core::ComponentType::NET_LABEL) {
            continue;
        }
        if (const std::string &net = static_cast<const Core::NetLabel &>(element->GetComponent()).GetNet();
            !net.empty()) {
            return net;
        }
    }
    return {};
}

/**
 * @brief   Suggests the next bus tap selector after the newest placed tap (e.g., `"0"` -> `"1"` or `"Q[0]"` ->
 *          `"Q[1]"`), so placing consecutive bit taps advances automatically.
 * @param[in] schematic  Schematic whose bus taps are inspected from newest to oldest.
 * @return  Suggested next member selector, or empty when no prior named bus tap exists.
 */
std::string FindNextBusTapMember(const Schematic &schematic) {
    for (const auto &element : std::views::reverse(schematic.GetElements())) {
        if (element->GetComponent().GetType() != Core::ComponentType::BUS_TAP) {
            continue;
        }
        const std::string &member = static_cast<const Core::BusTap &>(element->GetComponent()).GetMember();
        if (member.empty()) {
            continue;
        }
        if (const std::optional<Core::BusTapTarget> target = Core::ParseBusTapTarget(member)) {
            if (target->Type == Core::BusTapTarget::Kind::BIT_INDEX && target->Start < Core::MAX_BUS_INDEX) {
                return std::to_string(target->Start + 1);
            }
            if (target->Type == Core::BusTapTarget::Kind::FULL_BIT) {
                if (const std::optional<Core::BusBit> bit = Core::ParseIndexedNet(member);
                    bit && bit->Index < Core::MAX_BUS_INDEX) {
                    return Core::FormatIndexedNet(bit->Base, bit->Index + 1);
                }
            }
        }
        return member;
    }
    return {};
}

} // namespace GUI
