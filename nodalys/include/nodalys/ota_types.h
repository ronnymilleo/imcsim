/**
 * @file    ota_types.h
 * @brief   Operational transconductance amplifier (LM13700 / CA3080 / CA3094) compact-model parameter structures for
 *          Nodalys.
 */

#ifndef NODALYS_OTA_TYPES_H
#define NODALYS_OTA_TYPES_H

namespace Nodalys {

/**
 * @struct  OtaParameters
 * @brief   Electrical parameters for an operational transconductance amplifier (such as LM13700 / CA3080 / CA3094).
 * @details Models a smooth \f$C^\infty\f$ bias-current sink pin (`I_ABC` to `VEE`), a bias-controlled differential
 *          transconductance \f$I_{\text{gm}} = I_{\text{abc}} \tanh(g_{\text{eff}} v_d)\f$ with optional linearizing
 *          diodes expanding the linear input range by 3x, smooth rail headroom clamping at `VDD - Headroom` and
 *          `VEE + Headroom`, differential input resistance, symmetric rail-referenced output resistance, and quiescent
 *          supply current.
 */
struct OtaParameters {
    double TransconductancePerAmp = 19.2; ///< Small-signal transconductance proportionality factor (gm / I_abc), 1/V.
    double BiasPinDrop = 1.2;             ///< Diode voltage drop from `I_ABC` to `VEE`, in Volts.
    double BiasPinResistance = 100.0;     ///< Dynamic series resistance of the `I_ABC` bias mirror pin, in Ohms.
    double MaxBiasCurrent = 2.0e-3;       ///< Maximum active bias current saturation limit, in Amperes.
    double InputResistance = 100.0e3;     ///< Differential input resistance between `IN+` and `IN-`, in Ohms.
    double OutputResistance = 50.0e6;     ///< Output resistance (split symmetrically to `VDD` and `VEE`), in Ohms.
    double Headroom = 1.2;                ///< Output voltage headroom from `VDD` and `VEE`, in Volts.
    double SupplyCurrent = 1.3e-3;        ///< Quiescent supply current from `VDD` to `VEE`, in Amperes.
    double BiasPinDropTempco = 0.0;       ///< Linear temperature coefficient of `BiasPinDrop`, in V/K (0 disables).
    double InputCapacitance = 0.0;        ///< Optional differential input capacitance (`IN+` to `IN-`), in F.
    double OutputCapacitance = 0.0;       ///< Optional output capacitance (split to `VDD` and `VEE`), in F.
    double DiodeBiasCurrent = 0.0;        ///< Optional per-diode linearizing bias `I_D` (LM13700), in A (0 disables).
    double InputOffsetVoltage = 0.0;      ///< Differential input offset voltage `V_OS` (`v_d_eff = v_d + V_OS`), in V.
    double InputBiasCurrent = 0.0;        ///< Common-mode input bias current `I_B` entering `IN+`/`IN-` to `VEE`, in A.
    double InputOffsetCurrent = 0.0;      ///< Differential input offset current `I_OS = I_B+ - I_B-`, in A.
    double NoiseDensityVPerSqrtHz = 0.0;  ///< Input-referred noise at `I_ABC = 500 uA`, in V/sqrt(Hz) (0 disables).
    bool LinearizingDiodes = false;       ///< True when input linearizing diodes are enabled (~3x wider linear range).

    /**
     * @brief   Compares two OtaParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const OtaParameters &) const = default;
};

/**
 * @struct  OtaBufferParameters
 * @brief   Electrical parameters for an uncommitted LM13700 NPN Darlington output buffer.
 * @details Lowered into two Gummel-Poon NPN transistors (`Q1` driving `Q2` with collectors tied to `VDD`), with `Q2`
 *          area-scaled by `OutputAreaScale` so the output transistor carries up to 20 mA while preserving the input
 *          transistor's low base current (~0.5 uA typical at +/-15 V with a 5 kOhm pull-down to `V-`).
 */
struct OtaBufferParameters {
    double SaturationCurrent = 1.0e-15;    ///< Input NPN `IS`, in Amperes.
    double ForwardBeta = 75.0;             ///< Forward current gain `BF` of each NPN stage.
    double EarlyVoltage = 80.0;            ///< Forward Early voltage `VAF`, in Volts (0 disables).
    double ForwardKneeCurrent = 5.0e-3;    ///< Input NPN high-injection knee `IKF`, in Amperes (0 disables).
    double BaseResistance = 50.0;          ///< Input NPN base series resistance `RB`, in Ohms.
    double CollectorResistance = 20.0;     ///< Input NPN collector series resistance `RC`, in Ohms.
    double EmitterResistance = 10.0;       ///< Input NPN emitter series resistance `RE`, in Ohms.
    double EmitterCapacitance = 2.0e-12;   ///< Input NPN zero-bias BE depletion capacitance `CJE`, in Farads.
    double CollectorCapacitance = 1.0e-12; ///< Input NPN zero-bias BC depletion capacitance `CJC`, in Farads.
    double TransitTime = 0.5e-9;           ///< Forward transit time `TF` of each NPN stage, in seconds.
    double OutputAreaScale = 5.0;          ///< Area ratio of output NPN `Q2` relative to input NPN `Q1`.

    /**
     * @brief   Compares two OtaBufferParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const OtaBufferParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_OTA_TYPES_H
