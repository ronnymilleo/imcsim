/**
 * @file    s_parameter_block_device.h
 * @brief   Linear N-port given by a table of scattering matrices, stamped in the wave form that holds for any matrix,
 *          including a through, a short and an open.
 */

#ifndef NODALYS_S_PARAMETER_BLOCK_DEVICE_H
#define NODALYS_S_PARAMETER_BLOCK_DEVICE_H

#include "devices/device.h"
#include <complex>
#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

namespace Nodalys {

/**
 * @class   SParameterBlockDevice
 * @brief   N-port whose ports share one reference terminal, each with a branch current entering its positive terminal.
 * @details With the power waves \f$a = (v + Z_0 i) / (2\sqrt{Z_0})\f$ and \f$b = (v - Z_0 i) / (2\sqrt{Z_0})\f$ of
 *          the ports, \f$b = S a\f$ reads \f$(I - S) v - Z_0 (I + S) i = 0\f$, one row per port. Unlike the admittance
 *          \f$Y = (I - S)(I + S)^{-1} / Z_0\f$ or the impedance, this form exists for every matrix, so an ideal through
 *          (\f$S_{21} = 1\f$), a short (\f$S_{11} = -1\f$) and an open (\f$S_{11} = 1\f$) need no special case. The DC
 *          stamp uses the real matrix of GetDcScattering(); every frequency-domain analysis, harmonic balance included,
 *          adds the difference to the interpolated matrix at its frequency.
 */
class SParameterBlockDevice : public Device, public FrequencyDevice {
public:
    SParameterBlockDevice(std::vector<int> port_nodes,
                          int reference,
                          std::vector<int> branches,
                          SParameterBlockParameters params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    double OutputNoiseVariance(const std::vector<double> &x_dc,
                               const std::vector<std::complex<double>> &adjoint,
                               double frequency_hz) const override;
    void SetTemperature(const ThermalConditions &thermal) override;

    // FrequencyDevice role
    [[nodiscard]] std::string_view TransientUnsupportedReason() const override;
    void StampFrequencyDelta(const ComplexStamper &stamper, double omega) const override;

    [[nodiscard]] DeviceRoles GetRoles() override { return {.Frequency = this}; }

    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    std::vector<int> m_PortNodes;
    int m_Reference;
    std::vector<int> m_Branches; ///< Current entering the positive terminal of each port.
    SParameterBlockParameters m_Params;
    std::vector<double> m_DcScattering;
    double m_FourKt = FOUR_KT_NOMINAL;

    [[nodiscard]] std::size_t GetPortCount() const;
    void StampKcl(MnaSystem &sys) const;
};

} // namespace Nodalys

#endif // NODALYS_S_PARAMETER_BLOCK_DEVICE_H
