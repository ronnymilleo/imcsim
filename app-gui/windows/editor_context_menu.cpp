/**
 * @file    editor_context_menu.cpp
 * @brief   The menu a right click opens on the schematic: what the part, the wire or the empty canvas under it can do.
 */

#include "windows/editor_context_menu.h"

#include "imgui.h"
#include "schematic/selection.h"
#include "schematic/selection_editing.h"
#include "schematic/shortcuts.h"
#include "windows/editor_menus.h"
#include <format>
#include <string>

namespace GUI {

namespace {

constexpr const char *CONTEXT_MENU = "Schematic actions";

/**
 * @brief   Properties and, for a block, its contents, for a part selected alone.
 */
void DrawPartItems(const ContextMenuServices &services, CommandItems &items) {
    if (ImGui::MenuItem("Properties...", "Enter")) {
        services.Popover.Request();
    }
    Core::Component &component = services.Shown.GetSelectedElement()->GetComponent();
    if (component.SupportsFidelity()) {
        const bool is_ideal = component.GetFidelity() == Core::ComponentFidelity::IDEAL;
        if (ImGui::MenuItem(is_ideal ? "Switch to Real" : "Switch to Ideal")) {
            component.SetFidelity(is_ideal ? Core::ComponentFidelity::REAL : Core::ComponentFidelity::IDEAL);
            services.Shown.MarkModified();
            services.Shown.CommitUndoStep();
        }
    }
    if (component.GetType() == Core::ComponentType::SUBCIRCUIT) {
        items.Draw("Edit Block Contents", EditorCommand::EDIT_BLOCK);
    }
    ImGui::Separator();
}

/**
 * @brief   Adds the item under the cursor to the plots, or removes it.
 */
void DrawMeasureItem(Schematic &schematic, const MeasurementTarget &target) {
    const bool measured = target.Node ? schematic.GetMeasurements().IsVoltageMeasured(*target.Node)
                                      : schematic.GetMeasurements().IsCurrentMeasured(target.Current);
    const std::string label = std::format("{} {}",
                                          measured ? "Stop measuring" : "Measure",
                                          GetMeasurementLabel(target, schematic.GetConnectivity()));
    if (ImGui::MenuItem(label.c_str())) {
        if (target.Node) {
            schematic.SetVoltageMeasured(*target.Node, !measured);
        } else {
            schematic.GetMeasurements().SetCurrentMeasured(target.Current, !measured);
        }
    }
}

/**
 * @brief   Running, stopping or continuing the live run, for the document and not a block.
 * @details These drive the run directly, as the Run button does, since each says which of the three it does; F5 only
 *          ever runs or continues.
 */
void DrawRunItems(AnalysisControls &controls, const Analysis selected_analysis) {
    if (controls.IsLive() && ImGui::MenuItem("Discard the Live Run")) {
        controls.DiscardLive();
    }
    if (controls.GetRunAction() == RunAction::CONTINUE) {
        if (ImGui::MenuItem("Continue the Live Run", GetShortcutLabel(EditorCommand::RUN))) {
            controls.ContinueLive();
        }
    } else if (controls.IsRunning()) {
        if (ImGui::MenuItem("Stop the Run")) {
            controls.StopRun();
        }
    } else if (ImGui::MenuItem(std::format("Run {}", GetAnalysisName(selected_analysis)).c_str(),
                               GetShortcutLabel(EditorCommand::RUN))) {
        controls.RunSelected();
    }
}

/**
 * @brief   What the empty canvas offers: finding a part, running and fitting the view.
 */
void DrawCanvasItems(const ContextMenuServices &services,
                     CommandItems &items,
                     const Analysis selected_analysis,
                     const bool is_editing_block) {
    if (ImGui::MenuItem("Find a Part...", "Space")) {
        services.Picker.RequestOpen();
    }
    items.Draw("Add Note", EditorCommand::ADD_NOTE);
    if (!is_editing_block) {
        DrawRunItems(services.Controls, selected_analysis);
    }
    items.Draw("Fit Schematic", EditorCommand::FIT);
}

} // namespace

/**
 * @brief   A right click while selecting selects what is under the cursor and opens the menu of what it can do.
 * @param[in,out] schematic  Schematic on show, whose selection takes what the click landed on.
 * @param[in,out] mode       The mode of the editor; nothing happens outside selecting.
 * @param[in]     pointer    Where the mouse is over the canvas.
 * @param[in,out] popover    Properties popover, placed so the Properties item opens it where a double click would.
 */
void EditorContextMenu::HandleRightClick(Schematic &schematic,
                                         EditorMode &mode,
                                         const CanvasPointer &pointer,
                                         PartPopover &popover) {
    if (!IsSelecting(mode) || !pointer.IsHovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        return;
    }
    const ImVec2 cursor_world = pointer.GetWorldPosition();
    // Right click keeps a group when it lands on one of its items; anywhere else it selects what is under the cursor
    const Selection picked = PickAt(schematic.GetElements(),
                                    schematic.GetWires(),
                                    cursor_world,
                                    pointer.GetPickTolerance(),
                                    schematic.GetAnnotations());
    const Selection current = schematic.GetSelection();
    if (picked.Empty() || Joined(current, picked) != current) {
        ApplySelection(schematic, mode, picked);
    }
    m_Target = FindMeasurementTarget(schematic.GetElements(),
                                     schematic.GetWires(),
                                     schematic.GetConnectivity(),
                                     cursor_world,
                                     pointer.GetPickTolerance());
    popover.Place();
    ImGui::OpenPopup(CONTEXT_MENU);
}

/**
 * @brief   Draws the context menu: properties, orientation, measuring and deletion for a part, measuring and
 *          deletion for a wire, and finding a part, running and fitting the view on empty canvas.
 * @param[in] services           What the items act on.
 * @param[in] selected_analysis  The analysis the Run item runs.
 * @param[in] is_editing_block   Whether a block is open, which has no run of its own.
 * @return  The command of the item picked, such as turning the selection or opening the selected block, which the
 *          editor carries out; none when the menu is closed or the item acted by itself.
 */
std::optional<EditorCommand> EditorContextMenu::Draw(const ContextMenuServices &services,
                                                     const Analysis selected_analysis,
                                                     const bool is_editing_block) {
    if (!ImGui::BeginPopup(CONTEXT_MENU)) {
        return std::nullopt;
    }
    Schematic &schematic = services.Shown;
    const Selection &selection = schematic.GetSelection();
    const bool on_element = !selection.Elements.empty();
    const bool on_wire = !selection.Wires.empty();
    const bool on_annotation = !selection.Annotations.empty();
    const bool single = selection.Elements.size() + selection.Wires.size() + selection.Annotations.size() == 1;
    CommandItems items;
    if (schematic.GetSelectedElement() != nullptr) {
        DrawPartItems(services, items);
    }
    if (schematic.GetSelectedAnnotation() != nullptr && ImGui::MenuItem("Edit Note...", "Enter")) {
        services.NotePopover.Open();
    }
    if (on_element) {
        DrawTurnItems(items, true);
    }
    if (single && !on_annotation && m_Target) {
        if (on_element) {
            ImGui::Separator();
        }
        DrawMeasureItem(schematic, *m_Target);
    }
    if (on_element || on_wire || on_annotation) {
        ImGui::Separator();
        items.Draw("Delete", EditorCommand::DELETE_SELECTION);
    } else {
        DrawCanvasItems(services, items, selected_analysis, is_editing_block);
    }
    ImGui::EndPopup();
    return items.GetPicked();
}

} // namespace GUI
