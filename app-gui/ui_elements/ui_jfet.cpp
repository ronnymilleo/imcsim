/**
 * @file    ui_jfet.cpp
 * @brief   Schematic symbol of an N- or P-channel JFET.
 */

#include "ui_elements/ui_jfet.h"

#include "circuit/components/jfet.h"
#include <memory>

namespace GUI {

namespace {

constexpr float CHANNEL_X = -0.3f;
constexpr float CHANNEL_HALF_HEIGHT = 0.7f;
/// Drain and source leave the channel near its ends.
constexpr float CONTACT_Y = 0.55f;
constexpr float NJF_ARROW_TIP_X = CHANNEL_X - 0.05f;
constexpr float PJF_ARROW_TIP_X = -0.95f;
constexpr ImVec2 IEC_CIRCLE_CENTER = {0.15f, 0.0f};
constexpr float IEC_CIRCLE_RADIUS = 1.1f;

} // namespace

/**
 * @brief   Creates a JFET placed on the grid, together with its simulation component.
 * @param[in] type      Core::ComponentType::NJF or PJF.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIJFET::UIJFET(const Core::ComponentType type, const GridPoint position, const Rotation rotation)
    : UITransistor(std::make_unique<Core::JFET>(type), position, rotation) {
}

void UIJFET::DrawSymbol(SchematicCanvas &canvas,
                        const ViewTransform &view,
                        const ImU32 color,
                        const SymbolStyle style) const {
    if (style == SymbolStyle::IEC) {
        DrawCircleAt(canvas, view, IEC_CIRCLE_CENTER, IEC_CIRCLE_RADIUS, color);
    }

    canvas.AddLine(LocalToScreen(view, -1, 0), LocalToScreen(view, CHANNEL_X, 0), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, CHANNEL_X, -CHANNEL_HALF_HEIGHT),
                   LocalToScreen(view, CHANNEL_X, CHANNEL_HALF_HEIGHT),
                   color,
                   LINE_THICKNESS);

    // Drain on top, source below
    canvas.AddLine(LocalToScreen(view, CHANNEL_X, -CONTACT_Y),
                   LocalToScreen(view, 1, -CONTACT_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 1, -CONTACT_Y), LocalToScreen(view, 1, -1), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, CHANNEL_X, CONTACT_Y), LocalToScreen(view, 1, CONTACT_Y), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 1, CONTACT_Y), LocalToScreen(view, 1, 1), color, LINE_THICKNESS);

    if (GetComponent().GetType() == Core::ComponentType::NJF) {
        DrawFilledArrowHead(canvas, view, {NJF_ARROW_TIP_X, 0.0f}, {1.0f, 0.0f}, ARROW_HEAD, color);
    } else {
        DrawFilledArrowHead(canvas, view, {PJF_ARROW_TIP_X, 0.0f}, {-1.0f, 0.0f}, ARROW_HEAD, color);
    }
}

const char *UIJFET::GetModelName() const {
    return static_cast<const Core::JFET &>(GetComponent()).GetModelName();
}

} // namespace GUI
