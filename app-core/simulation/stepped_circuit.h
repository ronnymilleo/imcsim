/**
 * @file    stepped_circuit.h
 * @brief   The circuit one run of a stepped analysis simulates: a part at its stepped value, or a temperature.
 * @details Independent of the simulation backend: every backend runs the circuit this builds.
 */

#ifndef IMCSIM_STEPPED_CIRCUIT_H
#define IMCSIM_STEPPED_CIRCUIT_H

#include "circuit/circuit.h"
#include "circuit/components/component.h"
#include "simulation/analysis_settings.h"
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Core {

/**
 * @struct  ParameterCircuit
 * @brief   A circuit as one run of a stepped analysis simulates it, and the temperature of the run, when it is stepped.
 * @details Simulated refers to Parts, the copies of the stepped parts at their values, so all live together. A two-
 *          dimensional step owns one copy per stepped dimension.
 */
struct ParameterCircuit {
    std::vector<std::unique_ptr<Component>> Parts;
    Circuit Simulated;
    /// Temperature of the run in degrees Celsius when the stepped parameter is the temperature.
    std::optional<double> Temperature;
};

std::expected<ParameterCircuit, std::string> ApplyParameter(const Circuit &circuit,
                                                            const std::optional<ParameterValue> &parameter);
std::expected<ParameterCircuit, std::string> ApplyParameters(const Circuit &circuit,
                                                             std::span<const ParameterValue> parameters);
std::vector<std::string> GetSteppableParts(const Circuit &circuit);

} // namespace Core

#endif // IMCSIM_STEPPED_CIRCUIT_H
