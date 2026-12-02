/**
 * @file    check_load_pull.h
 * @brief   Checks the input power, the grid of loads and the ports of a harmonic balance load-pull before it runs.
 */

#ifndef IMCSIM_CHECK_LOAD_PULL_H
#define IMCSIM_CHECK_LOAD_PULL_H

#include "circuit/circuit.h"
#include "simulation/analysis_settings.h"
#include <optional>
#include <string>

namespace Core {

std::optional<std::string> CheckLoadPullGrid(const LoadPullGrid &grid);
std::optional<std::string> CheckLoadPullSettings(const Circuit &circuit, const HarmonicBalanceSettings &settings);

} // namespace Core

#endif // IMCSIM_CHECK_LOAD_PULL_H
