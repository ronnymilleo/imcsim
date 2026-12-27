/**
 * @file    ui_bbd.h
 * @brief   Schematic symbol of a six-terminal dual-output bucket-brigade delay line (BBD) IC.
 */

#ifndef IMCSIM_UI_BBD_H
#define IMCSIM_UI_BBD_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UIBbd
 * @brief   A six-pin IC box with `IN` at (-3, -1), `CV`/`CLK` at (-3, 1), `VDD` at (0, -3), `GND` at (0, 3),
 *          `OUT1` at (3, -1), and `OUT2` at (3, 1).
 * @details Terminal order matches `Nodalys::CircuitBuilder::AddBbd`: `IN`, `CTRL`, `VDD`, `GND`, `OUT1`, `OUT2`.
 *          The active model name sits centered inside the body and the designator sits above the top edge, clear of
 *          the `VDD` lead.
 */
class UIBbd : public UIElement {
public:
    UIBbd(GridPoint position, Rotation rotation);
    ~UIBbd() override = default;

    // Pin label
    const char *GetControlPinLabel() const;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_BBD_H
