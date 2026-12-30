/**
 * @file    dual_rail_charge_pump_device.cpp
 * @brief   Six-terminal single-converter dual-rail DC-DC charge pump with `FAST_AVERAGED` and `SWITCHED` modes.
 */

#include "devices/power/dual_rail_charge_pump_device.h"

#include "devices/power/charge_pump_math.h"
#include "devices/semiconductor_math.h"
#include "devices/stamp_helpers.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>

namespace Nodalys {

namespace {

/// Currents and analytic `3x3` Jacobian for `(VDD, VOUT_NEG, VOUT_POS)` relative to `GND`.
struct DualRailAveragedPoint {
    std::array<double, 3> Currents{};
    std::array<std::array<double, 3>, 3> Jacobian{};
};

/// Targets and derivatives with respect to `VDD` for the negative and positive rails.
struct DualRailTargets {
    double Gate = 0.0;
    double DGate = 0.0;
    double NegTarget = 0.0;
    double DNegTarget = 0.0;
    double PosTarget = 0.0;
    double DPosTarget = 0.0;
};

/// Limited coupled rail currents and their partial derivatives with respect to `(VDD, VOUT_NEG, VOUT_POS)`.
struct CoupledRailCurrents {
    double NegErr = 0.0;
    double PosErr = 0.0;
    double NegCurrent = 0.0;
    double PosCurrent = 0.0;
    std::array<double, 3> DNeg{};
    std::array<double, 3> DPos{};
};

DualRailTargets EvaluateDualRailTargets(const double v_dd, const double diode_drop) {
    const double gate = v_dd > 0.0 ? std::tanh(v_dd / VDD_GATE_KNEE_VOLTS) : 0.0;
    const double d_gate = v_dd > 0.0 ? (1.0 - gate * gate) / VDD_GATE_KNEE_VOLTS : 0.0;
    const SmoothValue pos_base = EvaluateSmoothMax(2.0 * v_dd - 2.0 * diode_drop, 0.0, VOLTAGE_SMOOTH_WIDTH);
    return {
        .Gate = gate,
        .DGate = d_gate,
        .NegTarget = -gate * v_dd,
        .DNegTarget = -(d_gate * v_dd + gate),
        .PosTarget = gate * pos_base.Value,
        .DPosTarget = d_gate * pos_base.Value + gate * 2.0 * pos_base.Derivative,
    };
}

CoupledRailCurrents EvaluateCoupledRailCurrents(const DualRailTargets &t,
                                                const double v_neg,
                                                const double v_pos,
                                                const DualRailChargePumpParameters &params) {
    const double v_neg_err = v_neg - t.NegTarget;
    const double v_pos_err = t.PosTarget - v_pos;
    const double r_out = params.OutputResistance;
    const double r_cross = params.CrossCouplingFactor * r_out;
    const double det = r_out * r_out - r_cross * r_cross;
    const double g_self = r_out / det;
    const double g_cross = -r_cross / det;

    // Symmetric coupled output impedance Z = [[R_out, R_cross], [R_cross, R_out]] inverted directly
    const SmoothValue i_neg = EvaluateOutputLimit(g_self * v_neg_err + g_cross * v_pos_err, params.MaxOutputCurrent);
    const SmoothValue i_pos = EvaluateOutputLimit(g_self * v_pos_err + g_cross * v_neg_err, params.MaxOutputCurrent);
    return {
        .NegErr = v_neg_err,
        .PosErr = v_pos_err,
        .NegCurrent = i_neg.Value,
        .PosCurrent = i_pos.Value,
        .DNeg = {i_neg.Derivative * (-g_self * t.DNegTarget + g_cross * t.DPosTarget),
                 i_neg.Derivative * g_self,
                 i_neg.Derivative * (-g_cross)},
        .DPos = {i_pos.Derivative * (g_self * t.DPosTarget - g_cross * t.DNegTarget),
                 i_pos.Derivative * g_cross,
                 i_pos.Derivative * (-g_self)},
    };
}

DualRailAveragedPoint EvaluateDualRailAveraged(const double v_dd,
                                               const double v_neg,
                                               const double v_pos,
                                               const DualRailChargePumpParameters &params) {
    const DualRailTargets t = EvaluateDualRailTargets(v_dd, params.DiodeDrop);
    const CoupledRailCurrents rails = EvaluateCoupledRailCurrents(t, v_neg, v_pos, params);
    const SupplyPoint iq = EvaluateSupplyCurrent(v_dd, params.QuiescentCurrent);
    const SmoothValue ref_neg = EvaluateSmoothMax(rails.NegCurrent, 0.0, CURRENT_SMOOTH_WIDTH);
    const SmoothValue ref_pos = EvaluateSmoothMax(rails.PosCurrent, 0.0, CURRENT_SMOOTH_WIDTH);
    const double ref_total = ref_neg.Value + 2.0 * ref_pos.Value;

    return {
        .Currents = {iq.Current + t.Gate * ref_total,
                     rails.NegCurrent + OUTPUT_LEAK_CONDUCTANCE * rails.NegErr,
                     -rails.PosCurrent - OUTPUT_LEAK_CONDUCTANCE * rails.PosErr},
        .Jacobian = {{{iq.Conductance + t.DGate * ref_total
                           + t.Gate * (ref_neg.Derivative * rails.DNeg[0] + 2.0 * ref_pos.Derivative * rails.DPos[0]),
                       t.Gate * (ref_neg.Derivative * rails.DNeg[1] + 2.0 * ref_pos.Derivative * rails.DPos[1]),
                       t.Gate * (ref_neg.Derivative * rails.DNeg[2] + 2.0 * ref_pos.Derivative * rails.DPos[2])},
                      {rails.DNeg[0] - OUTPUT_LEAK_CONDUCTANCE * t.DNegTarget,
                       rails.DNeg[1] + OUTPUT_LEAK_CONDUCTANCE,
                       rails.DNeg[2]},
                      {-rails.DPos[0] - OUTPUT_LEAK_CONDUCTANCE * t.DPosTarget,
                       -rails.DPos[1],
                       -rails.DPos[2] + OUTPUT_LEAK_CONDUCTANCE}}},
    };
}

template <typename T>
T SelectDualRailCurrent(const int terminal,
                        const T i_vdd,
                        const T i_cap_p,
                        const T i_cap_n,
                        const T i_vneg,
                        const T i_vpos) {
    switch (terminal) {
    case 0:
        return i_vdd;
    case 1:
        return -(i_vdd + i_cap_p + i_cap_n + i_vneg + i_vpos);
    case 2:
        return i_cap_p;
    case 3:
        return i_cap_n;
    case 4:
        return i_vneg;
    case 5:
        return i_vpos;
    default:
        return T{0};
    }
}

bool LimitRailJump(std::vector<double> &x_new,
                   const std::vector<double> &x_old,
                   const int rail_node,
                   const int gnd_node,
                   const double target,
                   const double margin) {
    if (rail_node < 0) {
        return false;
    }
    const double v_old = BranchVoltage(x_old, rail_node, gnd_node);
    const double v_new = BranchVoltage(x_new, rail_node, gnd_node);
    const double delta = v_new - v_old;
    if (std::abs(delta) <= margin) {
        return false;
    }
    const bool overshot_high = v_old <= target && v_new > target + margin;
    const bool overshot_low = v_old >= target && v_new < target - margin;
    if (!overshot_high && !overshot_low) {
        return false;
    }
    const double alpha = std::clamp((target - v_old) / delta, 1.0e-4, 1.0);
    const auto idx = static_cast<std::size_t>(rail_node);
    x_new[idx] = x_old[idx] + alpha * (x_new[idx] - x_old[idx]);
    return true;
}

} // namespace

/**
 * @brief   Constructs a six-terminal single-converter dual-rail DC-DC charge pump device.
 * @param[in] vdd_node       Positive supply input MNA unknown (`-1` for ground).
 * @param[in] gnd_node       Ground reference MNA unknown (`-1` for ground).
 * @param[in] cap_p_node     Flying capacitor positive terminal MNA unknown (`-1` for ground).
 * @param[in] cap_n_node     Flying capacitor negative terminal MNA unknown (`-1` for ground).
 * @param[in] vout_neg_node  Negative inverted output MNA unknown (`-1` for ground).
 * @param[in] vout_pos_node  Positive doubled output MNA unknown (`-1` for ground).
 * @param[in] boost_node     Internal positive multiplier node MNA unknown (`-1` in `FAST_AVERAGED` mode).
 * @param[in] params         Validated dual-rail charge pump parameters.
 */
DualRailChargePumpDevice::DualRailChargePumpDevice(const int vdd_node,
                                                   const int gnd_node,
                                                   const int cap_p_node,
                                                   const int cap_n_node,
                                                   const int vout_neg_node,
                                                   const int vout_pos_node,
                                                   const int boost_node,
                                                   const DualRailChargePumpParameters &params)
    : m_VddNode(vdd_node), m_GndNode(gnd_node), m_CapPNode(cap_p_node), m_CapNNode(cap_n_node),
      m_VoutNegNode(vout_neg_node), m_VoutPosNode(vout_pos_node), m_BoostNode(boost_node), m_Params(params),
      m_HalfPeriod(0.5 / params.SwitchingFrequencyHz), m_SwitchConductance(1.0 / params.SwitchResistance) {
}

void DualRailChargePumpDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    if (time.IsTransientStart && !time.IsTransient) {
        ResetTransientState();
    }
    m_LastWasTransient = time.IsTransient;

