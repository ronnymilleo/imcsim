/**
 * @file    triode.cpp
 * @brief   Vacuum tube triodes, simulated by Nodalys using the Norman Koren model from a built-in list or custom
 *          parameters.
 */

#include "circuit/components/triode.h"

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

/// Default model first. Koren parameters fitted to Philips 1954 (ECC83) and RCA/GE plate-characteristic curves and
/// typical datasheet ratings for common audio triodes.
constexpr auto TRIODE_MODELS = std::to_array<TriodeModel>({
    {"12AX7",
     "ECC83 high-mu dual triode, mu 100, 300 V, 1.2 W plate",
     "TRIODE_12AX7",
     {.Mu = 104.3,
      .Exponent = 1.138,
      .Kg1 = 937.9,
      .Kp = 665.5,
      .Kvb = 9332.2,
      .GridResistance = 2000.0,
      .GridPlateCapacitance = 1.7e-12,
      .GridCathodeCapacitance = 1.6e-12,
      .PlateCathodeCapacitance = 0.46e-12,
      .MaxPlateVoltage = 300.0,
      .MaxPlateCurrent = 0.008,
      .MaxPlatePower = 1.2},
     ComponentType::TRIODE},
    {"12AU7",
     "ECC82 low-mu dual triode, mu 22, 300 V, 2.75 W plate",
     "TRIODE_12AU7",
     {.Mu = 22.0,
      .Exponent = 1.325,
      .Kg1 = 1420.1,
      .Kp = 71.3,
      .Kvb = 939.6,
      .GridResistance = 2000.0,
      .GridPlateCapacitance = 1.5e-12,
      .GridCathodeCapacitance = 1.6e-12,
      .PlateCathodeCapacitance = 0.4e-12,
      .MaxPlateVoltage = 300.0,
      .MaxPlateCurrent = 0.020,
      .MaxPlatePower = 2.75},
     ComponentType::TRIODE},
    {"12AT7",
     "ECC81 medium-mu dual triode, mu 60, 300 V, 2.5 W plate",
     "TRIODE_12AT7",
     {.Mu = 60.2,
      .Exponent = 1.235,
      .Kg1 = 525.5,
      .Kp = 503.7,
      .Kvb = 10393.5,
      .GridResistance = 2000.0,
      .GridPlateCapacitance = 1.5e-12,
      .GridCathodeCapacitance = 2.2e-12,
      .PlateCathodeCapacitance = 0.5e-12,
      .MaxPlateVoltage = 300.0,
      .MaxPlateCurrent = 0.015,
      .MaxPlatePower = 2.5},
     ComponentType::TRIODE},
    {"6SN7",
     "Octal medium-mu dual triode, mu 20, 300 V, 5.0 W plate",
     "TRIODE_6SN7",
     {.Mu = 20.1,
      .Exponent = 1.290,
      .Kg1 = 1563.5,
      .Kp = 175.5,
      .Kvb = 679.0,
      .GridResistance = 2000.0,
      .GridPlateCapacitance = 4.0e-12,
      .GridCathodeCapacitance = 3.0e-12,
      .PlateCathodeCapacitance = 0.7e-12,
      .MaxPlateVoltage = 300.0,
      .MaxPlateCurrent = 0.020,
      .MaxPlatePower = 5.0},
     ComponentType::TRIODE},
});

} // namespace

/**
 * @brief   Creates a triode initialized with the default 12AX7 model.
 */
Triode::Triode() : ModeledComponent(ComponentType::TRIODE, GetTriodeModels().front(), "VTCUSTOM_") {
}

/**
 * @brief   Copies the triode with its name, model and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> Triode::Clone() const {
    return std::make_unique<Triode>(*this);
}

/**
 * @brief   Checks whether custom triode parameters can be simulated safely.
 * @param[in] parameters  Candidate Koren parameters and ratings.
 * @return  True when Mu, Kg1, Kp, GridResistance and all ratings are positive, Exponent > 1, and Kvb and all
 *          inter-electrode capacitances are non-negative and finite.
 */
bool Triode::IsValidParameters(const TriodeParameters &parameters) {
    const std::array positive_fields = {parameters.Mu,
                                        parameters.Kg1,
                                        parameters.Kp,
                                        parameters.GridResistance,
                                        parameters.MaxPlateVoltage,
                                        parameters.MaxPlateCurrent,
                                        parameters.MaxPlatePower};
    const std::array non_negative_fields = {parameters.Kvb,
                                            parameters.GridPlateCapacitance,
                                            parameters.GridCathodeCapacitance,
                                            parameters.PlateCathodeCapacitance};
    return std::isfinite(parameters.Exponent) && parameters.Exponent > 1.0
        && std::ranges::all_of(positive_fields, IsPositive) && std::ranges::all_of(non_negative_fields, IsNonNegative);
}

/**
 * @brief   Reports whether a component type is a vacuum tube triode.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::TRIODE.
 */
bool IsTriode(const ComponentType type) {
    return type == ComponentType::TRIODE;
}

/**
 * @brief   Lists the built-in vacuum tube triode models.
 * @return  Available models, default (12AX7) first.
 */
std::span<const TriodeModel> GetTriodeModels() {
    return TRIODE_MODELS;
}

/**
 * @brief   Finds a built-in triode model by name.
 * @param[in] type  Kind of component; only ComponentType::TRIODE has models.
 * @param[in] name  Model name as in TriodeModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const TriodeModel *FindTriodeModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<TriodeModel>(GetModelsOfType<TriodeModel>(TRIODE_MODELS, type), name);
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for a triode in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_triode"`.
 */
const char *GetTriodeSubcircuitName() {
    return "imcsim_triode";
}

/**
 * @brief   Formats the descriptive Norman Koren subcircuit emitted in exported netlists for a triode.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the triode natively without parsing this subcircuit, and ngspice refuses it.
 */
std::string FormatTriodeSubcircuit() {
    return ".subckt imcsim_triode p g k params: MU=104.3 EX=1.138 KG1=937.9 KP=665.5 KVB=9332.2 RGI=2000 "
           "CGP=1.7p CGK=1.6p CPK=0.46p\n"
           "E1 1 0 VALUE={V(p,k)/KP*LOG(1+EXP(KP*(1/MU+V(g,k)/SQRT(KVB+V(p,k)*V(p,k)))))}\n"
           "G1 p k VALUE={(PWR(V(1),EX)+PWRS(V(1),EX))/KG1}\n"
           "R1 p k 1e12\n"
           "D3 g 2 DX\n"
           "R2 2 k {RGI}\n"
           "C1 g p {CGP}\n"
           "C2 g k {CGK}\n"
           "C3 p k {CPK}\n"
           ".model DX D(IS=1e-9)\n"
           ".ends imcsim_triode\n";
}

} // namespace Core
