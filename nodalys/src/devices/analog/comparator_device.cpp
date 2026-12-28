/**
 * @file    comparator_device.cpp
 * @brief   Smooth differentiable analog voltage comparator (LM311 / LM393 / TLV3501) device for Nodalys.
 */

#include "devices/analog/comparator_device.h"

#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cmath>

namespace Nodalys {

namespace {

/// Reference output swing in Volts used to map OpenLoopGain onto the smooth tanh threshold width.
constexpr double NOMINAL_SWING_VOLTS = 5.0;
/// Soft knee in Volts for turning on quiescent supply current and output drive above zero rail voltage.
constexpr double SUPPLY_KNEE_VOLTS = 0.5;
/// Dimensionless transition width mapping the internal state variable in [-1, +1] to the output drive in (0, 1).
constexpr double STATE_OUTPUT_WIDTH = 0.05;
/// Softplus width in Volts preventing reverse conduction below NegativeHeadroom or above VDD - PositiveHeadroom.
constexpr double HEADROOM_SMOOTH_VOLTS = 0.002;
/// Fraction of MaxSinkCurrent that remains strictly linear before smooth tanh current limiting begins.
constexpr double LIMIT_LINEAR_FRACTION = 0.90;
/// Width of the current-limit tanh roll-off as a fraction of MaxSinkCurrent.
constexpr double LIMIT_WIDTH_FRACTION = 0.10;
/// Unit conductance of the internal state relaxation equation so C_delay = t_pd / ln(2).
constexpr double STATE_CONDUCTANCE = 1.0;
/// Natural logarithm of 2, matching the zero-crossing of a first-order RC step from -1 to +1.
constexpr double LN2 = 0.6931471805599453;
/// Maximum clamp magnitude for the internal state node during Newton iterations.
constexpr double STATE_LIMIT_BOUND = 1.05;
/// Maximum per-iteration voltage step on the internal state node.
constexpr double STATE_MAX_STEP = 0.35;
/// Maximum upward/downward jump beyond the rail headroom boundary before pulling back in Limit().
constexpr double OUT_LIMIT_MARGIN_VOLTS = 0.2;
/// Pull-in offset from the active rail limit so differential conductance remains well conditioned.
constexpr double OUT_KNEE_PULL_IN = 0.05;

struct ScalarDeriv {
    double Value = 0.0;
    double Deriv = 0.0;
};

struct ThresholdResult {
    double Target = 0.0;
    double DerivIn = 0.0;
    double DerivState = 0.0;
};

void StampControlledVoltage(MnaSystem &sys,
                            const int out_pos,
                            const int out_neg,
                            const int ctrl_pos,
                            const int ctrl_neg,
                            const double gm) {
    sys.AddA(out_pos, ctrl_pos, gm);
    sys.AddA(out_pos, ctrl_neg, -gm);
    sys.AddA(out_neg, ctrl_pos, -gm);
    sys.AddA(out_neg, ctrl_neg, gm);
}

void StampControlledSingle(MnaSystem &sys, const int out_pos, const int out_neg, const int ctrl_node, const double gm) {
    sys.AddA(out_pos, ctrl_node, gm);
    sys.AddA(out_neg, ctrl_node, -gm);
}

ScalarDeriv SmoothPositive(const double u, const double width) {
    const double z = u / width;
    if (z > 0.0) {
        const double e = std::exp(-z);
        return {.Value = u + width * std::log1p(e), .Deriv = 1.0 / (1.0 + e)};
    }
    const double e = std::exp(z);
    return {.Value = width * std::log1p(e), .Deriv = e / (1.0 + e)};
}

ScalarDeriv EvaluateSupplyGate(const double v_sup) {
    if (v_sup <= 0.0) {
        return {};
    }
    const double t = std::tanh(v_sup / SUPPLY_KNEE_VOLTS);
    return {.Value = t, .Deriv = (1.0 - t * t) / SUPPLY_KNEE_VOLTS};
}

ScalarDeriv EvaluatePositiveCurrentLimit(const double i_raw, const double i_max) {
    const double knee = LIMIT_LINEAR_FRACTION * i_max;
    if (i_raw <= knee) {
        return {.Value = i_raw, .Deriv = 1.0};
    }
    const double span = LIMIT_WIDTH_FRACTION * i_max;
    const double t = std::tanh((i_raw - knee) / span);
    return {.Value = knee + span * t, .Deriv = 1.0 - t * t};
}

ScalarDeriv EvaluateOutputLogic(const double v_state) {
    const double z = v_state / STATE_OUTPUT_WIDTH;
    const double t = std::tanh(z);
    return {.Value = 0.5 * (1.0 + t), .Deriv = 0.5 * (1.0 - t * t) / STATE_OUTPUT_WIDTH};
}

ThresholdResult EvaluateThreshold(const double v_d,
                                  const double v_state,
                                  const double threshold_width,
                                  const double hysteresis_volts,
                                  const bool has_state_node) {
    const double half_hyst = has_state_node ? 0.5 * hysteresis_volts : 0.0;
    const double v_eff = v_d + half_hyst * v_state;
    const double t = std::tanh(v_eff / threshold_width);
    const double slope = (1.0 - t * t) / threshold_width;
    return {.Target = t, .DerivIn = slope, .DerivState = slope * half_hyst};
}

bool LimitStateNode(std::vector<double> &x_new, const std::vector<double> &x_old, const int state_node) {
    if (state_node < 0) {
        return false;
    }
    const auto idx = static_cast<std::size_t>(state_node);
    const double v_old = x_old[idx];
    double v_new = std::clamp(x_new[idx], -STATE_LIMIT_BOUND, STATE_LIMIT_BOUND);
    const double delta = v_new - v_old;
    if (std::abs(delta) > STATE_MAX_STEP) {
        v_new = v_old + std::copysign(STATE_MAX_STEP, delta);
    }
    if (v_new == x_new[idx]) {
        return false;
    }
    x_new[idx] = v_new;
    return true;
}

bool LimitOutputRail(std::vector<double> &x_new,
                     const std::vector<double> &x_old,
                     const int out_node,
                     const int vdd_node,
                     const int vee_node,
                     const double pos_headroom,
                     const double neg_headroom,
                     const bool is_push_pull) {
    if (out_node < 0) {
        return false;
    }
    const double v_vdd = NodeVoltage(x_new, vdd_node);
    const double v_vee = NodeVoltage(x_new, vee_node);
    if (v_vdd - v_vee <= pos_headroom + neg_headroom) {
        return false;
    }
    const double lower = v_vee + neg_headroom;
    const double upper = v_vdd - pos_headroom;
    const double v_old = NodeVoltage(x_old, out_node);
    const double v_new = NodeVoltage(x_new, out_node);
    if (std::abs(v_new - v_old) <= OUT_LIMIT_MARGIN_VOLTS) {
        return false;
    }
    if ((v_old >= lower && v_new < lower - OUT_KNEE_PULL_IN) || (v_old < lower && v_new > lower + OUT_KNEE_PULL_IN)) {
        x_new[static_cast<std::size_t>(out_node)] = lower + OUT_KNEE_PULL_IN;
        return true;
    }
    if (is_push_pull
        && ((v_old <= upper && v_new > upper + OUT_KNEE_PULL_IN)
            || (v_old > upper && v_new < upper - OUT_KNEE_PULL_IN))) {
        x_new[static_cast<std::size_t>(out_node)] = upper - OUT_KNEE_PULL_IN;
        return true;
    }
    return false;
}

} // namespace

/**
 * @brief   Constructs a five-terminal analog voltage comparator device.
 * @param[in] in_pos_node  Non-inverting input terminal index (`IN+`), or negative for ground.
 * @param[in] in_neg_node  Inverting input terminal index (`IN-`), or negative for ground.
 * @param[in] vdd_node     Positive supply rail terminal index (`VDD`), or negative for ground.
 * @param[in] vee_node     Negative supply rail terminal index (`VEE`), or negative for ground.
 * @param[in] out_node     Output terminal index (`OUT`), or negative for ground.
 * @param[in] state_node   Internal delay/hysteresis state node index, or negative when purely algebraic.
 * @param[in] params       Comparator gain, impedances, headrooms, hysteresis, delay, and output-stage parameters.
 */
ComparatorDevice::ComparatorDevice(const int in_pos_node,
                                   const int in_neg_node,
                                   const int vdd_node,
                                   const int vee_node,
                                   const int out_node,
                                   const int state_node,
                                   const ComparatorParameters &params)
    : m_InPosNode(in_pos_node), m_InNegNode(in_neg_node), m_VddNode(vdd_node), m_VeeNode(vee_node), m_OutNode(out_node),
      m_StateNode(state_node), m_Params(params), m_InputConductance(1.0 / params.InputResistance),
      m_SinkConductance(1.0 / params.SinkResistance), m_LeakageConductance(1.0 / params.PullUpLeakageResistance),
      m_ThresholdWidth((NOMINAL_SWING_VOLTS * 0.5 / STATE_OUTPUT_WIDTH) / params.OpenLoopGain) {
    if (m_StateNode >= 0 && m_Params.PropagationDelaySeconds > 0.0) {
        m_FilterCapacitance = (m_Params.PropagationDelaySeconds / LN2) * STATE_CONDUCTANCE;
    }
}

/**
 * @brief   Stamps the linearized comparator Jacobian, internal state pole, and Norton equivalent sources into `sys`.
 * @param[in,out] sys   MNA system receiving matrix and RHS contributions.
 * @param[in]     x     Current Newton iterate vector.
 * @param[in]     time  Time context carrying transient integration settings.
 */
void ComparatorDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    const Evaluation eval = Evaluate(x);
    const double v_d = BranchVoltage(x, m_InPosNode, m_InNegNode);
    const double v_sup = BranchVoltage(x, m_VddNode, m_VeeNode);
    const double v_out_vee = BranchVoltage(x, m_OutNode, m_VeeNode);
    const double v_vdd_out = BranchVoltage(x, m_VddNode, m_OutNode);
    const double v_state = NodeVoltage(x, m_StateNode);

