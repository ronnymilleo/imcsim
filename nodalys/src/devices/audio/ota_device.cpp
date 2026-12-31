/**
 * @file    ota_device.cpp
 * @brief   Smooth differentiable operational transconductance amplifier (LM13700 / CA3080 / CA3094) device for Nodalys.
 */

#include "devices/audio/ota_device.h"

#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cmath>

namespace Nodalys {

namespace {

/// Soft knee voltage for turning on quiescent supply and bias current above zero rail voltage, in Volts.
constexpr double SUPPLY_KNEE_VOLTS = 0.5;
/// Thermal voltage used as the smooth knee of the `I_ABC` diode-like current mirror, in Volts.
constexpr double BIAS_KNEE_VOLTS = 0.02585;
/// Tiny leak conductance on `I_ABC` so the pin remains nonsingular even when driven negative.
constexpr double BIAS_LEAK_CONDUCTANCE = 1.0e-12;
/// Fraction of `MaxBiasCurrent` that stays strictly linear before smooth `tanh` saturation begins.
constexpr double BIAS_SAT_LINEAR_FRACTION = 0.90;
/// Width of the `I_ABC` saturation `tanh` roll-off as a fraction of `MaxBiasCurrent`.
constexpr double BIAS_SAT_WIDTH_FRACTION = 0.10;
/// Linearizing diodes on the LM13700 expand the differential linear range by roughly 3x.
constexpr double LINEARIZING_DIODE_FACTOR = 3.0;
/// Offset in Volts shifting the output headroom clamp knee so current reaches ~0.1% right at the headroom limit.
constexpr double CLAMP_OFFSET_VOLTS = 0.10;
/// Transition width in Volts for the smooth output rail headroom clamp.
constexpr double CLAMP_WIDTH_VOLTS = 0.03;
/// Tiny smoothing current in Amperes for splitting `I_gm` smoothly into sourcing and sinking branches.
constexpr double SPLIT_SMOOTH_AMPS = 1.0e-10;
/// Maximum upward step per Newton iteration on `I_ABC` above its turn-on region, in Volts.
constexpr double BIAS_MAX_STEP_VOLTS = 0.2;
/// Margin beyond the headroom boundary that triggers Newton limiting on `OUT`, in Volts.
constexpr double OUT_LIMIT_MARGIN_VOLTS = 0.2;

struct ScalarDeriv {
    double Value = 0.0;
    double Deriv = 0.0;
};

struct SplitCurrent {
    double Pos = 0.0;
    double Neg = 0.0;
    double PosDeriv = 0.0;
    double NegDeriv = 0.0;
};

struct BiasParams {
    double PinConductance = 0.0;
    double PinDrop = 0.0;
    double KneeVolts = 0.0;
    double MaxCurrent = 0.0;
};

struct GmDeriv {
    double Current = 0.0;
    double GmIn = 0.0;
    double GmBias = 0.0;
    double GmSup = 0.0;
};

struct BiasResult {
    double PinCurrent = 0.0;
    double PinConductance = 0.0;
    double ActiveCurrent = 0.0;
    double ActiveBiasDeriv = 0.0;
    double ActiveSupDeriv = 0.0;
};

GmDeriv EvaluateTransconductance(const double v_d, const double effective_gm, const BiasResult &bias) {
    const double tanh_d = std::tanh(effective_gm * v_d);
    return {
        .Current = bias.ActiveCurrent * tanh_d,
        .GmIn = bias.ActiveCurrent * effective_gm * (1.0 - tanh_d * tanh_d),
        .GmBias = tanh_d * bias.ActiveBiasDeriv,
        .GmSup = tanh_d * bias.ActiveSupDeriv,
    };
}

void StampControlledCurrent(MnaSystem &sys,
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
 * @brief   Computes overflow-safe softplus `width * log(1 + exp(u / width))` and its logistic derivative.
 */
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

ScalarDeriv EvaluateBiasSaturation(const double i_pin, const double i_max) {
    const double knee = BIAS_SAT_LINEAR_FRACTION * i_max;
    if (i_pin <= knee) {
        return {.Value = i_pin, .Deriv = 1.0};
    }
    const double span = BIAS_SAT_WIDTH_FRACTION * i_max;
    const double t = std::tanh((i_pin - knee) / span);
    return {.Value = knee + span * t, .Deriv = 1.0 - t * t};
}

BiasResult EvaluateBias(const double v_bias, const ScalarDeriv supply_gate, const BiasParams &bias_params) {
    const ScalarDeriv soft = SmoothPositive(v_bias - bias_params.PinDrop, bias_params.KneeVolts);
    const double i_pin_pos = soft.Value * bias_params.PinConductance;
    const double g_pin_pos = soft.Deriv * bias_params.PinConductance;
    const ScalarDeriv sat = EvaluateBiasSaturation(i_pin_pos, bias_params.MaxCurrent);
    return {
        .PinCurrent = i_pin_pos + BIAS_LEAK_CONDUCTANCE * v_bias,
        .PinConductance = g_pin_pos + BIAS_LEAK_CONDUCTANCE,
        .ActiveCurrent = supply_gate.Value * sat.Value,
        .ActiveBiasDeriv = supply_gate.Value * sat.Deriv * g_pin_pos,
        .ActiveSupDeriv = supply_gate.Deriv * sat.Value,
    };
}

ScalarDeriv EvaluateClamp(const double headroom) {
    const double z = (headroom - CLAMP_OFFSET_VOLTS) / CLAMP_WIDTH_VOLTS;
    const double t = std::tanh(z);
    return {.Value = 0.5 * (1.0 + t), .Deriv = 0.5 * (1.0 - t * t) / CLAMP_WIDTH_VOLTS};
}

/**
 * @brief   Splits a signed current into smooth non-negative parts satisfying `Pos - Neg == current` identically.
 */
SplitCurrent SplitSignedCurrent(const double current) {
    const double hyp = std::hypot(current, SPLIT_SMOOTH_AMPS);
    const double half_eps_sq = 0.5 * SPLIT_SMOOTH_AMPS * SPLIT_SMOOTH_AMPS;
    const double ratio = current / hyp;
    if (current >= 0.0) {
        return {
            .Pos = 0.5 * (current + hyp),
            .Neg = half_eps_sq / (hyp + current),
            .PosDeriv = 0.5 * (1.0 + ratio),
            .NegDeriv = -0.5 * (1.0 - ratio),
        };
    }
    return {
        .Pos = half_eps_sq / (hyp - current),
        .Neg = 0.5 * (-current + hyp),
        .PosDeriv = 0.5 * (1.0 + ratio),
        .NegDeriv = -0.5 * (1.0 - ratio),
    };
}

bool LimitBiasStep(std::vector<double> &x_new,
                   const std::vector<double> &x_old,
                   const int i_abc_node,
                   const int vee_node,
                   const double bias_drop) {
    if (i_abc_node < 0) {
        return false;
    }
    const double v_old = BranchVoltage(x_old, i_abc_node, vee_node);
    const double v_new = BranchVoltage(x_new, i_abc_node, vee_node);
    const double delta = v_new - v_old;
    if (v_new <= bias_drop - 0.1 || delta <= BIAS_MAX_STEP_VOLTS) {
        return false;
    }
    const double v_vee_new = NodeVoltage(x_new, vee_node);
    const double target_bias = std::max(bias_drop, v_old + BIAS_MAX_STEP_VOLTS);
    if (v_new <= target_bias) {
        return false;
    }
    x_new[static_cast<std::size_t>(i_abc_node)] = v_vee_new + target_bias;
    return true;
}

bool LimitOutputStep(std::vector<double> &x_new,
                     const std::vector<double> &x_old,
                     const int out_node,
                     const int vdd_node,
                     const int vee_node,
                     const double headroom) {
    if (out_node < 0) {
        return false;
    }
    const double v_vdd = NodeVoltage(x_new, vdd_node);
    const double v_vee = NodeVoltage(x_new, vee_node);
    if (v_vdd - v_vee <= 2.0 * headroom) {
        return false;
    }
    const double upper = v_vdd - headroom;
    const double lower = v_vee + headroom;
    const double v_old = NodeVoltage(x_old, out_node);
    const double v_new = NodeVoltage(x_new, out_node);
    if (std::abs(v_new - v_old) <= OUT_LIMIT_MARGIN_VOLTS) {
        return false;
    }
    // Land inside the active clamp transition so differential conductance stays strong and Newton does not ping-pong.
    constexpr double KNEE_PULL_IN = 0.05;
    if ((v_old <= upper && v_new > upper + KNEE_PULL_IN) || (v_old > upper && v_new < upper - KNEE_PULL_IN)) {
        x_new[static_cast<std::size_t>(out_node)] = upper - KNEE_PULL_IN;
        return true;
    }
    if ((v_old >= lower && v_new < lower - KNEE_PULL_IN) || (v_old < lower && v_new > lower + KNEE_PULL_IN)) {
        x_new[static_cast<std::size_t>(out_node)] = lower + KNEE_PULL_IN;
        return true;
    }
    return false;
}

} // namespace

/**
 * @brief   Constructs a six-terminal operational transconductance amplifier device.
 * @param[in] in_pos_node  Non-inverting input terminal index (`IN+`), or negative for ground.
 * @param[in] in_neg_node  Inverting input terminal index (`IN-`), or negative for ground.
 * @param[in] i_abc_node   Amplifier bias current pin index (`I_ABC`), or negative for ground.
 * @param[in] vdd_node     Positive supply rail terminal index (`VDD`), or negative for ground.
 * @param[in] vee_node     Negative supply rail terminal index (`VEE`), or negative for ground.
 * @param[in] out_node     Current output terminal index (`OUT`), or negative for ground.
 * @param[in] params       OTA transconductance, bias pin, impedance, headroom, supply current, and linearizing-diode
 *                         parameters.
 */
OtaDevice::OtaDevice(const int in_pos_node,
                     const int in_neg_node,
                     const int i_abc_node,
                     const int vdd_node,
                     const int vee_node,
                     const int out_node,
                     const OtaParameters &params)
    : m_InPosNode(in_pos_node), m_InNegNode(in_neg_node), m_IabcNode(i_abc_node), m_VddNode(vdd_node),
      m_VeeNode(vee_node), m_OutNode(out_node), m_Params(params), m_InputConductance(1.0 / params.InputResistance),
      m_HalfOutputConductance(0.5 / params.OutputResistance), m_BiasPinConductance(1.0 / params.BiasPinResistance),
      m_BiasPinDrop(params.BiasPinDrop), m_BiasKneeVolts(BIAS_KNEE_VOLTS),
      m_EffectiveTransconductance(params.LinearizingDiodes ? params.TransconductancePerAmp / LINEARIZING_DIODE_FACTOR
                                                           : params.TransconductancePerAmp) {
}

/**
 * @brief   Stamps the linearized OTA Jacobian and Norton equivalent current sources into the MNA system.
 * @param[in,out] sys   MNA system receiving matrix and RHS contributions.
 * @param[in]     x     Current Newton iterate vector.
 * @param[in]     time  Time context (unused; the device is purely algebraic).
 */
void OtaDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext & /*time*/) {
    const Evaluation eval = Evaluate(x);
    const double v_sup = BranchVoltage(x, m_VddNode, m_VeeNode);
    const double v_d = BranchVoltage(x, m_InPosNode, m_InNegNode);
    const double v_bias = BranchVoltage(x, m_IabcNode, m_VeeNode);
    const double v_vdd_out = BranchVoltage(x, m_VddNode, m_OutNode);
    const double v_out_vee = BranchVoltage(x, m_OutNode, m_VeeNode);

    // Quiescent supply current from VDD to VEE
    StampConductance(sys, m_VddNode, m_VeeNode, eval.SupplyConductance);
    StampCurrentSource(sys, m_VddNode, m_VeeNode, eval.SupplyCurrent - eval.SupplyConductance * v_sup);

    // Bias current control pin (I_ABC to VEE)
    StampConductance(sys, m_IabcNode, m_VeeNode, eval.BiasPinConductance);
    StampCurrentSource(sys, m_IabcNode, m_VeeNode, eval.BiasPinCurrent - eval.BiasPinConductance * v_bias);

    // Differential input resistance and symmetric rail-referenced output resistance
    StampConductance(sys, m_InPosNode, m_InNegNode, m_InputConductance);
    StampConductance(sys, m_OutNode, m_VddNode, m_HalfOutputConductance);
    StampConductance(sys, m_OutNode, m_VeeNode, m_HalfOutputConductance);

    // Sourcing branch (VDD -> OUT)
    StampControlledCurrent(sys, m_VddNode, m_OutNode, m_InPosNode, m_InNegNode, eval.SrcGmIn);
    StampControlledCurrent(sys, m_VddNode, m_OutNode, m_IabcNode, m_VeeNode, eval.SrcGmBias);
    StampControlledCurrent(sys, m_VddNode, m_OutNode, m_VddNode, m_VeeNode, eval.SrcGmSup);
    StampControlledCurrent(sys, m_VddNode, m_OutNode, m_VddNode, m_OutNode, eval.SrcGClamp);
    const double i_src_eq = eval.SrcCurrent - eval.SrcGmIn * v_d - eval.SrcGmBias * v_bias - eval.SrcGmSup * v_sup
                          - eval.SrcGClamp * v_vdd_out;
    StampCurrentSource(sys, m_VddNode, m_OutNode, i_src_eq);

    // Sinking branch (OUT -> VEE)
    StampControlledCurrent(sys, m_OutNode, m_VeeNode, m_InPosNode, m_InNegNode, eval.SnkGmIn);
    StampControlledCurrent(sys, m_OutNode, m_VeeNode, m_IabcNode, m_VeeNode, eval.SnkGmBias);
    StampControlledCurrent(sys, m_OutNode, m_VeeNode, m_VddNode, m_VeeNode, eval.SnkGmSup);
    StampControlledCurrent(sys, m_OutNode, m_VeeNode, m_OutNode, m_VeeNode, eval.SnkGClamp);
    const double i_snk_eq = eval.SnkCurrent - eval.SnkGmIn * v_d - eval.SnkGmBias * v_bias - eval.SnkGmSup * v_sup
                          - eval.SnkGClamp * v_out_vee;
    StampCurrentSource(sys, m_OutNode, m_VeeNode, i_snk_eq);
}

/**
 * @brief   Returns the exact DC or instantaneous terminal current entering the device at `terminal`.
 * @param[in] terminal  Zero-based terminal index (`0`: IN+, `1`: IN-, `2`: I_ABC, `3`: VDD, `4`: VEE, `5`: OUT).
 * @param[in] x         Real MNA solution vector.
 * @return  Current entering the terminal in Amperes; all six terminals sum identically to zero.
 */
double OtaDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const Evaluation eval = Evaluate(x);
    const double i_ro_pos = m_HalfOutputConductance * BranchVoltage(x, m_OutNode, m_VddNode);
    const double i_ro_neg = m_HalfOutputConductance * BranchVoltage(x, m_OutNode, m_VeeNode);
    const double i_vdd = eval.SupplyCurrent + eval.SrcCurrent - i_ro_pos;
    const double i_vee = -eval.SupplyCurrent - eval.BiasPinCurrent - eval.SnkCurrent - i_ro_neg;
    const double i_out = -eval.SrcCurrent + eval.SnkCurrent + i_ro_pos + i_ro_neg;

