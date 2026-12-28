/**
 * @file    charge_pump_device.cpp
 * @brief   DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044) device with `FAST_AVERAGED` and `SWITCHED` modes.
 */

#include "devices/power/charge_pump_device.h"

#include "devices/semiconductor_math.h"
#include "devices/stamp_helpers.h"
#include <cmath>
#include <complex>
#include <limits>

namespace Nodalys {

namespace {

/// Smooth turn-on knee voltage keeping output and supply currents zero when `VDD <= 0`.
constexpr double VDD_GATE_KNEE_VOLTS = 0.2;
/// Transition width of the softplus smooth-max used in the doubler target and rectifier diodes.
constexpr double VOLTAGE_SMOOTH_WIDTH = 0.02;
/// Transition width of the softplus smooth-max used when reflecting positive load current onto `VDD`.
constexpr double CURRENT_SMOOTH_WIDTH = 1.0e-4;
/// Upper linear fraction of `MaxOutputCurrent` before smooth saturation begins.
constexpr double POSITIVE_LINEAR_FRACTION = 0.90;
/// Lower linear fraction of `MaxOutputCurrent` before smooth reverse saturation begins.
constexpr double NEGATIVE_LINEAR_FRACTION = 0.05;
/// Tiny leak conductance across the averaged output stage to keep the Jacobian nonsingular at deep saturation.
constexpr double OUTPUT_LEAK_CONDUCTANCE = 1.0e-9;
/// High-impedance bleed from unused flying-capacitor pins to `GND` in `FAST_AVERAGED` mode.
constexpr double AVERAGED_CAP_BLEED = 1.0e-6;
/// Off-state switch conductance and unloaded `VOUT` bleed in `SWITCHED` mode.
constexpr double SWITCH_OFF_CONDUCTANCE = 1.0e-7;
/// Softplus clamping threshold preventing exponential overflow.
constexpr double SOFTPLUS_CLAMP = 40.0;
/// Relative tolerance for snapping breakpoint phase computation across floating-point rounding.
constexpr double PHASE_EPSILON = 1.0e-9;

struct SmoothValue {
    double Value = 0.0;
    double Derivative = 0.0;
};

struct SupplyPoint {
    double Current = 0.0;
    double Conductance = 0.0;
};

struct AveragedPoint {
    double IVdd = 0.0;
    double DVddDVdd = 0.0;
    double DVddDVout = 0.0;
    double IVout = 0.0;
    double DVoutDVdd = 0.0;
    double DVoutDVout = 0.0;
};

struct DiodePoint {
    double Current = 0.0;
    double Conductance = 0.0;
};

SmoothValue EvaluateSmoothMax(const double x, const double floor_value, const double width) {
    const double scaled = (x - floor_value) / width;
    if (scaled > SOFTPLUS_CLAMP) {
        return {.Value = x, .Derivative = 1.0};
    }
    if (scaled < -SOFTPLUS_CLAMP) {
        return {.Value = floor_value, .Derivative = 0.0};
    }
    const double exp_term = std::exp(scaled);
    return {.Value = floor_value + width * std::log1p(exp_term), .Derivative = exp_term / (1.0 + exp_term)};
}

SupplyPoint EvaluateSupplyCurrent(const double v_dd, const double quiescent_current) {
    if (v_dd <= 0.0 || quiescent_current <= 0.0) {
        return {};
    }
    const double t = std::tanh(v_dd / VDD_GATE_KNEE_VOLTS);
    return {
        .Current = quiescent_current * t,
        .Conductance = quiescent_current * (1.0 - t * t) / VDD_GATE_KNEE_VOLTS,
    };
}

SmoothValue EvaluateOutputLimit(const double i_raw, const double max_current) {
    const double pos_knee = POSITIVE_LINEAR_FRACTION * max_current;
    const double pos_width = (1.0 - POSITIVE_LINEAR_FRACTION) * max_current;
    if (i_raw > pos_knee) {
        const double t = std::tanh((i_raw - pos_knee) / pos_width);
        return {.Value = pos_knee + pos_width * t, .Derivative = 1.0 - t * t};
    }
    const double neg_knee = -NEGATIVE_LINEAR_FRACTION * max_current;
    const double neg_width = NEGATIVE_LINEAR_FRACTION * max_current;
    if (i_raw < neg_knee) {
        const double t = std::tanh((i_raw - neg_knee) / neg_width);
        return {.Value = neg_knee + neg_width * t, .Derivative = 1.0 - t * t};
    }
    return {.Value = i_raw, .Derivative = 1.0};
}

AveragedPoint EvaluateAveraged(const double v_dd, const double v_out, const ChargePumpParameters &params) {
    const bool is_doubler = params.Topology == ChargePumpTopology::DOUBLER;
    const double s_out = is_doubler ? 1.0 : -1.0;
    const double gain_factor = is_doubler ? 2.0 : 1.0;
    const double g_out = 1.0 / params.OutputResistance;

    const double gate = v_dd > 0.0 ? std::tanh(v_dd / VDD_GATE_KNEE_VOLTS) : 0.0;
    const double d_gate = v_dd > 0.0 ? (1.0 - gate * gate) / VDD_GATE_KNEE_VOLTS : 0.0;

    double v_target = 0.0;
    double d_target = 0.0;
    if (is_doubler) {
        const SmoothValue base = EvaluateSmoothMax(2.0 * v_dd - 2.0 * params.DiodeDrop, 0.0, VOLTAGE_SMOOTH_WIDTH);
        v_target = gate * base.Value;
        d_target = d_gate * base.Value + gate * 2.0 * base.Derivative;
    } else {
        v_target = -gate * v_dd;
        d_target = -(d_gate * v_dd + gate);
    }

    const double i_raw = s_out * (v_target - v_out) * g_out;
    const SmoothValue i_lim = EvaluateOutputLimit(i_raw, params.MaxOutputCurrent);
    const double d_vout_dvout = i_lim.Derivative * g_out + OUTPUT_LEAK_CONDUCTANCE;
    const double i_vout = -s_out * i_lim.Value + OUTPUT_LEAK_CONDUCTANCE * (v_out - v_target);

    const SupplyPoint iq = EvaluateSupplyCurrent(v_dd, params.QuiescentCurrent);
    const SmoothValue i_ref = EvaluateSmoothMax(i_lim.Value, 0.0, CURRENT_SMOOTH_WIDTH);
    const double d_iref_dvout = i_ref.Derivative * i_lim.Derivative * (-s_out * g_out);
    const double d_iref_dvdd = -d_iref_dvout * d_target;

    return {
        .IVdd = iq.Current + gain_factor * gate * i_ref.Value,
        .DVddDVdd = iq.Conductance + gain_factor * (d_gate * i_ref.Value + gate * d_iref_dvdd),
        .DVddDVout = gain_factor * gate * d_iref_dvout,
        .IVout = i_vout,
        .DVoutDVdd = -d_vout_dvout * d_target,
        .DVoutDVout = d_vout_dvout,
    };
}

DiodePoint EvaluateRectifierDiode(const double v_diode, const double diode_drop, const double g_on) {
    const SmoothValue excess = EvaluateSmoothMax(v_diode - diode_drop, 0.0, VOLTAGE_SMOOTH_WIDTH);
    return {
        .Current = excess.Value * g_on + SWITCH_OFF_CONDUCTANCE * v_diode,
        .Conductance = excess.Derivative * g_on + SWITCH_OFF_CONDUCTANCE,
    };
}

template <typename T>
T SelectChargePumpCurrent(const int terminal, const T i_vdd, const T i_cap_p, const T i_cap_n, const T i_vout) {
    switch (terminal) {
    case 0:
        return i_vdd;
    case 1:
        return -(i_vdd + i_cap_p + i_cap_n + i_vout);
    case 2:
        return i_cap_p;
    case 3:
        return i_cap_n;
    case 4:
        return i_vout;
    default:
        return T{0};
    }
}

void StampTransconductance(MnaSystem &sys,
                           const int out_pos,
                           const int out_neg,
                           const int ctrl_pos,
                           const int ctrl_neg,
                           const double gm) {
    if (gm == 0.0) {
        return;
    }
    sys.AddA(out_pos, ctrl_pos, gm);
    sys.AddA(out_pos, ctrl_neg, -gm);
    sys.AddA(out_neg, ctrl_pos, -gm);
    sys.AddA(out_neg, ctrl_neg, gm);
}

void StampControlledBranch(MnaSystem &sys,
                           const int branch_node,
                           const int other_ctrl_node,
                           const int gnd_node,
                           const double self_g,
                           const double cross_gm,
                           const double current,
                           const double v_self,
                           const double v_other) {
    StampConductance(sys, branch_node, gnd_node, self_g);
    StampTransconductance(sys, branch_node, gnd_node, other_ctrl_node, gnd_node, cross_gm);
    const double i_eq = current - self_g * v_self - cross_gm * v_other;
    StampCurrentSource(sys, branch_node, gnd_node, i_eq);
}

} // namespace

/**
 * @brief   Constructs a five-terminal DC-DC charge pump device.
 * @param[in] vdd_node    Positive supply input MNA unknown (`-1` for ground).
 * @param[in] gnd_node    Ground reference MNA unknown (`-1` for ground).
 * @param[in] cap_p_node  Flying capacitor positive terminal MNA unknown (`-1` for ground).
 * @param[in] cap_n_node  Flying capacitor negative terminal MNA unknown (`-1` for ground).
 * @param[in] vout_node   Doubled or inverted output MNA unknown (`-1` for ground).
 * @param[in] params      Validated charge pump parameters.
 */
ChargePumpDevice::ChargePumpDevice(const int vdd_node,
                                   const int gnd_node,
                                   const int cap_p_node,
                                   const int cap_n_node,
                                   const int vout_node,
                                   const ChargePumpParameters &params)
    : m_VddNode(vdd_node), m_GndNode(gnd_node), m_CapPNode(cap_p_node), m_CapNNode(cap_n_node), m_VoutNode(vout_node),
      m_Params(params), m_HalfPeriod(0.5 / params.SwitchingFrequencyHz),
      m_SwitchConductance(1.0 / params.SwitchResistance) {
}

void ChargePumpDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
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

