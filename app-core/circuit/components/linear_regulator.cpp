/**
 * @file    linear_regulator.cpp
 * @brief   Linear voltage regulator (78Lxx / 78xx / 79xx / LM317) devices, simulated natively by Nodalys from a
 *          built-in catalog or custom parameters.
 */

#include "circuit/components/linear_regulator.h"

#include "circuit/components/model_catalog.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace Core {

namespace {

bool IsPositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

/// Default model first. Parameters calibrated to typical 78Lxx, 78xx, 79xx, and LM317 datasheets.
constexpr auto LINEAR_REGULATOR_MODELS = std::to_array<LinearRegulatorModel>({
    {"78L15",
     "Positive +15 V, 100 mA low-power linear regulator (TO-92)",
     "REG_78L15",
     {.RegulatedVoltage = 15.0,
      .DropoutVoltage = 1.7,
      .OutputResistance = 0.25,
      .CurrentLimit = 0.10,
      .QuiescentCurrent = 3.5e-3,
      .PsrrDecibels = 50.0,
      .IsAdjustable = false},
     ComponentType::LINEAR_REGULATOR},
    {"78L12",
     "Positive +12 V, 100 mA low-power linear regulator (TO-92)",
     "REG_78L12",
     {.RegulatedVoltage = 12.0,
      .DropoutVoltage = 1.7,
      .OutputResistance = 0.20,
      .CurrentLimit = 0.10,
      .QuiescentCurrent = 3.5e-3,
      .PsrrDecibels = 52.0,
      .IsAdjustable = false},
     ComponentType::LINEAR_REGULATOR},
    {"78L05",
     "Positive +5 V, 100 mA low-power linear regulator (TO-92)",
     "REG_78L05",
     {.RegulatedVoltage = 5.0,
      .DropoutVoltage = 1.7,
      .OutputResistance = 0.10,
      .CurrentLimit = 0.10,
      .QuiescentCurrent = 3.0e-3,
      .PsrrDecibels = 55.0,
      .IsAdjustable = false},
     ComponentType::LINEAR_REGULATOR},
    {"7815",
     "Positive +15 V, 1.5 A fixed linear regulator (TO-220)",
     "REG_7815",
     {.RegulatedVoltage = 15.0,
      .DropoutVoltage = 2.0,
      .OutputResistance = 0.03,
      .CurrentLimit = 1.50,
      .QuiescentCurrent = 5.0e-3,
      .PsrrDecibels = 60.0,
      .IsAdjustable = false},
     ComponentType::LINEAR_REGULATOR},
    {"7812",
     "Positive +12 V, 1.5 A fixed linear regulator (TO-220)",
     "REG_7812",
     {.RegulatedVoltage = 12.0,
      .DropoutVoltage = 2.0,
      .OutputResistance = 0.025,
      .CurrentLimit = 1.50,
      .QuiescentCurrent = 5.0e-3,
      .PsrrDecibels = 62.0,
      .IsAdjustable = false},
     ComponentType::LINEAR_REGULATOR},
    {"7805",
     "Positive +5 V, 1.5 A fixed linear regulator (TO-220)",
     "REG_7805",
     {.RegulatedVoltage = 5.0,
      .DropoutVoltage = 2.0,
      .OutputResistance = 0.015,
      .CurrentLimit = 1.50,
      .QuiescentCurrent = 5.0e-3,
      .PsrrDecibels = 68.0,
      .IsAdjustable = false},
     ComponentType::LINEAR_REGULATOR},
    {"7915",
     "Negative -15 V, 1.5 A fixed linear regulator (TO-220)",
     "REG_7915",
     {.RegulatedVoltage = -15.0,
      .DropoutVoltage = 2.0,
      .OutputResistance = 0.03,
      .CurrentLimit = 1.50,
      .QuiescentCurrent = 3.0e-3,
      .PsrrDecibels = 60.0,
      .IsAdjustable = false},
     ComponentType::LINEAR_REGULATOR},
    {"7912",
     "Negative -12 V, 1.5 A fixed linear regulator (TO-220)",
     "REG_7912",
     {.RegulatedVoltage = -12.0,
      .DropoutVoltage = 2.0,
      .OutputResistance = 0.025,
      .CurrentLimit = 1.50,
      .QuiescentCurrent = 3.0e-3,
      .PsrrDecibels = 60.0,
      .IsAdjustable = false},
     ComponentType::LINEAR_REGULATOR},
    {"LM317",
     "Adjustable 1.25 V reference, 1.5 A positive linear regulator (TO-220)",
     "REG_LM317",
     {.RegulatedVoltage = 1.25,
      .DropoutVoltage = 2.0,
      .OutputResistance = 0.02,
      .CurrentLimit = 1.50,
      .QuiescentCurrent = 50.0e-6,
      .PsrrDecibels = 65.0,
      .IsAdjustable = true},
     ComponentType::LINEAR_REGULATOR},
});

} // namespace

