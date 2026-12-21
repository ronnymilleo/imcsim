/**
 * @file    tube_glow.h
 * @brief   Works out the warm amber filament glow of each vacuum tube in a schematic from its plate current.
 */

#ifndef IMCSIM_TUBE_GLOW_H
#define IMCSIM_TUBE_GLOW_H

#include "base/helpers.h"
#include "simulation/simulator.h"
#include "ui_elements/ui_element.h"
#include <memory>
#include <vector>

namespace GUI {

/**
 * @struct  TubeGlow
 * @brief   A lit vacuum tube: where it sits and how brightly its filament glows, from 0 (off) to 1 (full conduction).
 */
struct TubeGlow {
    GridPoint Center;
    float Brightness = 0.0f;
};

float TubeBrightness(double plate_current, double rated_current);
std::vector<TubeGlow> ComputeTubeGlows(const std::vector<std::unique_ptr<UIElement>> &elements,
                                       const std::vector<Core::ComponentCurrent> &currents);

} // namespace GUI

#endif // IMCSIM_TUBE_GLOW_H
