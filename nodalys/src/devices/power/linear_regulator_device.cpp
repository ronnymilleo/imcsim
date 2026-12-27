/**
 * @file    linear_regulator_device.cpp
 * @brief   Three-terminal smooth linear voltage regulator (78Lxx / 78xx / 79xx / LM317) device.
 */

#include "devices/power/linear_regulator_device.h"

#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cmath>
#include <memory>

namespace Nodalys {

namespace {

/// Smoothing width in Volts for dropout and ground-floor corners (keeps PSRR tail <-90 dB at 2 V headroom).
constexpr double SMOOTH_CORNER_WIDTH = 0.02;
/// Turn-on gate width in Volts for the regulated target voltage above V(IN) - V(REF) = 0.
constexpr double POWER_ON_GATE_WIDTH = 0.2;
/// Turn-on gate width in Volts for quiescent/adjust current above V(IN) - V(REF) = 0.
constexpr double QUIESCENT_GATE_WIDTH = 0.5;
/// Fraction of current limit where positive tanh saturation begins (strictly linear below).
constexpr double POSITIVE_LIMIT_KNEE_RATIO = 0.90;
/// Width of positive current-limit tanh roll-off as a fraction of CurrentLimit.
constexpr double POSITIVE_LIMIT_WIDTH_RATIO = 0.10;
/// Negative current-limit knee as a fraction of CurrentLimit (allows small reverse sink current).
constexpr double NEGATIVE_LIMIT_KNEE_RATIO = -0.05;
/// Width of negative current-limit tanh roll-off as a fraction of CurrentLimit.
constexpr double NEGATIVE_LIMIT_WIDTH_RATIO = 0.05;
/// Minimum pass conductance in deep current limit so the MNA matrix stays nonsingular.
constexpr double LEAK_CONDUCTANCE = 1e-9;

struct SmoothValue {
    double Value = 0.0;
    double DerivA = 0.0;
    double DerivB = 0.0;
};

struct TargetEvaluation {
    double Voltage = 0.0;
    double InputDerivative = 0.0;
};

struct PassEvaluation {
    double Current = 0.0;
    double Conductance = 0.0;
};

struct QuiescentEvaluation {
    double Current = 0.0;
    double Conductance = 0.0;
};

struct OperatingPointState {
    double InputVoltage = 0.0;
    double OutputVoltage = 0.0;
    double TargetDerivative = 0.0;
    double PassCurrent = 0.0;
    double PassConductance = 0.0;
    double QuiescentCurrent = 0.0;
    double QuiescentConductance = 0.0;
};

SmoothValue SmoothMin(const double a, const double b, const double width) {
    const double diff = a - b;
    const double abs_diff = std::abs(diff);
    const double radius = std::hypot(diff, width);
    // Cancellation-free form avoids losing precision when a and b are large and close
    const double value = std::min(a, b) - 0.5 * (width * width) / (radius + abs_diff);
    return {
        .Value = value,
        .DerivA = 0.5 * (1.0 - diff / radius),
        .DerivB = 0.5 * (1.0 + diff / radius),
    };
}

SmoothValue SmoothMax(const double a, const double b, const double width) {
    const double diff = a - b;
    const double abs_diff = std::abs(diff);
    const double radius = std::hypot(diff, width);
    const double value = std::max(a, b) + 0.5 * (width * width) / (radius + abs_diff);
    return {
        .Value = value,
        .DerivA = 0.5 * (1.0 + diff / radius),
        .DerivB = 0.5 * (1.0 - diff / radius),
    };
}

TargetEvaluation
EvaluateTargetVoltage(const double v_in, const double v_nom, const double v_dropout, const double k_psrr) {
    const double headroom = v_in - (v_nom + v_dropout);
    const double v_reg_line = v_nom + k_psrr * headroom;
    const double v_drop_line = v_in - v_dropout;
    const SmoothValue dropped = SmoothMin(v_drop_line, v_reg_line, SMOOTH_CORNER_WIDTH);
    const double dv_drop = dropped.DerivA + dropped.DerivB * k_psrr;
    const SmoothValue floored = SmoothMax(dropped.Value, 0.0, SMOOTH_CORNER_WIDTH);
    const double dv_floor = floored.DerivA * dv_drop;

    if (v_in <= 0.0) {
        return {.Voltage = 0.0, .InputDerivative = 0.0};
    }
    const double gate = std::tanh(v_in / POWER_ON_GATE_WIDTH);
    const double dgate = (1.0 - gate * gate) / POWER_ON_GATE_WIDTH;
    return {
        .Voltage = gate * floored.Value,
        .InputDerivative = dgate * floored.Value + gate * dv_floor,
    };
}

PassEvaluation EvaluatePassCurrent(const double dv, const double g_out, const double current_limit) {
    const double i_raw = dv * g_out;
    const double pos_knee = POSITIVE_LIMIT_KNEE_RATIO * current_limit;
    const double pos_width = POSITIVE_LIMIT_WIDTH_RATIO * current_limit;
    const double neg_knee = NEGATIVE_LIMIT_KNEE_RATIO * current_limit;
    const double neg_width = NEGATIVE_LIMIT_WIDTH_RATIO * current_limit;

    double i_limited = i_raw;
    double slope = 1.0;
    if (i_raw > pos_knee) {
        const double t = std::tanh((i_raw - pos_knee) / pos_width);
        i_limited = pos_knee + pos_width * t;
        slope = 1.0 - t * t;
    } else if (i_raw < neg_knee) {
        const double t = std::tanh((i_raw - neg_knee) / neg_width);
        i_limited = neg_knee + neg_width * t;
        slope = 1.0 - t * t;
    }
    // Tiny leak keeps the differential conductance strictly positive even in deep saturation
    return {
        .Current = i_limited + LEAK_CONDUCTANCE * dv,
        .Conductance = slope * g_out + LEAK_CONDUCTANCE,
    };
}

QuiescentEvaluation EvaluateQuiescentCurrent(const double v_in, const double nominal_iq) {
    if (v_in <= 0.0) {
        return {.Current = 0.0, .Conductance = 0.0};
    }
    const double gate = std::tanh(v_in / QUIESCENT_GATE_WIDTH);
    return {
        .Current = nominal_iq * gate,
        .Conductance = nominal_iq * (1.0 - gate * gate) / QUIESCENT_GATE_WIDTH,
    };
}

OperatingPointState EvaluateOperatingPoint(const double v_in,
                                           const double v_out,
                                           const double v_nom,
                                           const double g_out,
                                           const double k_psrr,
                                           const LinearRegulatorParameters &params) {
    const TargetEvaluation target = EvaluateTargetVoltage(v_in, v_nom, params.DropoutVoltage, k_psrr);
    const PassEvaluation pass = EvaluatePassCurrent(target.Voltage - v_out, g_out, params.CurrentLimit);
    const QuiescentEvaluation quiescent = EvaluateQuiescentCurrent(v_in, params.QuiescentCurrent);
    return {
        .InputVoltage = v_in,
        .OutputVoltage = v_out,
        .TargetDerivative = target.InputDerivative,
        .PassCurrent = pass.Current,
        .PassConductance = pass.Conductance,
        .QuiescentCurrent = quiescent.Current,
        .QuiescentConductance = quiescent.Conductance,
    };
}

} // namespace

/**
 * @brief   Constructs a linear voltage regulator device connected to `IN`, `REF`, and `OUT`.
 * @param[in] in_node   MNA unknown index for `IN` (negative for ground).
 * @param[in] ref_node  MNA unknown index for `REF` (`GND` or `ADJ`, negative for ground).
 * @param[in] out_node  MNA unknown index for `OUT` (negative for ground).
 * @param[in] params    Validated electrical parameters of the regulator.
 */
LinearRegulatorDevice::LinearRegulatorDevice(const int in_node,
                                             const int ref_node,
                                             const int out_node,
                                             const LinearRegulatorParameters &params)
    : m_InNode(in_node), m_RefNode(ref_node), m_OutNode(out_node), m_Params(params),
      m_Polarity(params.RegulatedVoltage > 0.0 ? 1.0 : -1.0), m_NominalVoltage(std::abs(params.RegulatedVoltage)),
      m_OutputConductance(1.0 / params.OutputResistance), m_PsrrGain(std::pow(10.0, -params.PsrrDecibels / 20.0)) {
}

/**
 * @brief   Stamps the linearized pass-element and quiescent conductances and Norton equivalents into `sys`.
 * @param[in,out] sys   MNA system to stamp into.
 * @param[in]     x     Current Newton iterate vector.
 * @param[in]     time  Unused: the model is purely algebraic and instantaneous.
 */
void LinearRegulatorDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext & /*time*/) {
    const double v_in = m_Polarity * BranchVoltage(x, m_InNode, m_RefNode);
    const double v_out = m_Polarity * BranchVoltage(x, m_OutNode, m_RefNode);
    const OperatingPointState state =
        EvaluateOperatingPoint(v_in, v_out, m_NominalVoltage, m_OutputConductance, m_PsrrGain, m_Params);

    const double g_p_in = state.PassConductance * state.TargetDerivative;
    const double g_p_out = -state.PassConductance;
    const double g_p_ref = -(g_p_in + g_p_out);
    // Polarity squares to +1, so matrix conductances keep the same sign for 78xx and 79xx
    sys.AddA(m_InNode, m_InNode, g_p_in);
    sys.AddA(m_InNode, m_OutNode, g_p_out);
    sys.AddA(m_InNode, m_RefNode, g_p_ref);
    sys.AddA(m_OutNode, m_InNode, -g_p_in);
    sys.AddA(m_OutNode, m_OutNode, -g_p_out);
    sys.AddA(m_OutNode, m_RefNode, -g_p_ref);

    const double i_pass_eq = state.PassCurrent - (g_p_in * v_in + g_p_out * v_out);
    StampCurrentSource(sys, m_InNode, m_OutNode, m_Polarity * i_pass_eq);

    StampConductance(sys, m_InNode, m_RefNode, state.QuiescentConductance);
    const double i_q_eq = state.QuiescentCurrent - state.QuiescentConductance * v_in;
    StampCurrentSource(sys, m_InNode, m_RefNode, m_Polarity * i_q_eq);
}

