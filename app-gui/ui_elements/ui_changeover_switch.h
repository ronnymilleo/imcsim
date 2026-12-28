/**
 * @file    ui_changeover_switch.h
 * @brief   Schematic symbol of SPDT, DPDT and 3PDT changeover switches.
 */

#ifndef IMCSIM_UI_CHANGEOVER_SWITCH_H
#define IMCSIM_UI_CHANGEOVER_SWITCH_H

#include "ui_elements/ui_element.h"
#include <cstddef>
#include <vector>

namespace GUI {

/**
 * @class   UIChangeoverSwitch
 * @brief   Single-, double- or triple-pole double-throw switch with lever(s) showing the active throw.
 * @details `SPDT` places `COM` at (-2, 0), `A` at (2, -1) and `B` at (2, 1). `DPDT` stacks two poles at y = -2 and
 *          y = +2, and `TPDT` stacks three poles at y = -4, 0 and +4, linked by a dashed mechanical ganging line.
 */
class UIChangeoverSwitch : public UIElement {
public:
    UIChangeoverSwitch(Core::ComponentType type, GridPoint position, Rotation rotation);
    ~UIChangeoverSwitch() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;

private:
    std::size_t PoleCount() const;
    float GetLeverOffsetY() const;
    const char *GetPositionLabel() const;
    void DrawPoleTerminals(SchematicCanvas &canvas, const ViewTransform &view, float center_y, ImU32 color) const;
    void DrawPoleSymbol(SchematicCanvas &canvas,
                        const ViewTransform &view,
                        float center_y,
                        ImU32 color,
                        SymbolStyle style) const;
    void
    DrawGangingLine(SchematicCanvas &canvas, const ViewTransform &view, float from_y, float to_y, ImU32 color) const;
};

} // namespace GUI

#endif // IMCSIM_UI_CHANGEOVER_SWITCH_H
