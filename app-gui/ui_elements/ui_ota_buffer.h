/**
 * @file    ui_ota_buffer.h
 * @brief   Schematic symbol of a three-terminal LM13700 NPN Darlington output buffer.
 */

#ifndef IMCSIM_UI_OTA_BUFFER_H
#define IMCSIM_UI_OTA_BUFFER_H

#include "ui_elements/ui_element.h"
#include <vector>

namespace GUI {

/**
 * @class   UIOtaBuffer
 * @brief   A unity-gain buffer triangle representing an uncommitted LM13700 Darlington output stage with three pins:
 *          `IN` at (-3, 0), `VDD` at (0, -2), and `OUT` at (3, 0).
 * @details Terminal order matches `Nodalys::CircuitBuilder::AddOtaBuffer`: `IN`, `VDD`, `OUT`.
 */
class UIOtaBuffer : public UIElement {
public:
    UIOtaBuffer(GridPoint position, Rotation rotation);
    ~UIOtaBuffer() override = default;

protected:
    void DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    void DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color) const override;

    std::vector<GridPoint> GetLocalTerminals() const override;
    LocalBounds GetLocalBounds() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_OTA_BUFFER_H
