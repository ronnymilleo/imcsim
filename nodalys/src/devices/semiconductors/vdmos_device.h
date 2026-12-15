/**
 * @file    vdmos_device.h
 * @brief   Power VDMOS transistor compact model with internal gate resistance, nonlinear Miller capacitance, and body
 *          diode.
 */

#ifndef NODALYS_VDMOS_DEVICE_H
#define NODALYS_VDMOS_DEVICE_H

#include "devices/device.h"
#include "devices/semiconductors/diode_device.h"
#include "devices/semiconductors/fet_gate_helpers.h"
#include "nodalys/types.h"

namespace Nodalys {

/**
 * @class   VdmosDevice
 * @brief   N-channel or P-channel power VDMOS model combining Shichman-Hodges conduction, `RG`/`RD`/`RS` terminal
 *          resistances, constant `CGS`, charge-conserving arctangent Miller `CGD(V_GD)`, and an intrinsic body diode.
 * @details Terminal indices: `0 = Drain`, `1 = Gate`, `2 = Source`.
 */
class VdmosDevice final : public Device, public NonlinearDevice, public TransientDevice {
public:
    VdmosDevice(int drain,
                int gate,
                int source,
                int internal_drain,
                int internal_gate,
                int internal_source,
                int internal_body,
                VdmosParameters parameters,
                bool p_channel);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    void StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const override;
    void StampCharge(MnaSystem &sys, const std::vector<double> &x) const override;
    bool Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    double TerminalCharge(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    double OutputNoiseVariance(const std::vector<double> &x_dc,
                               const std::vector<std::complex<double>> &adjoint,
                               double frequency_hz) const override;
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;
    void SetTemperature(const ThermalConditions &thermal) override;

    [[nodiscard]] DeviceRoles GetRoles() override { return {.Nonlinear = this, .Transient = this}; }

    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_Drain;
    int m_Gate;
    int m_Source;
    int m_D;
    int m_G;
    int m_S;
    DiodeDevice m_BodyDiode;
    VdmosParameters m_Given;
    VdmosParameters m_Parameters;
    ThermalConditions m_Thermal;
    bool m_PChannel;
    ChargeHistory m_HistoryGs, m_SavedHistoryGs;
    ChargeHistory m_HistoryGd, m_SavedHistoryGd;
    double m_Gcgs = 0.0, m_Ieqgs = 0.0, m_Gcgd = 0.0, m_Ieqgd = 0.0;

    [[nodiscard]] bool HasGateCapacitances() const;
    void ApplyTemperature(const ThermalConditions &thermal);
    [[nodiscard]] FetChannel EvaluateChannel(double vgs_eff, double vds_eff) const;
    [[nodiscard]] DepletionCharge EvaluateMillerGd(double v_gate_drain) const;
    [[nodiscard]] int GetBodyDiodeDrainTerminal() const;
    void StampGateCapacitances(MnaSystem &sys, double vgs, double vgd, const TimeContext &time);
};

} // namespace Nodalys

#endif // NODALYS_VDMOS_DEVICE_H