    StampConductance(sys, m_VddNode, m_VeeNode, eval.SupplyConductance);
    StampCurrentSource(sys, m_VddNode, m_VeeNode, eval.SupplyCurrent - eval.SupplyConductance * v_sup);
    StampConductance(sys, m_InPosNode, m_InNegNode, m_InputConductance);
    StampConductance(sys, m_OutNode, m_VeeNode, m_LeakageConductance);

    StampStateEquation(sys, eval, v_d, v_state, time);
    StampOutputBranches(sys, eval, v_d, v_sup, v_state, v_out_vee, v_vdd_out);
}

/**
 * @brief   Stamps the internal propagation-delay pole capacitance into the small-signal AC reactive matrix.
 * @param[in,out] reactive  System holding imaginary-part reactive coefficients.
 * @param[in]     x_dc      Converged DC operating point (unused; the delay capacitance is linear).
 */
void ComparatorDevice::StampAc(MnaSystem &reactive, const std::vector<double> & /*x_dc*/) const {
    if (HasDelayState()) {
        reactive.AddA(m_StateNode, m_StateNode, m_FilterCapacitance);
    }
}

/**
 * @brief   Returns the exact DC or instantaneous terminal current entering the device at `terminal`.
 * @param[in] terminal  Zero-based terminal index (`0`: IN+, `1`: IN-, `2`: VDD, `3`: VEE, `4`: OUT).
 * @param[in] x         Real MNA solution vector.
 * @return  Current entering the terminal in Amperes; all five terminals sum identically to zero.
 */
double ComparatorDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const Evaluation eval = Evaluate(x);
    switch (terminal) {
    case 0:
        return eval.InputCurrent;
    case 1:
        return -eval.InputCurrent;
    case 2:
        return eval.SupplyCurrent + eval.Src.Current;
    case 3:
        return -eval.SupplyCurrent - eval.LeakageCurrent - eval.Snk.Current;
    case 4:
        return eval.LeakageCurrent + eval.Snk.Current - eval.Src.Current;
    default:
        return 0.0;
    }
}

/**
 * @brief   Returns the small-signal AC terminal current phasor matching the stamped Jacobian at `x_dc`.
 * @param[in] terminal  Zero-based terminal index (`0`: IN+, `1`: IN-, `2`: VDD, `3`: VEE, `4`: OUT).
 * @param[in] x_dc      DC operating-point solution vector.
 * @param[in] x_ac      Complex AC solution vector.
 * @param[in] omega     Angular frequency in rad/s (unused; external branches are algebraic).
 * @return  Complex current phasor entering the terminal in Amperes; all five terminals sum identically to zero.
 */
std::complex<double> ComparatorDevice::AcTerminalCurrent(const int terminal,
                                                         const std::vector<double> &x_dc,
                                                         const std::vector<std::complex<double>> &x_ac,
                                                         const double /*omega*/) const {
    const Evaluation eval = Evaluate(x_dc);
    const std::complex<double> v_d = AcBranchVoltage(x_ac, m_InPosNode, m_InNegNode);
    const std::complex<double> v_sup = AcBranchVoltage(x_ac, m_VddNode, m_VeeNode);
    const std::complex<double> v_out_vee = AcBranchVoltage(x_ac, m_OutNode, m_VeeNode);
    const std::complex<double> v_vdd_out = AcBranchVoltage(x_ac, m_VddNode, m_OutNode);
    const std::complex<double> v_state = AcNodeVoltage(x_ac, m_StateNode);

    const std::complex<double> i_in = m_InputConductance * v_d;
    const std::complex<double> i_q = eval.SupplyConductance * v_sup;
    const std::complex<double> i_leak = m_LeakageConductance * v_out_vee;
    const std::complex<double> i_snk =
        eval.Snk.GOut * v_out_vee + eval.Snk.GSup * v_sup + eval.Snk.GState * v_state + eval.Snk.GIn * v_d;
    const std::complex<double> i_src =
        eval.Src.GOut * v_vdd_out + eval.Src.GSup * v_sup + eval.Src.GState * v_state + eval.Src.GIn * v_d;

    switch (terminal) {
    case 0:
        return i_in;
    case 1:
        return -i_in;
    case 2:
        return i_q + i_src;
    case 3:
        return -i_q - i_leak - i_snk;
    case 4:
        return i_leak + i_snk - i_src;
    default:
        return {0.0, 0.0};
    }
}

