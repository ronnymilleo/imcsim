/**
 * @file    ui_touchstone_block.h
 * @brief   Schematic symbol of a Touchstone block: a box named after its file type, with its ports and its reference.
 */

#ifndef IMCSIM_UI_TOUCHSTONE_BLOCK_H
#define IMCSIM_UI_TOUCHSTONE_BLOCK_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UITouchstoneBlock
 * @brief   A box with "S1P" or "S2P" in it: port 1 at (-2, 0), port 2 at (2, 0) on a two-port, and the reference that
 *          both ports share at (0, 2), below the box.
 * @details The name is labeled above the box and the file the S-parameters came from below it, beside the reference
 *          lead.
 */
class UITouchstoneBlock : public UIElement {
public:
    UITouchstoneBlock(Core::ComponentType type, GridPoint position, Rotation rotation);
    ~UITouchstoneBlock() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_TOUCHSTONE_BLOCK_H
