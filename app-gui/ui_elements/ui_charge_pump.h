/**
 * @file    ui_charge_pump.h
 * @brief   Schematic symbol of a five-terminal DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044) IC.
 */

#ifndef IMCSIM_UI_CHARGE_PUMP_H
#define IMCSIM_UI_CHARGE_PUMP_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UIChargePump
 * @brief   A five-pin IC box with `VDD` at (-4, -1), `GND` at (-4, 1), `C+` at (-1, 3), `C-` at (1, 3), and
 *          `VOUT` at (4, 0).
 * @details Terminal order matches `Nodalys::CircuitBuilder::AddChargePump`:
 *          `VDD`, `GND`, `CAP_P`, `CAP_N`, `VOUT`.
 */
class UIChargePump : public UIElement {
public:
    UIChargePump(GridPoint position, Rotation rotation);
    ~UIChargePump() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_CHARGE_PUMP_H
