/**
 * @file    ui_bus_tap.h
 * @brief   Schematic symbol of a bus tap breaking a net or sub-bus slice out of a physical bus wire.
 */

#ifndef IMCSIM_UI_BUS_TAP_H
#define IMCSIM_UI_BUS_TAP_H

#include "ui_elements/ui_element.h"
#include <cstddef>
#include <vector>

namespace GUI {

/**
 * @class   UIBusTap
 * @brief   A 45-degree diagonal entry between a physical bus trunk at (0, 0) and a tapped wire at (1, -1).
 * @details Terminal 0 attaches to a physical bus wire and terminal 1 feeds the signal wire or sub-bus trunk named by
 *          the tap selector.
 */
class UIBusTap : public UIElement {
public:
    UIBusTap(GridPoint position, Rotation rotation);
    ~UIBusTap() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    GridPoint GetLocalTerminalInward(std::size_t terminal) const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_BUS_TAP_H
