/**
 * @file    ui_triode.h
 * @brief   Schematic symbol of a three-terminal vacuum tube triode.
 */

#ifndef IMCSIM_UI_TRIODE_H
#define IMCSIM_UI_TRIODE_H

#include "ui_elements/ui_transistor.h"

namespace GUI {

/**
 * @class   UITriode
 * @brief   Vacuum tube triode drawn inside a glass envelope circle with plate, dashed grid and cathode.
 * @details Uses the UITransistor terminal layout: `0 = P` at `(1, -2)`, `1 = G` at `(-2, 0)`, `2 = K` at `(1, 2)`.
 */
class UITriode : public UITransistor {
public:
    UITriode(GridPoint position, Rotation rotation);
    ~UITriode() override = default;

protected:
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    const char *GetModelName() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_TRIODE_H
