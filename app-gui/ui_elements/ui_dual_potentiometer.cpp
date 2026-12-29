/**
 * @file    ui_dual_potentiometer.cpp
 * @brief   Schematic symbol of a dual-gang 6-terminal potentiometer.
 */

#include "ui_elements/ui_dual_potentiometer.h"

#include "circuit/components/potentiometer.h"
#include "spice/spice_value.h"
#include <array>
#include <format>
#include <memory>

namespace GUI {

namespace {

constexpr float TRACK_1_Y = -2.0f;
constexpr float TRACK_2_Y = 2.0f;
constexpr float BODY_HALF_WIDTH = 1.0f;
constexpr float BODY_HALF_HEIGHT = 0.4f;
constexpr float TERMINAL_X = 2.0f;
constexpr float WIPER_OFFSET_Y = 2.0f;
constexpr float ARROW_TIP_OFFSET_Y = 0.45f;
constexpr ArrowHead ARROW_HEAD = {.Length = 0.3f, .HalfWidth = 0.15f};
constexpr int ZIG_ZAG_PEAK_COUNT = 6;
constexpr float ZIG_ZAG_STEP = (2.0f * BODY_HALF_WIDTH) / ZIG_ZAG_PEAK_COUNT;
constexpr float DASH_LENGTH = 0.2f;
constexpr float DASH_GAP = 0.15f;
constexpr float LABEL_OFFSET_Y = 4.5f;

const char *TaperCode(const Core::PotentiometerTaper taper) {
    if (taper == Core::PotentiometerTaper::LOGARITHMIC) {
        return " A";
    }
    if (taper == Core::PotentiometerTaper::REVERSE_LOG) {
        return " C";
    }
    if (taper == Core::PotentiometerTaper::W_TAPER) {
        return " W";
    }
    return "";
}

} // namespace

/**
 * @brief   Creates a dual-gang potentiometer placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIDualPotentiometer::UIDualPotentiometer(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::Potentiometer>(Core::ComponentType::DUAL_POTENTIOMETER), position, rotation) {
}

/**
 * @brief   Draws the four horizontal end leads connecting the track bodies to `A1`, `A2`, `B1` and `B2`.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UIDualPotentiometer::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    for (const float center_y : {TRACK_1_Y, TRACK_2_Y}) {
        canvas.AddLine(LocalToScreen(view, -TERMINAL_X, center_y),
                       LocalToScreen(view, -BODY_HALF_WIDTH, center_y),
                       color,
                       LINE_THICKNESS);
        canvas.AddLine(LocalToScreen(view, BODY_HALF_WIDTH, center_y),
                       LocalToScreen(view, TERMINAL_X, center_y),
                       color,
                       LINE_THICKNESS);
    }
}

/**
 * @brief   Draws both resistor tracks, the outward wiper arrows and the dashed mechanical ganging line.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 * @param[in]     style   Drawing standard selecting IEC rectangles or ANSI zig-zags.
 */
void UIDualPotentiometer::DrawSymbol(SchematicCanvas &canvas,
                                     const ViewTransform &view,
                                     const ImU32 color,
                                     const SymbolStyle style) const {
    DrawTrackBody(canvas, view, TRACK_1_Y, color, style);
    DrawTrackBody(canvas, view, TRACK_2_Y, color, style);
    DrawArrow(canvas,
              view,
              {0.0f, TRACK_1_Y - WIPER_OFFSET_Y},
              {0.0f, TRACK_1_Y - ARROW_TIP_OFFSET_Y},
              ARROW_HEAD,
              color);
    DrawArrow(canvas,
              view,
              {0.0f, TRACK_2_Y + WIPER_OFFSET_Y},
              {0.0f, TRACK_2_Y + ARROW_TIP_OFFSET_Y},
              ARROW_HEAD,
              color);
    DrawGangingLine(canvas, view, TRACK_1_Y + ARROW_TIP_OFFSET_Y, TRACK_2_Y - ARROW_TIP_OFFSET_Y, color);
}

/**
 * @brief   Draws the designator above gang 1 and the value, taper code and shared wiper below gang 2.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIDualPotentiometer::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &pot = static_cast<const Core::Potentiometer &>(GetComponent());
    DrawLabel(canvas, view, {0.0f, -LABEL_OFFSET_Y}, {0.0f, -1.0f}, pot.GetName(), color);
    DrawLabel(canvas,
              view,
              {0.0f, LABEL_OFFSET_Y},
              {0.0f, 1.0f},
              std::format("{}{} {:.0f}%",
                          Core::FormatValue(pot.GetValue()),
                          TaperCode(pot.GetTaper()),
                          pot.GetWiper() * 100.0),
              color);
}

/**
 * @brief   Returns the six terminals in component order (`A1`, `A2`, `W1`, `B1`, `B2`, `W2`).
 * @return  Non-overlapping grid coordinates for both stacked gangs.
 */
std::vector<GridPoint> UIDualPotentiometer::GetLocalTerminals() const {
    return {{-2, -2}, {2, -2}, {0, -4}, {-2, 2}, {2, 2}, {0, 4}};
}

/**
 * @brief   Returns the pick area covering both tracks, leads and wiper arrows.
 * @return  Bounding box in local grid units before rotation.
 */
LocalBounds UIDualPotentiometer::GetLocalBounds() const {
    return {{-TERMINAL_X, -LABEL_OFFSET_Y}, {TERMINAL_X, LABEL_OFFSET_Y}};
}

void UIDualPotentiometer::DrawTrackBody(SchematicCanvas &canvas,
                                        const ViewTransform &view,
                                        const float center_y,
                                        const ImU32 color,
                                        const SymbolStyle style) const {
    if (style == SymbolStyle::IEC) {
        const ImVec2 rectangle[4] = {LocalToScreen(view, -BODY_HALF_WIDTH, center_y - BODY_HALF_HEIGHT),
                                     LocalToScreen(view, BODY_HALF_WIDTH, center_y - BODY_HALF_HEIGHT),
                                     LocalToScreen(view, BODY_HALF_WIDTH, center_y + BODY_HALF_HEIGHT),
                                     LocalToScreen(view, -BODY_HALF_WIDTH, center_y + BODY_HALF_HEIGHT)};
        canvas.AddPolyline(rectangle, 4, color, ImDrawFlags_Closed, LINE_THICKNESS);
        return;
    }

    std::array<ImVec2, ZIG_ZAG_PEAK_COUNT + 2> zig_zag;
    zig_zag.front() = LocalToScreen(view, -BODY_HALF_WIDTH, center_y);
    for (int peak = 0; peak < ZIG_ZAG_PEAK_COUNT; ++peak) {
        const float x = -BODY_HALF_WIDTH + ZIG_ZAG_STEP * (static_cast<float>(peak) + 0.5f);
        const float y = center_y + (peak % 2 == 0 ? -BODY_HALF_HEIGHT : BODY_HALF_HEIGHT);
        zig_zag[peak + 1] = LocalToScreen(view, x, y);
    }
    zig_zag.back() = LocalToScreen(view, BODY_HALF_WIDTH, center_y);
    canvas.AddPolyline(zig_zag.data(), static_cast<int>(zig_zag.size()), color, ImDrawFlags_None, LINE_THICKNESS);
}

void UIDualPotentiometer::DrawGangingLine(SchematicCanvas &canvas,
                                          const ViewTransform &view,
                                          const float from_y,
                                          const float to_y,
                                          const ImU32 color) const {
    for (int dash = 0;; ++dash) {
        const float y = from_y + DASH_GAP + static_cast<float>(dash) * (DASH_LENGTH + DASH_GAP);
        if (y + DASH_LENGTH > to_y) {
            break;
        }
        canvas.AddLine(LocalToScreen(view, 0.0f, y), LocalToScreen(view, 0.0f, y + DASH_LENGTH), color, LINE_THICKNESS);
    }
}

} // namespace GUI
