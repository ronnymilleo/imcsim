/**
 * @file    ui_transfer_function_block.cpp
 * @brief   Schematic symbol of a four-terminal Laplace \f$H(s)\f$ or Z-domain \f$H(z)\f$ transfer-function block.
 */

#include "ui_elements/ui_transfer_function_block.h"

#include "circuit/components/transfer_function_block.h"
#include "spice/spice_value.h"
#include <array>
#include <cfloat>
#include <format>
#include <memory>
#include <string>

namespace GUI {

namespace {

constexpr float BOX_HALF_WIDTH = 1.2f;
constexpr float BOX_HALF_HEIGHT = 1.3f;
constexpr float CAPTION_SCALE = 0.6f;
constexpr float NAME_OFFSET_Y = 1.55f;
constexpr ImVec2 IN_PLUS_SIGN = {-1.6f, -1.35f};
constexpr ImVec2 IN_MINUS_SIGN = {-1.6f, 1.35f};
constexpr ImVec2 OUT_PLUS_SIGN = {1.6f, -1.35f};
constexpr ImVec2 OUT_MINUS_SIGN = {1.6f, 1.35f};

std::unique_ptr<Core::Component> MakeTransferFunctionComponent(const Core::ComponentType type) {
    if (type == Core::ComponentType::LAPLACE_BLOCK) {
        return std::make_unique<Core::LaplaceBlock>();
    }
    return std::make_unique<Core::ZDomainBlock>();
}

} // namespace

/**
 * @brief   Creates a transfer-function block placed on the grid, together with its simulation component.
 * @param[in] type      `LAPLACE_BLOCK` or `Z_DOMAIN_BLOCK`.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UITransferFunctionBlock::UITransferFunctionBlock(const Core::ComponentType type,
                                                 const GridPoint position,
                                                 const Rotation rotation)
    : UIElement(MakeTransferFunctionComponent(type), position, rotation) {
}

/**
 * @brief   Draws the input (`IN+`, `IN-`) and output (`OUT+`, `OUT-`) horizontal leads with polarity signs.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UITransferFunctionBlock::DrawTerminals(SchematicCanvas &canvas,
                                            const ViewTransform &view,
                                            const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, -2.0f, -1.0f),
                   LocalToScreen(view, -BOX_HALF_WIDTH, -1.0f),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, -2.0f, 1.0f), LocalToScreen(view, -BOX_HALF_WIDTH, 1.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, -1.0f), LocalToScreen(view, 2.0f, -1.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, 1.0f), LocalToScreen(view, 2.0f, 1.0f), color, LINE_THICKNESS);
    DrawSign(canvas, view, IN_PLUS_SIGN, true, color);
    DrawSign(canvas, view, IN_MINUS_SIGN, false, color);
    DrawSign(canvas, view, OUT_PLUS_SIGN, true, color);
    DrawSign(canvas, view, OUT_MINUS_SIGN, false, color);
}

/**
 * @brief   Draws the rectangular block body with `H(s)` or `H(z)` centered inside.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line and text color.
 * @param[in]     style   Unused: the block looks identical in both drawing standards.
 */
void UITransferFunctionBlock::DrawSymbol(SchematicCanvas &canvas,
                                         const ViewTransform &view,
                                         const ImU32 color,
                                         const SymbolStyle /*style*/) const {
    const std::array<ImVec2, 4> box = {LocalToScreen(view, -BOX_HALF_WIDTH, -BOX_HALF_HEIGHT),
                                       LocalToScreen(view, BOX_HALF_WIDTH, -BOX_HALF_HEIGHT),
                                       LocalToScreen(view, BOX_HALF_WIDTH, BOX_HALF_HEIGHT),
                                       LocalToScreen(view, -BOX_HALF_WIDTH, BOX_HALF_HEIGHT)};
    canvas.AddPolyline(box.data(), static_cast<int>(box.size()), color, ImDrawFlags_Closed, LINE_THICKNESS);

    const float font_size = LocalLengthToScreen(view, CAPTION_SCALE);
    if (font_size < MIN_LABEL_SIZE) {
        return;
    }
    const char *caption = GetComponent().GetType() == Core::ComponentType::LAPLACE_BLOCK ? "H(s)" : "H(z)";
    ImFont *font = ImGui::GetFont();
    const ImVec2 text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, caption);
    canvas.AddText(font, font_size, LocalToScreen(view, 0.0f, 0.0f) - text_size / 2.0f, color, caption);
}

/**
 * @brief   Draws the component name above and the transfer summary below the box.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UITransferFunctionBlock::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const Core::Component &component = GetComponent();
    DrawLabel(canvas, view, {0.0f, -NAME_OFFSET_Y}, {0.0f, -1.0f}, component.GetName(), color);
    if (component.GetType() == Core::ComponentType::LAPLACE_BLOCK) {
        const auto &block = static_cast<const Core::LaplaceBlock &>(component);
        DrawLabel(canvas, view, {0.0f, NAME_OFFSET_Y}, {0.0f, 1.0f}, block.FormatLaplaceExpression(), color);
        return;
    }
    const auto &block = static_cast<const Core::ZDomainBlock &>(component);
    DrawLabel(canvas,
              view,
              {0.0f, NAME_OFFSET_Y},
              {0.0f, 1.0f},
              std::format("fs={}Hz", Core::FormatValue(block.GetSampleRateHz())),
              color);
}

/**
 * @brief   Returns the terminals in component order, in local grid units before rotation.
 * @return  `IN+` at (-2, -1), `IN-` at (-2, 1), `OUT+` at (2, -1), and `OUT-` at (2, 1).
 */
std::vector<GridPoint> UITransferFunctionBlock::GetLocalTerminals() const {
    return {{-2, -1}, {-2, 1}, {2, -1}, {2, 1}};
}

/**
 * @brief   Returns the pick area of the block, in local grid units before rotation.
 * @return  Bounding box covering the symbol body and its four leads.
 */
LocalBounds UITransferFunctionBlock::GetLocalBounds() const {
    return {{-2.0f, -1.5f}, {2.0f, 1.5f}};
}

} // namespace GUI
