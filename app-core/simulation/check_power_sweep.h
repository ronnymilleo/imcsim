/**
 * @file    check_power_sweep.h
 * @brief   Checks the range of powers and the ports of a harmonic balance power sweep before it runs.
 */

#ifndef IMCSIM_CHECK_POWER_SWEEP_H
#define IMCSIM_CHECK_POWER_SWEEP_H

#include "circuit/circuit.h"
#include "simulation/analysis_settings.h"
#include <optional>
#include <string>

namespace Core {

std::optional<std::string> CheckPowerSweepRange(const PowerSweepRange &range);
std::optional<std::string> CheckPowerSweepSettings(const Circuit &circuit, const HarmonicBalanceSettings &settings);

} // namespace Core

#endif // IMCSIM_CHECK_POWER_SWEEP_H
