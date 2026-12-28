/**
 * @file    ui_comparator.cpp
 * @brief   Schematic symbol of a five-terminal analog voltage comparator (LM311 / LM393 / TLV3501).
 */

#include "ui_elements/ui_comparator.h"

#include "circuit/components/comparator.h"
#include <array>
#include <memory>
#include <string>

namespace GUI {

namespace {

constexpr float BASE_X = -2.5f;
constexpr float HALF_HEIGHT = 2.2f;
constexpr float APEX_X = 2.2f;
constexpr float LEAD_IN_X = -4.0f;
constexpr float LEAD_OUT_X = 4.0f;
constexpr float LEAD_TOP_Y = -3.0f;
constexpr float LEAD_BOTTOM_Y = 3.0f;
constexpr float INPUT_Y = 1.0f;

constexpr float SIGN_X = -1.8f;
constexpr float SIGN_HALF_SIZE = 0.22f;

/// Open-collector cue: small open circle/diamond near the apex output tip.
constexpr float OC_RING_X = 1.35f;
constexpr float OC_RING_RADIUS = 0.24f;
constexpr int OC_RING_SEGMENTS = 12;

/// Small threshold/hysteresis loop drawn inside the triangle.
constexpr float HYST_X0 = -0.75f;
constexpr float HYST_X1 = -0.25f;
constexpr float HYST_X2 = 0.25f;
constexpr float HYST_X3 = 0.75f;
constexpr float HYST_Y = 0.45f;

constexpr float NAME_OFFSET_X = 0.45f;
constexpr float NAME_OFFSET_Y = -2.0f;
constexpr float MODEL_OFFSET_X = 0.65f;
constexpr float MODEL_OFFSET_Y = 2.0f;
constexpr float PIN_LABEL_INSET = 0.15f;

float TriangleEdgeY(const float x) {
    return HALF_HEIGHT * (APEX_X - x) / (APEX_X - BASE_X);
}

} // namespace

/**
 * @brief   Creates a comparator placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIComparator::UIComparator(const GridPoint position, const Rotation rotation)
    : UIElement(std::make_unique<Core::Comparator>(), position, rotation) {
}

/**
 * @brief   Draws the five comparator leads connecting the triangle edges to the grid terminals.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 */
void UIComparator::DrawTerminals(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    canvas.AddLine(LocalToScreen(view, LEAD_IN_X, -INPUT_Y),
                   LocalToScreen(view, BASE_X, -INPUT_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, LEAD_IN_X, INPUT_Y),
                   LocalToScreen(view, BASE_X, INPUT_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, LEAD_TOP_Y),
                   LocalToScreen(view, 0.0f, -TriangleEdgeY(0.0f)),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, 0.0f, TriangleEdgeY(0.0f)),
                   LocalToScreen(view, 0.0f, LEAD_BOTTOM_Y),
                   color,
                   LINE_THICKNESS);
    canvas.AddLine(LocalToScreen(view, APEX_X, 0.0f), LocalToScreen(view, LEAD_OUT_X, 0.0f), color, LINE_THICKNESS);
}

/**
 * @brief   Draws the comparator triangle, input polarity marks, hysteresis/step glyph, and open-collector cue.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 * @param[in]     style   Unused: the symbol is identical in IEC and ANSI.
 */
void UIComparator::DrawSymbol(SchematicCanvas &canvas,
                              const ViewTransform &view,
                              const ImU32 color,
                              const SymbolStyle /*style*/) const {
    const auto &comparator = static_cast<const Core::Comparator &>(GetComponent());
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

    // Threshold step glyph (with hysteresis loop when built-in hysteresis is enabled)
    if (comparator.GetParameters().HysteresisVoltage > 0.0) {
        const std::array<ImVec2, 6> loop = {
            LocalToScreen(view, HYST_X0, HYST_Y),
            LocalToScreen(view, HYST_X2, HYST_Y),
            LocalToScreen(view, HYST_X2, -HYST_Y),
            LocalToScreen(view, HYST_X3, -HYST_Y),
            LocalToScreen(view, HYST_X1, -HYST_Y),
            LocalToScreen(view, HYST_X1, HYST_Y),
        };
        canvas.AddPolyline(loop.data(), static_cast<int>(loop.size()), color, ImDrawFlags_None, LINE_THICKNESS);
    } else {
        const std::array<ImVec2, 4> step = {
            LocalToScreen(view, HYST_X0, HYST_Y),
            LocalToScreen(view, 0.0f, HYST_Y),
            LocalToScreen(view, 0.0f, -HYST_Y),
            LocalToScreen(view, HYST_X3, -HYST_Y),
        };
        canvas.AddPolyline(step.data(), static_cast<int>(step.size()), color, ImDrawFlags_None, LINE_THICKNESS);
    }

    if (comparator.GetOutputStage() == Core::ComparatorOutputStage::OPEN_COLLECTOR) {
        canvas.AddCircle(LocalToScreen(view, OC_RING_X, 0.0f),
                         LocalLengthToScreen(view, OC_RING_RADIUS),
                         color,
                         OC_RING_SEGMENTS,
                         LINE_THICKNESS);
    }
}

/**
 * @brief   Draws the instance designator, model name (with output-stage cue when overridden), and supply pin tags.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIComparator::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &comparator = static_cast<const Core::Comparator &>(GetComponent());
    std::string model = comparator.GetModelName();
    if (comparator.GetOutputStage() != comparator.GetParameters().OutputStage) {
        model += comparator.GetOutputStage() == Core::ComparatorOutputStage::PUSH_PULL ? " (PP)" : " (OC)";
    }
    DrawLabel(canvas, view, {NAME_OFFSET_X, NAME_OFFSET_Y}, {1.0f, 0.0f}, comparator.GetName(), color);
    DrawLabel(canvas, view, {MODEL_OFFSET_X, MODEL_OFFSET_Y}, {1.0f, 0.0f}, model, color);
    DrawLabel(canvas, view, {0.0f, LEAD_TOP_Y + PIN_LABEL_INSET}, {1.0f, 1.0f}, "VDD", color);
    DrawLabel(canvas, view, {0.0f, LEAD_BOTTOM_Y - PIN_LABEL_INSET}, {1.0f, -1.0f}, "VEE", color);
}

/**
 * @brief   Returns the five terminals in Nodalys order (`IN+`, `IN-`, `VDD`, `VEE`, `OUT`).
 * @return  Terminal offsets in local grid units before rotation.
 */
std::vector<GridPoint> UIComparator::GetLocalTerminals() const {
    return {{-4, -1}, {-4, 1}, {0, -3}, {0, 3}, {4, 0}};
}

/**
 * @brief   Returns the pick area of the comparator symbol in local grid units before rotation.
 * @return  The bounding box enclosing the triangle and all five leads.
 */
LocalBounds UIComparator::GetLocalBounds() const {
    return {{LEAD_IN_X, LEAD_TOP_Y}, {LEAD_OUT_X, LEAD_BOTTOM_Y}};
}

} // namespace GUI
