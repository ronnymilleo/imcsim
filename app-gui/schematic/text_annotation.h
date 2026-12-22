/**
 * @file    text_annotation.h
 * @brief   Free-form text notes placed on the schematic canvas without affecting the electrical circuit.
 */

#ifndef IMCSIM_TEXT_ANNOTATION_H
#define IMCSIM_TEXT_ANNOTATION_H

#include "base/helpers.h"
#include "imgui.h"
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/// Lowest font scale allowed for a text annotation relative to part labels.
inline constexpr float MIN_ANNOTATION_FONT_SCALE = 0.5f;
/// Highest font scale allowed for a text annotation relative to part labels.
inline constexpr float MAX_ANNOTATION_FONT_SCALE = 4.0f;
/// Initial text assigned when placing a new note on the canvas.
inline constexpr std::string_view DEFAULT_ANNOTATION_TEXT = "Note";
/// Padding around a text annotation's hit box and selection outline, in world units.
inline constexpr float ANNOTATION_HIT_PADDING = 0.25f;

/**
 * @struct  TextAnnotation
 * @brief   A free-form text note attached to a grid position; never exported to SPICE or simulated.
 */
struct TextAnnotation {
    GridPoint Position;
    std::string Text;
    float FontScale = 1.0f; ///< Scale relative to the schematic label font size.

    /**
     * @brief   Checks whether two TextAnnotation instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const TextAnnotation &) const = default;
};

/**
 * @struct  AnnotationBounds
 * @brief   Axis-aligned bounding box of a text annotation in grid units.
 */
struct AnnotationBounds {
    ImVec2 Min;
    ImVec2 Max;
};

// Scaling and text layout
float ClampAnnotationFontScale(float scale);
std::vector<std::string_view> SplitAnnotationLines(std::string_view text);
AnnotationBounds MeasureAnnotationBounds(const TextAnnotation &annotation);

// Hit testing
bool AnnotationContains(const TextAnnotation &annotation, ImVec2 world_pos);
bool AnnotationIntersects(const TextAnnotation &annotation, ImVec2 min, ImVec2 max);

} // namespace GUI

#endif // IMCSIM_TEXT_ANNOTATION_H
