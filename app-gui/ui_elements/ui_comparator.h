/**
 * @file    ui_comparator.h
 * @brief   Schematic symbol of a five-terminal analog voltage comparator (LM311 / LM393 / TLV3501).
 */

#ifndef IMCSIM_UI_COMPARATOR_H
#define IMCSIM_UI_COMPARATOR_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UIComparator
 * @brief   A comparator triangle with input polarity marks, output-stage/hysteresis cue, and five pins:
 *          `IN+` at (-4, -1), `IN-` at (-4, 1), `VDD` at (0, -3), `VEE` at (0, 3), and `OUT` at (4, 0).
 * @details Terminal order matches `Nodalys::CircuitBuilder::AddComparator`:
 *          `IN+`, `IN-`, `VDD`, `VEE`, `OUT`.
 */
class UIComparator : public UIElement {
public:
    UIComparator(GridPoint position, Rotation rotation);
    ~UIComparator() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_COMPARATOR_H
