/**
 * @file    knob_widget.cpp
 * @brief   Theme-aware Dear ImGui rotary knob and vertical/horizontal fader widgets.
 */

#include "base/knob_widget.h"

#include "base/theme.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace GUI {

namespace {

constexpr float NORMAL_DRAG_PIXELS = 140.0f;
constexpr float FINE_DRAG_PIXELS = 450.0f;
constexpr float START_ANGLE_DEGREES = 135.0f;
constexpr float SWEEP_ANGLE_DEGREES = 270.0f;
constexpr float DEG_TO_RAD = std::numbers::pi_v<float> / 180.0f;
constexpr float TRACK_WIDTH = 4.5f;
constexpr float POINTER_WIDTH = 2.5f;
constexpr float BODY_RATIO = 0.72f;
constexpr float INNER_RATIO = 0.58f;
constexpr float POINTER_START_RATIO = 0.18f;
constexpr float POINTER_END_RATIO = 0.62f;
constexpr float MIN_ARC_EPSILON = 0.002f;
constexpr float CHANGE_EPSILON = 1e-4f;
constexpr int ARC_SEGMENTS = 32;

bool HandleWheelAndReset(float &value, const float default_value, const float wheel_step) {
    if (!ImGui::IsItemHovered()) {
        return false;
    }
    const float clamped_default = std::clamp(default_value, 0.0f, 1.0f);
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && std::fabs(value - clamped_default) > CHANGE_EPSILON) {
        value = clamped_default;
        return true;
    }
    const float wheel = ImGui::GetIO().MouseWheel;
    if (wheel != 0.0f) {
        const float next = ApplyWheelStep(value, wheel, wheel_step);
        if (std::fabs(next - value) > CHANGE_EPSILON) {
            value = next;
            return true;
        }
    }
    return false;
}

void DrawKnobArcs(ImDrawList &draw_list,
                  const ImVec2 center,
                  const float radius,
                  const float value,
                  const bool is_bipolar,
                  const bool is_hovered_or_active,
                  const ThemePalette &palette) {
    const float start_rad = START_ANGLE_DEGREES * DEG_TO_RAD;
    const float sweep_rad = SWEEP_ANGLE_DEGREES * DEG_TO_RAD;
    const ImU32 track_color = ImGui::ColorConvertFloat4ToU32(palette.Border);
    const ImU32 active_color =
        ImGui::ColorConvertFloat4ToU32(is_hovered_or_active ? palette.AccentHot : palette.Accent);

    draw_list.PathArcTo(center, radius, start_rad, start_rad + sweep_rad, ARC_SEGMENTS);
    draw_list.PathStroke(track_color, ImDrawFlags_None, TRACK_WIDTH);

    const float clamped = std::clamp(value, 0.0f, 1.0f);
    const float value_rad = start_rad + clamped * sweep_rad;
    const float anchor_rad = is_bipolar ? start_rad + 0.5f * sweep_rad : start_rad;
    if (std::fabs(value_rad - anchor_rad) > MIN_ARC_EPSILON * sweep_rad) {
        const float arc_min = std::min(anchor_rad, value_rad);
        const float arc_max = std::max(anchor_rad, value_rad);
        draw_list.PathArcTo(center, radius, arc_min, arc_max, ARC_SEGMENTS);
        draw_list.PathStroke(active_color, ImDrawFlags_None, TRACK_WIDTH);
    }

    if (is_bipolar) {
        const float mid_rad = start_rad + 0.5f * sweep_rad;
        const ImVec2 inner_tick{center.x + std::cos(mid_rad) * (radius - 4.5f),
                                center.y + std::sin(mid_rad) * (radius - 4.5f)};
        const ImVec2 outer_tick{center.x + std::cos(mid_rad) * (radius + 4.5f),
                                center.y + std::sin(mid_rad) * (radius + 4.5f)};
        draw_list.AddLine(inner_tick, outer_tick, ImGui::ColorConvertFloat4ToU32(palette.TextMuted), 1.5f);
    }
}

} // namespace

/**
 * @brief   Applies vertical pointer drag motion to a normalized control value.
 * @param[in] value    Current normalized value in [0, 1].
 * @param[in] delta_y  Pointer vertical movement in pixels (negative moves upward and increases value).
 * @param[in] is_fine  True to use finer sensitivity (for example while Shift is held).
 * @return  Updated value clamped to [0, 1].
 */
float ApplyKnobDrag(const float value, const float delta_y, const bool is_fine) {
    const float travel = is_fine ? FINE_DRAG_PIXELS : NORMAL_DRAG_PIXELS;
    return std::clamp(value - delta_y / travel, 0.0f, 1.0f);
}

/**
 * @brief   Steps a normalized control value by mouse-wheel notches, snapping to the step grid.
 * @param[in] value        Current normalized value in [0, 1].
 * @param[in] wheel_delta  Mouse wheel delta (positive increases value).
 * @param[in] step         Normalized increment per notch; values <= 0 leave value unchanged.
 * @return  Stepped value clamped to [0, 1].
 */
