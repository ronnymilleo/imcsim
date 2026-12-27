/**
 * @file    bbd.h
 * @brief   Bucket-brigade delay line (BBD) devices, simulated natively by Nodalys from a built-in catalog or custom
 *          parameters.
 */

#ifndef IMCSIM_BBD_H
#define IMCSIM_BBD_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/**
 * @enum    BbdClockMode
 * @brief   Clocking source mode for a bucket-brigade delay line (BBD) device.
 */
enum class BbdClockMode {
    INTERNAL_VCO,   ///< Internal voltage-controlled clock oscillator modulated by `CTRL - GND`.
    EXTERNAL_CLOCK, ///< External logic clock advancing bucket transfers on hysteretic edges of `CTRL - GND`.
};

/**
 * @struct  BbdParameters
 * @brief   Electrical and timing parameters for a dual-output bucket-brigade delay line (such as MN3007 / MN3207).
 * @details Mirrors `Nodalys::BbdParameters` field-for-field so `Core` stays decoupled from the simulation engine.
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
    double InputResistance = 100e3;                      ///< Input shunt resistance to `GND`, in Ohms.
    double InputCapacitance = 10e-12;                    ///< Input shunt capacitance to `GND`, in Farads.
    double OutputResistance = 2e3;                       ///< Output Thevenin resistance per tap, in Ohms.
    double SupplyCurrent = 8e-3;                         ///< Quiescent supply current drawn from `VDD` to `GND`, in A.
    double ClockFeedthroughVolts = 5e-3;                 ///< Opposite-phase clock bleed amplitude per tap, in Volts.
    double NoiseDensityVPerSqrtHz = 150e-9;              ///< Broadband output noise density per tap, in V/sqrt(Hz).

    /**
     * @brief   Compares two BbdParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const BbdParameters &) const = default;
};

/**
 * @struct  BbdModel
 * @brief   A built-in datasheet-calibrated bucket-brigade delay line model.
 */
struct BbdModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    BbdParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_BBD_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   Bbd
 * @brief   A six-terminal dual-output bucket-brigade delay line with `IN`, `CTRL`, `VDD`, `GND`, `OUT1`, and `OUT2`
 *          terminals, in that order.
 * @details Only Nodalys simulates it natively; ngspice refuses it, and exported netlists show an instance of the
 *          descriptive `imcsim_bbd` subcircuit.
 */
class Bbd : public ModeledComponent<BbdModel, BbdParameters> {
public:
    Bbd();
    ~Bbd() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Custom parameters
    static bool IsValidParameters(const BbdParameters &parameters);
};

// BBD devices
bool IsBbd(ComponentType type);
std::span<const BbdModel> GetBbdModels();
const BbdModel *FindBbdModel(ComponentType type, std::string_view name);

// Clock modes
std::span<const BbdClockMode> GetBbdClockModes();
const char *GetBbdClockModeName(BbdClockMode mode);
const char *GetBbdClockModeLabel(BbdClockMode mode);
const char *GetBbdClockPinLabel(BbdClockMode mode);
[[nodiscard]] std::optional<BbdClockMode> ParseBbdClockMode(std::string_view text);

// Netlist
const char *GetBbdSubcircuitName();
std::string FormatBbdSubcircuit();

} // namespace Core

#endif // IMCSIM_BBD_H
