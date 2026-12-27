/**
 * @file    bbd_clock_types.h
 * @brief   Two-phase BBD clock driver (MN3101 / MN3102) compact-model parameter structures for Nodalys.
 */

#ifndef NODALYS_BBD_CLOCK_TYPES_H
#define NODALYS_BBD_CLOCK_TYPES_H

namespace Nodalys {

/**
 * @enum    BbdClockOutputMode
 * @brief   Output mode of a two-phase BBD clock driver (MN3101 / MN3102).
 */
enum class BbdClockOutputMode {
    FAST_CV,         ///< Smoothly maps `MOD - GND` to a DC control voltage on `CP1`/`CP2` for fast audio runs.
    TWO_PHASE_CLOCK, ///< Real hysteretic Schmitt RC oscillator on `OSC` outputting complementary `0` to `VDD` clocks.
};

/**
 * @struct  BbdClockDriverParameters
 * @brief   Electrical and timing parameters for a two-phase BBD clock driver (such as MN3101 / MN3102).
 * @details Always drives `VGG = VggRatio * VDD` (when `VDD > 0`) through `OutputResistance`. In `FAST_CV` mode,
 *          `CP1` and `CP2` carry complementary control voltages mapped from `MOD - GND` while `OSC` stays high-Z.
 *          In `TWO_PHASE_CLOCK` mode, `OSC` drives an external RC timing network through `OscDriveResistance`
 *          between Schmitt thresholds modulated by `MOD`, outputting complementary `0` to `VDD` clocks on `CP1`/`CP2`.
 */
struct BbdClockDriverParameters {
    BbdClockOutputMode OutputMode = BbdClockOutputMode::FAST_CV; ///< Active output mode (`FAST_CV` or clock).
    double MinClockHz = 10e3;                                    ///< Minimum nominal clock frequency in Hertz.
    double MaxClockHz = 100e3;                                   ///< Maximum nominal clock frequency in Hertz.
    double ModMinVoltage = 0.0;                                  ///< Modulation voltage at minimum speed, in Volts.
    double ModMaxVoltage = 5.0;                                  ///< Modulation voltage at maximum speed, in Volts.
    double CvOutMinVoltage = 0.0;                                ///< `FAST_CV` output minimum voltage, in Volts.
    double CvOutMaxVoltage = 5.0;                                ///< `FAST_CV` output maximum voltage, in Volts.
    double VggRatio = 14.0 / 15.0;                               ///< Gate bias voltage as a fraction of \f$V_{DD}\f$.
    double OscLowThresholdRatio = 0.30;                          ///< Lower Schmitt threshold fraction of \f$V_{DD}\f$.
    double OscHighThresholdRatio = 0.70;                         ///< Upper Schmitt threshold fraction of \f$V_{DD}\f$.
    double OscDriveResistance = 500.0;                           ///< Oscillator pin drive resistance, in Ohms.
    double OutputResistance = 200.0;                             ///< Output resistance on `CP1`, `CP2`, `VGG`, Ohms.
    double SupplyCurrent = 2.0e-3;                               ///< Quiescent supply current from `VDD` to `GND`, A.

    /**
     * @brief   Compares two BbdClockDriverParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const BbdClockDriverParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_BBD_CLOCK_TYPES_H
