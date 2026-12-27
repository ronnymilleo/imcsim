/**
 * @file    linear_regulator_types.h
 * @brief   Linear voltage regulator (78Lxx / 78xx / 79xx / LM317) parameter structures for Nodalys.
 */

#ifndef NODALYS_LINEAR_REGULATOR_TYPES_H
#define NODALYS_LINEAR_REGULATOR_TYPES_H

namespace Nodalys {

/**
 * @struct  LinearRegulatorParameters
 * @brief   Electrical parameters for a three-terminal fixed or adjustable linear voltage regulator (`IN`, `REF`,
 *          `OUT`).
 * @details Positive `RegulatedVoltage` models positive regulators (78Lxx, 78xx, LM317) and negative values model
 *          negative regulators (79xx). Fixed regulators label terminal `REF` as `GND`; adjustable regulators
 *          (`IsAdjustable = true`, such as LM317) label it `ADJ` and push `QuiescentCurrent` out of `ADJ`.
 */
struct LinearRegulatorParameters {
    double RegulatedVoltage = 15.0;   ///< Nominal V(OUT) - V(REF), Volts (+ for 78xx/LM317, - for 79xx).
    double DropoutVoltage = 2.0;      ///< Minimum |IN - OUT| headroom before dropout, Volts.
    double OutputResistance = 0.05;   ///< Closed-loop output resistance (load regulation), Ohms.
    double CurrentLimit = 1.0;        ///< Output load current limit, Amperes.
    double QuiescentCurrent = 4.5e-3; ///< Quiescent/adjust current from IN to REF, Amperes.
    double PsrrDecibels = 60.0;       ///< Power-supply rejection ratio (IN to OUT ripple attenuation), dB.
    bool IsAdjustable = false;        ///< True for adjustable regulators (LM317: pins/UI label ADJ).

    /**
     * @brief   Compares two LinearRegulatorParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const LinearRegulatorParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_LINEAR_REGULATOR_TYPES_H
