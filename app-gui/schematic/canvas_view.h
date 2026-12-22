/**
 * @file    canvas_view.h
 * @brief   Pan and zoom of the schematic canvas, and the framing that shows the whole schematic.
 */

#ifndef IMCSIM_CANVAS_VIEW_H
#define IMCSIM_CANVAS_VIEW_H

#include "base/helpers.h"
#include "imgui.h"
#include "schematic/schematic.h"
#include "ui_elements/ui_element.h"
#include <optional>

namespace GUI {

/**
 * @class   CanvasView
 * @brief   Where the editor looks at the schematic: the pan offset in pixels and the zoom in pixels per grid unit.
 * @details A framing is requested at any time and done by the next frame of the canvas, once its size is known.
 */
class CanvasView {
public:
    // Framing
    void RequestFit();
    void RequestDefaultFrame();
    void RequestFocus(ImVec2 min, ImVec2 max);
    void FrameIfRequested(Schematic &schematic, ImVec2 canvas_size, SymbolStyle style, bool terminal_numbers);
    void FollowCanvasSize(ImVec2 canvas_size);

    // Mouse
    void HandlePanAndZoom(ImVec2 origin, bool hovered, bool active);

    // Transform
    ViewTransform GetTransform(ImVec2 origin) const;
    float GetZoom() const;

private:
    struct FocusArea {
        ImVec2 Min;
        ImVec2 Max;
    };

    static constexpr float DEFAULT_ZOOM = 20.0f;

    ImVec2 m_Pan = {0, 0};
    float m_Zoom = DEFAULT_ZOOM;
    /// Largest zoom of a framing the next frame does, once the canvas size is known: the default when a schematic is
    /// opened, more for Fit.
    std::optional<float> m_FrameMaxZoom;
    /// World bounding box to center and frame on the next frame, set by RequestFocus().
    std::optional<FocusArea> m_FocusArea;
    std::optional<ImVec2> m_CanvasSize; ///< Size of the canvas the last frame, none before the first one.
};

// Grid
int GetGridStep(float zoom);

} // namespace GUI

#endif // IMCSIM_CANVAS_VIEW_H
