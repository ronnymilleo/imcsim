/**
 * @file    ui_ota_buffer.cpp
 * @brief   Schematic symbol of a three-terminal LM13700 NPN Darlington output buffer.
 */

#include "ui_elements/ui_ota_buffer.h"

#include "circuit/components/ota_buffer.h"
#include <array>
#include <memory>

namespace GUI {

namespace {

constexpr float BASE_X = -1.6f;
constexpr float APEX_X = 1.6f;
constexpr float HALF_HEIGHT = 1.5f;
constexpr float LEAD_IN_X = -3.0f;
constexpr float LEAD_OUT_X = 3.0f;
constexpr float LEAD_TOP_Y = -2.0f;
constexpr float NAME_OFFSET_X = 0.6f;
constexpr float NAME_OFFSET_Y = -1.4f;
constexpr float MODEL_OFFSET_X = 0.6f;
constexpr float MODEL_OFFSET_Y = 1.4f;
constexpr float PIN_LABEL_INSET = 0.15f;
constexpr float GLYPH_OFFSET_X = -0.5f;

float TriangleTopY(const float x) {
    return -HALF_HEIGHT * (APEX_X - x) / (APEX_X - BASE_X);
}

} // namespace

/**
 * @brief   Creates an OTA Darlington output buffer placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIOtaBuffer::UIOtaBuffer(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::OtaBuffer>(), position, rotation) {
}

/**
 * @brief   Draws the three leads (`IN`, `VDD`, and `OUT`) connecting the buffer triangle to the grid terminals.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UIOtaBuffer::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, LEAD_IN_X, 0.0f), LocalToScreen(view, BASE_X, 0.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, LEAD_TOP_Y),
                   LocalToScreen(view, 0.0f, TriangleTopY(0.0f)),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, APEX_X, 0.0f), LocalToScreen(view, LEAD_OUT_X, 0.0f), color, LINE_THICKNESS);
}

/**
 * @brief   Draws the unity-gain buffer triangle and inner Darlington marker.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 * @param[in]     style   Unused: the symbol is identical in IEC and ANSI.
 */
void UIOtaBuffer::DrawSymbol(SchematicCanvas &canvas,
                             const ViewTransform &view,
                             const ImU32 color,
                             const SymbolStyle /*style*/) const {
    const std::array<ImVec2, 3> triangle = {LocalToScreen(view, BASE_X, -HALF_HEIGHT),
                                            LocalToScreen(view, APEX_X, 0.0f),
                                            LocalToScreen(view, BASE_X, HALF_HEIGHT)};
    canvas.AddPolyline(triangle.data(), static_cast<int>(triangle.size()), color, ImDrawFlags_Closed, LINE_THICKNESS);
    DrawLabel(canvas, view, {GLYPH_OFFSET_X, 0.0f}, {0.0f, 0.0f}, "x1", color);
}

/**
 * @brief   Draws the instance designator, model name, and `VDD` supply pin tag.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIOtaBuffer::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &buffer = static_cast<const Core::OtaBuffer &>(GetComponent());
    DrawLabel(canvas, view, {NAME_OFFSET_X, NAME_OFFSET_Y}, {1.0f, 0.0f}, buffer.GetName(), color);
    DrawLabel(canvas, view, {MODEL_OFFSET_X, MODEL_OFFSET_Y}, {1.0f, 0.0f}, buffer.GetModelName(), color);
    DrawLabel(canvas, view, {0.0f, LEAD_TOP_Y + PIN_LABEL_INSET}, {1.0f, 1.0f}, "VDD", color);
}

/**
 * @brief   Returns the three terminals in Nodalys order (`IN`, `VDD`, `OUT`).
 * @return  Terminal offsets in local grid units before rotation.
 */
std::vector<GridPoint> UIOtaBuffer::GetLocalTerminals() const {
    return {{-3, 0}, {0, -2}, {3, 0}};
}

/**
 * @brief   Returns the pick area of the buffer symbol in local grid units before rotation.
 * @return  The bounding box enclosing the triangle and all three leads.
 */
LocalBounds UIOtaBuffer::GetLocalBounds() const {
    return {{LEAD_IN_X, LEAD_TOP_Y}, {LEAD_OUT_X, HALF_HEIGHT}};
}

} // namespace GUI
