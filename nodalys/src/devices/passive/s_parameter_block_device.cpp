/**
 * @file    s_parameter_block_device.cpp
 * @brief   Linear N-port given by a table of scattering matrices, stamped in the wave form that holds for any matrix,
 *          including a through, a short and an open.
 */

#include "devices/passive/s_parameter_block_device.h"

#include "devices/passive/s_parameter_table.h"
#include "devices/stamp_helpers.h"
#include <algorithm>
#include <numbers>
#include <utility>

namespace Nodalys {

namespace {

constexpr std::string_view TRANSIENT_REFUSAL =
    "Nodalys transient analysis cannot run S-parameter blocks: a table of measured S-parameters has no time-domain "
    "model; run them in AC, S-parameter, noise or harmonic balance analyses";

/**
 * @brief   Sums one complex vector times another one conjugated, \f$\sum_k u_k \overline{v_k}\f$.
 */
std::complex<double> DotConjugate(const std::vector<std::complex<double>> &u,
                                  const std::vector<std::complex<double>> &v) {
    std::complex<double> sum = 0.0;
    for (std::size_t index = 0; index < u.size(); ++index) {
        sum += u[index] * std::conj(v[index]);
    }
    return sum;
}

} // namespace

/**
 * @brief   Constructs an N-port from its table, with one branch current per port.
 * @param[in] port_nodes  Positive MNA node unknown of each port (`-1` for ground), in the order of the matrix rows.
 * @param[in] reference   Negative MNA node unknown every port shares (`-1` for ground).
 * @param[in] branches    Branch-current unknown allocated for each port.
 * @param[in] params      Reference impedance and table, already checked by the compiler.
 */
SParameterBlockDevice::SParameterBlockDevice(std::vector<int> port_nodes,
                                             const int reference,
                                             std::vector<int> branches,
                                             SParameterBlockParameters params)
    : m_PortNodes(std::move(port_nodes)), m_Reference(reference), m_Branches(std::move(branches)),
      m_Params(std::move(params)), m_DcScattering(GetDcScattering(m_Params)) {
}

void SParameterBlockDevice::Stamp(MnaSystem &sys, const std::vector<double> & /*x*/, const TimeContext & /*time*/) {
    StampKcl(sys);
    const std::size_t ports = GetPortCount();
    const double z0 = m_Params.ReferenceOhms;
    for (std::size_t row = 0; row < ports; ++row) {
        const int equation = m_Branches[row];
        for (std::size_t column = 0; column < ports; ++column) {
            const double identity = row == column ? 1.0 : 0.0;
            const double scattering = m_DcScattering[row * ports + column];
            sys.AddA(equation, m_PortNodes[column], identity - scattering);
            sys.AddA(equation, m_Reference, scattering - identity);
            sys.AddA(equation, m_Branches[column], -z0 * (identity + scattering));
        }
    }
}

double SParameterBlockDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const auto port = static_cast<std::size_t>(terminal);
    if (port < GetPortCount()) {
        return x[static_cast<std::size_t>(m_Branches[port])];
    }
    double returned = 0.0;
    for (const int branch : m_Branches) {
        returned -= x[static_cast<std::size_t>(branch)];
    }
    return returned;
}

std::complex<double> SParameterBlockDevice::AcTerminalCurrent(const int terminal,
                                                              const std::vector<double> & /*x_dc*/,
                                                              const std::vector<std::complex<double>> &x_ac,
                                                              const double /*omega*/) const {
    const auto port = static_cast<std::size_t>(terminal);
    if (port < GetPortCount()) {
        return x_ac[static_cast<std::size_t>(m_Branches[port])];
    }
    std::complex<double> returned = 0.0;
    for (const int branch : m_Branches) {
        returned -= x_ac[static_cast<std::size_t>(branch)];
    }
    return returned;
}

