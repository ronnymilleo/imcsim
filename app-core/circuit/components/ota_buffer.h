/**
 * @file    ota_buffer.h
 * @brief   Uncommitted LM13700 NPN Darlington output buffer, simulated natively by Nodalys and via a 2-NPN SPICE
 *          subcircuit in ngspice.
 */

#ifndef IMCSIM_OTA_BUFFER_H
#define IMCSIM_OTA_BUFFER_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/**
 * @struct  OtaBufferParameters
 * @brief   Electrical parameters and output rating for an uncommitted LM13700 NPN Darlington output buffer.
 * @details Physical fields mirror `Nodalys::OtaBufferParameters` so `Core` stays decoupled from the simulation
 *          engine. `MaxOutputCurrent` is checked as a datasheet rating warning and is not stamped into the device.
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
    // Datasheet ratings
    double MaxOutputCurrent = 20.0e-3; ///< Maximum continuous output current `IO`, in Amperes.

    /**
     * @brief   Compares two OtaBufferParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const OtaBufferParameters &) const = default;
};

/**
 * @struct  OtaBufferModel
 * @brief   A built-in datasheet-calibrated OTA Darlington output buffer model.
 */
struct OtaBufferModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    OtaBufferParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_OTA_BUFFER_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   OtaBuffer
 * @brief   A three-terminal uncommitted NPN Darlington output buffer with `IN`, `VDD`, and `OUT` terminals, in that
 *          order.
 * @details Matches the TI `LM13700` (`SNOSBW2`) output buffers (pins 7-8 / 9-10 with collectors tied to `V+` pin 11
 *          only and no internal `V-` connection). Requires an external pull-down resistor or current sink on `OUT`.
 *          Simulated natively in Nodalys as two Gummel-Poon NPNs and in ngspice via a matching 2-NPN `.subckt`.
 */
class OtaBuffer : public ModeledComponent<OtaBufferModel, OtaBufferParameters> {
public:
    OtaBuffer();
    ~OtaBuffer() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Custom parameters
    static bool IsValidParameters(const OtaBufferParameters &parameters);
};

// OTA Darlington buffers
bool IsOtaBuffer(ComponentType type);
std::span<const OtaBufferModel> GetOtaBufferModels();
const OtaBufferModel *FindOtaBufferModel(ComponentType type, std::string_view name);

// Netlist
std::string FormatOtaBufferSubcircuit(std::string_view name, const OtaBufferParameters &parameters);

} // namespace Core

#endif // IMCSIM_OTA_BUFFER_H
