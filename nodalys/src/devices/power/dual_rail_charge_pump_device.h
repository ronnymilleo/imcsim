/**
 * @file    dual_rail_charge_pump_device.h
 * @brief   Six-terminal single-converter dual-rail DC-DC charge pump with `FAST_AVERAGED` and `SWITCHED` modes.
 */

#ifndef NODALYS_DUAL_RAIL_CHARGE_PUMP_DEVICE_H
#define NODALYS_DUAL_RAIL_CHARGE_PUMP_DEVICE_H

#include "devices/device.h"
#include "devices/integration.h"
#include "nodalys/charge_pump_types.h"
#include <complex>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   DualRailChargePumpDevice
 * @brief   Six-terminal single-converter dual-rail charge pump (`VDD`, `GND`, `CAP_P`, `CAP_N`, `VOUT_NEG`,
 *          `VOUT_POS`).
 * @details In `FAST_AVERAGED` mode, models both rails (`VOUT_NEG ≈ -VDD` and `VOUT_POS ≈ 2*VDD - 2*Vd`) with a
 *          symmetric coupled `2x2` output resistance matrix (`R_cross = CrossCouplingFactor * OutputResistance`),
 *          smooth per-rail current limiting, a single quiescent draw `Iq`, and exact power-conserving current
 *          reflection onto `VDD`. In `SWITCHED` mode, runs a shared two-phase oscillator driving the inverter
 *          switches plus an internal positive multiplier (`BoostCapacitance` between `CAP_P` and the internal boost
 *          node, rectified onto `VOUT_POS` by two smooth diodes).
 */
class DualRailChargePumpDevice : public Device, public FrequencyDevice, public TransientDevice, public NonlinearDevice {
public:
    DualRailChargePumpDevice(int vdd_node,
                             int gnd_node,
                             int cap_p_node,
                             int cap_n_node,
                             int vout_neg_node,
                             int vout_pos_node,
                             int boost_node,
                             const DualRailChargePumpParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    void StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const override;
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
    bool Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const override;

    [[nodiscard]] DeviceRoles GetRoles() override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_VddNode;
    int m_GndNode;
    int m_CapPNode;
    int m_CapNNode;
    int m_VoutNegNode;
    int m_VoutPosNode;
    /// Internal node between the positive multiplier flying capacitor and rectifier diodes (`-1` in `FAST_AVERAGED`).
    int m_BoostNode;
    DualRailChargePumpParameters m_Params;
    double m_HalfPeriod = 0.0;
    double m_SwitchConductance = 0.0;
    bool m_HasAcceptedStart = false;
    bool m_LastWasTransient = false;
    int m_SavedPhase = 0;
    int m_PendingPhase = 0;
    ChargeHistory m_BoostHistory;
    ChargeHistory m_SavedBoostHistory;
    double m_BoostCapConductance = 0.0;
    double m_BoostCapEquivalent = 0.0;

    [[nodiscard]] int ActivePhase() const;
    [[nodiscard]] double SwitchedCurrent(int terminal, const std::vector<double> &x, int phase) const;
    [[nodiscard]] std::complex<double> AcSwitchedCurrent(int terminal,
                                                         const std::vector<double> &x_dc,
                                                         const std::vector<std::complex<double>> &x_ac,
                                                         double omega) const;
    void StampAveraged(MnaSystem &sys, const std::vector<double> &x) const;
    void StampSwitched(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time, int phase);
};

} // namespace Nodalys

#endif // NODALYS_DUAL_RAIL_CHARGE_PUMP_DEVICE_H