    if (m_Params.Topology == ChargePumpTopology::DOUBLER) {
        StampSwitchedDoubler(sys, x, m_PendingPhase);
    } else {
        StampSwitchedInverter(sys, x, m_PendingPhase);
    }
}

double ChargePumpDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    if (m_Params.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED) {
        const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
        const double v_out = BranchVoltage(x, m_VoutNode, m_GndNode);
        const AveragedPoint pt = EvaluateAveraged(v_dd, v_out, m_Params);
        const double i_cap_p = AVERAGED_CAP_BLEED * BranchVoltage(x, m_CapPNode, m_GndNode);
        const double i_cap_n = AVERAGED_CAP_BLEED * BranchVoltage(x, m_CapNNode, m_GndNode);
        return SelectChargePumpCurrent(terminal, pt.IVdd, i_cap_p, i_cap_n, pt.IVout);
    }
    const int phase = ActivePhase();
    return (m_Params.Topology == ChargePumpTopology::DOUBLER) ? SwitchedDoublerCurrent(terminal, x, phase)
                                                              : SwitchedInverterCurrent(terminal, x, phase);
}

std::complex<double> ChargePumpDevice::AcTerminalCurrent(const int terminal,
                                                         const std::vector<double> &x_dc,
                                                         const std::vector<std::complex<double>> &x_ac,
                                                         const double /*omega*/) const {
    if (m_Params.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED) {
        const std::complex<double> v_dd_ac = AcBranchVoltage(x_ac, m_VddNode, m_GndNode);
        const std::complex<double> v_out_ac = AcBranchVoltage(x_ac, m_VoutNode, m_GndNode);
        const AveragedPoint pt = EvaluateAveraged(BranchVoltage(x_dc, m_VddNode, m_GndNode),
                                                  BranchVoltage(x_dc, m_VoutNode, m_GndNode),
                                                  m_Params);
        const std::complex<double> i_vdd = pt.DVddDVdd * v_dd_ac + pt.DVddDVout * v_out_ac;
        const std::complex<double> i_vout = pt.DVoutDVdd * v_dd_ac + pt.DVoutDVout * v_out_ac;
        const std::complex<double> i_cap_p = AVERAGED_CAP_BLEED * AcBranchVoltage(x_ac, m_CapPNode, m_GndNode);
        const std::complex<double> i_cap_n = AVERAGED_CAP_BLEED * AcBranchVoltage(x_ac, m_CapNNode, m_GndNode);
        return SelectChargePumpCurrent(terminal, i_vdd, i_cap_p, i_cap_n, i_vout);
    }
    if (m_Params.Topology == ChargePumpTopology::DOUBLER) {
        return AcSwitchedDoublerCurrent(terminal, x_dc, x_ac);
    }
    const double g_q =
        EvaluateSupplyCurrent(BranchVoltage(x_dc, m_VddNode, m_GndNode), m_Params.QuiescentCurrent).Conductance;
    return AcSwitchedInverterCurrent(terminal, x_ac, g_q);
}

