/**
 * @file    potentiometer_currents.h
 * @brief   Synthesizes dual-gang potentiometer terminal currents from their lowered track resistor branches.
 */

#ifndef IMCSIM_POTENTIOMETER_CURRENTS_H
#define IMCSIM_POTENTIOMETER_CURRENTS_H

#include "circuit/circuit.h"
#include "simulation/simulation_results.h"
#include <vector>

namespace Core {

// Dual-gang potentiometer current synthesis
void AddDualPotentiometerCurrents(const Circuit &circuit, std::vector<ComponentCurrent> &currents);
void AddDualPotentiometerCurrents(const Circuit &circuit, std::vector<ComponentTrace> &currents);
void AddDualPotentiometerAcCurrents(const Circuit &circuit,
                                    std::vector<ComponentTrace> &magnitudes_db,
                                    std::vector<ComponentTrace> &phases_deg);

} // namespace Core

#endif // IMCSIM_POTENTIOMETER_CURRENTS_H
