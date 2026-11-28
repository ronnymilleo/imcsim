/**
 * @file    check_loop_stability.h
 * @brief   Checks the settings of a loop stability (.stb) analysis before it runs.
 */

#ifndef IMCSIM_CHECK_LOOP_STABILITY_H
#define IMCSIM_CHECK_LOOP_STABILITY_H

#include "circuit/circuit.h"
#include "simulation/analysis_settings.h"
#include <optional>
#include <string>

namespace Core {

std::optional<std::string> CheckLoopStabilitySettings(const Circuit &circuit, const LoopStabilitySettings &settings);

} // namespace Core

#endif // IMCSIM_CHECK_LOOP_STABILITY_H
