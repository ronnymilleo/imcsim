/**
 * @file    ai_summary.h
 * @brief   Formats a circuit's netlist, analysis settings, and simulation results as concise Markdown for an AI.
 * @details Pure functions with no ImGui, so tests can verify every analysis summary directly.
 */

#ifndef IMCSIM_AI_SUMMARY_H
#define IMCSIM_AI_SUMMARY_H

#include "results/result_store.h"
#include "schematic/schematic.h"
#include "schematic/simulation_settings.h"
#include <optional>
#include <string>

namespace GUI {

std::string BuildAiSummary(const Schematic &schematic,
                           const ResultStore &results,
                           std::optional<Analysis> analysis_override = std::nullopt);

} // namespace GUI

#endif // IMCSIM_AI_SUMMARY_H
