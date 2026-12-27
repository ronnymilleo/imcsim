/**
 * @file    charge_pump_device.h
 * @brief   DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044) device with `FAST_AVERAGED` and `SWITCHED` modes.
 */

#ifndef NODALYS_CHARGE_PUMP_DEVICE_H
#define NODALYS_CHARGE_PUMP_DEVICE_H

#include "devices/device.h"
#include "nodalys/charge_pump_types.h"
#include <complex>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   ChargePumpDevice
 * @brief   Five-terminal switched-capacitor charge pump (`VDD`, `GND`, `CAP_P`, `CAP_N`, `VOUT`).
 * @details In `FAST_AVERAGED` mode, models the steady-state conversion (`2*VDD - 2*Vd` for `DOUBLER`, `-VDD` for
 *          `INVERTER`) with smooth current limiting, exact output resistance in the linear range, and power-conserving
 *          input current reflection onto `VDD`. In `SWITCHED` mode, runs a deterministic two-phase internal oscillator
 *          driving external flying and reservoir capacitors through `SwitchResistance` (and smooth rectifier diodes for
 *          `DOUBLER`).
 */
class ChargePumpDevice : public Device, public FrequencyDevice, public TransientDevice, public NonlinearDevice {
public:
    ChargePumpDevice(int vdd_node,
                     int gnd_node,
                     int cap_p_node,
                     int cap_n_node,
                     int vout_node,
                     const ChargePumpParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;

    // FrequencyDevice role
    [[nodiscard]] bool SupportsPoleZero() const override;
    void StampFrequencyDelta(const ComplexStamper &stamper, double omega) const override;

    // TransientDevice role
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;
    bool HasSwitched() const override;
    double NextBreakpoint(double time) const override;

    // NonlinearDevice role
    bool SupportsHarmonicBalance() const override;

    [[nodiscard]] DeviceRoles GetRoles() override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_VddNode;
    int m_GndNode;
    int m_CapPNode;
    int m_CapNNode;
    int m_VoutNode;
    ChargePumpParameters m_Params;
    double m_HalfPeriod = 0.0;
    double m_SwitchConductance = 0.0;
    bool m_HasAcceptedStart = false;
    bool m_LastWasTransient = false;
    int m_SavedPhase = 0;
    int m_PendingPhase = 0;

    [[nodiscard]] int ActivePhase() const;
    [[nodiscard]] double SwitchedDoublerCurrent(int terminal, const std::vector<double> &x, int phase) const;
    [[nodiscard]] double SwitchedInverterCurrent(int terminal, const std::vector<double> &x, int phase) const;
    [[nodiscard]] std::complex<double> AcSwitchedDoublerCurrent(int terminal,
                                                                const std::vector<double> &x_dc,
                                                                const std::vector<std::complex<double>> &x_ac) const;
    [[nodiscard]] std::complex<double>
    AcSwitchedInverterCurrent(int terminal, const std::vector<std::complex<double>> &x_ac, double g_q) const;
    void StampAveraged(MnaSystem &sys, const std::vector<double> &x) const;
    void StampSwitchedDoubler(MnaSystem &sys, const std::vector<double> &x, int phase) const;
    void StampSwitchedInverter(MnaSystem &sys, const std::vector<double> &x, int phase) const;
};

} // namespace Nodalys

#endif // NODALYS_CHARGE_PUMP_DEVICE_H
