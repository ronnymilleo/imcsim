/**
 * @file    ui_compander.h
 * @brief   Schematic symbol of a six-terminal single-section dual compander (NE570 / SA571 / V571) IC.
 */

#ifndef IMCSIM_UI_COMPANDER_H
#define IMCSIM_UI_COMPANDER_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UICompander
 * @brief   A six-pin IC box with `IN` at (-4, -1), `CRECT` at (-4, 1), `VDD` at (0, -3), `GND` at (0, 3),
 *          `OUT` at (4, -1), and `VREF` at (4, 1).
 * @details Terminal order matches `Nodalys::CircuitBuilder::AddCompander`:
 *          `IN`, `CRECT`, `VDD`, `GND`, `OUT`, `VREF`.
 */
class UICompander : public UIElement {
public:
    UICompander(GridPoint position, Rotation rotation);
    ~UICompander() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_COMPANDER_H
