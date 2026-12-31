/**
 * @file    ota_device.h
 * @brief   Smooth differentiable operational transconductance amplifier (LM13700 / CA3080 / CA3094) device for Nodalys.
 */

#ifndef NODALYS_OTA_DEVICE_H
#define NODALYS_OTA_DEVICE_H

#include "devices/device.h"
#include "nodalys/ota_types.h"
#include <complex>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   OtaDevice
 * @brief   Six-terminal operational transconductance amplifier (`IN+`, `IN-`, `I_ABC`, `VDD`, `VEE`, `OUT`).
 * @details Purely algebraic smooth \f$C^\infty\f$ compact model supporting OP, DC, AC, PZ, transient, noise (noiseless
 *          default), and Harmonic Balance. Terminal currents sum identically to zero across all six pins.
 */
class OtaDevice : public Device, public NonlinearDevice {
public:
    OtaDevice(int in_pos_node,
              int in_neg_node,
              int i_abc_node,
              int vdd_node,
              int vee_node,
              int out_node,
              const OtaParameters &params);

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

    // NonlinearDevice role
    bool Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const override;
    [[nodiscard]] DeviceRoles GetRoles() override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    /// Linearized current and partial derivatives for one sourcing or sinking output branch.
    struct OutputBranch {
        double Current = 0.0;
        double GmIn = 0.0;
        double GmBias = 0.0;
        double GmSup = 0.0;
        double GClamp = 0.0;
    };

    /// Evaluated branch currents and exact partial derivatives at one operating point.
    struct Evaluation {
        double SupplyCurrent = 0.0;
        double SupplyConductance = 0.0;

        double BiasPinCurrent = 0.0;
        double BiasPinConductance = 0.0;

        double InputCurrent = 0.0;
        double InputConductance = 0.0;
        double InputGmSup = 0.0;

        double BiasPosCurrent = 0.0;
        double BiasPosGmSup = 0.0;
        double BiasNegCurrent = 0.0;
        double BiasNegGmSup = 0.0;

        double ActiveBiasCurrent = 0.0;

        OutputBranch Src;
        OutputBranch Snk;
    };

    int m_InPosNode;
    int m_InNegNode;
    int m_IabcNode;
    int m_VddNode;
    int m_VeeNode;
    int m_OutNode;
    OtaParameters m_Params;
    double m_InputConductance = 0.0;
    double m_HalfOutputConductance = 0.0;
    double m_BiasPinConductance = 0.0;
    double m_BiasPinDrop = 0.0;
    double m_BiasKneeVolts = 0.0;
    double m_EffectiveTransconductance = 0.0;

    [[nodiscard]] Evaluation Evaluate(const std::vector<double> &x) const;
};

} // namespace Nodalys

#endif // NODALYS_OTA_DEVICE_H
