/**
 * @file    nodalys_configs.h
 * @brief   Conversions from imcsim circuit ports and analysis settings to the configurations of Nodalys analyses.
 */

#ifndef IMCSIM_NODALYS_CONFIGS_H
#define IMCSIM_NODALYS_CONFIGS_H

#include "circuit/circuit.h"
#include "simulation/analysis_settings.h"
#include "simulation/simulation_backend.h"
#include <nodalys/analyses.h>
#include <vector>

namespace Core {

// Ports
[[nodiscard]] std::vector<Nodalys::CircuitPort> ToNodalysPorts(const Circuit &circuit);

// Analyses
[[nodiscard]] Nodalys::HarmonicBalanceConfig ToHarmonicBalanceConfig(const HarmonicBalanceSettings &settings,
                                                                     RunControl *control);
[[nodiscard]] Nodalys::PowerSweepConfig
ToPowerSweepConfig(const Circuit &circuit, const HarmonicBalanceSettings &settings, const PowerSweepMonitor &monitor);
[[nodiscard]] Nodalys::LoadPullConfig
ToLoadPullConfig(const Circuit &circuit, const HarmonicBalanceSettings &settings, const LoadPullMonitor &monitor);

} // namespace Core

#endif // IMCSIM_NODALYS_CONFIGS_H
