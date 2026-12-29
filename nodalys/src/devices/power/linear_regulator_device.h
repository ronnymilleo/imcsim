/**
 * @file    linear_regulator_device.h
 * @brief   Three-terminal smooth linear voltage regulator (78Lxx / 78xx / 79xx / LM317) device.
 */

#ifndef NODALYS_DEVICES_POWER_LINEAR_REGULATOR_DEVICE_H
#define NODALYS_DEVICES_POWER_LINEAR_REGULATOR_DEVICE_H

#include "devices/device.h"
#include "nodalys/linear_regulator_types.h"
#include <complex>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   LinearRegulatorDevice
 * @brief   Three-terminal linear voltage regulator (`IN`, `REF`, `OUT`) with smooth dropout, PSRR, current limiting,
 *          and quiescent/adjust current.
 * @details Uses polarity-aligned coordinates so positive regulators (78Lxx, 78xx, LM317) and negative regulators
 *          (79xx) share identical equations and strictly positive pass-element conductances.
 */
class LinearRegulatorDevice : public Device, public NonlinearDevice {
public:
    LinearRegulatorDevice(int in_node, int ref_node, int out_node, const LinearRegulatorParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;

    // NonlinearDevice role
    bool Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const override;
    [[nodiscard]] DeviceRoles GetRoles() override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_InNode;
    int m_RefNode;
    int m_OutNode;
    LinearRegulatorParameters m_Params;
    double m_Polarity = 1.0;
    double m_NominalVoltage = 15.0;
    double m_OutputConductance = 20.0;
    double m_PsrrGain = 1e-3;
};

} // namespace Nodalys

#endif // NODALYS_DEVICES_POWER_LINEAR_REGULATOR_DEVICE_H
