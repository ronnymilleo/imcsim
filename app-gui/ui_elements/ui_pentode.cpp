/**
 * @file    ui_pentode.cpp
 * @brief   Schematic symbol of a four-terminal vacuum tube pentode or beam tetrode.
 */

#include "ui_elements/ui_pentode.h"

#include "circuit/components/pentode.h"
#include <array>
#include <memory>

namespace GUI {

namespace {

constexpr float ENVELOPE_RADIUS = 1.0f;
constexpr float PLATE_Y = -0.58f;
constexpr float PLATE_HALF_WIDTH = 0.45f;
constexpr float PLATE_THICKNESS_SCALE = 1.8f;
constexpr float SUPPRESSOR_Y = -0.35f;
constexpr float SCREEN_Y = -0.10f;
constexpr float CONTROL_Y = 0.16f;
constexpr float CATHODE_Y = 0.50f;
constexpr float CATHODE_HALF_WIDTH = 0.40f;
constexpr float CATHODE_LEG_HEIGHT = 0.14f;
constexpr float SUPPRESSOR_TIE_X = 0.62f;
constexpr float SUPPRESSOR_TIE_Y = 0.72f;
constexpr float LABEL_OFFSET_X = 1.2f;
constexpr float NAME_OFFSET_Y = -1.25f;
constexpr float MODEL_OFFSET_Y = -0.75f;
constexpr std::array<std::pair<float, float>, 3> GRID_DASHES = {{
    {-0.52f, -0.28f},
    {-0.12f, 0.12f},
    {0.28f, 0.52f},
}};

} // namespace

/**
 * @brief   Creates a pentode placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIPentode::UIPentode(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::Pentode>(), position, rotation) {
}

void UIPentode::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, 0.0f, -2.0f), LocalToScreen(view, 0.0f, -1.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, -2.0f, 0.0f), LocalToScreen(view, -1.0f, 0.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 2.0f, 0.0f), LocalToScreen(view, 1.0f, 0.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, 1.0f), LocalToScreen(view, 0.0f, 2.0f), color, LINE_THICKNESS);
}

void UIPentode::DrawSymbol(SchematicCanvas &canvas,
                           const ViewTransform &view,
                           const ImU32 color,
                           const SymbolStyle style) const {
    // Glass envelope circle centered at the body origin
    DrawCircleAt(canvas, view, {0.0f, 0.0f}, ENVELOPE_RADIUS, color);

    // Plate (anode) thick bar connected straight up to P at (0, -2)
    canvas.AddLine(LocalToScreen(view, 0.0f, -1.0f), LocalToScreen(view, 0.0f, PLATE_Y), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, -PLATE_HALF_WIDTH, PLATE_Y),
                   LocalToScreen(view, PLATE_HALF_WIDTH, PLATE_Y),
                   color,
                   LINE_THICKNESS * PLATE_THICKNESS_SCALE);

    // Suppressor grid (G3), internally tied to cathode via the right side inside the envelope
    DrawDashedGrid(canvas, view, SUPPRESSOR_Y, color);
    const std::array<ImVec2, 4> suppressor_tie = {
        LocalToScreen(view, GRID_DASHES.back().second, SUPPRESSOR_Y),
        LocalToScreen(view, SUPPRESSOR_TIE_X, SUPPRESSOR_Y),
        LocalToScreen(view, SUPPRESSOR_TIE_X, SUPPRESSOR_TIE_Y),
        LocalToScreen(view, 0.0f, SUPPRESSOR_TIE_Y),
    };
    canvas.AddPolyline(suppressor_tie.data(), static_cast<int>(suppressor_tie.size()), color, 0, LINE_THICKNESS);

    // Screen grid (G2), connected to the right lead at (1, 0)
    DrawDashedGrid(canvas, view, SCREEN_Y, color);
    const std::array<ImVec2, 4> screen_lead = {
        LocalToScreen(view, 1.0f, 0.0f),
        LocalToScreen(view, 0.80f, 0.0f),
        LocalToScreen(view, 0.80f, SCREEN_Y),
        LocalToScreen(view, GRID_DASHES.back().second, SCREEN_Y),
    };
    canvas.AddPolyline(screen_lead.data(), static_cast<int>(screen_lead.size()), color, 0, LINE_THICKNESS);

    // Control grid (G1), connected to the left lead at (-1, 0)
    DrawDashedGrid(canvas, view, CONTROL_Y, color);
    const std::array<ImVec2, 4> control_lead = {
        LocalToScreen(view, -1.0f, 0.0f),
        LocalToScreen(view, -0.78f, 0.0f),
        LocalToScreen(view, -0.78f, CONTROL_Y),
        LocalToScreen(view, GRID_DASHES.front().first, CONTROL_Y),
    };
    canvas.AddPolyline(control_lead.data(), static_cast<int>(control_lead.size()), color, 0, LINE_THICKNESS);

    // Cathode bar connected straight down to K at (0, 2)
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

void UIPentode::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &pentode = static_cast<const Core::Pentode &>(GetComponent());
    DrawLabel(canvas, view, {LABEL_OFFSET_X, NAME_OFFSET_Y}, {1.0f, 0.0f}, pentode.GetName(), color);
    DrawLabel(canvas, view, {LABEL_OFFSET_X, MODEL_OFFSET_Y}, {1.0f, 0.0f}, pentode.GetModelName(), color);
}

std::vector<GridPoint> UIPentode::GetLocalTerminals() const {
    return {{0, -2}, {-2, 0}, {2, 0}, {0, 2}};
}

LocalBounds UIPentode::GetLocalBounds() const {
    return {{-2.0f, -2.0f}, {2.0f, 2.0f}};
}

void UIPentode::DrawDashedGrid(SchematicCanvas &canvas,
                               const ViewTransform &view,
                               const float y,
                               const ImU32 color) const {
    for (const auto &[start_x, end_x] : GRID_DASHES) {
        canvas.AddLine(LocalToScreen(view, start_x, y), LocalToScreen(view, end_x, y), color, LINE_THICKNESS);
    }
}

} // namespace GUI
