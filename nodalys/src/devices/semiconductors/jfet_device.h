/**
 * @file    jfet_device.h
 * @brief   SPICE Shichman-Hodges JFET compact model (NJF/PJF).
 */

#ifndef NODALYS_JFET_DEVICE_H
#define NODALYS_JFET_DEVICE_H

#include "devices/device.h"
#include "devices/semiconductors/fet_gate_helpers.h"
#include "nodalys/types.h"

namespace Nodalys {

/**
 * @class   JfetDevice
 * @brief   N-channel or P-channel Shichman-Hodges JFET with symmetric drain/source reversal, gate-channel PN diodes,
 *          nonlinear depletion capacitances, series resistances, and temperature scaling.
 * @details Terminal indices: `0 = Drain`, `1 = Gate`, `2 = Source`.
 */
class JfetDevice final : public Device, public NonlinearDevice, public TransientDevice {
public:
    JfetDevice(int drain,
               int gate,
               int source,
               int internal_drain,
               int internal_source,
               JfetParameters parameters,
               bool pjf);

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
    int m_S;
    JfetParameters m_Given;
    JfetParameters m_Parameters;
    ThermalConditions m_Thermal;
    bool m_Pjf;
    double m_Vt = THERMAL_VOLTAGE;
    double m_Critical = 0.0;
    ChargeHistory m_HistoryGs, m_SavedHistoryGs;
    ChargeHistory m_HistoryGd, m_SavedHistoryGd;
    double m_Gcgs = 0.0, m_Ieqgs = 0.0, m_Gcgd = 0.0, m_Ieqgd = 0.0;

    [[nodiscard]] bool HasCapacitance() const;
    void ApplyTemperature(const ThermalConditions &thermal);
    [[nodiscard]] FetChannel EvaluateChannel(double vgs_eff, double vds_eff) const;
    [[nodiscard]] DepletionCharge EvaluateGateDepletion(double v_gate_other, double cj0) const;
    void StampDepletionCaps(MnaSystem &sys, double vgs, double vgd, const TimeContext &time);
};

} // namespace Nodalys

#endif // NODALYS_JFET_DEVICE_H
