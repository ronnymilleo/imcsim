/**
 * @file    ui_bbd.cpp
 * @brief   Schematic symbol of a six-terminal dual-output bucket-brigade delay line (BBD) IC.
 */

#include "ui_elements/ui_bbd.h"

#include "circuit/components/bbd.h"
#include <array>
#include <cfloat>
#include <memory>

namespace GUI {

namespace {

constexpr float BOX_HALF_WIDTH = 2.0f;
constexpr float BOX_HALF_HEIGHT = 2.0f;
constexpr float LEAD_END = 3.0f;
constexpr float SIGNAL_PIN_Y = 1.0f;
constexpr float PIN_LABEL_INSET = 0.2f;
constexpr float NAME_OFFSET_X = 0.35f;
constexpr float NAME_OFFSET_Y = 2.4f;
constexpr float MODEL_TEXT_SCALE = 0.48f;

} // namespace

/**
 * @brief   Creates a BBD IC placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIBbd::UIBbd(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::Bbd>(), position, rotation) {
}

/**
 * @brief   Returns the label shown on the control terminal (`CV` or `CLK`) for the active clock mode.
 * @return  `"CV"` in internal VCO mode, or `"CLK"` in external clock mode.
 */
const char *UIBbd::GetControlPinLabel() const {
    const auto &bbd = static_cast<const Core::Bbd &>(GetComponent());
    return Core::GetBbdClockPinLabel(bbd.GetParameters().ClockMode);
}

/**
 * @brief   Draws the six IC leads connecting the box edges to the grid terminals.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UIBbd::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, -LEAD_END, -SIGNAL_PIN_Y),
                   LocalToScreen(view, -BOX_HALF_WIDTH, -SIGNAL_PIN_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, -LEAD_END, SIGNAL_PIN_Y),
                   LocalToScreen(view, -BOX_HALF_WIDTH, SIGNAL_PIN_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, -LEAD_END),
                   LocalToScreen(view, 0.0f, -BOX_HALF_HEIGHT),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, BOX_HALF_HEIGHT),
                   LocalToScreen(view, 0.0f, LEAD_END),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, -SIGNAL_PIN_Y),
                   LocalToScreen(view, LEAD_END, -SIGNAL_PIN_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, SIGNAL_PIN_Y),
                   LocalToScreen(view, LEAD_END, SIGNAL_PIN_Y),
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
void UIBbd::DrawSymbol(SchematicCanvas &canvas,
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
    const auto &bbd = static_cast<const Core::Bbd &>(GetComponent());
    const char *model_name = bbd.GetModelName();
    ImFont *font = ImGui::GetFont();
    const ImVec2 text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, model_name);
    canvas.AddText(font, font_size, LocalToScreen(view, 0.0f, 0.0f) - text_size / 2.0f, color, model_name);
}

/**
 * @brief   Draws the instance designator above the box and the six pin labels inside the body.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIBbd::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &bbd = static_cast<const Core::Bbd &>(GetComponent());
    DrawLabel(canvas, view, {NAME_OFFSET_X, -NAME_OFFSET_Y}, {1.0f, -1.0f}, bbd.GetName(), color);
    DrawLabel(canvas, view, {-BOX_HALF_WIDTH + PIN_LABEL_INSET, -SIGNAL_PIN_Y}, {1.0f, 0.0f}, "IN", color);
    DrawLabel(canvas,
              view,
              {-BOX_HALF_WIDTH + PIN_LABEL_INSET, SIGNAL_PIN_Y},
              {1.0f, 0.0f},
              GetControlPinLabel(),
              color);
    DrawLabel(canvas, view, {0.0f, -BOX_HALF_HEIGHT + PIN_LABEL_INSET}, {0.0f, 1.0f}, "VDD", color);
    DrawLabel(canvas, view, {0.0f, BOX_HALF_HEIGHT - PIN_LABEL_INSET}, {0.0f, -1.0f}, "GND", color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, -SIGNAL_PIN_Y}, {-1.0f, 0.0f}, "OUT1", color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, SIGNAL_PIN_Y}, {-1.0f, 0.0f}, "OUT2", color);
}

/**
 * @brief   Returns the six terminals in Nodalys order (`IN`, `CTRL`, `VDD`, `GND`, `OUT1`, `OUT2`).
 * @return  Terminal offsets in local grid units before rotation.
 */
std::vector<GridPoint> UIBbd::GetLocalTerminals() const {
    return {{-3, -1}, {-3, 1}, {0, -3}, {0, 3}, {3, -1}, {3, 1}};
}

/**
 * @brief   Returns the pick area of the BBD symbol in local grid units before rotation.
 * @return  The bounding box enclosing the body and all six leads.
 */
LocalBounds UIBbd::GetLocalBounds() const {
    return {{-LEAD_END, -LEAD_END}, {LEAD_END, LEAD_END}};
}

} // namespace GUI