    if (m_Params.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED) {
        StampAveraged(sys, x);
        return;
    }

    if (!time.IsTransient) {
        m_PendingPhase = 0;
    } else if (time.HoldDiscreteState) {
        m_PendingPhase = m_SavedPhase;
    } else {
        m_PendingPhase = static_cast<int>(std::floor(time.Time / m_HalfPeriod + PHASE_EPSILON)) & 1;
    }

    StampSwitched(sys, x, time, m_PendingPhase);
}

void DualRailChargePumpDevice::StampAc(MnaSystem &reactive, const std::vector<double> & /*x_dc*/) const {
    if (m_Params.SimulationMode == ChargePumpSimulationMode::SWITCHED && m_BoostNode >= 0) {
        StampConductance(reactive, m_CapPNode, m_BoostNode, m_Params.BoostCapacitance);
    }
}

double DualRailChargePumpDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    if (m_Params.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED) {
        const DualRailAveragedPoint pt = EvaluateDualRailAveraged(BranchVoltage(x, m_VddNode, m_GndNode),
                                                                  BranchVoltage(x, m_VoutNegNode, m_GndNode),
                                                                  BranchVoltage(x, m_VoutPosNode, m_GndNode),
                                                                  m_Params);
        const double i_cap_p = AVERAGED_CAP_BLEED * BranchVoltage(x, m_CapPNode, m_GndNode);
        const double i_cap_n = AVERAGED_CAP_BLEED * BranchVoltage(x, m_CapNNode, m_GndNode);
        return SelectDualRailCurrent(terminal, pt.Currents[0], i_cap_p, i_cap_n, pt.Currents[1], pt.Currents[2]);
    }
    return SwitchedCurrent(terminal, x, ActivePhase());
}

