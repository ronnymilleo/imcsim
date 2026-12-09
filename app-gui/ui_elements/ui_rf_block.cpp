/**
 * @file    ui_rf_block.cpp
 * @brief   Schematic symbol of a behavioral RF IC block: a box with an amplifier triangle, `IN`, `OUT`, and `REF`
 *          leads.
 */

#include "ui_elements/ui_rf_block.h"

#include "circuit/components/rf_block.h"
#include "spice/spice_value.h"
#include <array>
#include <cfloat>
#include <format>
#include <memory>
#include <string>

namespace GUI {

namespace {

constexpr float BOX_HALF_WIDTH = 1.2f;
constexpr float BOX_HALF_HEIGHT = 1.0f;
constexpr float TRIANGLE_HALF_WIDTH = 0.55f;
constexpr float TRIANGLE_HALF_HEIGHT = 0.55f;
constexpr float CAPTION_SCALE = 0.5f;
constexpr float NAME_OFFSET_Y = 1.2f;
/// Sits below the box, right of the reference lead so a ground symbol on `REF` never hides it.
constexpr ImVec2 SPEC_LABEL_ANCHOR = {0.3f, 1.5f};

} // namespace

/**
 * @brief   Creates an RF IC block placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIRfBlock::UIRfBlock(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::RfBlock>(), position, rotation) {
}

/**
 * @brief   Draws the `IN`, `OUT`, and `REF` leads meeting the box.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UIRfBlock::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, -2.0f, 0.0f), LocalToScreen(view, -BOX_HALF_WIDTH, 0.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BOX_HALF_WIDTH, 0.0f), LocalToScreen(view, 2.0f, 0.0f), color, LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, BOX_HALF_HEIGHT), LocalToScreen(view, 0.0f, 2.0f), color, LINE_THICKNESS);
}

/**
 * @brief   Draws the RF block box and forward amplifier triangle inside it.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line and text color.
 * @param[in]     style   Unused: the symbol is the same in both drawing standards.
 */
void UIRfBlock::DrawSymbol(SchematicCanvas &canvas,
                           const ViewTransform &view,
                           const ImU32 color,
                           const SymbolStyle /*style*/) const {
    const std::array<ImVec2, 4> box = {LocalToScreen(view, -BOX_HALF_WIDTH, -BOX_HALF_HEIGHT),
                                       LocalToScreen(view, BOX_HALF_WIDTH, -BOX_HALF_HEIGHT),
                                       LocalToScreen(view, BOX_HALF_WIDTH, BOX_HALF_HEIGHT),
                                       LocalToScreen(view, -BOX_HALF_WIDTH, BOX_HALF_HEIGHT)};
    canvas.AddPolyline(box.data(), static_cast<int>(box.size()), color, ImDrawFlags_Closed, LINE_THICKNESS);

    const std::array<ImVec2, 3> triangle = {LocalToScreen(view, -TRIANGLE_HALF_WIDTH, -TRIANGLE_HALF_HEIGHT),
                                            LocalToScreen(view, TRIANGLE_HALF_WIDTH, 0.0f),
                                            LocalToScreen(view, -TRIANGLE_HALF_WIDTH, TRIANGLE_HALF_HEIGHT)};
    canvas.AddPolyline(triangle.data(), static_cast<int>(triangle.size()), color, ImDrawFlags_Closed, LINE_THICKNESS);

    const float font_size = LocalLengthToScreen(view, CAPTION_SCALE);
    if (font_size < MIN_LABEL_SIZE) {
        return;
    }
    ImFont *font = ImGui::GetFont();
    const char *caption = "RF";
    const ImVec2 text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, caption);
    canvas.AddText(font, font_size, LocalToScreen(view, -0.18f, 0.0f) - text_size / 2.0f, color, caption);
}

/**
 * @brief   Draws the name above the box and a concise gain/noise-figure readout below it.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIRfBlock::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &block = static_cast<const Core::RfBlock &>(GetComponent());
    const Core::RfBlockParameters &params = block.GetParameters();
    DrawLabel(canvas, view, {0.0f, -NAME_OFFSET_Y}, {0.0f, -1.0f}, block.GetName(), color);
    const std::string summary = std::format("{} dB, NF {} dB",
                                            Core::FormatFixed(params.GainDecibels, 1),
                                            Core::FormatFixed(params.NoiseFigureDecibels, 1));
    DrawLabel(canvas, view, SPEC_LABEL_ANCHOR, {1.0f, 0.0f}, summary, color);
}

/**
 * @brief   Returns the terminals in component order (`IN`, `OUT`, `REF`) in local grid units before rotation.
 * @return  Input at (-2, 0), output at (2, 0), and reference at (0, 2).
 */
std::vector<GridPoint> UIRfBlock::GetLocalTerminals() const {
    return {{-2, 0}, {2, 0}, {0, 2}};
}

/**
 * @brief   Returns the pick area of the block in local grid units before rotation.
 * @return  The box and its leads.
 */
LocalBounds UIRfBlock::GetLocalBounds() const {
    return {{-2.0f, -BOX_HALF_HEIGHT}, {2.0f, 2.0f}};
}

} // namespace GUI
