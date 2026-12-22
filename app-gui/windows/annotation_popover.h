/**
 * @file    annotation_popover.h
 * @brief   The popover at the top of the editor canvas that edits the selected free-form text note.
 */

#ifndef IMCSIM_ANNOTATION_POPOVER_H
#define IMCSIM_ANNOTATION_POPOVER_H

#include "imgui.h"
#include "schematic/schematic.h"

namespace GUI {

/**
 * @class   AnnotationPopover
 * @brief   Opens and draws a multiline text and scale editor for the selected text annotation.
 */
class AnnotationPopover {
public:
    // Canvas
    void SetCanvas(ImVec2 center, float top);

    // Opening
    void Place();
    void Open();

    // Drawing
    void Draw(Schematic &schematic);

private:
    ImVec2 m_Anchor = {0.0f, 0.0f};       ///< Top-center screen position where the popover opens.
    ImVec2 m_CanvasCenter = {0.0f, 0.0f}; ///< Last drawn center of the canvas on screen.
    float m_CanvasTop = 0.0f;             ///< Last drawn top edge of the canvas on screen.
    bool m_IsRequested = false;           ///< Whether an action asked to open the popover on the next Draw().
    bool m_IsFocusRequested = false;      ///< Focuses the text input on the first frame the popover appears.
    bool m_WasOpen = false;               ///< Tracks closing so edits are committed as one undo step.
};

} // namespace GUI

#endif // IMCSIM_ANNOTATION_POPOVER_H
