/**
 * @file    port_noise.h
 * @brief   The noise voltages that the devices of a circuit put on its ports, each port terminated by its reference
 *          impedance, and how they correlate.
 */

#ifndef NODALYS_PORT_NOISE_H
#define NODALYS_PORT_NOISE_H

#include "compiler/compiled_circuit.h"
#include "mna/mna_system.h"
#include "nodalys/results.h"
#include <complex>
#include <cstddef>
#include <optional>
#include <vector>

namespace Nodalys {

/**
 * @struct  LinearizedCircuit
 * @brief   A circuit linearized at its operating point: its matrices and the solution they were built around.
 */
struct LinearizedCircuit {
    const CompiledCircuit &Compiled;
    const MnaSystem &Reactive;
    const std::vector<double> &DcSolution;
};

/**
 * @struct  PortNoiseProbe
 * @brief   What the noise of the ports is read with: the linearized circuit, with the terminations of the ports in it,
 *          and a readout per port.
 */
struct PortNoiseProbe {
    LinearizedCircuit Circuit;
    /// One right-hand side per port, 1 at its positive terminal and -1 at its negative one, whose transposed solution
    /// carries the noise of every device to the voltage of the port.
    std::vector<std::vector<std::complex<double>>> Readouts;
    /// The devices before this index make noise; the terminations of the ports, added after them, are noiseless, as
    /// the noise of the two-port alone needs.
    std::size_t NoisyDeviceCount = 0;
};

// Readouts
std::vector<std::vector<std::complex<double>>> MakePortReadouts(const std::vector<int> &positive_unknowns,
                                                                const std::vector<int> &negative_unknowns,
                                                                std::size_t system_size);

// Correlation
[[nodiscard]] std::optional<PortMatrix> ComputePortNoiseCorrelation(const PortNoiseProbe &probe, double frequency_hz);

} // namespace Nodalys

#endif // NODALYS_PORT_NOISE_H