bool ChargePumpDevice::SupportsPoleZero() const {
    return m_Params.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED;
}

void ChargePumpDevice::StampFrequencyDelta(const ComplexStamper & /*stamper*/, const double /*omega*/) const {
}

void ChargePumpDevice::ResetTransientState() {
    m_HasAcceptedStart = false;
    m_LastWasTransient = false;
    m_SavedPhase = 0;
    m_PendingPhase = 0;
}

void ChargePumpDevice::AcceptStep(const std::vector<double> & /*x*/) {
    m_HasAcceptedStart = true;
    m_SavedPhase = m_PendingPhase;
}

void ChargePumpDevice::RejectStep() {
    m_PendingPhase = m_SavedPhase;
}

bool ChargePumpDevice::HasSwitched() const {
    return m_HasAcceptedStart && m_PendingPhase != m_SavedPhase;
}

double ChargePumpDevice::NextBreakpoint(const double time) const {
    if (m_Params.SimulationMode != ChargePumpSimulationMode::SWITCHED) {
        return std::numeric_limits<double>::infinity();
    }
    return (std::floor(time / m_HalfPeriod + PHASE_EPSILON) + 1.0) * m_HalfPeriod;
}

bool ChargePumpDevice::SupportsHarmonicBalance() const {
    return m_Params.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED;
}