std::complex<double> DualRailChargePumpDevice::AcTerminalCurrent(const int terminal,
                                                                 const std::vector<double> &x_dc,
                                                                 const std::vector<std::complex<double>> &x_ac,
                                                                 const double omega) const {
    if (m_Params.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED) {
        const DualRailAveragedPoint pt = EvaluateDualRailAveraged(BranchVoltage(x_dc, m_VddNode, m_GndNode),
                                                                  BranchVoltage(x_dc, m_VoutNegNode, m_GndNode),
                                                                  BranchVoltage(x_dc, m_VoutPosNode, m_GndNode),
                                                                  m_Params);
        const std::array<std::complex<double>, 3> v_ac = {AcBranchVoltage(x_ac, m_VddNode, m_GndNode),
                                                          AcBranchVoltage(x_ac, m_VoutNegNode, m_GndNode),
                                                          AcBranchVoltage(x_ac, m_VoutPosNode, m_GndNode)};
        std::array<std::complex<double>, 3> i_ac{};
        for (std::size_t row = 0; row < 3; ++row) {
            i_ac[row] = pt.Jacobian[row][0] * v_ac[0] + pt.Jacobian[row][1] * v_ac[1] + pt.Jacobian[row][2] * v_ac[2];
        }
        const std::complex<double> i_cap_p = AVERAGED_CAP_BLEED * AcBranchVoltage(x_ac, m_CapPNode, m_GndNode);
        const std::complex<double> i_cap_n = AVERAGED_CAP_BLEED * AcBranchVoltage(x_ac, m_CapNNode, m_GndNode);
        return SelectDualRailCurrent(terminal, i_ac[0], i_cap_p, i_cap_n, i_ac[1], i_ac[2]);
    }
    return AcSwitchedCurrent(terminal, x_dc, x_ac, omega);
}

