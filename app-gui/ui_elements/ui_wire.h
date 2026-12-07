/**
 * @file    ui_wire.h
 * @brief   Straight wire segment between two grid points of the schematic.
 */

#ifndef IMCSIM_UI_WIRE_H
#define IMCSIM_UI_WIRE_H

#include "base/helpers.h"
#include "canvas/schematic_canvas.h"
#include "imgui.h"

namespace GUI {

/**
 * @enum    WireKind
 * @brief   Electrical role of a straight wire segment on the schematic grid.
 */
enum class WireKind {
    SIGNAL, ///< Single-net point-to-point signal or power wire.
    BUS     ///< Multi-bit physical bus trunk carrying named vector members bridged via BusTap markers.
};

/**
 * @class   UIWire
 * @brief   A horizontal or vertical wire segment between two grid points.
 * @details Bent wires are stored as several segments. Wires carry no simulation component: they only connect
 *          the points they touch.
 */
class UIWire {
public:
    UIWire(GridPoint start, GridPoint end, WireKind kind = WireKind::SIGNAL);

    void Draw(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const;

    /**
     * @brief   Checks whether two wire segments share endpoints and kind.
     * @return  True when endpoints and kind match.
     */
    bool operator==(const UIWire &) const = default;

    GridPoint GetStart() const;
    GridPoint GetEnd() const;
    WireKind GetKind() const;
    bool IsBus() const;
    bool PassesThrough(GridPoint point) const;
    bool IsNear(ImVec2 world_pos, float tolerance) const;

private:
    GridPoint m_Start;
    GridPoint m_End;
    WireKind m_Kind = WireKind::SIGNAL;
};

} // namespace GUI

#endif // IMCSIM_UI_WIRE_H
