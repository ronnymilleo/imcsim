/**
 * @file    ota_math.h
 * @brief   Pure smooth-model math helpers and constants shared by the Nodalys operational transconductance amplifier.
 */

#ifndef NODALYS_OTA_MATH_H
#define NODALYS_OTA_MATH_H

namespace Nodalys {

// Model constants
/// Soft knee voltage for turning on quiescent supply and bias current above zero rail voltage, in Volts.
inline constexpr double OTA_SUPPLY_KNEE_VOLTS = 0.5;
/// Thermal voltage used as the smooth knee of the `I_ABC` diode-like current mirror, in Volts.
inline constexpr double OTA_BIAS_KNEE_VOLTS = 0.02585;
/// Tiny leak conductance on `I_ABC` so the pin remains nonsingular even when driven negative, in Siemens.
inline constexpr double OTA_BIAS_LEAK_CONDUCTANCE = 1.0e-12;
/// Fraction of `MaxBiasCurrent` that stays strictly linear before smooth `tanh` saturation begins.
inline constexpr double OTA_BIAS_SAT_LINEAR_FRACTION = 0.90;
/// Width of the `I_ABC` saturation `tanh` roll-off as a fraction of `MaxBiasCurrent`.
inline constexpr double OTA_BIAS_SAT_WIDTH_FRACTION = 0.10;
/// Legacy linearizing-diode approximation factor expanding differential input range by roughly 3x.
inline constexpr double OTA_LINEARIZING_DIODE_FACTOR = 3.0;
/// Maximum per-diode linearizing bias current `I_D` (matches the 2 mA TI `SNOSBW2` pin rating), in Amperes.
inline constexpr double OTA_MAX_DIODE_BIAS_CURRENT_AMPS = 1.0e-3;
/// Reference bias current at which `NoiseDensityVPerSqrtHz` is calibrated (TI `SNOSBW2` / `FN475`), in Amperes.
inline constexpr double OTA_NOISE_REF_BIAS_AMPS = 500.0e-6;
/// Offset in Volts shifting the output headroom clamp knee so current reaches ~0.1% right at the headroom limit.
inline constexpr double OTA_CLAMP_OFFSET_VOLTS = 0.10;
/// Transition width in Volts for the smooth output rail headroom clamp.
inline constexpr double OTA_CLAMP_WIDTH_VOLTS = 0.03;
/// Tiny smoothing current in Amperes for splitting `I_gm` smoothly into sourcing and sinking branches.
inline constexpr double OTA_SPLIT_SMOOTH_AMPS = 1.0e-10;

/**
 * @struct  OtaScalarDeriv
 * @brief   Value and first derivative of a smooth scalar activation function.
 */
struct OtaScalarDeriv {
    double Value = 0.0;
    double Deriv = 0.0;
};

/**
 * @struct  OtaSplitCurrent
 * @brief   Smooth non-negative split satisfying `Pos - Neg == current` identically.
 */
struct OtaSplitCurrent {
    double Pos = 0.0;
    double Neg = 0.0;
    double PosDeriv = 0.0;
    double NegDeriv = 0.0;
};

/**
 * @struct  OtaBiasParams
 * @brief   Effective `I_ABC` bias-pin parameters at the active run temperature.
 */
struct OtaBiasParams {
    double PinConductance = 0.0;
    double PinDrop = 0.0;
    double KneeVolts = 0.0;
    double MaxCurrent = 0.0;
};

/**
 * @struct  OtaBiasResult
 * @brief   Evaluated `I_ABC` pin current, active bias current, and partial derivatives.
 */
struct OtaBiasResult {
    double PinCurrent = 0.0;
    double PinConductance = 0.0;
    double ActiveCurrent = 0.0;
    double ActiveBiasDeriv = 0.0;
    double ActiveSupDeriv = 0.0;
};

/**
 * @struct  OtaGmDeriv
 * @brief   Core differential transconductance output current and partial derivatives.
 */
struct OtaGmDeriv {
    double Current = 0.0;
    double GmIn = 0.0;
    double GmBias = 0.0;
    double GmSup = 0.0;
};

/**
 * @struct  OtaInputBridgeResult
 * @brief   Differential input current and derivatives including optional explicit LM13700 diode bridge.
 */
struct OtaInputBridgeResult {
    double Current = 0.0;
    double GIn = 0.0;
    double GSup = 0.0;
};

// Pure evaluation helpers
OtaScalarDeriv EvaluateOtaSupplyGate(double v_sup);
OtaBiasResult EvaluateOtaBias(double v_bias, OtaScalarDeriv supply_gate, const OtaBiasParams &bias_params);
OtaGmDeriv EvaluateOtaTransconductance(double v_d, double effective_gm, const OtaBiasResult &bias);
OtaInputBridgeResult EvaluateOtaInputBridge(double v_d,
                                            double effective_gm,
                                            double input_conductance,
                                            double diode_bias_current,
                                            OtaScalarDeriv supply_gate);
OtaScalarDeriv EvaluateOtaClamp(double headroom);
OtaSplitCurrent SplitOtaSignedCurrent(double current);

} // namespace Nodalys

#endif // NODALYS_OTA_MATH_H
