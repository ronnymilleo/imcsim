/**
 * @file    check_loop_stability.cpp
 * @brief   Checks the settings of a loop stability (.stb) analysis before it runs.
 */

#include "simulation/check_loop_stability.h"

#include "simulation/analysis_sources.h"
#include "simulation/check_frequency_range.h"
#include <algorithm>
#include <format>

namespace Core {

/**
 * @brief   Checks the frequency range and loop probe placement of a loop stability analysis.
 * @param[in] circuit   Circuit to analyze.
 * @param[in] settings  Probe name and logarithmic frequency sweep settings.
 * @return  The reason the analysis cannot run, or empty when it can.
 */
std::optional<std::string> CheckLoopStabilitySettings(const Circuit &circuit, const LoopStabilitySettings &settings) {
    if (std::optional<std::string> error =
            CheckFrequencyRange(settings.StartFrequency, settings.StopFrequency, settings.PointsPerDecade)) {
        return error;
    }
    if (GetLoopProbes(circuit).empty()) {
        return "A loop stability analysis needs a Loop probe placed in series with the feedback loop";
    }
    if (settings.Probe.empty()) {
        return "Loop stability probe is empty";
    }
    const auto entry = std::ranges::find_if(circuit.GetEntries(), [&settings](const CircuitEntry &candidate) {
        return candidate.Part->GetType() == ComponentType::LOOP_PROBE && candidate.Part->GetName() == settings.Probe;
    });
    if (entry == circuit.GetEntries().end()) {
        return std::format("Loop probe \"{}\" was not found in the circuit", settings.Probe);
    }
    if (entry->Nodes.size() < 2 || entry->Nodes[0] == entry->Nodes[1]) {
        return std::format("{} has both terminals connected to the same net; place it in series with the feedback loop",
                           settings.Probe);
    }
    if (entry->Nodes[0] == 0 || entry->Nodes[1] == 0) {
        return std::format(
            "{} has a terminal on ground; place it in series between two non-ground nets of the feedback loop",
            settings.Probe);
    }
    return std::nullopt;
}

} // namespace Core