/**
 * @brief   Creates a linear voltage regulator initialized with the default 78L15 model.
 */
LinearRegulator::LinearRegulator()
    : ModeledComponent(ComponentType::LINEAR_REGULATOR, GetLinearRegulatorModels().front(), "REGCUSTOM_") {
}

/**
 * @brief   Copies the linear regulator with its name, model and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> LinearRegulator::Clone() const {
    return std::make_unique<LinearRegulator>(*this);
}

/**
 * @brief   Checks whether candidate linear regulator parameters can be simulated safely by Nodalys.
 * @param[in] parameters  Candidate voltage, dropout, output resistance, current limit, Iq and PSRR parameters.
 * @return  True when all fields match Nodalys's domain constraints.
 */
bool LinearRegulator::IsValidParameters(const LinearRegulatorParameters &parameters) {
    if (!std::isfinite(parameters.RegulatedVoltage) || parameters.RegulatedVoltage == 0.0) {
        return false;
    }
    const std::array positive_fields = {parameters.OutputResistance, parameters.CurrentLimit};
    const std::array non_negative_fields = {parameters.DropoutVoltage,
                                            parameters.QuiescentCurrent,
                                            parameters.PsrrDecibels};
    return std::ranges::all_of(positive_fields, IsPositive) && std::ranges::all_of(non_negative_fields, IsNonNegative);
}

/**
 * @brief   Reports whether a component type is a linear voltage regulator.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::LINEAR_REGULATOR.
 */
bool IsLinearRegulator(const ComponentType type) {
    return type == ComponentType::LINEAR_REGULATOR;
}

/**
 * @brief   Lists the built-in linear voltage regulator models.
 * @return  Available models, default (78L15) first.
 */
std::span<const LinearRegulatorModel> GetLinearRegulatorModels() {
    return LINEAR_REGULATOR_MODELS;
}

/**
 * @brief   Finds a built-in linear voltage regulator model by name.
 * @param[in] type  Kind of component; only ComponentType::LINEAR_REGULATOR has models.
 * @param[in] name  Model name as in LinearRegulatorModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const LinearRegulatorModel *FindLinearRegulatorModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<LinearRegulatorModel>(GetModelsOfType<LinearRegulatorModel>(LINEAR_REGULATOR_MODELS, type),
                                                 name);
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for a linear regulator in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_linear_regulator"`.
 */
const char *GetLinearRegulatorSubcircuitName() {
    return "imcsim_linear_regulator";
}

/**
 * @brief   Formats the descriptive subcircuit block emitted in exported netlists for a linear regulator.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the regulator natively without parsing this subcircuit, and ngspice refuses it.
 */
std::string FormatLinearRegulatorSubcircuit() {
    return ".subckt imcsim_linear_regulator in ref out params: VREG=15 VDO=2 ROUT=0.05 ILIM=1 IQ=4.5m PSRR=60 ADJ=0\n"
           "* Descriptive placeholder; simulated natively by Nodalys only.\n"
           "Iq in ref {IQ}\n"
           "Ereg int ref VALUE={VREG}\n"
           "Rout int out {ROUT}\n"
           ".ends imcsim_linear_regulator\n";
}

} // namespace Core