/**
 * @brief   Computes the DC or transient current entering terminal `0` (`IN`), `1` (`REF`), or `2` (`OUT`).
 * @param[in] terminal  Zero-based terminal index (`0` = IN, `1` = REF, `2` = OUT).
 * @param[in] x         Solution vector at which to evaluate the current.
 * @return  Current entering the terminal in Amperes.
 */
double LinearRegulatorDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const double v_in = m_Polarity * BranchVoltage(x, m_InNode, m_RefNode);
    const double v_out = m_Polarity * BranchVoltage(x, m_OutNode, m_RefNode);
    const OperatingPointState state =
        EvaluateOperatingPoint(v_in, v_out, m_NominalVoltage, m_OutputConductance, m_PsrrGain, m_Params);

    switch (terminal) {
    case 0:
        return m_Polarity * (state.PassCurrent + state.QuiescentCurrent);
    case 1:
        return -m_Polarity * state.QuiescentCurrent;
    case 2:
        return -m_Polarity * state.PassCurrent;
    default:
        return 0.0;
    }
}

/**
 * @brief   Computes the small-signal complex current entering terminal `0` (`IN`), `1` (`REF`), or `2` (`OUT`).
 * @param[in] terminal  Zero-based terminal index (`0` = IN, `1` = REF, `2` = OUT).
 * @param[in] x_dc      Converged DC operating point vector.
 * @param[in] x_ac      Small-signal complex phasor solution vector.
 * @param[in] omega     Unused: the regulator model has no reactive state.
 * @return  Complex current phasor entering the terminal in Amperes.
 */
