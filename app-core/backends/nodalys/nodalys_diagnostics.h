/**
 * @file    nodalys_diagnostics.h
 * @brief   Maps Nodalys diagnostic node and element targets back to schematic components.
 */

#ifndef IMCSIM_NODALYS_DIAGNOSTICS_H
#define IMCSIM_NODALYS_DIAGNOSTICS_H

#include "circuit/circuit.h"
#include "simulation/simulation_results.h"
#include <nodalys/types.h>
#include <string>
#include <vector>

namespace Core {

// Diagnostics mapping
void AppendNodalysDiagnostics(const Circuit &circuit,
                              std::vector<Nodalys::DiagnosticMessage> messages,
                              std::vector<SimulatorMessage> &out_messages);
[[nodiscard]] std::string EnrichNodalysFailure(std::string error, const std::vector<SimulatorMessage> &messages);

} // namespace Core

#endif // IMCSIM_NODALYS_DIAGNOSTICS_H
