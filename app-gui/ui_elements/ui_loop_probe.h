/**
 * @file    ui_loop_probe.h
 * @brief   Schematic symbol of a 0 V series loop stability probe.
 */

#ifndef IMCSIM_UI_LOOP_PROBE_H
#define IMCSIM_UI_LOOP_PROBE_H

#include "ui_elements/ui_element.h"

namespace GUI {

/**
 * @class   UILoopProbe
 * @brief   Circular series probe badge with a continuous signal line and loop arrow between (-2, 0) and (2, 0).
 */
class UILoopProbe : public UIElement {
public:
    UILoopProbe(GridPoint position, Rotation rotation);
    ~UILoopProbe() override = default;

protected:
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
};

} // namespace GUI

#endif // IMCSIM_UI_LOOP_PROBE_H
