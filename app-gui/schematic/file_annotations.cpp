/**
 * @file    file_annotations.cpp
 * @brief   Writes schematic text annotations to JSON and reads them back, skipping invalid entries.
 */

#include "schematic/file_annotations.h"

#include "nlohmann/json.hpp"
#include "schematic/file_json.h"
#include <cmath>
#include <format>
#include <optional>
#include <string>

namespace GUI {

namespace {

constexpr float DEFAULT_SCALE_TOLERANCE = 1e-4f;

} // namespace

/**
 * @brief   Writes text annotations as a JSON array.
 * @param[in] annotations  Text notes to write.
 * @return  The array, storing integer position, text, and font_scale when it differs from 1.0.
 */
nlohmann::json WriteAnnotations(const std::vector<TextAnnotation> &annotations) {
    nlohmann::json list = nlohmann::json::array();
    for (const TextAnnotation &annotation : annotations) {
        nlohmann::json entry = {
            {"position", {annotation.Position.X, annotation.Position.Y}},
            {"text", annotation.Text},
        };
        const float scale = ClampAnnotationFontScale(annotation.FontScale);
        if (std::fabs(scale - 1.0f) > DEFAULT_SCALE_TOLERANCE) {
            entry["font_scale"] = scale;
        }
        list.push_back(std::move(entry));
    }
    return list;
}

/**
 * @brief   Reads the optional "annotations" array of a schematic document.
 * @details Missing arrays are accepted silently so older files load with no warnings. Entries without an integer
 *          position or string text are skipped with a warning; invalid font scales fall back to 1.0 with a warning.
 * @param[in]     object       Document JSON object that may contain "annotations".
 * @param[out]    annotations  Receives the valid annotations that were read.
 * @param[in,out] warnings     Receives one message for each skipped or adjusted annotation.
 */
void ReadAnnotations(const nlohmann::json &object,
                     std::vector<TextAnnotation> &annotations,
                     std::vector<std::string> &warnings) {
    const auto list = object.find("annotations");
    if (list == object.end() || !list->is_array()) {
        return;
    }
    for (std::size_t index = 0; index < list->size(); ++index) {
        const nlohmann::json &entry = (*list)[index];
        if (!entry.is_object()) {
            warnings.push_back(std::format("Annotation {} is invalid and was skipped", index + 1));
            continue;
        }
        const std::optional<GridPoint> position = ReadPoint(entry, "position");
        const std::optional<std::string> text = ReadString(entry, "text");
        if (!position || !text) {
            warnings.push_back(std::format("Annotation {} has no valid position and text and was skipped", index + 1));
            continue;
        }
        float font_scale = 1.0f;
        if (entry.contains("font_scale")) {
            const std::optional<double> raw_scale = ReadNumber(entry, "font_scale");
            if (!raw_scale || !std::isfinite(*raw_scale) || *raw_scale <= 0.0) {
                warnings.push_back(
                    std::format("Annotation {} has an invalid font_scale and was reset to 1.0", index + 1));
            } else {
                font_scale = ClampAnnotationFontScale(static_cast<float>(*raw_scale));
            }
        }
        annotations.push_back({.Position = *position, .Text = *text, .FontScale = font_scale});
    }
}

} // namespace GUI