DeviceRoles ChargePumpDevice::GetRoles() {
    return {
        .Frequency = this,
        .Nonlinear = this,
        .Transient = (m_Params.SimulationMode == ChargePumpSimulationMode::SWITCHED) ? this : nullptr,
    };
}

std::unique_ptr<Device> ChargePumpDevice::Clone() const {
    return std::make_unique<ChargePumpDevice>(*this);
}

int ChargePumpDevice::ActivePhase() const {
    return m_LastWasTransient ? m_PendingPhase : 0;
}

double
ChargePumpDevice::SwitchedDoublerCurrent(const int terminal, const std::vector<double> &x, const int phase) const {
    const double i_q = EvaluateSupplyCurrent(BranchVoltage(x, m_VddNode, m_GndNode), m_Params.QuiescentCurrent).Current;
    const double i_d1 =
        EvaluateRectifierDiode(BranchVoltage(x, m_VddNode, m_CapPNode), m_Params.DiodeDrop, m_SwitchConductance)
            .Current;
    const double i_d2 =
        EvaluateRectifierDiode(BranchVoltage(x, m_CapPNode, m_VoutNode), m_Params.DiodeDrop, m_SwitchConductance)
            .Current;
    const double g_capn_gnd = phase == 0 ? m_SwitchConductance : SWITCH_OFF_CONDUCTANCE;
    const double g_capn_vdd = phase == 0 ? SWITCH_OFF_CONDUCTANCE : m_SwitchConductance;
    const double i_capn_vdd = g_capn_vdd * BranchVoltage(x, m_VddNode, m_CapNNode);
    const double i_capn_gnd = g_capn_gnd * BranchVoltage(x, m_CapNNode, m_GndNode);
    const double i_vout = -i_d2 + SWITCH_OFF_CONDUCTANCE * BranchVoltage(x, m_VoutNode, m_GndNode);
    return SelectChargePumpCurrent(terminal, i_q + i_d1 + i_capn_vdd, -i_d1 + i_d2, -i_capn_vdd + i_capn_gnd, i_vout);
}

