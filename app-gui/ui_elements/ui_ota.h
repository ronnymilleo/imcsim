/**
 * @file    ui_ota.h
 * @brief   Schematic symbol of a six-terminal operational transconductance amplifier (LM13700 / CA3080 / CA3094).
 */

#ifndef IMCSIM_UI_OTA_H
#define IMCSIM_UI_OTA_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UIOta
 * @brief   An OTA triangle with double-circle current-output symbol and six pins:
 *          `IN+` at (-4, -1), `IN-` at (-4, 1), `I_ABC` at (-1, 3), `VDD` at (0, -3), `VEE` at (1, 3), and
 *          `OUT` at (4, 0).
 * @details Terminal order matches `Nodalys::CircuitBuilder::AddOta`:
 *          `IN+`, `IN-`, `I_ABC`, `VDD`, `VEE`, `OUT`.
 */
class UIOta : public UIElement {
public:
    UIOta(GridPoint position, Rotation rotation);
    ~UIOta() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_OTA_H
