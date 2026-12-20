/**
 * @file    triode.cpp
 * @brief   Vacuum tube triodes, simulated by Nodalys using the Norman Koren model from a built-in list or custom
 *          parameters.
 */

#include "circuit/components/triode.h"

#include "circuit/components/model_catalog.h"
#include <array>
#include <cmath>
#include <memory>

namespace Core {

namespace {

/// Default model first. Standard Norman Koren parameters and typical datasheet ratings for common audio triodes.
constexpr auto TRIODE_MODELS = std::to_array<TriodeModel>({
    {"12AX7",
     "ECC83 high-mu dual triode, mu 100, 300 V, 1.2 W plate",
     "TRIODE_12AX7",
     {.Mu = 100.0,
      .Exponent = 1.4,
      .Kg1 = 1060.0,
      .Kp = 600.0,
      .Kvb = 300.0,
      .GridResistance = 2000.0,
      .GridPlateCapacitance = 1.7e-12,
      .GridCathodeCapacitance = 1.6e-12,
      .PlateCathodeCapacitance = 0.46e-12,
      .MaxPlateVoltage = 300.0,
      .MaxPlateCurrent = 0.008,
      .MaxPlatePower = 1.2},
     ComponentType::TRIODE},
    {"12AU7",
     "ECC82 low-mu dual triode, mu 21.5, 300 V, 2.75 W plate",
     "TRIODE_12AU7",
     {.Mu = 21.5,
      .Exponent = 1.3,
      .Kg1 = 1180.0,
      .Kp = 84.0,
      .Kvb = 300.0,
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
     {.Mu = 60.0,
      .Exponent = 1.35,
      .Kg1 = 460.0,
      .Kp = 300.0,
      .Kvb = 300.0,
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
     {.Mu = 20.0,
      .Exponent = 1.3,
      .Kg1 = 1270.0,
      .Kp = 100.0,
      .Kvb = 300.0,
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
    const bool is_koren_valid = std::isfinite(parameters.Mu) && parameters.Mu > 0.0
                             && std::isfinite(parameters.Exponent) && parameters.Exponent > 1.0
                             && std::isfinite(parameters.Kg1) && parameters.Kg1 > 0.0 && std::isfinite(parameters.Kp)
                             && parameters.Kp > 0.0 && std::isfinite(parameters.Kvb) && parameters.Kvb >= 0.0
                             && std::isfinite(parameters.GridResistance) && parameters.GridResistance > 0.0;
    const bool are_capacitances_valid =
        std::isfinite(parameters.GridPlateCapacitance) && parameters.GridPlateCapacitance >= 0.0
        && std::isfinite(parameters.GridCathodeCapacitance) && parameters.GridCathodeCapacitance >= 0.0
        && std::isfinite(parameters.PlateCathodeCapacitance) && parameters.PlateCathodeCapacitance >= 0.0;
    const bool are_ratings_valid = std::isfinite(parameters.MaxPlateVoltage) && parameters.MaxPlateVoltage > 0.0
                                && std::isfinite(parameters.MaxPlateCurrent) && parameters.MaxPlateCurrent > 0.0
                                && std::isfinite(parameters.MaxPlatePower) && parameters.MaxPlatePower > 0.0;
    return is_koren_valid && are_capacitances_valid && are_ratings_valid;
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
    return ".subckt imcsim_triode p g k params: MU=100 EX=1.4 KG1=1060 KP=600 KVB=300 RGI=2000 "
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