double
ChargePumpDevice::SwitchedInverterCurrent(const int terminal, const std::vector<double> &x, const int phase) const {
    const double i_q = EvaluateSupplyCurrent(BranchVoltage(x, m_VddNode, m_GndNode), m_Params.QuiescentCurrent).Current;
    const double g_capp_vdd = phase == 0 ? m_SwitchConductance : SWITCH_OFF_CONDUCTANCE;
    const double g_capn_gnd = phase == 0 ? m_SwitchConductance : SWITCH_OFF_CONDUCTANCE;
    const double g_capp_gnd = phase == 0 ? SWITCH_OFF_CONDUCTANCE : m_SwitchConductance;
    const double g_capn_vout = phase == 0 ? SWITCH_OFF_CONDUCTANCE : m_SwitchConductance;
    const double i_capp_vdd = g_capp_vdd * BranchVoltage(x, m_VddNode, m_CapPNode);
    const double i_capp_gnd = g_capp_gnd * BranchVoltage(x, m_CapPNode, m_GndNode);
    const double i_capn_gnd = g_capn_gnd * BranchVoltage(x, m_CapNNode, m_GndNode);
    const double i_capn_vout = g_capn_vout * BranchVoltage(x, m_CapNNode, m_VoutNode);
    const double i_vout = -i_capn_vout + SWITCH_OFF_CONDUCTANCE * BranchVoltage(x, m_VoutNode, m_GndNode);
    return SelectChargePumpCurrent(terminal,
                                   i_q + i_capp_vdd,
                                   -i_capp_vdd + i_capp_gnd,
                                   i_capn_gnd + i_capn_vout,
                                   i_vout);
}

std::complex<double> ChargePumpDevice::AcSwitchedDoublerCurrent(const int terminal,
                                                                const std::vector<double> &x_dc,
                                                                const std::vector<std::complex<double>> &x_ac) const {
    const double g_q =
        EvaluateSupplyCurrent(BranchVoltage(x_dc, m_VddNode, m_GndNode), m_Params.QuiescentCurrent).Conductance;
    const double g_d1 =
        EvaluateRectifierDiode(BranchVoltage(x_dc, m_VddNode, m_CapPNode), m_Params.DiodeDrop, m_SwitchConductance)
            .Conductance;
    const double g_d2 =
        EvaluateRectifierDiode(BranchVoltage(x_dc, m_CapPNode, m_VoutNode), m_Params.DiodeDrop, m_SwitchConductance)
            .Conductance;
    const std::complex<double> i_q = g_q * AcBranchVoltage(x_ac, m_VddNode, m_GndNode);
    const std::complex<double> i_d1 = g_d1 * AcBranchVoltage(x_ac, m_VddNode, m_CapPNode);
    const std::complex<double> i_d2 = g_d2 * AcBranchVoltage(x_ac, m_CapPNode, m_VoutNode);
    const std::complex<double> i_capn_vdd = SWITCH_OFF_CONDUCTANCE * AcBranchVoltage(x_ac, m_VddNode, m_CapNNode);
    const std::complex<double> i_capn_gnd = m_SwitchConductance * AcBranchVoltage(x_ac, m_CapNNode, m_GndNode);
    const std::complex<double> i_vout = -i_d2 + SWITCH_OFF_CONDUCTANCE * AcBranchVoltage(x_ac, m_VoutNode, m_GndNode);
    return SelectChargePumpCurrent(terminal, i_q + i_d1 + i_capn_vdd, -i_d1 + i_d2, -i_capn_vdd + i_capn_gnd, i_vout);
}

std::complex<double> ChargePumpDevice::AcSwitchedInverterCurrent(const int terminal,
                                                                 const std::vector<std::complex<double>> &x_ac,
                                                                 const double g_q) const {
    const std::complex<double> i_q = g_q * AcBranchVoltage(x_ac, m_VddNode, m_GndNode);
    const std::complex<double> i_capp_vdd = m_SwitchConductance * AcBranchVoltage(x_ac, m_VddNode, m_CapPNode);
    const std::complex<double> i_capp_gnd = SWITCH_OFF_CONDUCTANCE * AcBranchVoltage(x_ac, m_CapPNode, m_GndNode);
    const std::complex<double> i_capn_gnd = m_SwitchConductance * AcBranchVoltage(x_ac, m_CapNNode, m_GndNode);
    const std::complex<double> i_capn_vout = SWITCH_OFF_CONDUCTANCE * AcBranchVoltage(x_ac, m_CapNNode, m_VoutNode);
    const std::complex<double> i_vout =
        -i_capn_vout + SWITCH_OFF_CONDUCTANCE * AcBranchVoltage(x_ac, m_VoutNode, m_GndNode);
    return SelectChargePumpCurrent(terminal,
                                   i_q + i_capp_vdd,
                                   -i_capp_vdd + i_capp_gnd,
                                   i_capn_gnd + i_capn_vout,
                                   i_vout);
}

