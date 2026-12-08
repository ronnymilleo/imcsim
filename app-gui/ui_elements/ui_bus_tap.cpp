/**
 * @file    ui_bus_tap.cpp
 * @brief   Schematic symbol of a bus tap breaking a net or sub-bus slice out of a physical bus wire.
 */

#include "ui_elements/ui_bus_tap.h"

#include "circuit/bus_net.h"
#include "circuit/components/bus_tap.h"
#include <memory>
#include <optional>
#include <string>

namespace GUI {

namespace {

constexpr float BUS_NODE_HALF_SIZE = 0.16f;
constexpr float SLICE_THICKNESS_SCALE = 1.5f;
constexpr float BOUNDS_MARGIN = 0.2f;
constexpr float LABEL_Y = -1.2f;

bool IsSliceTap(const std::string &member) {
    const std::optional<Core::BusTapTarget> target = Core::ParseBusTapTarget(member);
    return target
        && (target->Type == Core::BusTapTarget::Kind::SLICE_INDEX
            || target->Type == Core::BusTapTarget::Kind::FULL_SPEC);
}

} // namespace

/**
 * @brief   Creates a bus tap placed on the grid, together with its simulation component.
 * @param[in] position  Grid position of the bus-trunk end in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIBusTap::UIBusTap(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::BusTap>(), position, rotation) {
}

void UIBusTap::DrawTerminals([[maybe_unused]] SchematicCanvas &canvas,
                             [[maybe_unused]] const ViewTransform &view,
                             [[maybe_unused]] const ImU32 color) const {
}

void UIBusTap::DrawSymbol(SchematicCanvas &canvas,
                          const ViewTransform &view,
                          const ImU32 color,
                          SymbolStyle /*style*/) const {
    const std::string &member = static_cast<const Core::BusTap &>(GetComponent()).GetMember();
    const float thickness = IsSliceTap(member) ? LINE_THICKNESS * SLICE_THICKNESS_SCALE : LINE_THICKNESS;
    const ImVec2 bus_end = LocalToScreen(view, 0, 0);
    const ImVec2 tap_end = LocalToScreen(view, 1, -1);
    canvas.AddLine(bus_end, tap_end, color, thickness);

    // Mark the bus attachment end so it stands apart from the signal end
    const float half_size = LocalLengthToScreen(view, BUS_NODE_HALF_SIZE);
    canvas.AddRectFilled({bus_end.x - half_size, bus_end.y - half_size},
                         {bus_end.x + half_size, bus_end.y + half_size},
                         color);
}

/**
 * @brief   Draws the tapped member selector beside the tap end, or "?" while unnamed.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIBusTap::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const std::string &member = static_cast<const Core::BusTap &>(GetComponent()).GetMember();
    DrawLabel(canvas, view, {1.0f, LABEL_Y}, {0.0f, -1.0f}, member.empty() ? "?" : member, color);
}

std::vector<GridPoint> UIBusTap::GetLocalTerminals() const {
    return {{0, 0}, {1, -1}};
}

GridPoint UIBusTap::GetLocalTerminalInward(const std::size_t terminal) const {
    return terminal == 0 ? GridPoint{1, 0} : GridPoint{-1, 0};
}

LocalBounds UIBusTap::GetLocalBounds() const {
    return {{-BOUNDS_MARGIN, -1.0f - BOUNDS_MARGIN}, {1.0f + BOUNDS_MARGIN, BOUNDS_MARGIN}};
}

} // namespace GUI
