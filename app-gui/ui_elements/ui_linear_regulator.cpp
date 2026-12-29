/**
 * @file    ui_linear_regulator.cpp
 * @brief   Schematic symbol of a three-terminal linear voltage regulator (78Lxx / 78xx / 79xx / LM317) IC.
 */

#include "ui_elements/ui_linear_regulator.h"

#include "circuit/components/linear_regulator.h"
#include <array>
#include <cfloat>
#include <memory>

namespace GUI {

namespace {

constexpr float BOX_HALF_WIDTH = 2.0f;
constexpr float BOX_HALF_HEIGHT = 1.2f;
constexpr float LEAD_END_X = 3.0f;
constexpr float LEAD_END_Y = 2.0f;
constexpr float PIN_LABEL_INSET = 0.16f;
constexpr float NAME_OFFSET_Y = 1.55f;
constexpr float MODEL_OFFSET_Y = -0.35f;
constexpr float MODEL_TEXT_SCALE = 0.44f;

} // namespace

/**
 * @brief   Creates a linear voltage regulator IC placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UILinearRegulator::UILinearRegulator(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::LinearRegulator>(), position, rotation) {
}

/**
 * @brief   Returns the label shown on terminal `1` (`ADJ` for adjustable regulators, `GND` for fixed ones).
 * @return  Null-terminated pin label string.
 */
const char *UILinearRegulator::GetReferencePinLabel() const {
    const auto &regulator = static_cast<const Core::LinearRegulator &>(GetComponent());
    return regulator.GetParameters().IsAdjustable ? "ADJ" : "GND";
}

/**
 * @brief   Draws the three IC leads connecting the box edges to the grid terminals.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UILinearRegulator::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, -LEAD_END_X, 0.0f),
                   LocalToScreen(view, -BOX_HALF_WIDTH, 0.0f),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, BOX_HALF_HEIGHT),
                   LocalToScreen(view, 0.0f, LEAD_END_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, 0.0f),
                   LocalToScreen(view, LEAD_END_X, 0.0f),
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
void UILinearRegulator::DrawSymbol(SchematicCanvas &canvas,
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
    const auto &regulator = static_cast<const Core::LinearRegulator &>(GetComponent());
    const char *model_name = regulator.GetModelName();
    ImFont *font = ImGui::GetFont();
    const ImVec2 text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, model_name);
    canvas.AddText(font, font_size, LocalToScreen(view, 0.0f, MODEL_OFFSET_Y) - text_size / 2.0f, color, model_name);
}

/**
 * @brief   Draws the instance designator above the box and the three pin labels (`IN`, `GND`/`ADJ`, `OUT`).
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UILinearRegulator::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &regulator = static_cast<const Core::LinearRegulator &>(GetComponent());
    DrawLabel(canvas, view, {0.0f, -NAME_OFFSET_Y}, {0.0f, -1.0f}, regulator.GetName(), color);
    DrawLabel(canvas, view, {-BOX_HALF_WIDTH + PIN_LABEL_INSET, 0.0f}, {1.0f, 0.0f}, "IN", color);
    DrawLabel(canvas, view, {0.0f, BOX_HALF_HEIGHT - PIN_LABEL_INSET}, {0.0f, -1.0f}, GetReferencePinLabel(), color);
    DrawLabel(canvas, view, {BOX_HALF_WIDTH - PIN_LABEL_INSET, 0.0f}, {-1.0f, 0.0f}, "OUT", color);
}

/**
 * @brief   Returns the three terminals in Nodalys order (`IN`, `REF`, `OUT`).
 * @return  Terminal offsets in local grid units before rotation.
 */
std::vector<GridPoint> UILinearRegulator::GetLocalTerminals() const {
    return {{-3, 0}, {0, 2}, {3, 0}};
}

/**
 * @brief   Returns the pick area of the linear regulator symbol in local grid units before rotation.
 * @return  The bounding box enclosing the body and all three leads.
 */
LocalBounds UILinearRegulator::GetLocalBounds() const {
    return {{-LEAD_END_X, -BOX_HALF_HEIGHT}, {LEAD_END_X, LEAD_END_Y}};
}

} // namespace GUI
