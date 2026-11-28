/**
 * @file    ui_loop_probe.cpp
 * @brief   Schematic symbol of a 0 V series loop stability probe.
 */

#include "ui_elements/ui_loop_probe.h"

#include "circuit/components/loop_probe.h"
#include <array>
#include <cmath>
#include <memory>
#include <numbers>

namespace GUI {

namespace {

constexpr float BODY_HALF_LENGTH = 1.0f;
constexpr float RING_RADIUS = 0.72f;
constexpr float ARROW_HALF_SPAN = 0.42f;
constexpr ArrowHead PROBE_ARROW{.Length = 0.28f, .HalfWidth = 0.20f};
constexpr float LOOP_ARC_RADIUS_X = 0.34f;
constexpr float LOOP_ARC_RADIUS_Y = 0.24f;
constexpr float LOOP_ARC_OFFSET_Y = -0.18f;
constexpr int LOOP_ARC_POINTS = 13;
constexpr float LABEL_OFFSET_Y = 0.95f;

} // namespace

/**
 * @brief   Creates a loop probe placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UILoopProbe::UILoopProbe(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::LoopProbe>(), position, rotation) {
}

void UILoopProbe::DrawSymbol(SchematicCanvas &canvas,
                             const ViewTransform &view,
                             const ImU32 color,
                             const SymbolStyle /*style*/) const {
    canvas.AddLine(LocalToScreen(view, -BODY_HALF_LENGTH, 0.0f),
                   LocalToScreen(view, -RING_RADIUS, 0.0f),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, RING_RADIUS, 0.0f),
                   LocalToScreen(view, BODY_HALF_LENGTH, 0.0f),
                   color,
                   LINE_THICKNESS);
    DrawCircleAt(canvas, view, {0.0f, 0.0f}, RING_RADIUS, color);
    DrawArrow(canvas, view, {-ARROW_HALF_SPAN, 0.08f}, {ARROW_HALF_SPAN, 0.08f}, PROBE_ARROW, color);

    std::array<ImVec2, LOOP_ARC_POINTS> arc{};
    for (int i = 0; i < LOOP_ARC_POINTS; ++i) {
        const float angle = std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(LOOP_ARC_POINTS - 1);
        const float x = LOOP_ARC_RADIUS_X * std::cos(angle);
        const float y = LOOP_ARC_OFFSET_Y - LOOP_ARC_RADIUS_Y * std::sin(angle);
        arc[static_cast<std::size_t>(i)] = LocalToScreen(view, x, y);
    }
    canvas.AddPolyline(arc.data(), LOOP_ARC_POINTS, color, ImDrawFlags_None, LINE_THICKNESS);
}

void UILoopProbe::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    DrawLabel(canvas, view, {0.0f, -LABEL_OFFSET_Y}, {0.0f, -1.0f}, GetComponent().GetName(), color);
}

} // namespace GUI
