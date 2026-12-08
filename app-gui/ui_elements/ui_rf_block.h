/**
 * @file    ui_rf_block.h
 * @brief   Schematic symbol of a behavioral RF IC block: a box with an amplifier triangle, `IN`, `OUT`, and `REF`
 *          leads.
 */

#ifndef IMCSIM_UI_RF_BLOCK_H
#define IMCSIM_UI_RF_BLOCK_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UIRfBlock
 * @brief   A box with `IN` at (-2, 0), `OUT` at (2, 0), and `REF` at (0, 2) below the box.
 * @details The part name sits above the box and its gain and noise figure summary sits below, beside the reference
 *          lead.
 */
class UIRfBlock : public UIElement {
public:
    UIRfBlock(GridPoint position, Rotation rotation);
    ~UIRfBlock() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_RF_BLOCK_H