/**
 * @brief   Reports whether Harmonic Balance is supported (disabled when built-in hysteresis is active).
 * @return  True when `HysteresisVoltage == 0.0`.
 */
bool ComparatorDevice::SupportsHarmonicBalance() const {
    return m_Params.HysteresisVoltage == 0.0;
}

/**
 * @brief   Limits Newton steps on the internal state node and output rail transitions.
 * @param[in,out] x_new  Candidate solution vector of the current Newton iteration.
 * @param[in]     x_old  Previous Newton iterate vector.
 * @return  True when any node voltage was clamped to aid convergence.
 */
bool ComparatorDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    const bool state_limited = LimitStateNode(x_new, x_old, m_StateNode);
    const bool is_push_pull = m_Params.OutputStage == ComparatorOutputStage::PUSH_PULL;
    const bool out_limited = LimitOutputRail(x_new,
                                             x_old,
                                             m_OutNode,
                                             m_VddNode,
                                             m_VeeNode,
                                             m_Params.PositiveHeadroom,
                                             m_Params.NegativeHeadroom,
                                             is_push_pull);
    return state_limited || out_limited;
}

/**
 * @brief   Stamps the linear delay capacitance into the Harmonic Balance charge matrix.
 * @param[in,out] sys  System receiving differential capacitance contributions.
 * @param[in]     x    Time-sample iterate vector (unused).
 */
void ComparatorDevice::StampCharge(MnaSystem &sys, const std::vector<double> & /*x*/) const {
    if (HasDelayState()) {
        sys.AddA(m_StateNode, m_StateNode, m_FilterCapacitance);
    }
}

/**
 * @brief   Clears the stored companion-model charge history before a new transient run.
 */
