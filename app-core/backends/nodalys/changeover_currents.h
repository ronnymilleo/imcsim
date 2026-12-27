/**
 * @file    changeover_currents.h
 * @brief   Synthesizes SPDT, DPDT and 3PDT COM currents from their lowered throw resistor branches.
 */

#ifndef IMCSIM_CHANGEOVER_CURRENTS_H
#define IMCSIM_CHANGEOVER_CURRENTS_H

#include "circuit/circuit.h"
#include "simulation/simulation_results.h"
#include <vector>

namespace Core {

// Changeover switch current synthesis
void AddChangeoverCurrents(const Circuit &circuit, std::vector<ComponentCurrent> &currents);
void AddChangeoverCurrents(const Circuit &circuit, std::vector<ComponentTrace> &currents);
void AddChangeoverAcCurrents(const Circuit &circuit,
                             std::vector<ComponentTrace> &magnitudes_db,
                             std::vector<ComponentTrace> &phases_deg);

} // namespace Core

#endif // IMCSIM_CHANGEOVER_CURRENTS_H