    switch (terminal) {
    case 0:
        return eval.InputCurrent;
    case 1:
        return -eval.InputCurrent;
    case 2:
        return eval.BiasPinCurrent;
    case 3:
        return i_vdd;
    case 4:
        return i_vee;
    case 5:
        return i_out;
    default:
        return 0.0;
    }
}

/**
 * @brief   Returns the small-signal AC terminal current phasor matching the stamped Jacobian at `x_dc`.
 * @param[in] terminal  Zero-based terminal index (`0`: IN+, `1`: IN-, `2`: I_ABC, `3`: VDD, `4`: VEE, `5`: OUT).
 * @param[in] x_dc      DC operating-point solution vector.
 * @param[in] x_ac      Complex AC solution vector.
 * @param[in] omega     Angular frequency in rad/s (unused; device is purely algebraic).
 * @return  Complex current phasor entering the terminal in Amperes; all six terminals sum identically to zero.
 */
std::complex<double> OtaDevice::AcTerminalCurrent(const int terminal,
                                                  const std::vector<double> &x_dc,
                                                  const std::vector<std::complex<double>> &x_ac,
                                                  const double /*omega*/) const {
    const Evaluation eval = Evaluate(x_dc);
    const std::complex<double> v_sup = AcBranchVoltage(x_ac, m_VddNode, m_VeeNode);
    const std::complex<double> v_d = AcBranchVoltage(x_ac, m_InPosNode, m_InNegNode);
    const std::complex<double> v_bias = AcBranchVoltage(x_ac, m_IabcNode, m_VeeNode);
    const std::complex<double> v_vdd_out = AcBranchVoltage(x_ac, m_VddNode, m_OutNode);
    const std::complex<double> v_out_vee = AcBranchVoltage(x_ac, m_OutNode, m_VeeNode);

    const std::complex<double> i_in = m_InputConductance * v_d;
    const std::complex<double> i_q = eval.SupplyConductance * v_sup;
    const std::complex<double> i_pin = eval.BiasPinConductance * v_bias;
    const std::complex<double> i_ro_pos = -m_HalfOutputConductance * v_vdd_out;
    const std::complex<double> i_ro_neg = m_HalfOutputConductance * v_out_vee;
    const std::complex<double> i_src =
        eval.SrcGmIn * v_d + eval.SrcGmBias * v_bias + eval.SrcGmSup * v_sup + eval.SrcGClamp * v_vdd_out;
    const std::complex<double> i_snk =
        eval.SnkGmIn * v_d + eval.SnkGmBias * v_bias + eval.SnkGmSup * v_sup + eval.SnkGClamp * v_out_vee;

    switch (terminal) {
    case 0:
        return i_in;
    case 1:
        return -i_in;
    case 2:
        return i_pin;
    case 3:
        return i_q + i_src - i_ro_pos;
    case 4:
        return -i_q - i_pin - i_snk - i_ro_neg;
    case 5:
        return -i_src + i_snk + i_ro_pos + i_ro_neg;
    default:
        return {0.0, 0.0};
    }
}

