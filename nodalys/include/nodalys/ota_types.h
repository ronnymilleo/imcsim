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
    bool LinearizingDiodes = false;       ///< True when input linearizing diodes are enabled (~3x wider linear range).

    /**
     * @brief   Compares two OtaParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const OtaParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_OTA_TYPES_H
