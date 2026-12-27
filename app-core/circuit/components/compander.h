/**
 * @file    compander.h
 * @brief   Dual compander (NE570 / SA571 / V571) devices, simulated natively by Nodalys from a built-in catalog or
 *          custom parameters.
 */

#ifndef IMCSIM_COMPANDER_H
#define IMCSIM_COMPANDER_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Core {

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
 * @details Mirrors `Nodalys::CompanderParameters` field-for-field so `Core` stays decoupled from the simulation engine.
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

/**
 * @struct  CompanderModel
 * @brief   A built-in datasheet-calibrated dual compander model.
 */
struct CompanderModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    CompanderParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_COMPANDER_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   Compander
 * @brief   A six-terminal single-section compander with `IN`, `CRECT`, `VDD`, `GND`, `OUT`, and `VREF` terminals, in
 *          that order.
 * @details Stores the operating mode independently so switching between Compressor (2:1) and Expander (1:2) preserves
 *          the selected built-in model instead of forcing `Custom`. Only Nodalys simulates it natively; ngspice
 *          refuses it, and exported netlists show an instance of the descriptive `imcsim_compander` subcircuit.
 */
class Compander : public ModeledComponent<CompanderModel, CompanderParameters> {
public:
    Compander();
    ~Compander() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Operating mode
    [[nodiscard]] CompanderMode GetMode() const;
    void SetMode(CompanderMode mode);
    [[nodiscard]] CompanderParameters GetEffectiveParameters() const;

    // Custom parameters
    static bool IsValidParameters(const CompanderParameters &parameters);

private:
    CompanderMode m_Mode = CompanderMode::COMPRESSOR;
};

// Compander devices
bool IsCompander(ComponentType type);
std::span<const CompanderModel> GetCompanderModels();
const CompanderModel *FindCompanderModel(ComponentType type, std::string_view name);

// Operating modes
std::span<const CompanderMode> GetCompanderModes();
const char *GetCompanderModeName(CompanderMode mode);
const char *GetCompanderModeLabel(CompanderMode mode);
[[nodiscard]] std::optional<CompanderMode> ParseCompanderMode(std::string_view text);

// Netlist
const char *GetCompanderSubcircuitName();
std::string FormatCompanderSubcircuit();

} // namespace Core

#endif // IMCSIM_COMPANDER_H