bool DualRailChargePumpDevice::SupportsPoleZero() const {
    return m_Params.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED;
}

void DualRailChargePumpDevice::StampFrequencyDelta(const ComplexStamper & /*stamper*/, const double /*omega*/) const {
}

void DualRailChargePumpDevice::ResetTransientState() {
    m_HasAcceptedStart = false;
    m_LastWasTransient = false;
    m_SavedPhase = 0;
    m_PendingPhase = 0;
    m_BoostHistory = {};
    m_SavedBoostHistory = {};
    m_BoostCapConductance = 0.0;
    m_BoostCapEquivalent = 0.0;
}

void DualRailChargePumpDevice::AcceptStep(const std::vector<double> &x) {
    m_HasAcceptedStart = true;
    m_SavedPhase = m_PendingPhase;
    if (m_LastWasTransient && m_BoostNode >= 0) {
        const double v_boost = BranchVoltage(x, m_CapPNode, m_BoostNode);
        const double i_boost = m_BoostCapConductance * v_boost + m_BoostCapEquivalent;
        m_BoostHistory = AdvanceHistory(m_BoostHistory, m_Params.BoostCapacitance * v_boost, i_boost);
        m_SavedBoostHistory = m_BoostHistory;
    }
}

void DualRailChargePumpDevice::RejectStep() {
    m_PendingPhase = m_SavedPhase;
    m_BoostHistory = m_SavedBoostHistory;
}

bool DualRailChargePumpDevice::HasSwitched() const {
    return m_HasAcceptedStart && m_PendingPhase != m_SavedPhase;
}

double DualRailChargePumpDevice::NextBreakpoint(const double time) const {
    if (m_Params.SimulationMode != ChargePumpSimulationMode::SWITCHED) {
        return std::numeric_limits<double>::infinity();
    }
    return (std::floor(time / m_HalfPeriod + PHASE_EPSILON) + 1.0) * m_HalfPeriod;
}

bool DualRailChargePumpDevice::SupportsHarmonicBalance() const {
    return m_Params.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED;
}

/**
 * @brief   Prevents Newton steps from overshooting across the linear regulation band into `tanh` saturation.
 * @param[in,out] x_new  Candidate MNA solution vector of the current iteration.
 * @param[in]     x_old  Previous Newton iterate vector.
 * @return  True when either output rail step was pulled back onto its regulation target.
 */
bool DualRailChargePumpDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    if (m_Params.SimulationMode != ChargePumpSimulationMode::FAST_AVERAGED) {
        return false;
    }
    const double v_dd_old = BranchVoltage(x_old, m_VddNode, m_GndNode);
    const double v_dd_new = BranchVoltage(x_new, m_VddNode, m_GndNode);
    const double v_dd_ref = std::max(v_dd_old, v_dd_new);
    if (v_dd_ref <= 0.0) {
        return false;
    }
    const DualRailTargets targets = EvaluateDualRailTargets(v_dd_ref, m_Params.DiodeDrop);
    const double margin =
        std::max(0.01, 0.5 * POSITIVE_LINEAR_FRACTION * m_Params.MaxOutputCurrent * m_Params.OutputResistance);
    const bool limited_neg = LimitRailJump(x_new, x_old, m_VoutNegNode, m_GndNode, targets.NegTarget, margin);
    const bool limited_pos = LimitRailJump(x_new, x_old, m_VoutPosNode, m_GndNode, targets.PosTarget, margin);
    return limited_neg || limited_pos;
}

DeviceRoles DualRailChargePumpDevice::GetRoles() {
    return {
        .Frequency = this,
        .Nonlinear = this,
        .Transient = (m_Params.SimulationMode == ChargePumpSimulationMode::SWITCHED) ? this : nullptr,
    };
}

std::unique_ptr<Device> DualRailChargePumpDevice::Clone() const {
    return std::make_unique<DualRailChargePumpDevice>(*this);
}

int DualRailChargePumpDevice::ActivePhase() const {
    return m_LastWasTransient ? m_PendingPhase : 0;
}

