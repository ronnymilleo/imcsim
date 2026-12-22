/**
 * @file    text_annotation.cpp
 * @brief   Free-form text notes placed on the schematic canvas without affecting the electrical circuit.
 */

#include "schematic/text_annotation.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

namespace GUI {

namespace {

/// Reference zoom (default editor zoom) used to convert font measurements into stable grid units.
constexpr float REFERENCE_ZOOM = 20.0f;
/// Fallback character width as a fraction of line height when no ImGui font is loaded (e.g. headless unit tests).
constexpr float FALLBACK_CHAR_WIDTH_RATIO = 0.55f;
/// Minimum box width in grid units so empty or single-character notes remain easy to click and drag.
constexpr float MIN_ANNOTATION_WIDTH = 1.0f;

ImVec2 MeasureTextBlockWorld(const std::vector<std::string_view> &lines, const float font_scale) {
    const float line_height = LABEL_SCALE * font_scale;
    const float total_height = static_cast<float>(std::max<std::size_t>(1, lines.size())) * line_height;
    float max_width = MIN_ANNOTATION_WIDTH;

    ImFont *font = ImGui::GetCurrentContext() != nullptr ? ImGui::GetFont() : nullptr;
    if (font != nullptr && font->IsLoaded()) {
        const float font_size = std::max(REFERENCE_ZOOM * line_height, MIN_LABEL_SIZE);
        for (const std::string_view line : lines) {
            if (line.empty()) {
                continue;
            }
            const std::string text(line);
            const ImVec2 size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text.c_str());
            max_width = std::max(max_width, size.x / REFERENCE_ZOOM);
        }
        return {max_width, total_height};
    }

    for (const std::string_view line : lines) {
        max_width = std::max(max_width, static_cast<float>(line.size()) * line_height * FALLBACK_CHAR_WIDTH_RATIO);
    }
    return {max_width, total_height};
}

} // namespace

/**
 * @brief   Clamps a note font scale to a valid readable range.
 * @param[in] scale  Requested scale factor relative to part labels.
 * @return  Scale within [MIN_ANNOTATION_FONT_SCALE, MAX_ANNOTATION_FONT_SCALE], or 1.0 for non-finite or non-positive
 *          values.
 */
float ClampAnnotationFontScale(const float scale) {
    if (!std::isfinite(scale) || scale <= 0.0f) {
        return 1.0f;
    }
    return std::clamp(scale, MIN_ANNOTATION_FONT_SCALE, MAX_ANNOTATION_FONT_SCALE);
}

/**
 * @brief   Splits annotation text into lines on line feeds, stripping trailing carriage returns.
 * @param[in] text  Annotation text.
 * @return  One view per line, always containing at least one element (empty view for empty text).
 */
std::vector<std::string_view> SplitAnnotationLines(const std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t newline = text.find('\n', start);
        const std::size_t end = newline == std::string_view::npos ? text.size() : newline;
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.push_back(line);
        if (newline == std::string_view::npos) {
            break;
        }
        start = newline + 1;
    }
    return lines;
}

/**
 * @brief   Computes the bounding box of a text annotation in grid units.
 * @param[in] annotation  Annotation to measure.
 * @return  Bounding box anchored at Position as its top-left corner, including a small hit padding.
 */
AnnotationBounds MeasureAnnotationBounds(const TextAnnotation &annotation) {
    const float font_scale = ClampAnnotationFontScale(annotation.FontScale);
    const std::vector<std::string_view> lines = SplitAnnotationLines(annotation.Text);
    const ImVec2 size = MeasureTextBlockWorld(lines, font_scale);
    const ImVec2 origin = ToVec2(annotation.Position);
    const ImVec2 pad = {ANNOTATION_HIT_PADDING, ANNOTATION_HIT_PADDING};
    return {.Min = origin - pad, .Max = origin + size + pad};
}

/**
 * @brief   Checks whether a world point falls inside an annotation's hit box.
 * @param[in] annotation  Annotation to test.
 * @param[in] world_pos   Point in grid units.
 * @return  True when the point lies within MeasureAnnotationBounds().
 */
bool AnnotationContains(const TextAnnotation &annotation, const ImVec2 world_pos) {
    const AnnotationBounds bounds = MeasureAnnotationBounds(annotation);
    return world_pos.x >= bounds.Min.x && world_pos.x <= bounds.Max.x && world_pos.y >= bounds.Min.y
        && world_pos.y <= bounds.Max.y;
}

/**
 * @brief   Checks whether a selection rectangle overlaps an annotation's hit box.
 * @param[in] annotation  Annotation to test.
 * @param[in] min         Top-left corner of the normalized selection box in grid units.
 * @param[in] max         Bottom-right corner of the normalized selection box in grid units.
 * @return  True when the two axis-aligned boxes overlap.
 */
bool AnnotationIntersects(const TextAnnotation &annotation, const ImVec2 min, const ImVec2 max) {
    const AnnotationBounds bounds = MeasureAnnotationBounds(annotation);
    return bounds.Min.x <= max.x && bounds.Max.x >= min.x && bounds.Min.y <= max.y && bounds.Max.y >= min.y;
}

} // namespace GUI
