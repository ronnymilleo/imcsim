/**
 * @file    bbd_types.h
 * @brief   Bucket-brigade delay line (BBD) compact-model parameter structures for Nodalys.
 */

#ifndef NODALYS_BBD_TYPES_H
#define NODALYS_BBD_TYPES_H

namespace Nodalys {

/**
 * @enum    BbdClockMode
 * @brief   Clocking source mode for a bucket-brigade delay line (BBD) device.
 */
enum class BbdClockMode {
    INTERNAL_VCO,   ///< Internal voltage-controlled clock oscillator modulated by `ctrl - gnd`.
    EXTERNAL_CLOCK, ///< External logic clock advancing bucket transfers on hysteretic edges of `ctrl - gnd`.
};

/**
 * @struct  BbdParameters
 * @brief   Electrical and timing parameters for a dual-output bucket-brigade delay line (such as MN3007 / MN3207).
 * @details Models an \f$N\f$-stage two-phase charge-transfer delay line with dual outputs `OUT1` and `OUT2` offset by
 *          one half-clock bucket transfer and opposite-phase clock feedthrough. The nominal propagation delay is
 *          \f$T_d = N / (2 f_{\text{clk}})\f$. Signals are soft-clipped around \f$V_{\text{bias}} = \text{BiasRatio}
 *          \cdot V_{DD}\f$ with rail-dependent headroom \f$V_{\text{hr}} = \text{HeadroomRatio} \cdot V_{DD}\f$.
 */
struct BbdParameters {
    int StageCount = 1024;                               ///< Number of bucket stages \f$N\f$.
    BbdClockMode ClockMode = BbdClockMode::INTERNAL_VCO; ///< Clock generation mode (internal VCO or external clock).
    double MinClockHz = 10e3;                            ///< Minimum internal VCO clock frequency in Hertz.
    double MaxClockHz = 100e3;                           ///< Maximum internal VCO clock frequency in Hertz.
    double ControlMinVoltage = 0.0;                      ///< Control voltage producing `MinClockHz`, in Volts.
    double ControlMaxVoltage = 5.0;                      ///< Control voltage producing `MaxClockHz`, in Volts.
    double ClockThresholdVoltage = 2.5;                  ///< Center switching threshold for `EXTERNAL_CLOCK`, in Volts.
    double ClockHysteresisVoltage = 0.2;                 ///< Full hysteresis band for `EXTERNAL_CLOCK`, in Volts.
    double ChargeTransferLoss = 1e-4;                    ///< Per-stage charge transfer inefficiency \f$\epsilon\f$.
    double DcGain = 0.95;                                ///< Small-signal midband voltage gain around bias.
    double BiasRatio = 0.45;                             ///< Output DC bias voltage as a fraction of \f$V_{DD}\f$.
    double HeadroomRatio = 0.25;                         ///< Soft-clipping headroom as a fraction of \f$V_{DD}\f$.
    double InputResistance = 100e3;                      ///< Input shunt resistance to `gnd`, in Ohms.
    double InputCapacitance = 10e-12;                    ///< Input shunt capacitance to `gnd`, in Farads.
    double OutputResistance = 2e3;                       ///< Output Thevenin resistance per tap, in Ohms.
    double SupplyCurrent = 8e-3;                         ///< Quiescent supply current drawn from `vdd` to `gnd`, in A.
    double ClockFeedthroughVolts = 5e-3;                 ///< Opposite-phase clock bleed amplitude per tap, in Volts.
    double NoiseDensityVPerSqrtHz = 150e-9;              ///< Broadband output noise density per tap, in V/sqrt(Hz).

    /**
     * @brief   Compares two BbdParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const BbdParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_BBD_TYPES_H