double
DualRailChargePumpDevice::SwitchedCurrent(const int terminal, const std::vector<double> &x, const int phase) const {
    const double i_q = EvaluateSupplyCurrent(BranchVoltage(x, m_VddNode, m_GndNode), m_Params.QuiescentCurrent).Current;
    const double g_on_p0 = phase == 0 ? m_SwitchConductance : SWITCH_OFF_CONDUCTANCE;
    const double g_on_p1 = phase == 0 ? SWITCH_OFF_CONDUCTANCE : m_SwitchConductance;
    const double i_capp_vdd = g_on_p0 * BranchVoltage(x, m_VddNode, m_CapPNode);
    const double i_capp_gnd = g_on_p1 * BranchVoltage(x, m_CapPNode, m_GndNode);
    const double i_capn_gnd = g_on_p0 * BranchVoltage(x, m_CapNNode, m_GndNode);
    const double i_capn_vneg = g_on_p1 * BranchVoltage(x, m_CapNNode, m_VoutNegNode);
    const double i_d1 =
        EvaluateRectifierDiode(BranchVoltage(x, m_VddNode, m_BoostNode), m_Params.DiodeDrop, m_SwitchConductance)
            .Current;
    const double i_d2 =
        EvaluateRectifierDiode(BranchVoltage(x, m_BoostNode, m_VoutPosNode), m_Params.DiodeDrop, m_SwitchConductance)
            .Current;
    const double i_cboost = m_BoostCapConductance * BranchVoltage(x, m_CapPNode, m_BoostNode) + m_BoostCapEquivalent;
    const double i_vneg = -i_capn_vneg + SWITCH_OFF_CONDUCTANCE * BranchVoltage(x, m_VoutNegNode, m_GndNode);
    const double i_vpos = -i_d2 + SWITCH_OFF_CONDUCTANCE * BranchVoltage(x, m_VoutPosNode, m_GndNode);
    return SelectDualRailCurrent(terminal,
                                 i_q + i_capp_vdd + i_d1,
                                 -i_capp_vdd + i_capp_gnd + i_cboost,
                                 i_capn_gnd + i_capn_vneg,
                                 i_vneg,
                                 i_vpos);
}

std::complex<double> DualRailChargePumpDevice::AcSwitchedCurrent(const int terminal,
                                                                 const std::vector<double> &x_dc,
                                                                 const std::vector<std::complex<double>> &x_ac,
                                                                 const double omega) const {
    const double g_q =
        EvaluateSupplyCurrent(BranchVoltage(x_dc, m_VddNode, m_GndNode), m_Params.QuiescentCurrent).Conductance;
    const double g_d1 =
        EvaluateRectifierDiode(BranchVoltage(x_dc, m_VddNode, m_BoostNode), m_Params.DiodeDrop, m_SwitchConductance)
            .Conductance;
    const double g_d2 =
        EvaluateRectifierDiode(BranchVoltage(x_dc, m_BoostNode, m_VoutPosNode), m_Params.DiodeDrop, m_SwitchConductance)
            .Conductance;
    const std::complex<double> i_q = g_q * AcBranchVoltage(x_ac, m_VddNode, m_GndNode);
    const std::complex<double> i_capp_vdd = m_SwitchConductance * AcBranchVoltage(x_ac, m_VddNode, m_CapPNode);
    const std::complex<double> i_capp_gnd = SWITCH_OFF_CONDUCTANCE * AcBranchVoltage(x_ac, m_CapPNode, m_GndNode);
    const std::complex<double> i_capn_gnd = m_SwitchConductance * AcBranchVoltage(x_ac, m_CapNNode, m_GndNode);
    const std::complex<double> i_capn_vneg = SWITCH_OFF_CONDUCTANCE * AcBranchVoltage(x_ac, m_CapNNode, m_VoutNegNode);
    const std::complex<double> i_d1 = g_d1 * AcBranchVoltage(x_ac, m_VddNode, m_BoostNode);
    const std::complex<double> i_d2 = g_d2 * AcBranchVoltage(x_ac, m_BoostNode, m_VoutPosNode);
    const std::complex<double> i_cboost =
        std::complex<double>(0.0, omega * m_Params.BoostCapacitance) * AcBranchVoltage(x_ac, m_CapPNode, m_BoostNode);
    const std::complex<double> i_vneg =
        -i_capn_vneg + SWITCH_OFF_CONDUCTANCE * AcBranchVoltage(x_ac, m_VoutNegNode, m_GndNode);
    const std::complex<double> i_vpos =
        -i_d2 + SWITCH_OFF_CONDUCTANCE * AcBranchVoltage(x_ac, m_VoutPosNode, m_GndNode);
    return SelectDualRailCurrent(terminal,
                                 i_q + i_capp_vdd + i_d1,
                                 -i_capp_vdd + i_capp_gnd + i_cboost,
                                 i_capn_gnd + i_capn_vneg,
                                 i_vneg,
                                 i_vpos);
}