std::complex<double> LinearRegulatorDevice::AcTerminalCurrent(const int terminal,
                                                              const std::vector<double> &x_dc,
                                                              const std::vector<std::complex<double>> &x_ac,
                                                              const double /*omega*/) const {
    const double v_in = m_Polarity * BranchVoltage(x_dc, m_InNode, m_RefNode);
    const double v_out = m_Polarity * BranchVoltage(x_dc, m_OutNode, m_RefNode);
    const OperatingPointState state =
        EvaluateOperatingPoint(v_in, v_out, m_NominalVoltage, m_OutputConductance, m_PsrrGain, m_Params);

    const std::complex<double> dv_in = m_Polarity * AcBranchVoltage(x_ac, m_InNode, m_RefNode);
    const std::complex<double> dv_out = m_Polarity * AcBranchVoltage(x_ac, m_OutNode, m_RefNode);
    const std::complex<double> di_pass = state.PassConductance * (state.TargetDerivative * dv_in - dv_out);
    const std::complex<double> di_q = state.QuiescentConductance * dv_in;

    switch (terminal) {
    case 0:
        return m_Polarity * (di_pass + di_q);
    case 1:
        return -m_Polarity * di_q;
    case 2:
        return -m_Polarity * di_pass;
    default:
        return {0.0, 0.0};
    }
}

