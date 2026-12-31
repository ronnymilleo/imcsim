/**
 * @file    ota_device.cpp
 * @brief   Smooth differentiable operational transconductance amplifier (LM13700 / CA3080 / CA3094) device for Nodalys.
 */

#include "devices/audio/ota_device.h"

#include "devices/audio/ota_math.h"
#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cmath>

namespace Nodalys {

namespace {

/// Maximum upward step per Newton iteration on `I_ABC` above its turn-on region, in Volts.
constexpr double BIAS_MAX_STEP_VOLTS = 0.2;
/// Margin beyond the headroom boundary that triggers Newton limiting on `OUT`, in Volts.
constexpr double OUT_LIMIT_MARGIN_VOLTS = 0.2;

/**
 * @struct  OtaBranchNodes
 * @brief   Node indices and differential voltages shared by an OTA output branch stamp.
 */
struct OtaBranchNodes {
    int OutPos = -1;
    int OutNeg = -1;
    int InPos = -1;
    int InNeg = -1;
    int Bias = -1;
    int Vdd = -1;
    int Vee = -1;
    double Vd = 0.0;
    double VBias = 0.0;
    double VSup = 0.0;
    double VClamp = 0.0;
};

/**
 * @struct  OtaBranchLinearization
 * @brief   Linearized current and partial derivatives for a single sourcing or sinking OTA output branch.
 */
struct OtaBranchLinearization {
    double Current = 0.0;
    double GmIn = 0.0;
    double GmBias = 0.0;
    double GmSup = 0.0;
    double GClamp = 0.0;
};

/**
 * @struct  OtaOutputPair
 * @brief   Linearized sourcing and sinking output branches for one OTA operating point.
 */
struct OtaOutputPair {
    OtaBranchLinearization Src;
    OtaBranchLinearization Snk;
};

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

void StampOutputBranch(MnaSystem &sys, const OtaBranchNodes &nodes, const OtaBranchLinearization &branch) {
    StampControlledCurrent(sys, nodes.OutPos, nodes.OutNeg, nodes.InPos, nodes.InNeg, branch.GmIn);
    StampControlledCurrent(sys, nodes.OutPos, nodes.OutNeg, nodes.Bias, nodes.Vee, branch.GmBias);
    StampControlledCurrent(sys, nodes.OutPos, nodes.OutNeg, nodes.Vdd, nodes.Vee, branch.GmSup);
    StampControlledCurrent(sys, nodes.OutPos, nodes.OutNeg, nodes.OutPos, nodes.OutNeg, branch.GClamp);
    const double i_eq = branch.Current - branch.GmIn * nodes.Vd - branch.GmBias * nodes.VBias
                      - branch.GmSup * nodes.VSup - branch.GClamp * nodes.VClamp;
    StampCurrentSource(sys, nodes.OutPos, nodes.OutNeg, i_eq);
}

void StampInputBias(MnaSystem &sys,
                    const int pin_node,
                    const OtaBranchNodes &nodes,
                    const double current,
                    const double gm_sup) {
    if (gm_sup != 0.0) {
        StampControlledCurrent(sys, pin_node, nodes.Vee, nodes.Vdd, nodes.Vee, gm_sup);
    }
    const double i_eq = current - gm_sup * nodes.VSup;
    if (i_eq != 0.0) {
        StampCurrentSource(sys, pin_node, nodes.Vee, i_eq);
    }
}

void StampDifferentialInput(MnaSystem &sys,
                            const OtaBranchNodes &nodes,
                            const double current,
                            const double g_in,
                            const double gm_sup) {
    StampConductance(sys, nodes.InPos, nodes.InNeg, g_in);
    if (gm_sup != 0.0) {
        StampControlledCurrent(sys, nodes.InPos, nodes.InNeg, nodes.Vdd, nodes.Vee, gm_sup);
    }
    const double i_in_eq = current - g_in * nodes.Vd - gm_sup * nodes.VSup;
    if (i_in_eq != 0.0) {
        StampCurrentSource(sys, nodes.InPos, nodes.InNeg, i_in_eq);
    }
}

OtaBranchLinearization
BuildOutputBranch(const OtaGmDeriv &gm, const double part, const double part_deriv, const OtaScalarDeriv &clamp) {
    return {.Current = clamp.Value * part,
            .GmIn = clamp.Value * part_deriv * gm.GmIn,
            .GmBias = clamp.Value * part_deriv * gm.GmBias,
            .GmSup = clamp.Value * part_deriv * gm.GmSup,
            .GClamp = clamp.Deriv * part};
}

OtaOutputPair
EvaluateOutputBranches(const OtaGmDeriv &gm, const double v_vdd_out, const double v_out_vee, const double headroom) {
    const OtaSplitCurrent split = SplitOtaSignedCurrent(gm.Current);
    const OtaScalarDeriv clamp_pos = EvaluateOtaClamp(v_vdd_out - headroom);
    const OtaScalarDeriv clamp_neg = EvaluateOtaClamp(v_out_vee - headroom);
    return {.Src = BuildOutputBranch(gm, split.Pos, split.PosDeriv, clamp_pos),
            .Snk = BuildOutputBranch(gm, split.Neg, split.NegDeriv, clamp_neg)};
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
      m_BiasPinDrop(params.BiasPinDrop), m_BiasKneeVolts(OTA_BIAS_KNEE_VOLTS),
      m_EffectiveTransconductance(params.LinearizingDiodes
                                      ? params.TransconductancePerAmp / OTA_LINEARIZING_DIODE_FACTOR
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

    // Quiescent supply current (plus 2*I_D when explicit diode bias is active) from VDD to VEE
    StampConductance(sys, m_VddNode, m_VeeNode, eval.SupplyConductance);
    StampCurrentSource(sys, m_VddNode, m_VeeNode, eval.SupplyCurrent - eval.SupplyConductance * v_sup);

    // Bias current control pin (I_ABC to VEE) and output resistance
    StampConductance(sys, m_IabcNode, m_VeeNode, eval.BiasPinConductance);
    StampCurrentSource(sys, m_IabcNode, m_VeeNode, eval.BiasPinCurrent - eval.BiasPinConductance * v_bias);
    StampConductance(sys, m_OutNode, m_VddNode, m_HalfOutputConductance);
    StampConductance(sys, m_OutNode, m_VeeNode, m_HalfOutputConductance);

    // Differential input network, input bias currents to VEE, and sourcing/sinking branches
    OtaBranchNodes nodes{.OutPos = m_VddNode,
                         .OutNeg = m_OutNode,
                         .InPos = m_InPosNode,
                         .InNeg = m_InNegNode,
                         .Bias = m_IabcNode,
                         .Vdd = m_VddNode,
                         .Vee = m_VeeNode,
                         .Vd = v_d,
                         .VBias = v_bias,
                         .VSup = v_sup,
                         .VClamp = v_vdd_out};
    StampDifferentialInput(sys, nodes, eval.InputCurrent, eval.InputConductance, eval.InputGmSup);
    StampInputBias(sys, m_InPosNode, nodes, eval.BiasPosCurrent, eval.BiasPosGmSup);
    StampInputBias(sys, m_InNegNode, nodes, eval.BiasNegCurrent, eval.BiasNegGmSup);
    StampOutputBranch(sys, nodes, {eval.Src.Current, eval.Src.GmIn, eval.Src.GmBias, eval.Src.GmSup, eval.Src.GClamp});
    nodes.OutPos = m_OutNode;
    nodes.OutNeg = m_VeeNode;
    nodes.VClamp = v_out_vee;
    StampOutputBranch(sys, nodes, {eval.Snk.Current, eval.Snk.GmIn, eval.Snk.GmBias, eval.Snk.GmSup, eval.Snk.GClamp});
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
    const double i_vdd = eval.SupplyCurrent + eval.Src.Current - i_ro_pos;
    const double i_vee = -eval.SupplyCurrent - eval.BiasPinCurrent - eval.Snk.Current - i_ro_neg - eval.BiasPosCurrent
                       - eval.BiasNegCurrent;
    const double i_out = -eval.Src.Current + eval.Snk.Current + i_ro_pos + i_ro_neg;

    switch (terminal) {
    case 0:
        return eval.InputCurrent + eval.BiasPosCurrent;
    case 1:
        return -eval.InputCurrent + eval.BiasNegCurrent;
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

    const std::complex<double> i_in = eval.InputConductance * v_d + eval.InputGmSup * v_sup;
    const std::complex<double> i_b_pos = eval.BiasPosGmSup * v_sup;
    const std::complex<double> i_b_neg = eval.BiasNegGmSup * v_sup;
    const std::complex<double> i_q = eval.SupplyConductance * v_sup;
    const std::complex<double> i_pin = eval.BiasPinConductance * v_bias;
    const std::complex<double> i_ro_pos = -m_HalfOutputConductance * v_vdd_out;
    const std::complex<double> i_ro_neg = m_HalfOutputConductance * v_out_vee;
    const std::complex<double> i_src =
        eval.Src.GmIn * v_d + eval.Src.GmBias * v_bias + eval.Src.GmSup * v_sup + eval.Src.GClamp * v_vdd_out;
    const std::complex<double> i_snk =
        eval.Snk.GmIn * v_d + eval.Snk.GmBias * v_bias + eval.Snk.GmSup * v_sup + eval.Snk.GClamp * v_out_vee;

    switch (terminal) {
    case 0:
        return i_in + i_b_pos;
    case 1:
        return -i_in + i_b_neg;
    case 2:
        return i_pin;
    case 3:
        return i_q + i_src - i_ro_pos;
    case 4:
        return -i_q - i_pin - i_snk - i_ro_neg - i_b_pos - i_b_neg;
    case 5:
        return -i_src + i_snk + i_ro_pos + i_ro_neg;
    default:
        return {0.0, 0.0};
    }
}

/**
 * @brief   Returns the output noise variance contribution (V^2/Hz) of the OTA at one operating point.
 * @details Scales the calibrated input-referred noise density at `I_ABC = 500 uA` by `sqrt(I_ref / I_abc_act)` to
 *          follow differential-pair shot-noise physics, and injects the resulting output noise current symmetrically
 *          between `OUT` and the supply rails (`VDD`, `VEE`). Returns `0.0` when `NoiseDensityVPerSqrtHz <= 0`.
 * @param[in] x_dc          DC operating-point solution vector.
 * @param[in] adjoint       Complex adjoint solution vector mapping branch currents to the output node.
 * @param[in] frequency_hz  Frequency in Hertz (unused; broadband white noise model).
 * @return  Noise variance contribution at the output node in V^2/Hz.
 */
double OtaDevice::OutputNoiseVariance(const std::vector<double> &x_dc,
                                      const std::vector<std::complex<double>> &adjoint,
                                      const double /*frequency_hz*/) const {
    if (m_Params.NoiseDensityVPerSqrtHz <= 0.0) {
        return 0.0;
    }
    const Evaluation eval = Evaluate(x_dc);
    const double gm_eff = eval.Src.GmIn - eval.Snk.GmIn;
    if (eval.ActiveBiasCurrent <= 0.0 || gm_eff <= 0.0) {
        return 0.0;
    }
    const double i_n_eff = m_Params.NoiseDensityVPerSqrtHz * gm_eff;
    const double s_i_out = (i_n_eff * i_n_eff) * (OTA_NOISE_REF_BIAS_AMPS / eval.ActiveBiasCurrent);
    const std::complex<double> transfer =
        0.5 * (AcBranchVoltage(adjoint, m_OutNode, m_VddNode) + AcBranchVoltage(adjoint, m_OutNode, m_VeeNode));
    return s_i_out * std::norm(transfer);
}

/**
 * @brief   Moves the OTA's transconductance factor and `I_ABC` bias mirror drop to the run temperature.
 * @details Recomputes from the immutable nominal parameters on every call so repeated temperature sweeps never
 *          compound scaling. At nominal temperature (`IsNominal(thermal)`), exact baseline values are restored.
 * @param[in] thermal  Run temperature and nominal parameter temperature in kelvin.
 */
void OtaDevice::SetTemperature(const ThermalConditions &thermal) {
    const double base_gm = m_Params.LinearizingDiodes ? m_Params.TransconductancePerAmp / OTA_LINEARIZING_DIODE_FACTOR
                                                      : m_Params.TransconductancePerAmp;
    if (IsNominal(thermal)) {
        m_EffectiveTransconductance = base_gm;
        m_BiasPinDrop = m_Params.BiasPinDrop;
        m_BiasKneeVolts = OTA_BIAS_KNEE_VOLTS;
        return;
    }
    const double temp_k = std::max(thermal.TemperatureKelvin, 1.0);
    const double nom_k = std::max(thermal.NominalKelvin, 1.0);
    m_EffectiveTransconductance = base_gm * (nom_k / temp_k);
    m_BiasPinDrop = std::max(0.0, m_Params.BiasPinDrop + m_Params.BiasPinDropTempco * (temp_k - nom_k));
    m_BiasKneeVolts = OTA_BIAS_KNEE_VOLTS * (temp_k / nom_k);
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

    const OtaScalarDeriv supply_gate = EvaluateOtaSupplyGate(v_sup);
    const double total_supply = m_Params.SupplyCurrent + 2.0 * m_Params.DiodeBiasCurrent;
    const OtaBiasParams bias_params{m_BiasPinConductance, m_BiasPinDrop, m_BiasKneeVolts, m_Params.MaxBiasCurrent};
    const OtaBiasResult bias = EvaluateOtaBias(v_bias, supply_gate, bias_params);
    const OtaGmDeriv gm =
        EvaluateOtaTransconductance(v_d + m_Params.InputOffsetVoltage, m_EffectiveTransconductance, bias);
    const OtaInputBridgeResult input = EvaluateOtaInputBridge(v_d,
                                                              m_EffectiveTransconductance,
                                                              m_InputConductance,
                                                              m_Params.DiodeBiasCurrent,
                                                              supply_gate);
    const double i_b_pos = m_Params.InputBiasCurrent + 0.5 * m_Params.InputOffsetCurrent;
    const double i_b_neg = m_Params.InputBiasCurrent - 0.5 * m_Params.InputOffsetCurrent;
    const OtaOutputPair out = EvaluateOutputBranches(gm, v_vdd_out, v_out_vee, m_Params.Headroom);
    return {.SupplyCurrent = total_supply * supply_gate.Value,
            .SupplyConductance = total_supply * supply_gate.Deriv,
            .BiasPinCurrent = bias.PinCurrent,
            .BiasPinConductance = bias.PinConductance,
            .InputCurrent = input.Current,
            .InputConductance = input.GIn,
            .InputGmSup = input.GSup,
            .BiasPosCurrent = i_b_pos * supply_gate.Value,
            .BiasPosGmSup = i_b_pos * supply_gate.Deriv,
            .BiasNegCurrent = i_b_neg * supply_gate.Value,
            .BiasNegGmSup = i_b_neg * supply_gate.Deriv,
            .ActiveBiasCurrent = bias.ActiveCurrent,
            .Src = {out.Src.Current, out.Src.GmIn, out.Src.GmBias, out.Src.GmSup, out.Src.GClamp},
            .Snk = {out.Snk.Current, out.Snk.GmIn, out.Snk.GmBias, out.Snk.GmSup, out.Snk.GClamp}};
}

} // namespace Nodalys
