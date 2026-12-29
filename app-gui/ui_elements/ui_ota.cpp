/**
 * @file    ui_ota.cpp
 * @brief   Schematic symbol of a six-terminal operational transconductance amplifier (LM13700 / CA3080 / CA3094).
 */

#include "ui_elements/ui_ota.h"

#include "circuit/components/ota.h"
#include <array>
#include <memory>
#include <string>

namespace GUI {

namespace {

/// Triangle base lies at x = -2.5 and apex meets the overlapping output circles at x = 1.6.
constexpr float BASE_X = -2.5f;
constexpr float HALF_HEIGHT = 2.2f;
constexpr float APEX_X = 1.6f;
constexpr float CIRCLE_LEFT_X = 2.0f;
constexpr float CIRCLE_RIGHT_X = 2.6f;
constexpr float CIRCLE_RADIUS = 0.55f;
constexpr int CIRCLE_SEGMENTS = 16;

constexpr float LEAD_IN_X = -4.0f;
constexpr float LEAD_OUT_X = 4.0f;
constexpr float LEAD_TOP_Y = -3.0f;
constexpr float LEAD_BOTTOM_Y = 3.0f;
constexpr float INPUT_Y = 1.0f;
constexpr float BIAS_X = -1.0f;
constexpr float VEE_X = 1.0f;

constexpr float SIGN_X = -1.8f;
constexpr float SIGN_HALF_SIZE = 0.22f;
constexpr float NAME_OFFSET_X = 0.45f;
constexpr float NAME_OFFSET_Y = -2.0f;
constexpr float MODEL_OFFSET_X = 1.6f;
constexpr float MODEL_OFFSET_Y = 2.0f;
constexpr float PIN_LABEL_INSET = 0.15f;

/**
 * @brief   Slanted triangle edge height at a given x in `[BASE_X, APEX_X]`.
 */
float TriangleEdgeY(const float x) {
    return HALF_HEIGHT * (APEX_X - x) / (APEX_X - BASE_X);
}

} // namespace

/**
 * @brief   Creates an OTA placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIOta::UIOta(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::Ota>(), position, rotation) {
}

/**
 * @brief   Draws the six OTA leads connecting the triangle edges and output circles to the grid terminals.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UIOta::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, LEAD_IN_X, -INPUT_Y),
                   LocalToScreen(view, BASE_X, -INPUT_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, LEAD_IN_X, INPUT_Y),
                   LocalToScreen(view, BASE_X, INPUT_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, BIAS_X, TriangleEdgeY(BIAS_X)),
                   LocalToScreen(view, BIAS_X, LEAD_BOTTOM_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, LEAD_TOP_Y),
                   LocalToScreen(view, 0.0f, -TriangleEdgeY(0.0f)),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, VEE_X, TriangleEdgeY(VEE_X)),
                   LocalToScreen(view, VEE_X, LEAD_BOTTOM_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, CIRCLE_RIGHT_X + CIRCLE_RADIUS, 0.0f),
                   LocalToScreen(view, LEAD_OUT_X, 0.0f),
                   color,
                   LINE_THICKNESS);
}

/**
 * @brief   Draws the OTA triangle, input polarity signs, and interlocking double-circle current-output symbol.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 * @param[in]     style   Unused: the symbol is identical in IEC and ANSI.
 */
void UIOta::DrawSymbol(SchematicCanvas &canvas,
                       const ViewTransform &view,
                       const ImU32 color,
                       const SymbolStyle /*style*/) const {
    const std::array<ImVec2, 3> triangle = {LocalToScreen(view, BASE_X, -HALF_HEIGHT),
                                            LocalToScreen(view, APEX_X, 0.0f),
                                            LocalToScreen(view, BASE_X, HALF_HEIGHT)};
    canvas.AddPolyline(triangle.data(), static_cast<int>(triangle.size()), color, ImDrawFlags_Closed, LINE_THICKNESS);

    // Input '+' on IN+ (-INPUT_Y) and '-' on IN- (+INPUT_Y)
    canvas.AddLine(LocalToScreen(view, SIGN_X - SIGN_HALF_SIZE, -INPUT_Y),
                   LocalToScreen(view, SIGN_X + SIGN_HALF_SIZE, -INPUT_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, SIGN_X, -INPUT_Y - SIGN_HALF_SIZE),
                   LocalToScreen(view, SIGN_X, -INPUT_Y + SIGN_HALF_SIZE),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, SIGN_X - SIGN_HALF_SIZE, INPUT_Y),
                   LocalToScreen(view, SIGN_X + SIGN_HALF_SIZE, INPUT_Y),
                   color,
                   LINE_THICKNESS);

    const float radius_px = LocalLengthToScreen(view, CIRCLE_RADIUS);
    canvas.AddCircle(LocalToScreen(view, CIRCLE_LEFT_X, 0.0f), radius_px, color, CIRCLE_SEGMENTS, LINE_THICKNESS);
    canvas.AddCircle(LocalToScreen(view, CIRCLE_RIGHT_X, 0.0f), radius_px, color, CIRCLE_SEGMENTS, LINE_THICKNESS);
}

/**
 * @brief   Draws the instance designator, model name (with linearizing-diode suffix when active), and pin tags.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIOta::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &ota = static_cast<const Core::Ota &>(GetComponent());
    std::string model = ota.GetModelName();
    if (ota.HasLinearizingDiodes()) {
        model += " (lin)";
    }
    DrawLabel(canvas, view, {NAME_OFFSET_X, NAME_OFFSET_Y}, {1.0f, 0.0f}, ota.GetName(), color);
    DrawLabel(canvas, view, {MODEL_OFFSET_X, MODEL_OFFSET_Y}, {1.0f, 0.0f}, model, color);
    DrawLabel(canvas, view, {BIAS_X, LEAD_BOTTOM_Y - PIN_LABEL_INSET}, {-1.0f, -1.0f}, "IABC", color);
    DrawLabel(canvas, view, {0.0f, LEAD_TOP_Y + PIN_LABEL_INSET}, {1.0f, 1.0f}, "VDD", color);
    DrawLabel(canvas, view, {VEE_X, LEAD_BOTTOM_Y - PIN_LABEL_INSET}, {1.0f, -1.0f}, "VEE", color);
}

/**
 * @brief   Returns the six terminals in Nodalys order (`IN+`, `IN-`, `I_ABC`, `VDD`, `VEE`, `OUT`).
 * @return  Terminal offsets in local grid units before rotation.
 */
std::vector<GridPoint> UIOta::GetLocalTerminals() const {
    return {{-4, -1}, {-4, 1}, {-1, 3}, {0, -3}, {1, 3}, {4, 0}};
}

/**
 * @brief   Returns the pick area of the OTA symbol in local grid units before rotation.
 * @return  The bounding box enclosing the triangle, output circles, and all six leads.
 */
LocalBounds UIOta::GetLocalBounds() const {
    return {{LEAD_IN_X, LEAD_TOP_Y}, {LEAD_OUT_X, LEAD_BOTTOM_Y}};
}

} // namespace GUI
