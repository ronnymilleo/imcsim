/**
 * @file    compander_device.cpp
 * @brief   Smooth differentiable dual compander (NE570 / SA571 / V571) device for Nodalys.
 */

#include "devices/audio/compander_device.h"

#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace Nodalys {

namespace {

/// Soft knee voltage for turning on quiescent supply current above zero rail voltage, in Volts.
constexpr double SUPPLY_KNEE_VOLTS = 0.5;
/// Fraction of available output swing that remains strictly linear before soft rail compression begins.
constexpr double LIMITER_LINEAR_FRACTION = 0.85;
/// Average-to-RMS conversion factor pi / (2 * sqrt(2)) so a steady sine wave charges CRECT to its RMS voltage.
constexpr double RECTIFIER_SCALE = std::numbers::pi / (2.0 * std::numbers::sqrt2);
/// Corner smoothing fraction of ReferenceVoltage for the full-wave rectifier |v| approximation.
constexpr double RECTIFIER_EPS_FACTOR = 1.0e-3;
/// Upper bound beyond which z * sech^2(z) is identically zero in double precision, avoiding inf * 0.
constexpr double LIMITER_TAIL_CUTOFF = 40.0;

/// Soft rail limiter result and its partial derivatives with respect to input signal and available swing.
struct LimiterResult {
    double Value = 0.0;
    double InputDerivative = 0.0;
    double SwingDerivative = 0.0;
};

struct GainCellResult {
    double Gain = 0.0;
    double RectDerivative = 0.0;
};

void StampTransconductance(MnaSystem &sys,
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

/**
 * @brief   Computes the smooth positive envelope floor and its derivative without cancellation for negative `v_rect`.
 */
void EvaluateEnvelope(const double v_rect, const double floor_smooth, double &env, double &d_env) {
    const double hyp = std::hypot(v_rect, floor_smooth);
    if (v_rect >= 0.0) {
        env = 0.5 * (v_rect + hyp);
        d_env = 0.5 * (1.0 + v_rect / hyp);
    } else {
        const double denom = hyp - v_rect;
        env = (0.5 * floor_smooth * floor_smooth) / denom;
        d_env = (0.5 * floor_smooth * floor_smooth) / (hyp * denom);
    }
}

GainCellResult EvaluateGainCell(const double v_rect, const CompanderParameters &params) {
    const double v0 = params.ReferenceVoltage;
    const double v_floor = v0 / params.MaxGain;
    double env = 0.0;
    double d_env = 0.0;
    EvaluateEnvelope(v_rect, 2.0 * v_floor, env, d_env);
    if (params.Mode == CompanderMode::COMPRESSOR) {
        return {.Gain = v0 / env, .RectDerivative = -v0 * d_env / (env * env)};
    }
    return {.Gain = env / v0, .RectDerivative = d_env / v0};
}

void EvaluateRectifier(const double v_sense,
                       const double v0,
                       const double rectifier_conductance,
                       double &rect_current,
                       double &rect_gm) {
    const double eps = RECTIFIER_EPS_FACTOR * v0;
    const double r_hyp = std::hypot(v_sense, eps);
    const double abs_eps = (v_sense * v_sense) / (r_hyp + eps);
    const double scale = rectifier_conductance * RECTIFIER_SCALE;
    rect_current = scale * abs_eps;
    rect_gm = scale * (v_sense / r_hyp);
}

void EvaluateSupplyAndBias(const double v_dd,
                           const CompanderParameters &params,
                           double &supply_current,
                           double &supply_conductance,
                           double &ref_target,
                           double &ref_supply_derivative) {
    const double supply_t = std::tanh(v_dd / SUPPLY_KNEE_VOLTS);
    supply_current = params.SupplyCurrent * supply_t;
    supply_conductance = (params.SupplyCurrent / SUPPLY_KNEE_VOLTS) * (1.0 - supply_t * supply_t);
    ref_target = params.BiasRatio * v_dd;
    ref_supply_derivative = params.BiasRatio;
}

/**
 * @brief   Applies a C^1 limiter that is strictly linear inside `±0.85 * swing` and smoothly saturates at `±swing`.
 */
LimiterResult ApplyRailLimiter(const double input, const double swing) {
    if (swing <= 0.0) {
        return {};
    }
    const double linear_limit = LIMITER_LINEAR_FRACTION * swing;
    const double abs_input = std::abs(input);
    if (abs_input <= linear_limit) {
        return {.Value = input, .InputDerivative = 1.0, .SwingDerivative = 0.0};
    }
    const double knee_span = (1.0 - LIMITER_LINEAR_FRACTION) * swing;
    const double z = (abs_input - linear_limit) / knee_span;
    const double t = std::tanh(z);
    const double sech2 = 1.0 - t * t;
    const double z_sech2 = z < LIMITER_TAIL_CUTOFF ? z * sech2 : 0.0;
    const double sign = input >= 0.0 ? 1.0 : -1.0;
    return {
        .Value = sign * (linear_limit + knee_span * t),
        .InputDerivative = sech2,
        .SwingDerivative = sign * (LIMITER_LINEAR_FRACTION * t * t + (1.0 - LIMITER_LINEAR_FRACTION) * (t - z_sech2)),
    };
}

} // namespace

/**
 * @brief   Constructs a six-terminal single-section compander device.
 * @param[in] in_node     Audio signal input terminal index (`IN`), or negative for ground.
 * @param[in] crect_node  External rectifier timing capacitor terminal index (`CRECT`), or negative for ground.
 * @param[in] vdd_node    Positive supply rail terminal index (`VDD`), or negative for ground.
 * @param[in] gnd_node    Ground / negative supply rail terminal index (`GND`), or negative for ground.
 * @param[in] out_node    Compressed or expanded audio output terminal index (`OUT`), or negative for ground.
 * @param[in] vref_node   Internal bias voltage reference terminal index (`VREF`), or negative for ground.
 * @param[in] params      Compander mode, reference voltage, gain floor, impedances, bias ratio, headroom and supply
 *                        current.
 */
CompanderDevice::CompanderDevice(const int in_node,
                                 const int crect_node,
                                 const int vdd_node,
                                 const int gnd_node,
                                 const int out_node,
                                 const int vref_node,
                                 const CompanderParameters &params)
    : m_InNode(in_node), m_CrectNode(crect_node), m_VddNode(vdd_node), m_GndNode(gnd_node), m_OutNode(out_node),
      m_VrefNode(vref_node), m_Params(params), m_InputConductance(1.0 / params.InputResistance),
      m_OutputConductance(1.0 / params.OutputResistance), m_RectifierConductance(1.0 / params.RectifierResistance) {
}

/**
 * @brief   Stamps the linearized compander Jacobian and Norton equivalent current sources into the MNA system.
 * @param[in,out] sys   MNA system receiving matrix and RHS contributions.
 * @param[in]     x     Current Newton iterate vector.
 * @param[in]     time  Time context (unused; dynamics live in the external `CRECT` capacitor).
 */
void CompanderDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    (void)time;
    const Evaluation eval = Evaluate(x);

    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    const double v_in = BranchVoltage(x, m_InNode, m_VrefNode);
    const double v_rect = BranchVoltage(x, m_CrectNode, m_GndNode);
    const double v_sense = m_Params.Mode == CompanderMode::COMPRESSOR ? BranchVoltage(x, m_OutNode, m_VrefNode) : v_in;
    const int sense_pos = m_Params.Mode == CompanderMode::COMPRESSOR ? m_OutNode : m_InNode;