/**
 * @brief   Gives the thermal noise the N-port adds at the output, as a passive network at the run temperature.
 * @param[in] x_dc          Unused: the block is linear.
 * @param[in] adjoint       Adjoint vector solving \f$Y(j\omega)^T \lambda = e_{\text{out}}\f$.
 * @param[in] frequency_hz  Evaluation frequency in Hertz.
 * @return  Output noise density in \f$\text{V}^2/\text{Hz}\f$, never negative.
 * @details Bosma's theorem gives the noise waves of a passive N-port at temperature \f$T\f$ the correlation
 *          \f$k T (I - S S^H)\f$ per hertz. A noise wave \f$b_k\f$ enters the row of port \f$k\f$ as
 *          \f$2\sqrt{Z_0}\, b_k\f$, so the output density is
 *          \f$4 k T Z_0\, \lambda^T (I - S S^H) \overline{\lambda}\f$, with \f$\lambda\f$ the adjoint at the port rows.
 *          A measured table may be slightly active, where the form turns negative; the block then adds no noise.
 */
double SParameterBlockDevice::OutputNoiseVariance(const std::vector<double> & /*x_dc*/,
                                                  const std::vector<std::complex<double>> &adjoint,
                                                  const double frequency_hz) const {
    const std::size_t ports = GetPortCount();
    const std::vector<std::complex<double>> matrix = InterpolateScattering(m_Params, frequency_hz);
    std::vector<std::complex<double>> lambda(ports);
    for (std::size_t port = 0; port < ports; ++port) {
        lambda[port] = adjoint[static_cast<std::size_t>(m_Branches[port])];
    }
    // lambda^T S, whose squared norm is the part of the form that S S^H takes away
    std::vector<std::complex<double>> scattered(ports);
    for (std::size_t column = 0; column < ports; ++column) {
        for (std::size_t row = 0; row < ports; ++row) {
            scattered[column] += lambda[row] * matrix[row * ports + column];
        }
    }
    const double form = DotConjugate(lambda, lambda).real() - DotConjugate(scattered, scattered).real();
    return std::max(0.0, m_FourKt * m_Params.ReferenceOhms * form);
}

void SParameterBlockDevice::SetTemperature(const ThermalConditions &thermal) {
    m_FourKt = GetFourKt(thermal);
}

std::string_view SParameterBlockDevice::TransientUnsupportedReason() const {
    return TRANSIENT_REFUSAL;
}

void SParameterBlockDevice::StampFrequencyDelta(const ComplexStamper &stamper, const double omega) const {
    const std::size_t ports = GetPortCount();
    const double z0 = m_Params.ReferenceOhms;
    const std::vector<std::complex<double>> matrix = InterpolateScattering(m_Params, omega / (2.0 * std::numbers::pi));
    for (std::size_t row = 0; row < ports; ++row) {
        const int equation = m_Branches[row];
        for (std::size_t column = 0; column < ports; ++column) {
            const std::size_t entry = row * ports + column;
            const std::complex<double> change = matrix[entry] - m_DcScattering[entry];
            stamper.Add(equation, m_PortNodes[column], -change);
            stamper.Add(equation, m_Reference, change);
            stamper.Add(equation, m_Branches[column], -z0 * change);
        }
    }
}

std::unique_ptr<Device> SParameterBlockDevice::Clone() const {
    auto copy = std::make_unique<SParameterBlockDevice>(m_PortNodes, m_Reference, m_Branches, m_Params);
    copy->m_FourKt = m_FourKt;
    return copy;
}

std::size_t SParameterBlockDevice::GetPortCount() const {
    return m_PortNodes.size();
}

void SParameterBlockDevice::StampKcl(MnaSystem &sys) const {
    for (std::size_t port = 0; port < GetPortCount(); ++port) {
        sys.AddA(m_PortNodes[port], m_Branches[port], 1.0);
        sys.AddA(m_Reference, m_Branches[port], -1.0);
    }
}

} // namespace Nodalys
