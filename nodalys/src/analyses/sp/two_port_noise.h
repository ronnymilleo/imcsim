/**
 * @file    two_port_noise.h
 * @brief   The noise parameters of a two-port, worked out from the correlation of the noise voltages on its terminated
 *          ports.
 */

#ifndef NODALYS_TWO_PORT_NOISE_H
#define NODALYS_TWO_PORT_NOISE_H

#include "nodalys/results.h"
#include <optional>
#include <vector>

namespace Nodalys {

/// Standard noise temperature of the source that the noise factor is referred to, as IEEE defines it.
constexpr double NOISE_REFERENCE_KELVIN = 290.0;

// Noise parameters
[[nodiscard]] std::optional<TwoPortNoise> ComputeTwoPortNoise(const PortMatrix &voltage_correlation,
                                                              const PortMatrix &admittance,
                                                              const std::vector<double> &reference_ohms);

} // namespace Nodalys

#endif // NODALYS_TWO_PORT_NOISE_H
