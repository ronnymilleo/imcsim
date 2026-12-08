/**
 * @file    ui_touchstone_block.cpp
 * @brief   Schematic symbol of a Touchstone block: a box named after its file type, with its ports and its reference.
 */

#include "ui_elements/ui_touchstone_block.h"

#include "circuit/components/touchstone_block.h"
#include <array>
#include <cfloat>
#include <format>
#include <memory>
#include <string>

namespace GUI {

namespace {

constexpr float BOX_HALF_WIDTH = 1.2f;
constexpr float BOX_HALF_HEIGHT = 1.0f;
/// The file type in the box is smaller than the box, and larger than the labels around it.
constexpr float CAPTION_SCALE = 0.6f;
constexpr float NAME_OFFSET_Y = 1.2f;
/// The file name sits under the box, right of the reference lead, so a ground placed on the lead does not cover it.
constexpr ImVec2 FILE_LABEL_ANCHOR = {0.3f, 1.5f};

} // namespace

/**
 * @brief   Creates a Touchstone block placed on the grid, together with its simulation component.
 * @param[in] type      TOUCHSTONE_ONE_PORT or TOUCHSTONE_TWO_PORT.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UITouchstoneBlock::UITouchstoneBlock(const Core::ComponentType type, const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::TouchstoneBlock>(type), position, rotation) {
}

/**
 * @brief   Draws the leads from the ports at the sides and from the reference below to the box.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UITouchstoneBlock::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, -2.0f, 0.0f), LocalToScreen(view, -BOX_HALF_WIDTH, 0.0f), color, LINE_THICKNESS);
    if (static_cast<const Core::TouchstoneBlock &>(GetComponent()).GetPortCount() > 1) {
        canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, 0.0f),
                       LocalToScreen(view, 2.0f, 0.0f),
                       color,
                       LINE_THICKNESS);
    }
    canvas.AddLine(LocalToScreen(view, 0.0f, BOX_HALF_HEIGHT), LocalToScreen(view, 0.0f, 2.0f), color, LINE_THICKNESS);
}

/**
 * @brief   Draws the box with the file type in it, left out when too small to read.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line and text color.
 * @param[in]     style   Unused: the box is the same in both drawing standards.
 */
void UITouchstoneBlock::DrawSymbol(SchematicCanvas &canvas,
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
    const std::string caption =
        std::format("S{}P", static_cast<const Core::TouchstoneBlock &>(GetComponent()).GetPortCount());
    ImFont *font = ImGui::GetFont();
    const ImVec2 text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, caption.c_str());
    canvas.AddText(font, font_size, LocalToScreen(view, 0.0f, 0.0f) - text_size / 2.0f, color, caption.c_str());
}

/**
 * @brief   The name above the box and the file the S-parameters came from below it.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UITouchstoneBlock::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &block = static_cast<const Core::TouchstoneBlock &>(GetComponent());
    DrawLabel(canvas, view, {0.0f, -NAME_OFFSET_Y}, {0.0f, -1.0f}, block.GetName(), color);
    DrawLabel(canvas, view, FILE_LABEL_ANCHOR, {1.0f, 0.0f}, block.GetFileName(), color);
}

/**
 * @brief   Returns the terminals in component order, in local grid units before rotation.
 * @return  Port 1 at (-2, 0), port 2 at (2, 0) on a two-port, then the reference at (0, 2).
 */
std::vector<GridPoint> UITouchstoneBlock::GetLocalTerminals() const {
    if (static_cast<const Core::TouchstoneBlock &>(GetComponent()).GetPortCount() > 1) {
        return {{-2, 0}, {2, 0}, {0, 2}};
    }
    return {{-2, 0}, {0, 2}};
}

/**
 * @brief   Returns the pick area of the block, in local grid units before rotation.
 * @return  The box and its leads.
 */
LocalBounds UITouchstoneBlock::GetLocalBounds() const {
    return {{-2.0f, -BOX_HALF_HEIGHT}, {2.0f, 2.0f}};
}

} // namespace GUI
