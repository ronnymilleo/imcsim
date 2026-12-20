/**
 * @file    nodalys_monitors.h
 * @brief   Bridges imcsim run monitors to Nodalys run monitors, for the live transient and for the sweeps.
 */

#ifndef IMCSIM_NODALYS_MONITORS_H
#define IMCSIM_NODALYS_MONITORS_H

#include "circuit/circuit.h"
#include "simulation/live_pace.h"
#include "simulation/simulation_backend.h"
#include <nodalys/analyses.h>

namespace Core {

// Monitor bridging
[[nodiscard]] Nodalys::RunMonitor
ToNodalysMonitor(const RunMonitor &monitor, LivePacer &live_pacer, const Circuit &circuit);
[[nodiscard]] Nodalys::RunMonitor ToSweepMonitor(const RunMonitor &monitor, const Circuit &circuit);

} // namespace Core

#endif // IMCSIM_NODALYS_MONITORS_H