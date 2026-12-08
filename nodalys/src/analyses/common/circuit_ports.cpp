/**
 * @file    circuit_ports.cpp
 * @brief   Checks the RF ports of a circuit and terminates each one with its reference impedance.
 */

#include "analyses/common/circuit_ports.h"

#include "devices/passive/passive_devices.h"
#include <algorithm>
#include <format>
#include <optional>
#include <set>

namespace Nodalys {

namespace {

// The messages of the checks that imcsim runs before any backend are worded the same way here, so a cause reads the
// same wherever it is found: tests/s_parameters_tests.cpp keeps the two in step

std::optional<std::string> CheckPortNumbers(const std::vector<CircuitPort> &sorted_ports) {
    std::set<int> numbers;
    for (const CircuitPort &port : sorted_ports) {
        if (!numbers.insert(port.Number).second) {
            return std::format("Two S-parameter ports are numbered {}; give each port its own number", port.Number);
        }
    }
    // The matrix and the Touchstone file index the ports by number, so a gap would leave a row with no port
    for (int number = 1; number <= static_cast<int>(sorted_ports.size()); ++number) {
        if (!numbers.contains(number)) {
            return std::format("The S-parameter ports must be numbered 1 to {} with no gap; port {} is missing",
                               sorted_ports.size(),
                               number);
        }
    }
    return std::nullopt;
}

std::optional<std::string> CheckPortNodes(const std::vector<CircuitPort> &ports, const int circuit_node_count) {
    for (std::size_t first = 0; first < ports.size(); ++first) {
        const CircuitPort &port = ports[first];
        if (port.ReferenceOhms <= 0.0) {
            return std::format("The reference impedance of port {} must be positive", port.Number);
        }
        if (port.Node == 0 && port.NegativeNode == 0) {
            return std::format("Port {} is on ground; an S-parameter port needs a node of its own", port.Number);
        }
        if (port.Node == port.NegativeNode) {
            return std::format("Port {} has both terminals on node {}; a port needs two distinct terminals",
                               port.Number,
                               port.Node);
        }
        if (port.Node < 0 || port.Node >= circuit_node_count || port.NegativeNode < 0
            || port.NegativeNode >= circuit_node_count) {
            return std::format("Port {} is on a node that is not in the circuit", port.Number);
        }
        for (std::size_t second = first + 1; second < ports.size(); ++second) {
            const bool same_pair = (ports[second].Node == port.Node && ports[second].NegativeNode == port.NegativeNode)
                                || (ports[second].Node == port.NegativeNode && ports[second].NegativeNode == port.Node);
            if (same_pair) {
                return std::format("Ports {} and {} are on the same node; each port needs a node of its own",
                                   port.Number,
                                   ports[second].Number);
            }
        }
    }
    return std::nullopt;
}

} // namespace

/**
 * @brief   Checks the ports of a circuit and sorts them by number.
 * @param[in] raw_ports           The ports, in any order.
 * @param[in] circuit_node_count  Nodes of the circuit, ground included, which the ports must be on.
 * @return  The ports sorted by number, or the first reason they are refused: none at all, a gap or a repeat in the
 *          numbers, a reference impedance that is not positive, or a port on ground or on the node of another.
 */
std::expected<std::vector<CircuitPort>, std::string> ValidatePorts(const std::vector<CircuitPort> &raw_ports,
                                                                   const int circuit_node_count) {
    if (raw_ports.empty()) {
        return std::unexpected("The circuit has no S-parameter port");
    }
    // The ports may be listed in any order; the matrix follows their numbers
    std::vector<CircuitPort> ports = raw_ports;
    std::ranges::sort(ports, {}, &CircuitPort::Number);
    if (const std::optional<std::string> error = CheckPortNumbers(ports)) {
        return std::unexpected(*error);
    }
    if (const std::optional<std::string> error = CheckPortNodes(ports, circuit_node_count)) {
        return std::unexpected(*error);
    }
    return ports;
}

/**
 * @brief   Terminates each port with its reference impedance.
 * @details The terminations are devices added to the circuit, so the guard that is returned takes them out again
 *          when it goes out of scope.
 * @param[in,out] compiled  The circuit, which receives one resistor per port.
 * @param[in]     ports     The ports, already validated.
 * @return  The guard that removes the terminations.
 */
DeviceRestoreGuard AddPortTerminations(CompiledCircuit &compiled, const std::vector<CircuitPort> &ports) {
    const std::size_t original_device_count = compiled.Devices.size();
    for (const CircuitPort &port : ports) {
        const int u_pos = compiled.System->NodeIndex(port.Node);
        const int u_neg = compiled.System->NodeIndex(port.NegativeNode);
        compiled.Devices.push_back(std::make_unique<ResistorDevice>(u_pos, u_neg, port.ReferenceOhms));
    }
    return DeviceRestoreGuard{compiled.Devices, original_device_count};
}

} // namespace Nodalys
