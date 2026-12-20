/**
 * @file    tube_glow.cpp
 * @brief   Works out the warm amber filament glow of each vacuum tube in a schematic from its plate current.
 */

#include "overlays/tube_glow.h"

#include "circuit/components/pentode.h"
#include "circuit/components/triode.h"
#include "results/current_flow.h"
#include <algorithm>
#include <cmath>

namespace GUI {

namespace {

/// Subtle resting heater glow shown for a biased vacuum tube even at very low plate current.
constexpr float BASE_FILAMENT_GLOW = 0.25f;
/// Fraction of the glow range added as plate current approaches the tube's rated current.
constexpr float PLATE_GLOW_SPAN = 0.75f;
/// Minimum positive plate current considered active for boosting glow above the resting heater level, in Amperes.
constexpr double MIN_ACTIVE_CURRENT = 1e-6;

} // namespace

/**
 * @brief   Computes the filament glow brightness of a vacuum tube from its plate current.
 * @param[in] plate_current  Current entering the plate terminal, in Amperes.
 * @param[in] rated_current  Rated maximum continuous plate current, in Amperes.
 * @return  0 when reverse-biased or unpowered; subtle base heater glow up to 1.0 as current approaches rated_current.
 */
float TubeBrightness(const double plate_current, const double rated_current) {
    if (plate_current <= 0.0 || !std::isfinite(plate_current) || rated_current <= 0.0) {
        return 0.0f;
    }
    if (plate_current < MIN_ACTIVE_CURRENT) {
        return BASE_FILAMENT_GLOW;
    }
    const double ratio = std::clamp(plate_current / rated_current, 0.0, 1.0);
    const float boost = static_cast<float>(std::sqrt(ratio)) * PLATE_GLOW_SPAN;
    return std::min(1.0f, BASE_FILAMENT_GLOW + boost);
}

/**
 * @brief   Lists vacuum tubes in a schematic that emit a warm filament glow for the given simulation currents.
 * @param[in] elements  Schematic elements to scan.
 * @param[in] currents  Terminal currents reported by the operating point or transient snapshot.
 * @return  One entry per vacuum tube with positive glow brightness, centered on its symbol.
 */
std::vector<TubeGlow> ComputeTubeGlows(const std::vector<std::unique_ptr<UIElement>> &elements,
                                       const std::vector<Core::ComponentCurrent> &currents) {
    std::vector<TubeGlow> glows;
    for (const auto &element : elements) {
        const Core::Component &component = element->GetComponent();
        double rated_current = 0.0;
        if (Core::IsTriode(component.GetType())) {
            rated_current = static_cast<const Core::Triode &>(component).GetParameters().MaxPlateCurrent;
        } else if (Core::IsPentode(component.GetType())) {
            rated_current = static_cast<const Core::Pentode &>(component).GetParameters().MaxPlateCurrent;
        } else {
            continue;
        }
        const std::optional<double> plate_current = GetTerminalCurrent(component, 0, currents);
        if (!plate_current) {
            continue;
        }
        const float brightness = TubeBrightness(*plate_current, rated_current);
        if (brightness > 0.0f) {
            glows.push_back({element->GetPosition(), brightness});
        }
    }
    return glows;
}

} // namespace GUI