void DualRailChargePumpDevice::StampAveraged(MnaSystem &sys, const std::vector<double> &x) const {
    const std::array<int, 3> nodes = {m_VddNode, m_VoutNegNode, m_VoutPosNode};
    const std::array<double, 3> voltages = {BranchVoltage(x, m_VddNode, m_GndNode),
                                            BranchVoltage(x, m_VoutNegNode, m_GndNode),
                                            BranchVoltage(x, m_VoutPosNode, m_GndNode)};
    const DualRailAveragedPoint pt = EvaluateDualRailAveraged(voltages[0], voltages[1], voltages[2], m_Params);

    for (std::size_t row = 0; row < nodes.size(); ++row) {
        double i_eq = pt.Currents[row];
        for (std::size_t col = 0; col < nodes.size(); ++col) {
            const double gm = pt.Jacobian[row][col];
            StampTransconductance(sys, nodes[row], m_GndNode, nodes[col], m_GndNode, gm);
            i_eq -= gm * voltages[col];
        }
        StampCurrentSource(sys, nodes[row], m_GndNode, i_eq);
    }
    StampConductance(sys, m_CapPNode, m_GndNode, AVERAGED_CAP_BLEED);
    StampConductance(sys, m_CapNNode, m_GndNode, AVERAGED_CAP_BLEED);
}

void DualRailChargePumpDevice::StampSwitched(MnaSystem &sys,
                                             const std::vector<double> &x,
                                             const TimeContext &time,
                                             const int phase) {
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    const SupplyPoint iq = EvaluateSupplyCurrent(v_dd, m_Params.QuiescentCurrent);
    if (iq.Conductance > 0.0 || iq.Current > 0.0) {
        StampNortonBranch(sys, m_VddNode, m_GndNode, iq.Conductance, iq.Current, v_dd);
    }

    const double g_on_p0 = phase == 0 ? m_SwitchConductance : SWITCH_OFF_CONDUCTANCE;
    const double g_on_p1 = phase == 0 ? SWITCH_OFF_CONDUCTANCE : m_SwitchConductance;
    StampConductance(sys, m_CapPNode, m_VddNode, g_on_p0);
    StampConductance(sys, m_CapNNode, m_GndNode, g_on_p0);
    StampConductance(sys, m_CapPNode, m_GndNode, g_on_p1);
    StampConductance(sys, m_CapNNode, m_VoutNegNode, g_on_p1);

    const double v_d1 = BranchVoltage(x, m_VddNode, m_BoostNode);
    const DiodePoint d1 = EvaluateRectifierDiode(v_d1, m_Params.DiodeDrop, m_SwitchConductance);
    StampNortonBranch(sys, m_VddNode, m_BoostNode, d1.Conductance, d1.Current, v_d1);

    const double v_d2 = BranchVoltage(x, m_BoostNode, m_VoutPosNode);
    const DiodePoint d2 = EvaluateRectifierDiode(v_d2, m_Params.DiodeDrop, m_SwitchConductance);
    StampNortonBranch(sys, m_BoostNode, m_VoutPosNode, d2.Conductance, d2.Current, v_d2);

    m_BoostCapConductance = 0.0;
    m_BoostCapEquivalent = 0.0;
    if (time.IsTransient) {
        const double v_boost = BranchVoltage(x, m_CapPNode, m_BoostNode);
        const ChargeCompanion cap =
            ChargeModel(m_Params.BoostCapacitance, m_Params.BoostCapacitance * v_boost, v_boost, m_BoostHistory, time);
        m_BoostCapConductance = cap.Conductance;
        m_BoostCapEquivalent = cap.EquivalentCurrent;
        StampConductance(sys, m_CapPNode, m_BoostNode, cap.Conductance);
        StampCurrentSource(sys, m_CapPNode, m_BoostNode, cap.EquivalentCurrent);
    }

    StampConductance(sys, m_VoutNegNode, m_GndNode, SWITCH_OFF_CONDUCTANCE);
    StampConductance(sys, m_VoutPosNode, m_GndNode, SWITCH_OFF_CONDUCTANCE);
}

} // namespace Nodalys
