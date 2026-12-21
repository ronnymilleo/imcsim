/**
 * @file    ui_triode.cpp
 * @brief   Schematic symbol of a three-terminal vacuum tube triode.
 */

#include "ui_elements/ui_triode.h"

#include "circuit/components/triode.h"
#include <array>
#include <memory>

namespace GUI {

namespace {

constexpr float ENVELOPE_RADIUS = 1.0f;
constexpr float PLATE_Y = -0.5f;
constexpr float PLATE_HALF_WIDTH = 0.45f;
constexpr float PLATE_THICKNESS_SCALE = 1.8f;
constexpr float CATHODE_Y = 0.5f;
constexpr float CATHODE_HALF_WIDTH = 0.4f;
constexpr float CATHODE_LEG_HEIGHT = 0.15f;
constexpr float GRID_Y = 0.0f;
constexpr std::array<std::pair<float, float>, 3> GRID_DASHES = {{
    {-0.60f, -0.35f},
    {-0.18f, 0.07f},
    {0.24f, 0.49f},
}};

} // namespace

/**
 * @brief   Creates a triode placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UITriode::UITriode(const GridPoint position, const Rotation rotation)
    : UITransistor(std::make_unique<Core::Triode>(), position, rotation) {
}

void UITriode::DrawSymbol(SchematicCanvas &canvas,
                          const ViewTransform &view,
                          const ImU32 color,
                          const SymbolStyle style) const {
    // Glass envelope circle centered at the body origin
    DrawCircleAt(canvas, view, {0.0f, 0.0f}, ENVELOPE_RADIUS, color);

    // Plate (anode) bar and orthogonal connection to the P lead at (1, -1)
    canvas.AddLine(LocalToScreen(view, 1.0f, -1.0f), LocalToScreen(view, 0.0f, -1.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, -1.0f), LocalToScreen(view, 0.0f, PLATE_Y), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, -PLATE_HALF_WIDTH, PLATE_Y),
                   LocalToScreen(view, PLATE_HALF_WIDTH, PLATE_Y),
                   color,
                   LINE_THICKNESS * PLATE_THICKNESS_SCALE);

    // Dashed control grid line connected to the G lead at (-1, 0)
    canvas.AddLine(LocalToScreen(view, -1.0f, GRID_Y),
                   LocalToScreen(view, GRID_DASHES.front().first, GRID_Y),
                   color,
                   LINE_THICKNESS);
    for (const auto &[start_x, end_x] : GRID_DASHES) {
        canvas.AddLine(LocalToScreen(view, start_x, GRID_Y), LocalToScreen(view, end_x, GRID_Y), color, LINE_THICKNESS);
    }

    // Cathode bar and orthogonal connection to the K lead at (1, 1)
    canvas.AddLine(LocalToScreen(view, 1.0f, 1.0f), LocalToScreen(view, 0.0f, 1.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, 1.0f), LocalToScreen(view, 0.0f, CATHODE_Y), color, LINE_THICKNESS);
    if (style == SymbolStyle::IEC) {
        canvas.AddLine(LocalToScreen(view, -CATHODE_HALF_WIDTH, CATHODE_Y),
                       LocalToScreen(view, CATHODE_HALF_WIDTH, CATHODE_Y),
                       color,
                       LINE_THICKNESS);
    } else {
        const std::array<ImVec2, 4> cap = {
            LocalToScreen(view, -CATHODE_HALF_WIDTH, CATHODE_Y + CATHODE_LEG_HEIGHT),
            LocalToScreen(view, -CATHODE_HALF_WIDTH, CATHODE_Y),
            LocalToScreen(view, CATHODE_HALF_WIDTH, CATHODE_Y),
            LocalToScreen(view, CATHODE_HALF_WIDTH, CATHODE_Y + CATHODE_LEG_HEIGHT),
        };
        canvas.AddPolyline(cap.data(), static_cast<int>(cap.size()), color, 0, LINE_THICKNESS);
    }
}

const char *UITriode::GetModelName() const {
    return static_cast<const Core::Triode &>(GetComponent()).GetModelName();
}

} // namespace GUI
