/**
 * @file    port_noise.cpp
 * @brief   The noise voltages that the devices of a circuit put on its ports, each port terminated by its reference
 *          impedance, and how they correlate.
 * @details The noise analysis gives each device the adjoint of one output and asks for the variance it makes there,
 *          \f$Q(\lambda) = \sum_k S_k |c_k^T \lambda|^2\f$: a Hermitian form of the adjoint. The cross density of two
 *          ports is the sesquilinear form behind it, which the polarization identity recovers from four variances, so
 *          every device model that the noise analysis knows serves the correlation matrix as it is.
 */

#include "analyses/sp/port_noise.h"

#include "devices/device.h"
#include <numbers>

namespace Nodalys {

namespace {

using Complex = std::complex<double>;
using Adjoint = std::vector<Complex>;

/**
 * @brief   The noise variance that the noisy devices put on the output an adjoint reads, in V^2/Hz.
 */
double SumNoiseVariances(const PortNoiseProbe &probe, const Adjoint &adjoint, const double frequency_hz) {
    double variance = 0.0;
    for (std::size_t index = 0; index < probe.NoisyDeviceCount; ++index) {
        variance +=
            probe.Circuit.Compiled.Devices[index]->OutputNoiseVariance(probe.Circuit.DcSolution, adjoint, frequency_hz);
    }
    return variance;
}

/**
 * @brief   The adjoint \f$\lambda_1 + w \lambda_2\f$.
 */
Adjoint Combine(const Adjoint &first, const Complex weight, const Adjoint &second) {
    Adjoint combined(first.size());
    for (std::size_t index = 0; index < first.size(); ++index) {
        combined[index] = first[index] + weight * second[index];
    }
    return combined;
}

/**
 * @brief   The cross density \f$\langle V_r V_c^* \rangle\f$ of two outputs, in V^2/Hz.
 * @details With \f$B(x, y) = x^H M y\f$ the form behind \f$Q(x) = x^H M x\f$, \f$\langle V_r V_c^* \rangle =
 *          B(\lambda_c, \lambda_r)\f$ and \f$4 B(x, y) = Q(x + y) - Q(x - y) + j (Q(x - j y) - Q(x + j y))\f$.
 */
Complex ComputeCrossDensity(const PortNoiseProbe &probe,
                            const Adjoint &row_adjoint,
                            const Adjoint &column_adjoint,
                            const double frequency_hz) {
    const Complex j(0.0, 1.0);
    const auto variance = [&](const Complex weight) {
        return SumNoiseVariances(probe, Combine(column_adjoint, weight, row_adjoint), frequency_hz);
    };
    const double real_part = variance(1.0) - variance(-1.0);
    const double imaginary_part = variance(-j) - variance(j);
    return Complex(real_part, imaginary_part) / 4.0;
}

} // namespace

/**
 * @brief   The readouts of the voltages of the ports, for the transposed solves.
 * @param[in] positive_unknowns  Unknown of the positive terminal of each port, or -1 on ground.
 * @param[in] negative_unknowns  Unknown of the negative terminal of each port, or -1 on ground.
 * @param[in] system_size        Number of unknowns of the circuit.
 * @return  One right-hand side per port, 1 at its positive terminal and -1 at its negative one.
 */
std::vector<std::vector<std::complex<double>>> MakePortReadouts(const std::vector<int> &positive_unknowns,
                                                                const std::vector<int> &negative_unknowns,
                                                                const std::size_t system_size) {
    std::vector<std::vector<Complex>> readouts(positive_unknowns.size(), std::vector<Complex>(system_size));
    for (std::size_t port = 0; port < positive_unknowns.size(); ++port) {
        if (positive_unknowns[port] >= 0) {
            readouts[port][static_cast<std::size_t>(positive_unknowns[port])] += 1.0;
        }
        if (negative_unknowns[port] >= 0) {
            readouts[port][static_cast<std::size_t>(negative_unknowns[port])] -= 1.0;
        }
    }
    return readouts;
}

/**
 * @brief   Works out how the noise voltages of the ports correlate at one frequency.
 * @param[in] probe         The linearized circuit, with its ports terminated, and the readouts of the ports.
 * @param[in] frequency_hz  Frequency in hertz.
 * @return  \f$C_V = \langle V V^H \rangle\f$ in V^2/Hz, one row and one column per port, row by row; none when the
 *          matrix of the circuit is singular at the frequency.
 */
std::optional<PortMatrix> ComputePortNoiseCorrelation(const PortNoiseProbe &probe, const double frequency_hz) {
    const double omega = 2.0 * std::numbers::pi * frequency_hz;
    const std::size_t port_count = probe.Readouts.size();
    std::vector<Adjoint> adjoints(port_count);
    for (std::size_t port = 0; port < port_count; ++port) {
        const LinearizedCircuit &circuit = probe.Circuit;
        if (!circuit.Compiled.System->SolveAcTransposeFor(circuit.Reactive,
                                                          omega,
                                                          probe.Readouts[port],
                                                          adjoints[port])) {
            return std::nullopt;
        }
    }
    PortMatrix correlation(port_count * port_count);
    for (std::size_t row = 0; row < port_count; ++row) {
        correlation[row * port_count + row] = SumNoiseVariances(probe, adjoints[row], frequency_hz);
        for (std::size_t column = row + 1; column < port_count; ++column) {
            const Complex cross = ComputeCrossDensity(probe, adjoints[row], adjoints[column], frequency_hz);
            correlation[row * port_count + column] = cross;
            correlation[column * port_count + row] = std::conj(cross);
        }
    }
    return correlation;
}

} // namespace Nodalys