    // Quiescent supply current from VDD to GND
    StampConductance(sys, m_VddNode, m_GndNode, eval.SupplyConductance);
    StampCurrentSource(sys, m_VddNode, m_GndNode, eval.SupplyCurrent - eval.SupplyConductance * v_dd);

    // Internal VREF bias source referenced to GND (proportional to VDD when powered)
    StampConductance(sys, m_VrefNode, m_GndNode, m_OutputConductance);
    StampTransconductance(sys,
                          m_VrefNode,
                          m_GndNode,
                          m_VddNode,
                          m_GndNode,
                          -m_OutputConductance * eval.RefSupplyDerivative);

    // Signal input impedance from IN to VREF so AC-coupled inputs self-bias around VREF
    StampConductance(sys, m_InNode, m_VrefNode, m_InputConductance);

    // Controlled output stage from OUT to GND
    StampConductance(sys, m_OutNode, m_GndNode, m_OutputConductance);
    StampTransconductance(sys, m_OutNode, m_GndNode, m_InNode, m_VrefNode, -m_OutputConductance * eval.OutInGain);
    StampTransconductance(sys, m_OutNode, m_GndNode, m_CrectNode, m_GndNode, -m_OutputConductance * eval.OutRectGain);
    StampTransconductance(sys, m_OutNode, m_GndNode, m_VddNode, m_GndNode, -m_OutputConductance * eval.OutSupplyGain);
    const double out_eq_voltage =
        eval.OutTargetAbs - eval.OutInGain * v_in - eval.OutRectGain * v_rect - eval.OutSupplyGain * v_dd;
    StampCurrentSource(sys, m_OutNode, m_GndNode, -m_OutputConductance * out_eq_voltage);

