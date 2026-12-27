/**
 * @file    ui_bbd_clock_driver.h
 * @brief   Schematic symbol of a seven-terminal two-phase BBD clock driver (MN3101 / MN3102) IC.
 */

#ifndef IMCSIM_UI_BBD_CLOCK_DRIVER_H
#define IMCSIM_UI_BBD_CLOCK_DRIVER_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UIBbdClockDriver
 * @brief   A seven-pin IC box with `OSC` at (-4, -1), `MOD` at (-4, 1), `VDD` at (0, -3), `GND` at (0, 3),
 *          `CP1` at (4, -1), `CP2` at (4, 0), and `VGG` at (4, 1).
 * @details Terminal order matches `Nodalys::CircuitBuilder::AddBbdClockDriver`:
 *          `OSC`, `MOD`, `VDD`, `GND`, `CP1`, `CP2`, `VGG`.
 */
class UIBbdClockDriver : public UIElement {
public:
    UIBbdClockDriver(GridPoint position, Rotation rotation);
    ~UIBbdClockDriver() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_BBD_CLOCK_DRIVER_H
