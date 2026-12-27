/**
 * @file    bbd_clock_driver.h
 * @brief   Two-phase BBD clock driver (MN3101 / MN3102) devices, simulated natively by Nodalys from a built-in
 *          catalog or custom parameters.
 */

#ifndef IMCSIM_BBD_CLOCK_DRIVER_H
#define IMCSIM_BBD_CLOCK_DRIVER_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Core {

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
 * @details Mirrors `Nodalys::BbdClockDriverParameters` field-for-field so `Core` stays decoupled from the simulation
 *          engine.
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

/**
 * @struct  BbdClockDriverModel
 * @brief   A built-in datasheet-calibrated two-phase BBD clock driver model.
 */
struct BbdClockDriverModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    BbdClockDriverParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_BBD_CLOCK_DRIVER_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   BbdClockDriver
 * @brief   A seven-terminal two-phase BBD clock driver with `OSC`, `MOD`, `VDD`, `GND`, `CP1`, `CP2`, and `VGG`
 *          terminals, in that order.
 * @details Only Nodalys simulates it natively; ngspice refuses it, and exported netlists show an instance of the
 *          descriptive `imcsim_bbd_clock` subcircuit.
 */
class BbdClockDriver : public ModeledComponent<BbdClockDriverModel, BbdClockDriverParameters> {
public:
    BbdClockDriver();
    ~BbdClockDriver() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Custom parameters
    static bool IsValidParameters(const BbdClockDriverParameters &parameters);
};

// Clock driver devices
bool IsBbdClockDriver(ComponentType type);
std::span<const BbdClockDriverModel> GetBbdClockDriverModels();
const BbdClockDriverModel *FindBbdClockDriverModel(ComponentType type, std::string_view name);

// Output modes
std::span<const BbdClockOutputMode> GetBbdClockOutputModes();
const char *GetBbdClockOutputModeName(BbdClockOutputMode mode);
const char *GetBbdClockOutputModeLabel(BbdClockOutputMode mode);
[[nodiscard]] std::optional<BbdClockOutputMode> ParseBbdClockOutputMode(std::string_view text);

// Netlist
const char *GetBbdClockSubcircuitName();
std::string FormatBbdClockSubcircuit();

} // namespace Core

#endif // IMCSIM_BBD_CLOCK_DRIVER_H
