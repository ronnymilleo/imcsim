/**
 * @file    ota.h
 * @brief   Operational transconductance amplifier (LM13700 / CA3080 / CA3094) devices, simulated natively by Nodalys
 *          from a built-in catalog or custom parameters.
 */

#ifndef IMCSIM_OTA_H
#define IMCSIM_OTA_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/**
 * @struct  OtaParameters
 * @brief   Electrical parameters for an operational transconductance amplifier (such as LM13700 / CA3080 / CA3094).
 * @details Mirrors `Nodalys::OtaParameters` field-for-field so `Core` stays decoupled from the simulation engine.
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
 * @struct  OtaModel
 * @brief   A built-in datasheet-calibrated operational transconductance amplifier model.
 */
struct OtaModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    OtaParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_OTA_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   Ota
 * @brief   A six-terminal operational transconductance amplifier with `IN+`, `IN-`, `I_ABC`, `VDD`, `VEE`, and `OUT`
 *          terminals, in that order.
 * @details Stores the `LinearizingDiodes` toggle independently so enabling or disabling linearizing diodes preserves
 *          the selected built-in model (such as `LM13700`) instead of forcing `Custom`. Only Nodalys simulates it
 *          natively; ngspice refuses it, and exported netlists show an instance of the descriptive `imcsim_ota`
 *          subcircuit.
 */
class Ota : public ModeledComponent<OtaModel, OtaParameters> {
public:
    Ota();
    ~Ota() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Linearizing diodes
    [[nodiscard]] bool HasLinearizingDiodes() const;
    void SetLinearizingDiodes(bool enabled);
    [[nodiscard]] OtaParameters GetEffectiveParameters() const;

    // Custom parameters
    static bool IsValidParameters(const OtaParameters &parameters);

private:
    bool m_HasLinearizingDiodes = false;
};

// OTA devices
bool IsOta(ComponentType type);
std::span<const OtaModel> GetOtaModels();
const OtaModel *FindOtaModel(ComponentType type, std::string_view name);

// Netlist
const char *GetOtaSubcircuitName();
std::string FormatOtaSubcircuit();

} // namespace Core

#endif // IMCSIM_OTA_H
