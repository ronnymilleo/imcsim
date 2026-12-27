/**
 * @file    ui_linear_regulator.h
 * @brief   Schematic symbol of a three-terminal linear voltage regulator (78Lxx / 78xx / 79xx / LM317) IC.
 */

#ifndef IMCSIM_UI_LINEAR_REGULATOR_H
#define IMCSIM_UI_LINEAR_REGULATOR_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UILinearRegulator
 * @brief   A three-pin IC box with `IN` at (-3, 0), `REF` (`GND` or `ADJ`) at (0, 2), and `OUT` at (3, 0).
 * @details Terminal order matches `Nodalys::CircuitBuilder::AddLinearRegulator`: `IN`, `REF`, `OUT`.
 */
class UILinearRegulator : public UIElement {
public:
    UILinearRegulator(GridPoint position, Rotation rotation);
    ~UILinearRegulator() override = default;

    // Labels
    [[nodiscard]] const char *GetReferencePinLabel() const;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_LINEAR_REGULATOR_H
