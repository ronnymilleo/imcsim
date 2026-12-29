/**
 * @file    nodalys_monitors.cpp
 * @brief   Bridges imcsim run monitors to Nodalys run monitors, for the live transient and for the sweeps.
 */

#include "backends/nodalys/nodalys_monitors.h"

#include "backends/nodalys/compiler.h"
#include "backends/nodalys/nodalys_results.h"
#include "circuit/components/switch.h"
#include "simulation/live_pace.h"
#include "simulation/parallel_runs.h"
#include <format>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Core {

namespace {

/// What the netlist of ngspice puts before the name of a switch to name its resistor, as a live change does.
constexpr std::string_view SWITCH_RESISTOR_PREFIX = "R-";

std::set<std::string> FindSwitchElements(const Circuit &circuit) {
    std::set<std::string> elements;
    for (const Component *part : CollectParts(circuit)) {
        if (IsSwitch(part->GetType()) && !static_cast<const Switch *>(part)->HasTimedWindow()) {
            elements.insert(std::format("{}{}", SWITCH_RESISTOR_PREFIX, part->GetName()));
        }
    }
    return elements;
}

} // namespace

/**
 * @brief   Bridges an imcsim RunMonitor to a Nodalys::RunMonitor with live pacing, chunk streaming, and switch aliases.
 * @param[in]     monitor     Caller monitor callbacks and control handle.
 * @param[in,out] live_pacer  Incremental wall-clock pacer state.
 * @param[in]     circuit     Simulated circuit for top-level node count and switch element names.
 * @return  Configured Nodalys::RunMonitor.
 */
Nodalys::RunMonitor ToNodalysMonitor(const RunMonitor &monitor, LivePacer &live_pacer, const Circuit &circuit) {
    const int node_count = circuit.GetNodeCount();
    Nodalys::RunMonitor nodalys_monitor;
    if (monitor.Control != nullptr) {
        nodalys_monitor.ShouldStop = [&monitor]() { return monitor.Control->IsCancelled(); };
        nodalys_monitor.OnProgress = [&monitor](const double progress) { monitor.Control->SetProgress(progress); };
        nodalys_monitor.TakeLiveChanges = [&monitor, switch_elements = FindSwitchElements(circuit)]() {
            std::vector<Nodalys::LiveChange> changes;
            for (const LiveChange &change : monitor.Control->TakeChanges()) {
                const Nodalys::LiveQuantity quantity = change.Quantity == LiveQuantity::RESISTANCE
                                                         ? Nodalys::LiveQuantity::RESISTANCE
                                                         : Nodalys::LiveQuantity::DC_VOLTAGE;
                std::string element = change.Element;
                if (switch_elements.contains(element)) {
                    element.erase(0, SWITCH_RESISTOR_PREFIX.size());
                }
                changes.push_back({.Element = std::move(element), .Quantity = quantity, .Value = change.Value});
            }
            return changes;
        };
    }
    if (monitor.LivePace > 0.0) {
        nodalys_monitor.ChunkSpan = GetLiveChunkDuration(monitor.LivePace, monitor.Control);
        nodalys_monitor.NextChunkSpan = [&monitor]() {
            return GetLiveChunkDuration(monitor.LivePace, monitor.Control);
        };
        nodalys_monitor.AfterChunk = [&monitor, &live_pacer](const double time) {
            return KeepLivePace(live_pacer, time, monitor.LivePace, monitor.Control);
        };
    }
    if (monitor.OnChunk) {
        nodalys_monitor.PostTransientChunk = [&monitor, node_count](const Nodalys::TransientResult &chunk) {
            monitor.OnChunk(ToTransient(chunk, node_count));
        };
    }
    return nodalys_monitor;
}

/**
 * @brief   Bridges an imcsim RunMonitor to a Nodalys::RunMonitor for an AC or DC sweep.
 * @details The sweep hands over the result made so far, which replaces the previous partial one, so the bridge only
 *          converts it; there is no live pacing or change taking, which belong to a live transient.
 * @param[in] monitor  Caller monitor callbacks and control handle.
 * @param[in] circuit  Simulated circuit, for top-level node count and changeover switch current synthesis.
 * @return  Configured Nodalys::RunMonitor.
 */
Nodalys::RunMonitor ToSweepMonitor(const RunMonitor &monitor, const Circuit &circuit) {
    Nodalys::RunMonitor sweep_monitor;
    // A sweep started from a batch item stays serial: the outer team already occupies the cores
    sweep_monitor.MaxThreads = IsInsideConcurrentBatch() ? 1 : 0;
    if (monitor.Control != nullptr) {
        sweep_monitor.ShouldStop = [&monitor]() { return monitor.Control->IsCancelled(); };
        sweep_monitor.OnProgress = [&monitor](const double progress) { monitor.Control->SetProgress(progress); };
    }
    if (monitor.OnAcChunk) {
        sweep_monitor.PostAcChunk = [&monitor, &circuit](const Nodalys::AcSweepResult &partial) {
            monitor.OnAcChunk(ToACSweep(circuit, partial));
        };
    }
    if (monitor.OnDcChunk) {
        sweep_monitor.PostDcChunk = [&monitor, &circuit](const Nodalys::DcSweepResult &partial) {
            monitor.OnDcChunk(ToDCSweep(circuit, partial));
        };
    }
    return sweep_monitor;
}

} // namespace Core