/**
 * @file    ui_dual_rail_charge_pump.cpp
 * @brief   Schematic symbol of a six-terminal single-converter dual-rail DC-DC charge pump IC.
 */

#include "ui_elements/ui_dual_rail_charge_pump.h"

#include "circuit/components/dual_rail_charge_pump.h"
#include <array>
#include <cfloat>
#include <memory>

namespace GUI {

namespace {

constexpr float BOX_HALF_WIDTH = 3.0f;
constexpr float BOX_HALF_HEIGHT = 2.0f;
constexpr float LEAD_END_X = 4.0f;
constexpr float LEAD_END_Y = 3.0f;
constexpr float SIDE_PIN_Y = 1.0f;
constexpr float CAP_PIN_X = 1.0f;
constexpr float PIN_LABEL_INSET = 0.2f;
constexpr float NAME_OFFSET_X = 0.35f;
constexpr float NAME_OFFSET_Y = 2.4f;
constexpr float MODEL_TEXT_SCALE = 0.44f;
constexpr float TAG_TEXT_SCALE = 0.34f;
constexpr float MODEL_TEXT_Y = -0.35f;
constexpr float TAG_TEXT_Y = 0.35f;

} // namespace

/**
 * @brief   Creates a dual-rail charge pump IC placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIDualRailChargePump::UIDualRailChargePump(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::DualRailChargePump>(), position, rotation) {
}

/**
 * @brief   Draws the six IC leads connecting the box edges to the grid terminals.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UIDualRailChargePump::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, -LEAD_END_X, -SIDE_PIN_Y),
                   LocalToScreen(view, -BOX_HALF_WIDTH, -SIDE_PIN_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, -LEAD_END_X, SIDE_PIN_Y),
                   LocalToScreen(view, -BOX_HALF_WIDTH, SIDE_PIN_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, -CAP_PIN_X, BOX_HALF_HEIGHT),
                   LocalToScreen(view, -CAP_PIN_X, LEAD_END_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, CAP_PIN_X, BOX_HALF_HEIGHT),
                   LocalToScreen(view, CAP_PIN_X, LEAD_END_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, SIDE_PIN_Y),
                   LocalToScreen(view, LEAD_END_X, SIDE_PIN_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, -SIDE_PIN_Y),
                   LocalToScreen(view, LEAD_END_X, -SIDE_PIN_Y),
                   color,
                   LINE_THICKNESS);
}

/**
 * @brief   Draws the IC body outline, centered model name, and compact dual-rail tag (`±DUAL`).
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line and text color.
 * @param[in]     style   Unused: the symbol is identical in IEC and ANSI.
 */
void UIDualRailChargePump::DrawSymbol(SchematicCanvas &canvas,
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
    const auto &pump = static_cast<const Core::DualRailChargePump &>(GetComponent());
    const char *model_name = pump.GetModelName();
    ImFont *font = ImGui::GetFont();
    const ImVec2 model_size = font->CalcTextSizeA(model_font_size, FLT_MAX, 0.0f, model_name);
    canvas.AddText(font,
                   model_font_size,
                   LocalToScreen(view, 0.0f, MODEL_TEXT_Y) - model_size / 2.0f,
                   color,
                   model_name);

    const float tag_font_size = LocalLengthToScreen(view, TAG_TEXT_SCALE);
    if (tag_font_size < MIN_LABEL_SIZE) {
        return;
    }
    const char *tag = "±DUAL";
    const ImVec2 tag_size = font->CalcTextSizeA(tag_font_size, FLT_MAX, 0.0f, tag);
    canvas.AddText(font, tag_font_size, LocalToScreen(view, 0.0f, TAG_TEXT_Y) - tag_size / 2.0f, color, tag);
}

/**
 * @brief   Draws the instance designator above the box and the six pin labels inside the body.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIDualRailChargePump::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &pump = static_cast<const Core::DualRailChargePump &>(GetComponent());
    DrawLabel(canvas, view, {NAME_OFFSET_X, -NAME_OFFSET_Y}, {1.0f, -1.0f}, pump.GetName(), color);
    DrawLabel(canvas, view, {-BOX_HALF_WIDTH + PIN_LABEL_INSET, -SIDE_PIN_Y}, {1.0f, 0.0f}, "VDD", color);
    DrawLabel(canvas, view, {-BOX_HALF_WIDTH + PIN_LABEL_INSET, SIDE_PIN_Y}, {1.0f, 0.0f}, "GND", color);
    DrawLabel(canvas, view, {-CAP_PIN_X, BOX_HALF_HEIGHT - PIN_LABEL_INSET}, {0.0f, -1.0f}, "C+", color);
    DrawLabel(canvas, view, {CAP_PIN_X, BOX_HALF_HEIGHT - PIN_LABEL_INSET}, {0.0f, -1.0f}, "C-", color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, SIDE_PIN_Y}, {-1.0f, 0.0f}, "V-", color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, -SIDE_PIN_Y}, {-1.0f, 0.0f}, "V+", color);
}

/**
 * @brief   Returns the six terminals in Nodalys order (`VDD`, `GND`, `CAP_P`, `CAP_N`, `VOUT_NEG`, `VOUT_POS`).
 * @return  Terminal offsets in local grid units before rotation.
 */
std::vector<GridPoint> UIDualRailChargePump::GetLocalTerminals() const {
    return {{-4, -1}, {-4, 1}, {-1, 3}, {1, 3}, {4, 1}, {4, -1}};
}

/**
 * @brief   Returns the pick area of the dual-rail charge pump symbol in local grid units before rotation.
 * @return  The bounding box enclosing the body and all six leads.
 */
LocalBounds UIDualRailChargePump::GetLocalBounds() const {
    return {{-LEAD_END_X, -BOX_HALF_HEIGHT}, {LEAD_END_X, LEAD_END_Y}};
}

} // namespace GUI
