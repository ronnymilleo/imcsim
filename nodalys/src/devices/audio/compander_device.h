/**
 * @file    compander_device.h
 * @brief   Smooth differentiable dual compander (NE570 / SA571 / V571) device for Nodalys.
 */

#ifndef NODALYS_COMPANDER_DEVICE_H
#define NODALYS_COMPANDER_DEVICE_H

#include "devices/device.h"
#include "nodalys/compander_types.h"
#include <complex>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   CompanderDevice
 * @brief   Six-terminal single-section compander (`IN`, `CRECT`, `VDD`, `GND`, `OUT`, `VREF`).
 * @details Purely algebraic smooth \f$C^1\f$ macromodel: envelope timing dynamics come from the external capacitor
 *          connected to `CRECT`. Supports OP, DC, AC, PZ, transient, noise (noiseless default), and Harmonic Balance.
 */
class CompanderDevice : public Device, public NonlinearDevice {
public:
    CompanderDevice(int in_node,
                    int crect_node,
                    int vdd_node,
                    int gnd_node,
                    int out_node,
                    int vref_node,
                    const CompanderParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;

    // NonlinearDevice role
    [[nodiscard]] DeviceRoles GetRoles() override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    /// Evaluated branch currents and exact partial derivatives at one operating point.
    struct Evaluation {
        double SupplyCurrent = 0.0;
        double SupplyConductance = 0.0;

        double RefTarget = 0.0;
        double RefSupplyDerivative = 0.0;
        double RefCurrent = 0.0;

        double InputCurrent = 0.0;

        double OutTargetAbs = 0.0;
        double OutCurrent = 0.0;
        double OutInGain = 0.0;
        double OutRectGain = 0.0;
        double OutSupplyGain = 0.0;

        double RectCurrent = 0.0;
        double RectSenseGm = 0.0;
    };

    int m_InNode;
    int m_CrectNode;
    int m_VddNode;
    int m_GndNode;
    int m_OutNode;
    int m_VrefNode;
    CompanderParameters m_Params;
    double m_InputConductance = 0.0;
    double m_OutputConductance = 0.0;
    double m_RectifierConductance = 0.0;

    [[nodiscard]] Evaluation Evaluate(const std::vector<double> &x) const;
};

} // namespace Nodalys

#endif // NODALYS_COMPANDER_DEVICE_H
