/**
 * @file    ui_pentode.h
 * @brief   Schematic symbol of a four-terminal vacuum tube pentode or beam tetrode.
 */

#ifndef IMCSIM_UI_PENTODE_H
#define IMCSIM_UI_PENTODE_H

#include "ui_elements/ui_element.h"

namespace GUI {

/**
 * @class   UIPentode
 * @brief   Four-terminal vacuum tube pentode symbol with plate, control grid, screen grid, internal suppressor grid
 *          tied to cathode, and heated cathode inside a circular glass envelope.
 * @details Terminals in component order: Plate (`P`) at `(0, -2)`, Control Grid (`G1`) at `(-2, 0)`,
 *          Screen Grid (`G2`) at `(2, 0)`, and Cathode (`K`) at `(0, 2)`.
 */
class UIPentode : public UIElement {
public:
    UIPentode(GridPoint position, Rotation rotation);
    ~UIPentode() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;

private:
    void DrawDashedGrid(SchematicCanvas &canvas, const ViewTransform &view, float y, ImU32 color) const;
};

} // namespace GUI

#endif // IMCSIM_UI_PENTODE_H