/**
 * @brief   Moves the OTA's transconductance factor and `I_ABC` bias mirror drop to the run temperature.
 * @details Recomputes from the immutable nominal parameters on every call so repeated temperature sweeps never
 *          compound scaling. At nominal temperature (`IsNominal(thermal)`), exact baseline values are restored.
 * @param[in] thermal  Run temperature and nominal parameter temperature in kelvin.
 */
void OtaDevice::SetTemperature(const ThermalConditions &thermal) {
    const double base_gm = m_Params.LinearizingDiodes ? m_Params.TransconductancePerAmp / LINEARIZING_DIODE_FACTOR
                                                      : m_Params.TransconductancePerAmp;
    if (IsNominal(thermal)) {
        m_EffectiveTransconductance = base_gm;
        m_BiasPinDrop = m_Params.BiasPinDrop;
        m_BiasKneeVolts = BIAS_KNEE_VOLTS;
        return;
    }
    const double temp_k = std::max(thermal.TemperatureKelvin, 1.0);
    const double nom_k = std::max(thermal.NominalKelvin, 1.0);
    m_EffectiveTransconductance = base_gm * (nom_k / temp_k);
    m_BiasPinDrop = std::max(0.0, m_Params.BiasPinDrop + m_Params.BiasPinDropTempco * (temp_k - nom_k));
    m_BiasKneeVolts = BIAS_KNEE_VOLTS * (temp_k / nom_k);
}

