/**
 * @file    ui_dual_potentiometer.h
 * @brief   Schematic symbol of a dual-gang 6-terminal potentiometer.
 */

#ifndef IMCSIM_UI_DUAL_POTENTIOMETER_H
#define IMCSIM_UI_DUAL_POTENTIOMETER_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UIDualPotentiometer
 * @brief   Two stacked potentiometer tracks linked by a dashed mechanical ganging line.
 * @details Gang 1 sits at y = -2 with `A1` at (-2, -2), `A2` at (2, -2) and `W1` at (0, -4). Gang 2 sits at y = +2
 *          with `B1` at (-2, 2), `B2` at (2, 2) and `W2` at (0, 4). A dashed vertical line links the two tracks.
 */
class UIDualPotentiometer : public UIElement {
public:
    UIDualPotentiometer(GridPoint position, Rotation rotation);
    ~UIDualPotentiometer() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;

private:
    void DrawTrackBody(SchematicCanvas &canvas,
                       const ViewTransform &view,
                       float center_y,
                       ImU32 color,
                       SymbolStyle style) const;
    void
    DrawGangingLine(SchematicCanvas &canvas, const ViewTransform &view, float from_y, float to_y, ImU32 color) const;
};

} // namespace GUI

#endif // IMCSIM_UI_DUAL_POTENTIOMETER_H
