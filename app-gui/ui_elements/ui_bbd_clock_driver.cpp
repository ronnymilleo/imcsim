/**
 * @file    ui_bbd_clock_driver.cpp
 * @brief   Schematic symbol of a seven-terminal two-phase BBD clock driver (MN3101 / MN3102) IC.
 */

#include "ui_elements/ui_bbd_clock_driver.h"

#include "circuit/components/bbd_clock_driver.h"
#include <array>
#include <cfloat>
#include <memory>

namespace GUI {

namespace {

constexpr float BOX_HALF_WIDTH = 3.0f;
constexpr float BOX_HALF_HEIGHT = 2.0f;
constexpr float LEAD_END_X = 4.0f;
constexpr float LEAD_END_Y = 3.0f;
constexpr float SIGNAL_PIN_Y = 1.0f;
constexpr float PIN_LABEL_INSET = 0.2f;
constexpr float NAME_OFFSET_X = 0.35f;
constexpr float NAME_OFFSET_Y = 2.4f;
constexpr float MODEL_TEXT_SCALE = 0.46f;

} // namespace

/**
 * @brief   Creates a BBD clock driver IC placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIBbdClockDriver::UIBbdClockDriver(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::BbdClockDriver>(), position, rotation) {
}

/**
 * @brief   Draws the seven IC leads connecting the box edges to the grid terminals.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UIBbdClockDriver::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, -LEAD_END_X, -SIGNAL_PIN_Y),
                   LocalToScreen(view, -BOX_HALF_WIDTH, -SIGNAL_PIN_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, -LEAD_END_X, SIGNAL_PIN_Y),
                   LocalToScreen(view, -BOX_HALF_WIDTH, SIGNAL_PIN_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, -LEAD_END_Y),
                   LocalToScreen(view, 0.0f, -BOX_HALF_HEIGHT),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, BOX_HALF_HEIGHT),
                   LocalToScreen(view, 0.0f, LEAD_END_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, -SIGNAL_PIN_Y),
                   LocalToScreen(view, LEAD_END_X, -SIGNAL_PIN_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, 0.0f),
                   LocalToScreen(view, LEAD_END_X, 0.0f),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, SIGNAL_PIN_Y),
                   LocalToScreen(view, LEAD_END_X, SIGNAL_PIN_Y),
                   color,
                   LINE_THICKNESS);
}

/**
 * @brief   Draws the IC body outline and centered model name.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line and text color.
 * @param[in]     style   Unused: the symbol is identical in IEC and ANSI.
 */
void UIBbdClockDriver::DrawSymbol(SchematicCanvas &canvas,
                                  const ViewTransform &view,
                                  const ImU32 color,
                                  const SymbolStyle /*style*/) const {
    const std::array<ImVec2, 4> box = {LocalToScreen(view, -BOX_HALF_WIDTH, -BOX_HALF_HEIGHT),
                                       LocalToScreen(view, BOX_HALF_WIDTH, -BOX_HALF_HEIGHT),
                                       LocalToScreen(view, BOX_HALF_WIDTH, BOX_HALF_HEIGHT),
                                       LocalToScreen(view, -BOX_HALF_WIDTH, BOX_HALF_HEIGHT)};
    canvas.AddPolyline(box.data(), static_cast<int>(box.size()), color, ImDrawFlags_Closed, LINE_THICKNESS);

    const float font_size = LocalLengthToScreen(view, MODEL_TEXT_SCALE);
    if (font_size < MIN_LABEL_SIZE) {
        return;
    }
    const auto &driver = static_cast<const Core::BbdClockDriver &>(GetComponent());
    const char *model_name = driver.GetModelName();
    ImFont *font = ImGui::GetFont();
    const ImVec2 text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, model_name);
    canvas.AddText(font, font_size, LocalToScreen(view, 0.0f, 0.0f) - text_size / 2.0f, color, model_name);
}

/**
 * @brief   Draws the instance designator above the box and the seven pin labels inside the body.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIBbdClockDriver::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &driver = static_cast<const Core::BbdClockDriver &>(GetComponent());
    DrawLabel(canvas, view, {NAME_OFFSET_X, -NAME_OFFSET_Y}, {1.0f, -1.0f}, driver.GetName(), color);
    DrawLabel(canvas, view, {-BOX_HALF_WIDTH + PIN_LABEL_INSET, -SIGNAL_PIN_Y}, {1.0f, 0.0f}, "OSC", color);
    DrawLabel(canvas, view, {-BOX_HALF_WIDTH + PIN_LABEL_INSET, SIGNAL_PIN_Y}, {1.0f, 0.0f}, "MOD", color);
    DrawLabel(canvas, view, {0.0f, -BOX_HALF_HEIGHT + PIN_LABEL_INSET}, {0.0f, 1.0f}, "VDD", color);
    DrawLabel(canvas, view, {0.0f, BOX_HALF_HEIGHT - PIN_LABEL_INSET}, {0.0f, -1.0f}, "GND", color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, -SIGNAL_PIN_Y}, {-1.0f, 0.0f}, "CP1", color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, 0.0f}, {-1.0f, 0.0f}, "CP2", color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, SIGNAL_PIN_Y}, {-1.0f, 0.0f}, "VGG", color);
}

/**
 * @brief   Returns the seven terminals in Nodalys order (`OSC`, `MOD`, `VDD`, `GND`, `CP1`, `CP2`, `VGG`).
 * @return  Terminal offsets in local grid units before rotation.
 */
std::vector<GridPoint> UIBbdClockDriver::GetLocalTerminals() const {
    return {{-4, -1}, {-4, 1}, {0, -3}, {0, 3}, {4, -1}, {4, 0}, {4, 1}};
}

/**
 * @brief   Returns the pick area of the BBD clock driver symbol in local grid units before rotation.
 * @return  The bounding box enclosing the body and all seven leads.
 */
LocalBounds UIBbdClockDriver::GetLocalBounds() const {
    return {{-LEAD_END_X, -LEAD_END_Y}, {LEAD_END_X, LEAD_END_Y}};
}

} // namespace GUI