float ApplyWheelStep(const float value, const float wheel_delta, const float step) {
    if (wheel_delta == 0.0f || step <= 0.0f) {
        return std::clamp(value, 0.0f, 1.0f);
    }
    const float direction = wheel_delta > 0.0f ? 1.0f : -1.0f;
    const float stepped = std::round((value + direction * step) / step) * step;
    return std::clamp(stepped, 0.0f, 1.0f);
}

/**
 * @brief   Draws a theme-aware rotary knob with vertical drag, fine Shift drag, wheel step and double-click reset.
 * @param[in]     id       Unique ImGui widget identifier.
 * @param[in,out] value    Normalized control value in [0, 1].
 * @param[in]     options  Geometry, default value, wheel step, bipolar mode and optional tooltip.
 * @return  True when the value changed during this frame.
 */
bool DrawRotaryKnob(const char *id, float &value, const KnobOptions &options) {
    const float radius = std::max(14.0f, options.Radius);
    const float diameter = (radius + 6.0f) * 2.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 center{origin.x + diameter * 0.5f, origin.y + diameter * 0.5f};

    ImGui::InvisibleButton(id, ImVec2(diameter, diameter));
    const bool is_hovered = ImGui::IsItemHovered();
    const bool is_active = ImGui::IsItemActive();

    bool changed = false;
    if (is_active) {
        const float delta_y = ImGui::GetIO().MouseDelta.y;
        if (delta_y != 0.0f) {
            const bool is_fine = ImGui::GetIO().KeyShift;
            const float next = ApplyKnobDrag(value, delta_y, is_fine);
            if (std::fabs(next - value) > CHANGE_EPSILON) {
                value = next;
                changed = true;
            }
        }
    }
    changed = HandleWheelAndReset(value, options.DefaultValue, options.WheelStep) || changed;

    if (is_hovered && options.Tooltip != nullptr) {
        ImGui::SetTooltip("%s", options.Tooltip);
    }

    const ThemePalette &palette = GetPalette();
    ImDrawList *draw_list = ImGui::GetWindowDrawList();
    DrawKnobArcs(*draw_list, center, radius, value, options.IsBipolar, is_hovered || is_active, palette);

    const float body_radius = radius * BODY_RATIO;
    const ImU32 body_fill = ImGui::ColorConvertFloat4ToU32(is_hovered ? palette.RaisedHot : palette.Surface);
    const ImU32 inner_fill = ImGui::ColorConvertFloat4ToU32(palette.Raised);
    const ImU32 border_color = ImGui::ColorConvertFloat4ToU32(palette.Border);
    draw_list->AddCircleFilled(center, body_radius, body_fill, ARC_SEGMENTS);
    draw_list->AddCircle(center, body_radius, border_color, ARC_SEGMENTS, 1.5f);
    draw_list->AddCircleFilled(center, radius * INNER_RATIO, inner_fill, ARC_SEGMENTS);

    const float angle_rad = (START_ANGLE_DEGREES + std::clamp(value, 0.0f, 1.0f) * SWEEP_ANGLE_DEGREES) * DEG_TO_RAD;
    const ImVec2 p0{center.x + std::cos(angle_rad) * (radius * POINTER_START_RATIO),
                    center.y + std::sin(angle_rad) * (radius * POINTER_START_RATIO)};
    const ImVec2 p1{center.x + std::cos(angle_rad) * (radius * POINTER_END_RATIO),
                    center.y + std::sin(angle_rad) * (radius * POINTER_END_RATIO)};
    draw_list->AddLine(p0, p1, ImGui::ColorConvertFloat4ToU32(palette.Text), POINTER_WIDTH);

    return changed;
}

/**
 * @brief   Draws a vertical fader in [0, 1] supporting mouse-wheel stepping and double-click reset.
 * @param[in]     id             Unique ImGui widget identifier.
 * @param[in,out] value          Normalized control value in [0, 1].
 * @param[in]     size           Slider width and height in pixels.
 * @param[in]     default_value  Value restored on double-click.
 * @param[in]     wheel_step     Normalized increment per mouse-wheel notch.
 * @return  True when the value changed during this frame.
 */
bool DrawVerticalFader(const char *id,
                       float &value,
                       const ImVec2 size,
                       const float default_value,
                       const float wheel_step) {
    bool changed = ImGui::VSliderFloat(id, size, &value, 0.0f, 1.0f, "");
    changed = HandleWheelAndReset(value, default_value, wheel_step) || changed;
    return changed;
}

/**
 * @brief   Draws a horizontal fader in [0, 1] supporting mouse-wheel stepping and double-click reset.
 * @param[in]     id             Unique ImGui widget identifier.
 * @param[in,out] value          Normalized control value in [0, 1].
 * @param[in]     width          Slider width in pixels.
 * @param[in]     default_value  Value restored on double-click.
 * @param[in]     wheel_step     Normalized increment per mouse-wheel notch.
 * @return  True when the value changed during this frame.
 */
bool DrawHorizontalFader(const char *id,
                         float &value,
                         const float width,
                         const float default_value,
                         const float wheel_step) {
    ImGui::SetNextItemWidth(width);
    bool changed = ImGui::SliderFloat(id, &value, 0.0f, 1.0f, "");
    changed = HandleWheelAndReset(value, default_value, wheel_step) || changed;
    return changed;
}

} // namespace GUI