    // Internal CRECT discharge resistor and smooth full-wave rectifier charging current from GND to CRECT
    StampConductance(sys, m_CrectNode, m_GndNode, m_RectifierConductance);
    StampTransconductance(sys, m_CrectNode, m_GndNode, sense_pos, m_VrefNode, -eval.RectSenseGm);
    StampCurrentSource(sys, m_GndNode, m_CrectNode, eval.RectCurrent - eval.RectSenseGm * v_sense);
}

/**
 * @brief   Returns the exact DC or instantaneous terminal current entering the device at `terminal`.
 * @param[in] terminal  Zero-based terminal index (`0`: IN, `1`: CRECT, `2`: VDD, `3`: GND, `4`: OUT, `5`: VREF).
 * @param[in] x         Real MNA solution vector.
 * @return  Current entering the terminal in Amperes; all six terminals sum identically to zero.
 */
double CompanderDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const Evaluation eval = Evaluate(x);
    const double v_rect = BranchVoltage(x, m_CrectNode, m_GndNode);
    const double i_in = eval.InputCurrent;
    const double i_crect = m_RectifierConductance * v_rect - eval.RectCurrent;
    const double i_vdd = eval.SupplyCurrent;
    const double i_out = eval.OutCurrent;
    const double i_vref = eval.RefCurrent - eval.InputCurrent;

    switch (terminal) {
    case 0:
        return i_in;
    case 1:
        return i_crect;
    case 2:
        return i_vdd;
    case 3:
        return -(i_in + i_crect + i_vdd + i_out + i_vref);
    case 4:
        return i_out;
    case 5:
        return i_vref;
    default:
        return 0.0;
    }
}

/**
 * @brief   Returns the small-signal AC terminal current phasor matching the stamped Jacobian at `x_dc`.
 * @param[in] terminal  Zero-based terminal index (`0`: IN, `1`: CRECT, `2`: VDD, `3`: GND, `4`: OUT, `5`: VREF).
 * @param[in] x_dc      DC operating-point solution vector.
 * @param[in] x_ac      Complex AC solution vector.
 * @param[in] omega     Angular frequency in rad/s (unused; device is purely algebraic).
 * @return  Complex current phasor entering the terminal in Amperes; all six terminals sum identically to zero.
 */
