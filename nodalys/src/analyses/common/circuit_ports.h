/**
 * @file    circuit_ports.h
 * @brief   Checks the RF ports of a circuit and terminates each one with its reference impedance.
 */

#ifndef NODALYS_CIRCUIT_PORTS_H
#define NODALYS_CIRCUIT_PORTS_H

#include "compiler/compiled_circuit.h"
#include "devices/device.h"
#include "nodalys/types.h"
#include <cstddef>
#include <expected>
#include <memory>
#include <string>
#include <vector>

namespace Nodalys {

/**
 * @struct  DeviceRestoreGuard
 * @brief   Takes the devices added to a circuit for one analysis out of it again when it goes out of scope.
 */
struct DeviceRestoreGuard {
    std::vector<std::unique_ptr<Device>> &Devices;
    std::size_t OriginalCount = 0; ///< Devices the circuit had before the analysis added its own.

    /**
     * @brief   Removes every device past the original count.
     */
    ~DeviceRestoreGuard() {
        if (Devices.size() > OriginalCount) {
            Devices.erase(Devices.begin() + static_cast<std::ptrdiff_t>(OriginalCount), Devices.end());
        }
    }
};

// Validation
[[nodiscard]] std::expected<std::vector<CircuitPort>, std::string>
ValidatePorts(const std::vector<CircuitPort> &raw_ports, int circuit_node_count);

// Terminations
[[nodiscard]] DeviceRestoreGuard AddPortTerminations(CompiledCircuit &compiled, const std::vector<CircuitPort> &ports);

} // namespace Nodalys

#endif // NODALYS_CIRCUIT_PORTS_H