/**
 * @brief   Prevents Newton steps from overshooting across the narrow linear regulation band into `tanh` saturation.
 * @param[in,out] x_new  Candidate MNA solution vector of the current iteration.
 * @param[in]     x_old  Previous Newton iterate vector.
 * @return  True when the step was pulled back onto the regulation target.
 */
bool LinearRegulatorDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    if (m_OutNode < 0) {
        return false;
    }
    const double v_in_old = m_Polarity * BranchVoltage(x_old, m_InNode, m_RefNode);
    const double v_in_new = m_Polarity * BranchVoltage(x_new, m_InNode, m_RefNode);
    const double v_out_old = m_Polarity * BranchVoltage(x_old, m_OutNode, m_RefNode);
    const double v_out_new = m_Polarity * BranchVoltage(x_new, m_OutNode, m_RefNode);

    const double v_in_ref = std::max(v_in_old, v_in_new);
    if (v_in_ref <= 0.0) {
        return false;
    }
    const TargetEvaluation target =
        EvaluateTargetVoltage(v_in_ref, m_NominalVoltage, m_Params.DropoutVoltage, m_PsrrGain);
    const double margin =
        std::max(0.01, 0.5 * POSITIVE_LIMIT_KNEE_RATIO * m_Params.CurrentLimit * m_Params.OutputResistance);
    const double delta = v_out_new - v_out_old;
    if (std::abs(delta) <= margin) {
        return false;
    }
    const bool overshot_high = v_out_old <= target.Voltage && v_out_new > target.Voltage + margin;
    const bool overshot_low = v_out_old >= target.Voltage && v_out_new < target.Voltage - margin;
    if (!overshot_high && !overshot_low) {
        return false;
    }
    const double alpha = std::clamp((target.Voltage - v_out_old) / delta, 1e-4, 1.0);
    const auto out_idx = static_cast<std::size_t>(m_OutNode);
    x_new[out_idx] = x_old[out_idx] + alpha * (x_new[out_idx] - x_old[out_idx]);
    if (m_RefNode >= 0) {
        // Scale floating REF (LM317 ADJ) with OUT so feedback dividers land near their regulated operating point
        const auto ref_idx = static_cast<std::size_t>(m_RefNode);
        x_new[ref_idx] = x_old[ref_idx] + alpha * (x_new[ref_idx] - x_old[ref_idx]);
    }
    return true;
}

/**
 * @brief   Exposes the nonlinear device role for Newton-Raphson and Harmonic Balance solving.
 * @return  DeviceRoles referencing this object as NonlinearDevice.
 */
DeviceRoles LinearRegulatorDevice::GetRoles() {
    return {.Nonlinear = this};
}

/**
 * @brief   Returns an independent copy of this regulator device.
 * @return  Newly allocated copy of LinearRegulatorDevice.
 */
std::unique_ptr<Device> LinearRegulatorDevice::Clone() const {
    return std::make_unique<LinearRegulatorDevice>(*this);
}

} // namespace Nodalys