void ComparatorDevice::ResetTransientState() {
    m_CapConductance = 0.0;
    m_CapEquivalent = 0.0;
    m_History = {};
    m_SavedHistory = {};
}

/**
 * @brief   Commits the accepted transient step's internal delay-pole charge and current.
 * @param[in] x  Converged solution vector of the accepted time point.
 */
void ComparatorDevice::AcceptStep(const std::vector<double> &x) {
    if (!HasDelayState()) {
        return;
    }
    const double v_state = NodeVoltage(x, m_StateNode);
    m_History = AdvanceHistory(m_History, m_FilterCapacitance * v_state, m_CapConductance * v_state + m_CapEquivalent);
    m_SavedHistory = m_History;
}

/**
 * @brief   Restores the previous accepted history after an LTE-rejected transient step.
 */
void ComparatorDevice::RejectStep() {
    if (HasDelayState()) {
        m_History = m_SavedHistory;
    }
}

/**
 * @brief   Reports the optional role interfaces implemented by this comparator device.
 * @return  Role descriptor exposing NonlinearDevice and TransientDevice.
 */
DeviceRoles ComparatorDevice::GetRoles() {
    return {.Nonlinear = this, .Transient = this};
}

/**
 * @brief   Creates an independent copy of this comparator device.
 * @return  Owning pointer to the cloned device.
 */
std::unique_ptr<Device> ComparatorDevice::Clone() const {
    return std::make_unique<ComparatorDevice>(*this);
}

bool ComparatorDevice::HasDelayState() const {
    return m_StateNode >= 0 && m_FilterCapacitance > 0.0;
}

ComparatorDevice::BranchResult ComparatorDevice::EvaluateBranch(const double dv,
                                                                const double logic_weight,
                                                                const double dlogic_dstate,
                                                                const double supply_gate,
                                                                const double dsupply_gate,
                                                                const double dtarget_din) const {
    const ScalarDeriv soft_dv = SmoothPositive(dv, HEADROOM_SMOOTH_VOLTS);
    const ScalarDeriv lim = EvaluatePositiveCurrentLimit(m_SinkConductance * soft_dv.Value, m_Params.MaxSinkCurrent);
    const double gate_logic = supply_gate * logic_weight;
    const double d_drive_dstate = supply_gate * dlogic_dstate * lim.Value;
    const bool has_state_node = m_StateNode >= 0;
    return {
        .Current = gate_logic * lim.Value,
        .GOut = gate_logic * lim.Deriv * m_SinkConductance * soft_dv.Deriv,
        .GSup = dsupply_gate * logic_weight * lim.Value,
        .GState = has_state_node ? d_drive_dstate : 0.0,
        .GIn = has_state_node ? 0.0 : d_drive_dstate * dtarget_din,
    };
}

ComparatorDevice::Evaluation ComparatorDevice::Evaluate(const std::vector<double> &x) const {
    const double v_d = BranchVoltage(x, m_InPosNode, m_InNegNode);
    const double v_sup = BranchVoltage(x, m_VddNode, m_VeeNode);
    const double v_out_vee = BranchVoltage(x, m_OutNode, m_VeeNode);
    const bool has_state_node = m_StateNode >= 0;
    const double v_state = has_state_node ? NodeVoltage(x, m_StateNode) : 0.0;
    const ScalarDeriv gate = EvaluateSupplyGate(v_sup);
    const ThresholdResult th =
        EvaluateThreshold(v_d, v_state, m_ThresholdWidth, m_Params.HysteresisVoltage, has_state_node);
    const ScalarDeriv logic = EvaluateOutputLogic(has_state_node ? v_state : th.Target);
    const BranchResult snk = EvaluateBranch(v_out_vee - m_Params.NegativeHeadroom,
                                            1.0 - logic.Value,
                                            -logic.Deriv,
                                            gate.Value,
                                            gate.Deriv,
                                            th.DerivIn);
    const BranchResult src = m_Params.OutputStage == ComparatorOutputStage::PUSH_PULL
                               ? EvaluateBranch(BranchVoltage(x, m_VddNode, m_OutNode) - m_Params.PositiveHeadroom,
                                                logic.Value,
                                                logic.Deriv,
                                                gate.Value,
                                                gate.Deriv,
                                                th.DerivIn)
                               : BranchResult{};
    return {
        .SupplyCurrent = m_Params.SupplyCurrent * gate.Value,
        .SupplyConductance = m_Params.SupplyCurrent * gate.Deriv,
        .InputCurrent = m_InputConductance * v_d,
        .LeakageCurrent = m_LeakageConductance * v_out_vee,
        .TargetState = th.Target,
        .TargetDerivIn = th.DerivIn,
        .TargetDerivState = th.DerivState,
        .Snk = snk,
        .Src = src,
    };
}