/**
 * @brief   Limits Newton steps across the `I_ABC` exponential knee and output rail clamp boundaries.
 * @param[in,out] x_new  Candidate solution vector of the current Newton iteration.
 * @param[in]     x_old  Previous Newton iterate vector.
 * @return  True when any node voltage was clamped to aid convergence.
 */
bool OtaDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    const bool bias_limited = LimitBiasStep(x_new, x_old, m_IabcNode, m_VeeNode, m_BiasPinDrop);
    const bool out_limited = LimitOutputStep(x_new, x_old, m_OutNode, m_VddNode, m_VeeNode, m_Params.Headroom);
    return bias_limited || out_limited;
}

/**
 * @brief   Reports the optional role interfaces implemented by this device.
 * @return  Role table exposing the NonlinearDevice interface.
 */
DeviceRoles OtaDevice::GetRoles() {
    return {.Nonlinear = this};
}

/**
 * @brief   Creates an independent copy of this OTA device.
 * @return  Owning pointer to the cloned device.
 */
std::unique_ptr<Device> OtaDevice::Clone() const {
    return std::make_unique<OtaDevice>(*this);
}

OtaDevice::Evaluation OtaDevice::Evaluate(const std::vector<double> &x) const {
    const double v_sup = BranchVoltage(x, m_VddNode, m_VeeNode);
    const double v_d = BranchVoltage(x, m_InPosNode, m_InNegNode);
    const double v_bias = BranchVoltage(x, m_IabcNode, m_VeeNode);
    const double v_vdd_out = BranchVoltage(x, m_VddNode, m_OutNode);
    const double v_out_vee = BranchVoltage(x, m_OutNode, m_VeeNode);

    const ScalarDeriv supply_gate = EvaluateSupplyGate(v_sup);
    const BiasResult bias = EvaluateBias(v_bias,
                                         supply_gate,
                                         {.PinConductance = m_BiasPinConductance,
                                          .PinDrop = m_BiasPinDrop,
                                          .KneeVolts = m_BiasKneeVolts,
                                          .MaxCurrent = m_Params.MaxBiasCurrent});
    const GmDeriv gm = EvaluateTransconductance(v_d, m_EffectiveTransconductance, bias);
    const SplitCurrent split = SplitSignedCurrent(gm.Current);
    const ScalarDeriv clamp_pos = EvaluateClamp(v_vdd_out - m_Params.Headroom);
    const ScalarDeriv clamp_neg = EvaluateClamp(v_out_vee - m_Params.Headroom);

    return {
        .SupplyCurrent = m_Params.SupplyCurrent * supply_gate.Value,
        .SupplyConductance = m_Params.SupplyCurrent * supply_gate.Deriv,
        .BiasPinCurrent = bias.PinCurrent,
        .BiasPinConductance = bias.PinConductance,
        .InputCurrent = m_InputConductance * v_d,
        .SrcCurrent = clamp_pos.Value * split.Pos,
        .SrcGmIn = clamp_pos.Value * split.PosDeriv * gm.GmIn,
        .SrcGmBias = clamp_pos.Value * split.PosDeriv * gm.GmBias,
        .SrcGmSup = clamp_pos.Value * split.PosDeriv * gm.GmSup,
        .SrcGClamp = clamp_pos.Deriv * split.Pos,
        .SnkCurrent = clamp_neg.Value * split.Neg,
        .SnkGmIn = clamp_neg.Value * split.NegDeriv * gm.GmIn,
        .SnkGmBias = clamp_neg.Value * split.NegDeriv * gm.GmBias,
        .SnkGmSup = clamp_neg.Value * split.NegDeriv * gm.GmSup,
        .SnkGClamp = clamp_neg.Deriv * split.Neg,
    };
}

} // namespace Nodalys