std::complex<double> CompanderDevice::AcTerminalCurrent(const int terminal,
                                                        const std::vector<double> &x_dc,
                                                        const std::vector<std::complex<double>> &x_ac,
                                                        const double omega) const {
    (void)omega;
    const Evaluation eval = Evaluate(x_dc);
    const std::complex<double> v_dd = AcBranchVoltage(x_ac, m_VddNode, m_GndNode);
    const std::complex<double> v_ref = AcBranchVoltage(x_ac, m_VrefNode, m_GndNode);
    const std::complex<double> v_in = AcBranchVoltage(x_ac, m_InNode, m_VrefNode);
    const std::complex<double> v_out_gnd = AcBranchVoltage(x_ac, m_OutNode, m_GndNode);
    const std::complex<double> v_rect = AcBranchVoltage(x_ac, m_CrectNode, m_GndNode);
    const std::complex<double> v_sense =
        m_Params.Mode == CompanderMode::COMPRESSOR ? AcBranchVoltage(x_ac, m_OutNode, m_VrefNode) : v_in;

    const std::complex<double> i_in = m_InputConductance * v_in;
    const std::complex<double> i_crect = m_RectifierConductance * v_rect - eval.RectSenseGm * v_sense;
    const std::complex<double> i_vdd = eval.SupplyConductance * v_dd;
    const std::complex<double> i_out =
        m_OutputConductance
        * (v_out_gnd - eval.OutInGain * v_in - eval.OutRectGain * v_rect - eval.OutSupplyGain * v_dd);
    const std::complex<double> i_vref = m_OutputConductance * (v_ref - eval.RefSupplyDerivative * v_dd) - i_in;

    switch (terminal) {
    case 0:
        return i_in;
    case 1:
        return i_crect;
    case 2:
        return i_vdd;
    case 3:
        return -(i_in + i_crect + i_vdd + i_out + i_vref);
    case 4:
        return i_out;
    case 5:
        return i_vref;
    default:
        return {0.0, 0.0};
    }
}

/**
 * @brief   Reports the optional role interfaces implemented by this device.
 * @return  Role table exposing the NonlinearDevice interface.
 */
DeviceRoles CompanderDevice::GetRoles() {
    return {.Nonlinear = this};
}

/**
 * @brief   Creates an independent copy of this compander device.
 * @return  Owning pointer to the cloned device.
 */
std::unique_ptr<Device> CompanderDevice::Clone() const {
    return std::make_unique<CompanderDevice>(*this);
}

CompanderDevice::Evaluation CompanderDevice::Evaluate(const std::vector<double> &x) const {
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    const double v_ref = BranchVoltage(x, m_VrefNode, m_GndNode);
    const double v_in = BranchVoltage(x, m_InNode, m_VrefNode);
    const double v_out_gnd = BranchVoltage(x, m_OutNode, m_GndNode);
    const double v_out = BranchVoltage(x, m_OutNode, m_VrefNode);
    const double v_rect = BranchVoltage(x, m_CrectNode, m_GndNode);

    Evaluation eval;
    const bool is_powered = v_dd > 0.0;
    if (is_powered) {
        EvaluateSupplyAndBias(v_dd,
                              m_Params,
                              eval.SupplyCurrent,
                              eval.SupplyConductance,
                              eval.RefTarget,
                              eval.RefSupplyDerivative);
    }

    eval.InputCurrent = m_InputConductance * v_in;
    eval.RefCurrent = m_OutputConductance * (v_ref - eval.RefTarget);

    const GainCellResult cell = EvaluateGainCell(v_rect, m_Params);
    const double min_ratio = std::min(m_Params.BiasRatio, 1.0 - m_Params.BiasRatio);
    const double swing_raw = is_powered ? (min_ratio * v_dd - m_Params.Headroom) : 0.0;
    const double swing = swing_raw > 0.0 ? swing_raw : 0.0;
    const double d_swing_dvdd = swing_raw > 0.0 ? min_ratio : 0.0;

    const LimiterResult limited = ApplyRailLimiter(cell.Gain * v_in, swing);
    eval.OutTargetAbs = eval.RefTarget + limited.Value;
    eval.OutInGain = limited.InputDerivative * cell.Gain;
    eval.OutRectGain = limited.InputDerivative * cell.RectDerivative * v_in;
    eval.OutSupplyGain = eval.RefSupplyDerivative + limited.SwingDerivative * d_swing_dvdd;
    eval.OutCurrent = m_OutputConductance * (v_out_gnd - eval.OutTargetAbs);

    if (is_powered) {
        const double v_sense = m_Params.Mode == CompanderMode::COMPRESSOR ? v_out : v_in;
        EvaluateRectifier(v_sense,
                          m_Params.ReferenceVoltage,
                          m_RectifierConductance,
                          eval.RectCurrent,
                          eval.RectSenseGm);
    }
    return eval;
}

} // namespace Nodalys
