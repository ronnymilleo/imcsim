/**
 * @file    screenshot_annotations.h
 * @brief   Declarative tutorial callouts, arrows, circles and highlight boxes drawn onto ImGui's foreground draw list.
 */

#ifndef IMCSIM_SCREENSHOT_ANNOTATIONS_H
#define IMCSIM_SCREENSHOT_ANNOTATIONS_H

#include "app_frame.h"
#include "imgui.h"
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace GUI {

/**
 * @enum    AnnotationShape
 * @brief   Visual primitive drawn over a captured screenshot frame.
 */
enum class AnnotationShape {
    ARROW,
    BOX,
    CIRCLE,
    CALLOUT
};

/**
 * @struct  AnnotationAnchor
 * @brief   Screen-space target resolved from an ImGui window, a schematic component, a world grid point, or viewport
 *          coordinates.
 */
struct AnnotationAnchor {
    std::string Window;          ///< Optional ImGui window or popup title.
    std::string Component;       ///< Optional schematic component designator, such as "R1" or "Vin1".
    std::optional<ImVec2> Grid;  ///< Optional world grid coordinates (gx, gy) on the active schematic canvas.
    std::optional<ImVec2> Pixel; ///< Optional explicit screen pixel position (x, y).
    ImVec2 Rel{0.5f, 0.5f};      ///< Normalized position [0..1] inside Window, Component bounds, or viewport.
    ImVec2 Offset{0.0f, 0.0f};   ///< Additional screen-pixel offset applied after anchor resolution.
};

/**
 * @struct  ScreenshotAnnotation
 * @brief   One declarative tutorial overlay element rendered onto ImGui::GetForegroundDrawList().
 */
struct ScreenshotAnnotation {
    AnnotationShape Shape = AnnotationShape::BOX;
    AnnotationAnchor At;                      ///< Center or target anchor for BOX, CIRCLE and CALLOUT.
    AnnotationAnchor From;                    ///< Tail anchor for ARROW (or top-left corner for two-corner BOX).
    AnnotationAnchor To;                      ///< Tip anchor for ARROW (or bottom-right corner for two-corner BOX).
    bool HasEndpoints = false;                ///< True when From and To are explicitly specified on a BOX.
    ImVec2 Size{0.0f, 0.0f};                  ///< Explicit pixel width/height for BOX when non-zero.
    float Radius = 0.0f;                      ///< Circle radius in pixels; 0 auto-fits Component bounds when set.
    float RadiusY = 0.0f;                     ///< Optional vertical radius for an ellipse; 0 uses Radius (circle).
    float Padding = 10.0f;                    ///< Padding in pixels around auto-fitted Component or Window bounds.
    float Thickness = 2.8f;                   ///< Stroke width in pixels.
    float Rounding = 7.0f;                    ///< Corner radius in pixels for BOX and label pills.
    float TipGap = 4.0f;                      ///< Gap in pixels left between an ARROW tip and its target anchor.
    ImU32 Color = IM_COL32(255, 77, 79, 255); ///< Primary accent color (default coral red `#FF4D4F`).
    bool Filled = false;                      ///< Whether BOX/CIRCLE draws a subtle translucent accent fill.
    int Number = 0;                           ///< Optional step number (1, 2, 3...) drawn inside a CALLOUT badge.
    std::string Label;                        ///< Optional caption pill drawn beside a CALLOUT or at an ARROW tail.
};

// Parsing and resolution
[[nodiscard]] std::optional<ImU32> ParseAnnotationColor(std::string_view hex);
[[nodiscard]] std::optional<ImVec2> ResolveAnchorPoint(const AnnotationAnchor &anchor, const AppFrame &frame);
[[nodiscard]] std::optional<std::pair<ImVec2, ImVec2>> ResolveAnchorBounds(const AnnotationAnchor &anchor,
                                                                           const AppFrame &frame);

// Drawing
void DrawScreenshotAnnotations(ImDrawList *draw_list,
                               std::span<const ScreenshotAnnotation> annotations,
                               const AppFrame &frame);

} // namespace GUI

#endif // IMCSIM_SCREENSHOT_ANNOTATIONS_H
