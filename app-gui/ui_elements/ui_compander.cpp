/**
 * @file    ui_compander.cpp
 * @brief   Schematic symbol of a six-terminal single-section dual compander (NE570 / SA571 / V571) IC.
 */

#include "ui_elements/ui_compander.h"

#include "circuit/components/compander.h"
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
constexpr float MODE_TEXT_SCALE = 0.34f;
constexpr float MODEL_TEXT_OFFSET_Y = -0.25f;
constexpr float MODE_TEXT_OFFSET_Y = 0.3f;

const char *GetModeBadge(const Core::CompanderMode mode) {
    return mode == Core::CompanderMode::EXPANDER ? "1:2 EXP" : "2:1 COMP";
}

} // namespace

/**
 * @brief   Creates a compander IC placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UICompander::UICompander(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::Compander>(), position, rotation) {
}

/**
 * @brief   Draws the six IC leads connecting the box edges to the grid terminals.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UICompander::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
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
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, SIGNAL_PIN_Y),
                   LocalToScreen(view, LEAD_END_X, SIGNAL_PIN_Y),
                   color,
                   LINE_THICKNESS);
}

/**
 * @brief   Draws the IC body outline, centered model name, and compact mode badge.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line and text color.
 * @param[in]     style   Unused: the symbol is identical in IEC and ANSI.
 */
void UICompander::DrawSymbol(SchematicCanvas &canvas,
                             const ViewTransform &view,
                             const ImU32 color,
                             const SymbolStyle /*style*/) const {
    const std::array<ImVec2, 4> box = {LocalToScreen(view, -BOX_HALF_WIDTH, -BOX_HALF_HEIGHT),
                                       LocalToScreen(view, BOX_HALF_WIDTH, -BOX_HALF_HEIGHT),
                                       LocalToScreen(view, BOX_HALF_WIDTH, BOX_HALF_HEIGHT),
                                       LocalToScreen(view, -BOX_HALF_WIDTH, BOX_HALF_HEIGHT)};
    canvas.AddPolyline(box.data(), static_cast<int>(box.size()), color, ImDrawFlags_Closed, LINE_THICKNESS);

    const float model_font_size = LocalLengthToScreen(view, MODEL_TEXT_SCALE);
    if (model_font_size < MIN_LABEL_SIZE) {
        return;
    }
    const auto &compander = static_cast<const Core::Compander &>(GetComponent());
    const char *model_name = compander.GetModelName();
    ImFont *font = ImGui::GetFont();
    const ImVec2 model_size = font->CalcTextSizeA(model_font_size, FLT_MAX, 0.0f, model_name);
    canvas.AddText(font,
                   model_font_size,
                   LocalToScreen(view, 0.0f, MODEL_TEXT_OFFSET_Y) - model_size / 2.0f,
                   color,
                   model_name);

    const float mode_font_size = LocalLengthToScreen(view, MODE_TEXT_SCALE);
    if (mode_font_size < MIN_LABEL_SIZE) {
        return;
    }
    const char *mode_text = GetModeBadge(compander.GetMode());
    const ImVec2 mode_size = font->CalcTextSizeA(mode_font_size, FLT_MAX, 0.0f, mode_text);
    canvas.AddText(font,
                   mode_font_size,
                   LocalToScreen(view, 0.0f, MODE_TEXT_OFFSET_Y) - mode_size / 2.0f,
                   color,
                   mode_text);
}

/**
 * @brief   Draws the instance designator above the box and the six pin labels inside the body.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UICompander::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &compander = static_cast<const Core::Compander &>(GetComponent());
    DrawLabel(canvas, view, {NAME_OFFSET_X, -NAME_OFFSET_Y}, {1.0f, -1.0f}, compander.GetName(), color);
    DrawLabel(canvas, view, {-BOX_HALF_WIDTH + PIN_LABEL_INSET, -SIGNAL_PIN_Y}, {1.0f, 0.0f}, "IN", color);
    DrawLabel(canvas, view, {-BOX_HALF_WIDTH + PIN_LABEL_INSET, SIGNAL_PIN_Y}, {1.0f, 0.0f}, "CRECT", color);
    DrawLabel(canvas, view, {0.0f, -BOX_HALF_HEIGHT + PIN_LABEL_INSET}, {0.0f, 1.0f}, "VDD", color);
    DrawLabel(canvas, view, {0.0f, BOX_HALF_HEIGHT - PIN_LABEL_INSET}, {0.0f, -1.0f}, "GND", color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, -SIGNAL_PIN_Y}, {-1.0f, 0.0f}, "OUT", color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, SIGNAL_PIN_Y}, {-1.0f, 0.0f}, "VREF", color);
}

/**
 * @brief   Returns the six terminals in Nodalys order (`IN`, `CRECT`, `VDD`, `GND`, `OUT`, `VREF`).
 * @return  Terminal offsets in local grid units before rotation.
 */
std::vector<GridPoint> UICompander::GetLocalTerminals() const {
    return {{-4, -1}, {-4, 1}, {0, -3}, {0, 3}, {4, -1}, {4, 1}};
}

/**
 * @brief   Returns the pick area of the compander symbol in local grid units before rotation.
 * @return  The bounding box enclosing the body and all six leads.
 */
LocalBounds UICompander::GetLocalBounds() const {
    return {{-LEAD_END_X, -LEAD_END_Y}, {LEAD_END_X, LEAD_END_Y}};
}

} // namespace GUI
