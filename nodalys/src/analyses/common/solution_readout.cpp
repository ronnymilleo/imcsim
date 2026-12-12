/**
 * @file    solution_readout.cpp
 * @brief   Reads the quantities that the results hold out of the solution vector of an analysis.
 */

#include "analyses/common/solution_readout.h"

#include "devices/device.h"

namespace Nodalys {

/**
 * @brief   Reads the current of every component that the circuit reports, at a solution.
 * @param[in] compiled  Compiled circuit with the terminals of each current.
 * @param[in] x         Solution vector of the DC or transient solve.
 * @return  The currents in amperes, in the order of the circuit's currents; each is the sum of the terminal currents
 *          that make it up.
 */
std::vector<double> ReadCurrentValues(const CompiledCircuit &compiled, const std::vector<double> &x) {
    std::vector<double> currents;
    currents.reserve(compiled.Currents.size());
    for (const CurrentRef &ref : compiled.Currents) {
        double value = 0.0;
        for (const CurrentContribution &contribution : ref.Contributions) {
            value += contribution.Element->TerminalCurrent(contribution.Terminal, x);
        }
        currents.push_back(value);
    }
    return currents;
}

/**
 * @brief   Reads the named current of every component that the circuit reports, at a solution.
 * @param[in] compiled  Compiled circuit with the terminals of each current.
 * @param[in] x         Solution vector of the DC or transient solve.
 * @return  The currents with their names, in the order of the circuit's currents.
 */
std::vector<ComponentCurrent> ReadComponentCurrents(const CompiledCircuit &compiled, const std::vector<double> &x) {
    const std::vector<double> values = ReadCurrentValues(compiled, x);
    std::vector<ComponentCurrent> currents;
    currents.reserve(values.size());
    for (std::size_t index = 0; index < values.size(); ++index) {
        currents.push_back({compiled.Currents[index].Name, values[index]});
    }
    return currents;
}

/**
 * @brief   Reads the voltage of every circuit node at a solution, ground included.
 * @param[in] compiled  Compiled circuit with the node layout.
 * @param[in] x         Solution vector of the DC or transient solve.
 * @return  The voltages indexed by node number; node 0 is ground and stays 0 V.
 */
std::vector<double> ReadNodeVoltages(const CompiledCircuit &compiled, const std::vector<double> &x) {
    std::vector<double> voltages(static_cast<std::size_t>(compiled.CircuitNodeCount), 0.0);
    for (int node = 1; node < compiled.CircuitNodeCount; ++node) {
        voltages[static_cast<std::size_t>(node)] = x[static_cast<std::size_t>(compiled.System->NodeIndex(node))];
    }
    return voltages;
}

} // namespace Nodalys