void ChargePumpDevice::StampAveraged(MnaSystem &sys, const std::vector<double> &x) const {
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    const double v_out = BranchVoltage(x, m_VoutNode, m_GndNode);
    const AveragedPoint pt = EvaluateAveraged(v_dd, v_out, m_Params);

    StampControlledBranch(sys, m_VddNode, m_VoutNode, m_GndNode, pt.DVddDVdd, pt.DVddDVout, pt.IVdd, v_dd, v_out);
    StampControlledBranch(sys, m_VoutNode, m_VddNode, m_GndNode, pt.DVoutDVout, pt.DVoutDVdd, pt.IVout, v_out, v_dd);
    StampConductance(sys, m_CapPNode, m_GndNode, AVERAGED_CAP_BLEED);
    StampConductance(sys, m_CapNNode, m_GndNode, AVERAGED_CAP_BLEED);
}

void ChargePumpDevice::StampSwitchedDoubler(MnaSystem &sys, const std::vector<double> &x, const int phase) const {
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    const SupplyPoint iq = EvaluateSupplyCurrent(v_dd, m_Params.QuiescentCurrent);
    if (iq.Conductance > 0.0 || iq.Current > 0.0) {
        StampNortonBranch(sys, m_VddNode, m_GndNode, iq.Conductance, iq.Current, v_dd);
    }

    const double v_d1 = BranchVoltage(x, m_VddNode, m_CapPNode);
    const DiodePoint d1 = EvaluateRectifierDiode(v_d1, m_Params.DiodeDrop, m_SwitchConductance);
    StampNortonBranch(sys, m_VddNode, m_CapPNode, d1.Conductance, d1.Current, v_d1);

    const double v_d2 = BranchVoltage(x, m_CapPNode, m_VoutNode);
    const DiodePoint d2 = EvaluateRectifierDiode(v_d2, m_Params.DiodeDrop, m_SwitchConductance);
    StampNortonBranch(sys, m_CapPNode, m_VoutNode, d2.Conductance, d2.Current, v_d2);

    const double g_capn_gnd = phase == 0 ? m_SwitchConductance : SWITCH_OFF_CONDUCTANCE;
    const double g_capn_vdd = phase == 0 ? SWITCH_OFF_CONDUCTANCE : m_SwitchConductance;
    StampConductance(sys, m_CapNNode, m_GndNode, g_capn_gnd);
    StampConductance(sys, m_CapNNode, m_VddNode, g_capn_vdd);
    StampConductance(sys, m_VoutNode, m_GndNode, SWITCH_OFF_CONDUCTANCE);
}

void ChargePumpDevice::StampSwitchedInverter(MnaSystem &sys, const std::vector<double> &x, const int phase) const {
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    const SupplyPoint iq = EvaluateSupplyCurrent(v_dd, m_Params.QuiescentCurrent);
    if (iq.Conductance > 0.0 || iq.Current > 0.0) {
        StampNortonBranch(sys, m_VddNode, m_GndNode, iq.Conductance, iq.Current, v_dd);
    }

    const double g_capp_vdd = phase == 0 ? m_SwitchConductance : SWITCH_OFF_CONDUCTANCE;
    const double g_capn_gnd = phase == 0 ? m_SwitchConductance : SWITCH_OFF_CONDUCTANCE;
    const double g_capp_gnd = phase == 0 ? SWITCH_OFF_CONDUCTANCE : m_SwitchConductance;
    const double g_capn_vout = phase == 0 ? SWITCH_OFF_CONDUCTANCE : m_SwitchConductance;
    StampConductance(sys, m_CapPNode, m_VddNode, g_capp_vdd);
    StampConductance(sys, m_CapNNode, m_GndNode, g_capn_gnd);
    StampConductance(sys, m_CapPNode, m_GndNode, g_capp_gnd);
    StampConductance(sys, m_CapNNode, m_VoutNode, g_capn_vout);
    StampConductance(sys, m_VoutNode, m_GndNode, SWITCH_OFF_CONDUCTANCE);
}

} // namespace Nodalys
