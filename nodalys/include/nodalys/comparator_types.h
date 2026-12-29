/**
 * @file    comparator_types.h
 * @brief   Analog voltage comparator (LM311 / LM393 / TLV3501) compact-model parameter structures for Nodalys.
 */

#ifndef NODALYS_COMPARATOR_TYPES_H
#define NODALYS_COMPARATOR_TYPES_H

namespace Nodalys {

/**
 * @enum    ComparatorOutputStage
 * @brief   Output driver topology of an analog voltage comparator.
 */
enum class ComparatorOutputStage {
    OPEN_COLLECTOR, ///< Pulls `OUT` down to `VEE + NegativeHeadroom` when low; releases to high-Z leakage when high.
    PUSH_PULL,      ///< Drives `OUT` actively between `VEE + NegativeHeadroom` and `VDD - PositiveHeadroom`.
};

/**
 * @struct  ComparatorParameters
 * @brief   Electrical parameters for an analog voltage comparator (such as LM311 / LM393 / TLV3501).
 * @details Models differential input resistance, a smooth \f$\tanh\f$ threshold with optional internal hysteresis and
 *          first-order RC propagation delay, either an open-collector sink or a push-pull rail driver with smooth
 *          current limiting, pull-up leakage to `VEE`, and supply-gated quiescent current from `VDD` to `VEE`.
 */
struct ComparatorParameters {
    ComparatorOutputStage OutputStage = ComparatorOutputStage::OPEN_COLLECTOR; ///< Active output stage topology.
    double OpenLoopGain = 200.0e3;             ///< Small-signal differential voltage gain at threshold, V/V.
    double InputResistance = 10.0e6;           ///< Differential input resistance between `IN+` and `IN-`, in Ohms.
    double SinkResistance = 10.0;              ///< On-state output resistance of the sink (and source) driver, in Ohms.
    double MaxSinkCurrent = 50.0e-3;           ///< Smooth current limit of the sink (and push-pull source), in Amperes.
    double PullUpLeakageResistance = 100.0e6;  ///< Off-state leakage resistance from `OUT` to `VEE`, in Ohms.
    double NegativeHeadroom = 0.2;             ///< Low-state saturation voltage above `VEE`, in Volts.
    double PositiveHeadroom = 0.2;             ///< High-state drop below `VDD` (push-pull stage), in Volts.
    double HysteresisVoltage = 0.0;            ///< Built-in input hysteresis band width, in Volts.
    double PropagationDelaySeconds = 165.0e-9; ///< First-order switching propagation delay, in seconds.
    double SupplyCurrent = 5.1e-3;             ///< Quiescent supply current from `VDD` to `VEE`, in Amperes.

    /**
     * @brief   Compares two ComparatorParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const ComparatorParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_COMPARATOR_TYPES_H