void ComparatorDevice::StampStateEquation(MnaSystem &sys,
                                          const Evaluation &eval,
                                          const double v_d,
                                          const double v_state,
                                          const TimeContext &time) {
    if (m_StateNode < 0) {
        return;
    }
    if (HasDelayState() && time.IsTransient) {
        const Companion companion = MakeCompanion(m_History, time);
        m_CapConductance = companion.Coefficient * m_FilterCapacitance;
        m_CapEquivalent = companion.Offset;
        sys.AddA(m_StateNode, m_StateNode, m_CapConductance);
        sys.AddRhs(m_StateNode, -m_CapEquivalent);
    } else {
        m_CapConductance = 0.0;
        m_CapEquivalent = 0.0;
    }
    sys.AddA(m_StateNode, m_StateNode, STATE_CONDUCTANCE * (1.0 - eval.TargetDerivState));
    sys.AddA(m_StateNode, m_InPosNode, -STATE_CONDUCTANCE * eval.TargetDerivIn);
    sys.AddA(m_StateNode, m_InNegNode, STATE_CONDUCTANCE * eval.TargetDerivIn);
    const double rhs_target = eval.TargetState - eval.TargetDerivIn * v_d - eval.TargetDerivState * v_state;
    sys.AddRhs(m_StateNode, STATE_CONDUCTANCE * rhs_target);
}

void ComparatorDevice::StampOutputBranches(MnaSystem &sys,
                                           const Evaluation &eval,
                                           const double v_d,
                                           const double v_sup,
                                           const double v_state,
                                           const double v_out_vee,
                                           const double v_vdd_out) const {
    StampControlledVoltage(sys, m_OutNode, m_VeeNode, m_OutNode, m_VeeNode, eval.Snk.GOut);
    StampControlledVoltage(sys, m_OutNode, m_VeeNode, m_VddNode, m_VeeNode, eval.Snk.GSup);
    StampControlledSingle(sys, m_OutNode, m_VeeNode, m_StateNode, eval.Snk.GState);
    StampControlledVoltage(sys, m_OutNode, m_VeeNode, m_InPosNode, m_InNegNode, eval.Snk.GIn);
    const double i_snk_eq = eval.Snk.Current - eval.Snk.GOut * v_out_vee - eval.Snk.GSup * v_sup
                          - eval.Snk.GState * v_state - eval.Snk.GIn * v_d;
    StampCurrentSource(sys, m_OutNode, m_VeeNode, i_snk_eq);

    if (m_Params.OutputStage != ComparatorOutputStage::PUSH_PULL) {
        return;
    }
    StampControlledVoltage(sys, m_VddNode, m_OutNode, m_VddNode, m_OutNode, eval.Src.GOut);
    StampControlledVoltage(sys, m_VddNode, m_OutNode, m_VddNode, m_VeeNode, eval.Src.GSup);
    StampControlledSingle(sys, m_VddNode, m_OutNode, m_StateNode, eval.Src.GState);
    StampControlledVoltage(sys, m_VddNode, m_OutNode, m_InPosNode, m_InNegNode, eval.Src.GIn);
    const double i_src_eq = eval.Src.Current - eval.Src.GOut * v_vdd_out - eval.Src.GSup * v_sup
                          - eval.Src.GState * v_state - eval.Src.GIn * v_d;
    StampCurrentSource(sys, m_VddNode, m_OutNode, i_src_eq);
}

} // namespace Nodalys
