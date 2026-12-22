/**
 * @file    annotation_popover.cpp
 * @brief   The popover at the top of the editor canvas that edits the selected free-form text note.
 */

#include "windows/annotation_popover.h"

#include "base/theme.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include "schematic/text_annotation.h"
#include <utility>

namespace GUI {

namespace {

constexpr const char *ANNOTATION_POPOVER = "Edit note";
/// How far below the top of the canvas the note popover opens, in font sizes.
constexpr float POPOVER_TOP_MARGIN_FONT_SIZES = 1.0f;
/// Width of the multiline text input, in font sizes.
constexpr float INPUT_WIDTH_FONT_SIZES = 22.0f;
/// Height of the multiline text input, in font sizes.
constexpr float INPUT_HEIGHT_FONT_SIZES = 5.5f;
constexpr float SCALE_STEP = 0.1f;

/**
 * @struct  NoteEditResult
 * @brief   Outcome of drawing the note text and font-scale controls for one frame.
 */
struct NoteEditResult {
    bool IsChanged = false;
    bool IsCloseRequested = false;
};

NoteEditResult DrawNoteControls(TextAnnotation &edited, const bool should_focus) {
    NoteEditResult result;
    const float font_size = ImGui::GetFontSize();
    ImGui::TextUnformatted("Note text");
    if (should_focus) {
        ImGui::SetKeyboardFocusHere();
    }
    if (ImGui::InputTextMultiline("##note_text",
                                  &edited.Text,
                                  {font_size * INPUT_WIDTH_FONT_SIZES, font_size * INPUT_HEIGHT_FONT_SIZES},
                                  ImGuiInputTextFlags_CtrlEnterForNewLine)) {
        result.IsChanged = true;
    }
    result.IsCloseRequested = ImGui::IsKeyPressed(ImGuiKey_Enter, false) && ImGui::GetIO().KeyCtrl;
    ImGui::SetNextItemWidth(font_size * 8.0f);
    if (ImGui::SliderFloat("Scale",
                           &edited.FontScale,
                           MIN_ANNOTATION_FONT_SCALE,
                           MAX_ANNOTATION_FONT_SCALE,
                           "%.2fx",
                           ImGuiSliderFlags_AlwaysClamp)) {
        result.IsChanged = true;
    }
    if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f) {
        edited.FontScale =
            ClampAnnotationFontScale(edited.FontScale + (ImGui::GetIO().MouseWheel > 0.0f ? SCALE_STEP : -SCALE_STEP));
        result.IsChanged = true;
    }
    return result;
}

void HandlePopoverClose(Schematic &schematic, const bool is_close_requested) {
    ImGui::SameLine();
    if (PrimaryButton("Done") || is_close_requested) {
        ImGui::CloseCurrentPopup();
        schematic.CommitUndoStep();
    } else if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetCurrentWindow()->ID, ImGuiInputFlags_LockThisFrame);
        ImGui::CloseCurrentPopup();
        schematic.CommitUndoStep();
    }
}

} // namespace

/**
 * @brief   Records where the canvas sits so the popover opens centered near its top edge.
 * @param[in] center  Center of the canvas in screen pixels.
 * @param[in] top     Top edge of the canvas in screen pixels.
 */
void AnnotationPopover::SetCanvas(const ImVec2 center, const float top) {
    m_CanvasCenter = center;
    m_CanvasTop = top;
}

/**
 * @brief   Updates the anchor position to the top center of the canvas.
 */
void AnnotationPopover::Place() {
    m_Anchor = {m_CanvasCenter.x, m_CanvasTop + ImGui::GetFontSize() * POPOVER_TOP_MARGIN_FONT_SIZES};
}

/**
 * @brief   Places the popover and schedules it to open on the next Draw().
 */
void AnnotationPopover::Open() {
    Place();
    m_IsRequested = true;
    m_IsFocusRequested = true;
}

/**
 * @brief   Draws the multiline note editor, applying changes live and committing one undo step when closed.
 * @param[in,out] schematic  Schematic on show whose selected annotation is edited.
 */
void AnnotationPopover::Draw(Schematic &schematic) {
    if (std::exchange(m_IsRequested, false)) {
        ImGui::OpenPopup(ANNOTATION_POPOVER);
    }
    ImGui::SetNextWindowPos(m_Anchor, ImGuiCond_Appearing, {0.5f, 0.0f});
    if (!ImGui::BeginPopup(ANNOTATION_POPOVER)) {
        if (std::exchange(m_WasOpen, false)) {
            schematic.CommitUndoStep();
        }
        return;
    }
    m_WasOpen = true;

    const TextAnnotation *selected = schematic.GetSelectedAnnotation();
    if (selected == nullptr) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const std::size_t index = *schematic.GetSelection().Annotations.begin();
    TextAnnotation edited = *selected;
    const NoteEditResult result = DrawNoteControls(edited, std::exchange(m_IsFocusRequested, false));
    if (result.IsChanged) {
        schematic.UpdateAnnotation(index, std::move(edited));
    }
    HandlePopoverClose(schematic, result.IsCloseRequested);
    ImGui::EndPopup();
}

} // namespace GUI
