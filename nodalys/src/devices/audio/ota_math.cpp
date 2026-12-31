/**
 * @file    ota_math.cpp
 * @brief   Pure smooth-model math helpers and constants shared by the Nodalys operational transconductance amplifier.
 */

#include "devices/audio/ota_math.h"

#include <cmath>

namespace Nodalys {

namespace {

OtaScalarDeriv SmoothPositive(const double u, const double width) {
    const double z = u / width;
    if (z > 0.0) {
        const double e = std::exp(-z);
        return {.Value = u + width * std::log1p(e), .Deriv = 1.0 / (1.0 + e)};
    }
    const double e = std::exp(z);
    return {.Value = width * std::log1p(e), .Deriv = e / (1.0 + e)};
}

OtaScalarDeriv EvaluateBiasSaturation(const double i_pin, const double i_max) {
    const double knee = OTA_BIAS_SAT_LINEAR_FRACTION * i_max;
    if (i_pin <= knee) {
        return {.Value = i_pin, .Deriv = 1.0};
    }
    const double span = OTA_BIAS_SAT_WIDTH_FRACTION * i_max;
    const double t = std::tanh((i_pin - knee) / span);
    return {.Value = knee + span * t, .Deriv = 1.0 - t * t};
}

} // namespace

/**
 * @brief   Evaluates the smooth supply turn-on gate scaling quiescent and active currents above zero rail voltage.
 * @param[in] v_sup  Supply voltage `VDD - VEE` in Volts.
 * @return  Gate value in `[0, 1)` and its derivative with respect to `v_sup`.
 */
OtaScalarDeriv EvaluateOtaSupplyGate(const double v_sup) {
    if (v_sup <= 0.0) {
        return {};
    }
    const double t = std::tanh(v_sup / OTA_SUPPLY_KNEE_VOLTS);
    return {.Value = t, .Deriv = (1.0 - t * t) / OTA_SUPPLY_KNEE_VOLTS};
}

/**
 * @brief   Evaluates the `I_ABC` bias mirror pin current and saturated active bias current.
 * @param[in] v_bias       Bias pin voltage `I_ABC - VEE` in Volts.
 * @param[in] supply_gate  Supply turn-on gate and derivative.
 * @param[in] bias_params  Temperature-adjusted bias mirror parameters.
 * @return  Pin current, active current, and exact partial derivatives.
 */
OtaBiasResult EvaluateOtaBias(const double v_bias, const OtaScalarDeriv supply_gate, const OtaBiasParams &bias_params) {
    const OtaScalarDeriv soft = SmoothPositive(v_bias - bias_params.PinDrop, bias_params.KneeVolts);
    const double i_pin_pos = soft.Value * bias_params.PinConductance;
    const double g_pin_pos = soft.Deriv * bias_params.PinConductance;
    const OtaScalarDeriv sat = EvaluateBiasSaturation(i_pin_pos, bias_params.MaxCurrent);
    return {
        .PinCurrent = i_pin_pos + OTA_BIAS_LEAK_CONDUCTANCE * v_bias,
        .PinConductance = g_pin_pos + OTA_BIAS_LEAK_CONDUCTANCE,
        .ActiveCurrent = supply_gate.Value * sat.Value,
        .ActiveBiasDeriv = supply_gate.Value * sat.Deriv * g_pin_pos,
        .ActiveSupDeriv = supply_gate.Deriv * sat.Value,
    };
}

/**
 * @brief   Evaluates the differential `tanh` transconductance output current and partial derivatives.
 * @param[in] v_d           Differential input voltage `IN+ - IN-` in Volts.
 * @param[in] effective_gm  Effective proportionality factor `gm / I_abc` in 1/V.
 * @param[in] bias          Evaluated bias current and derivatives.
 * @return  Core output current and partial derivatives with respect to `v_d`, `v_bias`, and `v_sup`.
 */
OtaGmDeriv EvaluateOtaTransconductance(const double v_d, const double effective_gm, const OtaBiasResult &bias) {
    const double tanh_d = std::tanh(effective_gm * v_d);
    return {
        .Current = bias.ActiveCurrent * tanh_d,
        .GmIn = bias.ActiveCurrent * effective_gm * (1.0 - tanh_d * tanh_d),
        .GmBias = tanh_d * bias.ActiveBiasDeriv,
        .GmSup = tanh_d * bias.ActiveSupDeriv,
    };
}

/**
 * @brief   Evaluates differential input current including the optional explicit LM13700 translinear diode bridge.
 * @param[in] v_d                 Differential input voltage `IN+ - IN-` in Volts.
 * @param[in] effective_gm        Effective proportionality factor `1 / (2 V_T)` in 1/V.
 * @param[in] input_conductance   Internal linear input conductance `1 / R_in` in Siemens.
 * @param[in] diode_bias_current  Per-diode bias current `I_D` in Amperes (0 disables the bridge).
 * @param[in] supply_gate         Supply turn-on gate and derivative scaling the active diode bias current.
 * @return  Differential input current entering `IN+` (leaving `IN-`) and derivatives with respect to `v_d` and `v_sup`.
 */
OtaInputBridgeResult EvaluateOtaInputBridge(const double v_d,
                                            const double effective_gm,
                                            const double input_conductance,
                                            const double diode_bias_current,
                                            const OtaScalarDeriv supply_gate) {
    if (diode_bias_current <= 0.0) {
        return {.Current = input_conductance * v_d, .GIn = input_conductance, .GSup = 0.0};
    }
    const double tanh_d = std::tanh(effective_gm * v_d);
    const double sech2 = 1.0 - tanh_d * tanh_d;
    const double i_d_act = supply_gate.Value * diode_bias_current;
    return {
        .Current = input_conductance * v_d + i_d_act * tanh_d,
        .GIn = input_conductance + i_d_act * effective_gm * sech2,
        .GSup = supply_gate.Deriv * diode_bias_current * tanh_d,
    };
}

/**
 * @brief   Evaluates the smooth output rail headroom clamp factor and its derivative.
 * @param[in] headroom  Remaining voltage margin before the headroom limit, in Volts.
 * @return  Clamp factor in `(0, 1)` and its derivative with respect to `headroom`.
 */
OtaScalarDeriv EvaluateOtaClamp(const double headroom) {
    const double z = (headroom - OTA_CLAMP_OFFSET_VOLTS) / OTA_CLAMP_WIDTH_VOLTS;
    const double t = std::tanh(z);
    return {.Value = 0.5 * (1.0 + t), .Deriv = 0.5 * (1.0 - t * t) / OTA_CLAMP_WIDTH_VOLTS};
}

/**
 * @brief   Splits a signed current into smooth non-negative parts satisfying `Pos - Neg == current` identically.
 * @param[in] current  Signed current to split, in Amperes.
 * @return  Non-negative sourcing/sinking parts and their derivatives with respect to `current`.
 */
OtaSplitCurrent SplitOtaSignedCurrent(const double current) {
    const double hyp = std::hypot(current, OTA_SPLIT_SMOOTH_AMPS);
    const double half_eps_sq = 0.5 * OTA_SPLIT_SMOOTH_AMPS * OTA_SPLIT_SMOOTH_AMPS;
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

} // namespace Nodalys
