/**
 * @file    linear_regulator.h
 * @brief   Linear voltage regulator (78Lxx / 78xx / 79xx / LM317) devices, simulated natively by Nodalys from a
 *          built-in catalog or custom parameters.
 */

#ifndef IMCSIM_LINEAR_REGULATOR_H
#define IMCSIM_LINEAR_REGULATOR_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/**
 * @struct  LinearRegulatorParameters
 * @brief   Electrical parameters for a three-terminal fixed or adjustable linear voltage regulator (`IN`, `REF`,
 *          `OUT`).
 * @details Mirrors `Nodalys::LinearRegulatorParameters` field-for-field so `Core` stays decoupled from the simulation
 *          engine.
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

/**
 * @struct  LinearRegulatorModel
 * @brief   A built-in datasheet-calibrated linear voltage regulator model.
 */
struct LinearRegulatorModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    LinearRegulatorParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_LINEAR_REGULATOR_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   LinearRegulator
 * @brief   A three-terminal linear voltage regulator with `IN`, `REF` (`GND` or `ADJ`), and `OUT` terminals, in that
 *          order.
 * @details Only Nodalys simulates it natively; ngspice refuses it, and exported netlists show an instance of the
 *          descriptive `imcsim_linear_regulator` subcircuit.
 */
class LinearRegulator : public ModeledComponent<LinearRegulatorModel, LinearRegulatorParameters> {
public:
    LinearRegulator();
    ~LinearRegulator() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Custom parameters
    static bool IsValidParameters(const LinearRegulatorParameters &parameters);
};

// Linear regulator devices
bool IsLinearRegulator(ComponentType type);
std::span<const LinearRegulatorModel> GetLinearRegulatorModels();
const LinearRegulatorModel *FindLinearRegulatorModel(ComponentType type, std::string_view name);

// Netlist
const char *GetLinearRegulatorSubcircuitName();
std::string FormatLinearRegulatorSubcircuit();

} // namespace Core

#endif // IMCSIM_LINEAR_REGULATOR_H
