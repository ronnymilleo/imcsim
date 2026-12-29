/**
 * @file    knob_widget.h
 * @brief   Theme-aware Dear ImGui rotary knob and vertical/horizontal fader widgets.
 */

#ifndef IMCSIM_KNOB_WIDGET_H
#define IMCSIM_KNOB_WIDGET_H

#include "imgui.h"

namespace GUI {

/**
 * @struct  KnobOptions
 * @brief   Geometry and interaction options for DrawRotaryKnob().
 */
struct KnobOptions {
    float Radius = 28.0f;
    float DefaultValue = 0.5f;
    float WheelStep = 0.05f;
    /// Draws the active arc from the midpoint (0.5) and adds a top center tick for cut/boost controls.
    bool IsBipolar = false;
    const char *Tooltip = nullptr;
};

// Interaction math
float ApplyKnobDrag(float value, float delta_y, bool is_fine);
float ApplyWheelStep(float value, float wheel_delta, float step);

// Widgets
bool DrawRotaryKnob(const char *id, float &value, const KnobOptions &options = {});
bool DrawVerticalFader(const char *id, float &value, ImVec2 size, float default_value = 0.5f, float wheel_step = 0.05f);
bool DrawHorizontalFader(const char *id,
                         float &value,
                         float width,
                         float default_value = 0.5f,
                         float wheel_step = 0.05f);

} // namespace GUI

#endif // IMCSIM_KNOB_WIDGET_H
