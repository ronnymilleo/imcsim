/**
 * @file    run_loop_stability.cpp
 * @brief   Starts a bilateral loop stability (.stb) analysis.
 * @details Defines part of what analysis_controls.h declares, which has one source per analysis.
 */

#include "analysis/analysis_controls.h"

#include "analysis/analysis_inputs.h"
#include "analysis/run_starts.h"
#include "simulation/analysis_sources.h"
#include <optional>
#include <utility>

namespace GUI {

void AnalysisControls::RunLoopStabilityAnalysis(const Core::Circuit &circuit) {
    Core::LoopStabilitySettings run_settings = m_Schematic.GetSimulationSettings().LoopStability;
    run_settings.Probe = ResolveOptionalInput(run_settings.Probe, Core::GetLoopProbes(circuit));
    StartSingleRun(
        Analysis::LOOP_STABILITY,
        circuit,
        [run_settings](const Core::Circuit &copy, Core::RunControl & /*control*/) {
            return Core::RunLoopStability(copy, run_settings);
        },
        [this](std::optional<Core::LoopStability> result) { m_Results.SetLoopStability(std::move(result)); });
}

} // namespace GUI
