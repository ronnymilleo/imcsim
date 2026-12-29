/**
 * @file    ui_changeover_switch.cpp
 * @brief   Schematic symbol of SPDT, DPDT and 3PDT changeover switches.
 */

#include "ui_elements/ui_changeover_switch.h"

#include "circuit/components/changeover_switch.h"
#include <array>
#include <memory>
#include <span>

namespace GUI {

namespace {

constexpr float CONTACT_X = 1.0f;
constexpr float THROW_OFFSET_Y = 1.0f;
constexpr float CONTACT_RADIUS = 0.12f;
constexpr float IEC_BLADE_HALF_HEIGHT = 0.22f;
constexpr float DASH_LENGTH = 0.2f;
constexpr float DASH_GAP = 0.15f;
constexpr float SPDT_LABEL_OFFSET_Y = 1.5f;
constexpr float DPDT_LABEL_OFFSET_Y = 3.5f;
constexpr float TPDT_LABEL_OFFSET_Y = 5.5f;

constexpr std::array<float, 1> SPDT_POLE_CENTERS = {0.0f};
constexpr std::array<float, 2> DPDT_POLE_CENTERS = {-2.0f, 2.0f};
constexpr std::array<float, 3> TPDT_POLE_CENTERS = {-4.0f, 0.0f, 4.0f};

std::span<const float> PoleCenters(const std::size_t pole_count) {
    if (pole_count == 3) {
        return TPDT_POLE_CENTERS;
    }
    if (pole_count == 2) {
        return DPDT_POLE_CENTERS;
    }
    return SPDT_POLE_CENTERS;
}

float LabelOffsetY(const std::size_t pole_count) {
    if (pole_count == 3) {
        return TPDT_LABEL_OFFSET_Y;
    }
    if (pole_count == 2) {
        return DPDT_LABEL_OFFSET_Y;
    }
    return SPDT_LABEL_OFFSET_Y;
}

} // namespace

/**
 * @brief   Creates an SPDT, DPDT or 3PDT changeover switch on the grid, together with its simulation component.
 * @param[in] type      ComponentType::SPDT, ComponentType::DPDT or ComponentType::TPDT.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIChangeoverSwitch::UIChangeoverSwitch(const Core::ComponentType type,
                                       const GridPoint position,
                                       const Rotation rotation)
    : UIElement(std::make_unique<Core::ChangeoverSwitch>(type), position, rotation) {
}

void UIChangeoverSwitch::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    for (const float center_y : PoleCenters(PoleCount())) {
        DrawPoleTerminals(canvas, view, center_y, color);
    }
}

void UIChangeoverSwitch::DrawSymbol(SchematicCanvas &canvas,
                                    const ViewTransform &view,
                                    const ImU32 color,
                                    const SymbolStyle style) const {
    const std::span<const float> centers = PoleCenters(PoleCount());
    for (const float center_y : centers) {
        DrawPoleSymbol(canvas, view, center_y, color, style);
    }
    if (centers.size() > 1) {
        const float lever_mid_y = 0.5f * GetLeverOffsetY();
        DrawGangingLine(canvas, view, centers.front() + lever_mid_y, centers.back() + lever_mid_y, color);
    }
}

void UIChangeoverSwitch::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const float offset_y = LabelOffsetY(PoleCount());
    DrawLabel(canvas, view, {0.0f, -offset_y}, {0.0f, -1.0f}, GetComponent().GetName(), color);
    DrawLabel(canvas, view, {0.0f, offset_y}, {0.0f, 1.0f}, GetPositionLabel(), color);
}

std::vector<GridPoint> UIChangeoverSwitch::GetLocalTerminals() const {
    const std::span<const float> centers = PoleCenters(PoleCount());
    std::vector<GridPoint> terminals;
    terminals.reserve(centers.size() * 3);
    for (const float center_y : centers) {
        const int y = static_cast<int>(center_y);
        terminals.push_back({-2, y});
        terminals.push_back({2, y - 1});
        terminals.push_back({2, y + 1});
    }
    return terminals;
}

LocalBounds UIChangeoverSwitch::GetLocalBounds() const {
    const float half_height = LabelOffsetY(PoleCount());
    return {{-2.0f, -half_height}, {2.0f, half_height}};
}

std::size_t UIChangeoverSwitch::PoleCount() const {
    const Core::ComponentType type = GetComponent().GetType();
    if (type == Core::ComponentType::TPDT) {
        return 3;
    }
    if (type == Core::ComponentType::DPDT) {
        return 2;
    }
    return 1;
}

float UIChangeoverSwitch::GetLeverOffsetY() const {
    const auto &changeover = static_cast<const Core::ChangeoverSwitch &>(GetComponent());
    switch (changeover.GetPosition()) {
    case Core::ChangeoverPosition::THROW_A:
        return -THROW_OFFSET_Y;
    case Core::ChangeoverPosition::OFF:
        return 0.0f;
    case Core::ChangeoverPosition::THROW_B:
    default:
        return THROW_OFFSET_Y;
    }
}

const char *UIChangeoverSwitch::GetPositionLabel() const {
    const auto &changeover = static_cast<const Core::ChangeoverSwitch &>(GetComponent());
    if (!changeover.IsCenterOff()) {
        return changeover.IsThrowB() ? "throw B" : "throw A";
    }
    switch (changeover.GetPosition()) {
    case Core::ChangeoverPosition::THROW_A:
        return "A";
    case Core::ChangeoverPosition::OFF:
        return "OFF";
    case Core::ChangeoverPosition::THROW_B:
    default:
        return "B";
    }
}

void UIChangeoverSwitch::DrawPoleTerminals(SchematicCanvas &canvas,
                                           const ViewTransform &view,
                                           const float center_y,
                                           const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, -2.0f, center_y),
                   LocalToScreen(view, -CONTACT_X, center_y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, CONTACT_X, center_y - THROW_OFFSET_Y),
                   LocalToScreen(view, 2.0f, center_y - THROW_OFFSET_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, CONTACT_X, center_y + THROW_OFFSET_Y),
                   LocalToScreen(view, 2.0f, center_y + THROW_OFFSET_Y),
                   color,
                   LINE_THICKNESS);
}

void UIChangeoverSwitch::DrawPoleSymbol(SchematicCanvas &canvas,
                                        const ViewTransform &view,
                                        const float center_y,
                                        const ImU32 color,
                                        const SymbolStyle style) const {
    const float throw_a_y = center_y - THROW_OFFSET_Y;
    const float throw_b_y = center_y + THROW_OFFSET_Y;
    const float active_y = center_y + GetLeverOffsetY();

    if (style == SymbolStyle::IEC) {
        // IEC 60617 draws a fixed blade perpendicular to each throw lead and a pivot dot on COM
        DrawCircleAt(canvas, view, {-CONTACT_X, center_y}, CONTACT_RADIUS * 0.75f, color);
        canvas.AddLine(LocalToScreen(view, CONTACT_X, throw_a_y - IEC_BLADE_HALF_HEIGHT),
                       LocalToScreen(view, CONTACT_X, throw_a_y + IEC_BLADE_HALF_HEIGHT),
                       color,
                       LINE_THICKNESS);
        canvas.AddLine(LocalToScreen(view, CONTACT_X, throw_b_y - IEC_BLADE_HALF_HEIGHT),
                       LocalToScreen(view, CONTACT_X, throw_b_y + IEC_BLADE_HALF_HEIGHT),
                       color,
                       LINE_THICKNESS);
        canvas.AddLine(LocalToScreen(view, -CONTACT_X, center_y),
                       LocalToScreen(view, CONTACT_X, active_y),
                       color,
                       LINE_THICKNESS);
        return;
    }

    DrawCircleAt(canvas, view, {-CONTACT_X, center_y}, CONTACT_RADIUS, color);
    DrawCircleAt(canvas, view, {CONTACT_X, throw_a_y}, CONTACT_RADIUS, color);
    DrawCircleAt(canvas, view, {CONTACT_X, throw_b_y}, CONTACT_RADIUS, color);
    canvas.AddLine(LocalToScreen(view, -CONTACT_X + CONTACT_RADIUS, center_y),
                   LocalToScreen(view, CONTACT_X - CONTACT_RADIUS, active_y),
                   color,
                   LINE_THICKNESS);
}

void UIChangeoverSwitch::DrawGangingLine(SchematicCanvas &canvas,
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
