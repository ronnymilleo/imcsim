/**
 * @file    canvas_view.cpp
 * @brief   Pan and zoom of the schematic canvas, and the framing that shows the whole schematic.
 */

#include "schematic/canvas_view.h"

#include "schematic/schematic_drawing.h"
#include <algorithm>
#include <utility>

namespace GUI {

namespace {

constexpr float MIN_ZOOM = 4.0f;
constexpr float MAX_ZOOM = 200.0f;
constexpr float ZOOM_STEP = 1.1f;
/// Fit may zoom in this far on a small circuit; opening a file stops at the default zoom.
constexpr float FIT_MAX_ZOOM = 50.0f;
/// Below this spacing, in pixels, the dots of the grid are thinned out.
constexpr float MIN_DOT_SPACING = 8.0f;

} // namespace

/**
 * @brief   Asks the next frame to show the whole schematic, zooming in up to FitMaxZoom on a small one, as the Fit
 *          button and Home do.
 */
void CanvasView::RequestFit() {
    m_FrameMaxZoom = FIT_MAX_ZOOM;
}

/**
 * @brief   Asks the next frame to show the whole schematic without zooming in past the default zoom, as when a file
 *          or an example opens.
 */
void CanvasView::RequestDefaultFrame() {
    m_FrameMaxZoom = DEFAULT_ZOOM;
}

/**
 * @brief   Asks the next frame to center and frame a world bounding box (for example, a diagnostic target).
 * @param[in] min  Minimum world corner in grid units.
 * @param[in] max  Maximum world corner in grid units.
 */
void CanvasView::RequestFocus(const ImVec2 min, const ImVec2 max) {
    constexpr float FOCUS_PADDING = 3.0f;
    m_FocusArea = FocusArea{.Min = {min.x - FOCUS_PADDING, min.y - FOCUS_PADDING},
                            .Max = {max.x + FOCUS_PADDING, max.y + FOCUS_PADDING}};
    m_FrameMaxZoom.reset();
}

/**
 * @brief   Shows the whole schematic centered, labels included, when a framing was requested; a small circuit is not
 *          blown up past the zoom of the request.
 * @param[in] schematic         Schematic to frame.
 * @param[in] canvas_size       Size of the canvas this frame, in pixels.
 * @param[in] style             Symbol style, which changes the size of the parts.
 * @param[in] terminal_numbers  Whether terminal numbers are drawn, which they take room for.
 */
void CanvasView::FrameIfRequested(Schematic &schematic,
                                  const ImVec2 canvas_size,
                                  const SymbolStyle style,
                                  const bool terminal_numbers) {
    if (const std::optional<FocusArea> focus = std::exchange(m_FocusArea, std::nullopt)) {
        const ViewFrame frame = FrameBounds(focus->Min, focus->Max, canvas_size, MIN_ZOOM, FIT_MAX_ZOOM);
        m_Pan = frame.Pan;
        m_Zoom = frame.Zoom;
        return;
    }
    const std::optional<float> max_zoom = std::exchange(m_FrameMaxZoom, std::nullopt);
    if (!max_zoom) {
        return;
    }
    const std::optional<SchematicBounds> bounds = MeasureSchematic(schematic, style, terminal_numbers);
    const ViewFrame frame = bounds ? FrameBounds(bounds->Min, bounds->Max, canvas_size, MIN_ZOOM, *max_zoom)
                                   : FramePoints({}, canvas_size, MIN_ZOOM, *max_zoom);
    m_Pan = frame.Pan;
    m_Zoom = frame.Zoom;
}

/**
 * @brief   Keeps the point at the middle of the canvas in place when the canvas changes size, so the circuit stays in
 *          view when Output opens beside the schematic or a dock is dragged.
 * @param[in] canvas_size  Size of the canvas this frame, in pixels.
 * @note    Call once per frame, before FrameIfRequested(), so a framing works on the new size.
 */
void CanvasView::FollowCanvasSize(const ImVec2 canvas_size) {
    if (m_CanvasSize) {
        m_Pan += (canvas_size - *m_CanvasSize) * 0.5f;
    }
    m_CanvasSize = canvas_size;
}

/**
 * @brief   Pans while the middle button drags the canvas, and zooms with the wheel around the point under the cursor.
 * @param[in] origin   Top left corner of the canvas on screen.
 * @param[in] hovered  Whether the mouse is over the canvas.
 * @param[in] active   Whether the canvas holds a mouse button.
 */
void CanvasView::HandlePanAndZoom(const ImVec2 origin, const bool hovered, const bool active) {
    const ImGuiIO &io = ImGui::GetIO();
    if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
        m_Pan += io.MouseDelta;
    }
    if (hovered && io.MouseWheel != 0.0f) {
        // Keep the world point under the cursor fixed while zooming
        const ImVec2 before = ViewTransform(origin, m_Pan, m_Zoom).ToWorld(io.MousePos);
        m_Zoom = std::clamp(m_Zoom * (io.MouseWheel > 0 ? ZOOM_STEP : 1 / ZOOM_STEP), MIN_ZOOM, MAX_ZOOM);
        const ImVec2 after = ViewTransform(origin, m_Pan, m_Zoom).ToWorld(io.MousePos);
        m_Pan += (after - before) * m_Zoom;
    }
}

/**
 * @brief   Converts between grid units and screen pixels for a canvas.
 * @param[in] origin  Top left corner of the canvas on screen.
 * @return  The transform of the current pan and zoom.
 */
ViewTransform CanvasView::GetTransform(const ImVec2 origin) const {
    return {origin, m_Pan, m_Zoom};
}

/**
 * @brief   Tells how large one grid unit is on screen.
 * @return  The zoom, in pixels per grid unit.
 */
float CanvasView::GetZoom() const {
    return m_Zoom;
}

/**
 * @brief   How many grid units apart the dots of the grid are drawn, so far zoom-out does not draw hundreds of
 *          thousands of them.
 * @param[in] zoom  Pixels per grid unit.
 * @return  A power of two, 1 while the dots are at least MIN_DOT_SPACING pixels apart.
 */
int GetGridStep(const float zoom) {
    int step = 1;
    while (zoom * static_cast<float>(step) < MIN_DOT_SPACING) {
        step *= 2;
    }
    return step;
}

} // namespace GUI
