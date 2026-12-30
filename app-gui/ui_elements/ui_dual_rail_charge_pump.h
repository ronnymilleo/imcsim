/**
 * @file    ui_dual_rail_charge_pump.h
 * @brief   Schematic symbol of a six-terminal single-converter dual-rail DC-DC charge pump IC.
 */

#ifndef IMCSIM_UI_DUAL_RAIL_CHARGE_PUMP_H
#define IMCSIM_UI_DUAL_RAIL_CHARGE_PUMP_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UIDualRailChargePump
 * @brief   A six-pin IC box with `VDD` at (-4, -1), `GND` at (-4, 1), `C+` at (-1, 3), `C-` at (1, 3),
 *          `V-` at (4, 1), and `V+` at (4, -1).
 * @details Terminal order matches `Nodalys::CircuitBuilder::AddDualRailChargePump`:
 *          `VDD`, `GND`, `CAP_P`, `CAP_N`, `VOUT_NEG`, `VOUT_POS`.
 */
class UIDualRailChargePump : public UIElement {
public:
    UIDualRailChargePump(GridPoint position, Rotation rotation);
    ~UIDualRailChargePump() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_DUAL_RAIL_CHARGE_PUMP_H
