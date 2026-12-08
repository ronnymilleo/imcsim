/**
 * @file    ui_transfer_function_block.h
 * @brief   Schematic symbol of a four-terminal Laplace \f$H(s)\f$ or Z-domain \f$H(z)\f$ transfer-function block.
 */

#ifndef IMCSIM_UI_TRANSFER_FUNCTION_BLOCK_H
#define IMCSIM_UI_TRANSFER_FUNCTION_BLOCK_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UITransferFunctionBlock
 * @brief   A rectangular block with `H(s)` or `H(z)` inside, differential input pins `IN+` / `IN-` on the left
 *          (`(-2, -1)` and `(-2, 1)`), and differential output pins `OUT+` / `OUT-` on the right (`(2, -1)` and
 *          `(2, 1)`).
 */
class UITransferFunctionBlock : public UIElement {
public:
    UITransferFunctionBlock(Core::ComponentType type, GridPoint position, Rotation rotation);
    ~UITransferFunctionBlock() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_TRANSFER_FUNCTION_BLOCK_H
