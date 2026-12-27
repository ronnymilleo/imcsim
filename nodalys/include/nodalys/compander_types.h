/**
 * @file    compander_types.h
 * @brief   Dual compander (NE570 / SA571 / V571) compact-model parameter structures for Nodalys.
 */

#ifndef NODALYS_COMPANDER_TYPES_H
#define NODALYS_COMPANDER_TYPES_H

namespace Nodalys {

/**
 * @enum    CompanderMode
 * @brief   Operating mode of a dual gain-control compander section.
 */
enum class CompanderMode {
    COMPRESSOR, ///< 2:1 compressor (gain cell in feedback; rectifier senses output).
    EXPANDER,   ///< 1:2 expander (gain cell in forward path; rectifier senses input).
};

/**
 * @struct  CompanderParameters
 * @brief   Electrical parameters for a single section of a dual compander (such as NE570 / SA571 / V571).
 * @details Models a smooth C^1 full-wave rectifier driving the external `CRECT` timing capacitor across internal
 *          `RectifierResistance` (giving \f$\tau = R_{\text{rect}} C_{\text{rect}}\f$), a variable-gain cell with
 *          2:1 compression or 1:2 expansion centered at `ReferenceVoltage`, internal `VREF` bias generation, and a
 *          smooth C^1 output rail limiter with `Headroom` from `VDD` and `GND`.
 */
struct CompanderParameters {
    CompanderMode Mode = CompanderMode::COMPRESSOR;
    double ReferenceVoltage = 0.775;     ///< 0 dB unity-gain RMS reference voltage, in Volts.
    double MaxGain = 100.0;              ///< Maximum compressor gain (and inverse min expander gain), V/V.
    double RectifierResistance = 10.0e3; ///< Internal CRECT discharge resistance (tau = Rrect * Crect), Ohms.
    double InputResistance = 20.0e3;     ///< Signal input resistance to VREF, in Ohms.
    double OutputResistance = 100.0;     ///< Output resistance of OUT and VREF, in Ohms.
    double BiasRatio = 0.5;              ///< Internal VREF bias voltage as a fraction of VDD.
    double Headroom = 0.7;               ///< Output rail headroom from VDD and GND, in Volts.
    double SupplyCurrent = 1.6e-3;       ///< Quiescent supply current per section from VDD to GND, in Amperes.

    /**
     * @brief   Compares two CompanderParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const CompanderParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_COMPANDER_TYPES_H
