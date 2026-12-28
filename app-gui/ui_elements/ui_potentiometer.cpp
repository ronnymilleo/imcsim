/**
 * @file    ui_potentiometer.cpp
 * @brief   Schematic symbol of a potentiometer.
 */

#include "ui_elements/ui_potentiometer.h"

#include "circuit/components/potentiometer.h"
#include "spice/spice_value.h"
#include <format>
#include <memory>

namespace GUI {

namespace {

/// The arrow points down at the body, whose top edge is at y = -0.4.
constexpr float ARROW_TIP_Y = -0.45f;
constexpr ArrowHead ARROW_HEAD = {.Length = 0.3f, .HalfWidth = 0.15f};
/// The label hangs below the body.
constexpr float LABEL_OFFSET_Y = 0.7f;

} // namespace

/**
 * @brief   Creates a potentiometer placed on the grid, together with its simulation component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 */
UIPotentiometer::UIPotentiometer(const GridPoint position, const Rotation rotation)
    : UIResistor(std::make_unique<Core::Potentiometer>(), position, rotation) {
}

/**
 * @brief   The body of a resistor, and the wiper lead from the third terminal down to an arrow head on it.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Line color.
 * @param[in]     style   Drawing standard selecting IEC rectangle or ANSI zig-zag resistor body.
 */
void UIPotentiometer::DrawSymbol(SchematicCanvas &canvas,
                                 const ViewTransform &view,
                                 const ImU32 color,
                                 const SymbolStyle style) const {
    UIResistor::DrawSymbol(canvas, view, color, style);
    DrawArrow(canvas, view, {0.0f, -2.0f}, {0.0f, ARROW_TIP_Y}, ARROW_HEAD, color);
}

/**
 * @brief   One line with the name, value, optional taper code (A/C/W) and wiper position, such as "RV1 10k 25%" or
 *          "RV1 10k A 25%", so that the parts of the label never overlap whichever way the part is turned.
 * @param[in,out] canvas  Where it is drawn: the editor window or an exported image.
 * @param[in]     view    Transform of the current frame.
 * @param[in]     color   Text color.
 */
void UIPotentiometer::DrawLabels(SchematicCanvas &canvas, const ViewTransform &view, const ImU32 color) const {
    const auto &pot = static_cast<const Core::Potentiometer &>(GetComponent());
    const char *taper_code = "";
    if (pot.GetTaper() == Core::PotentiometerTaper::LOGARITHMIC) {
        taper_code = " A";
    } else if (pot.GetTaper() == Core::PotentiometerTaper::REVERSE_LOG) {
        taper_code = " C";
    } else if (pot.GetTaper() == Core::PotentiometerTaper::W_TAPER) {
        taper_code = " W";
    }
    DrawLabel(canvas,
              view,
              {0.0f, LABEL_OFFSET_Y},
              {0.0f, 1.0f},
              std::format("{} {}{} {:.0f}%",
                          pot.GetName(),
                          Core::FormatValue(pot.GetValue()),
                          taper_code,
                          pot.GetWiper() * 100.0),
              color);
}

/**
 * @brief   Returns the terminals in component order, in local grid units before rotation.
 * @return  The ends at (-2, 0) and (2, 0), then the wiper at (0, -2).
 */
std::vector<GridPoint> UIPotentiometer::GetLocalTerminals() const {
    return {{-2, 0}, {2, 0}, {0, -2}};
}

/**
 * @brief   Returns the pick area of the potentiometer, in local grid units before rotation.
 * @return  A box around the body, the end leads and the wiper lead.
 */
LocalBounds UIPotentiometer::GetLocalBounds() const {
    return {{-2.0f, -2.0f}, {2.0f, 0.8f}};
}

} // namespace GUI
