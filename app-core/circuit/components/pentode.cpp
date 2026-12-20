/**
 * @file    pentode.cpp
 * @brief   Vacuum tube power pentodes and beam tetrodes, simulated by Nodalys using the Norman Koren model from a
 *          built-in list or custom parameters.
 */

#include "circuit/components/pentode.h"

#include "circuit/components/model_catalog.h"
#include <array>
#include <cmath>
#include <memory>

namespace Core {

namespace {

/// Default model first. Norman Koren pentode parameters calibrated to standard datasheet operating points at
/// Va = 250 V, Vg2 = 250 V, together with typical inter-electrode capacitances and absolute maximum ratings.
constexpr auto PENTODE_MODELS = std::to_array<PentodeModel>({
    {"EL34",
     "6CA7 power pentode, 25 W plate, 800 V, 150 mA",
     "PENTODE_EL34",
     {.Mu = 11.0,
      .Exponent = 1.35,
      .Kg1 = 630.3,
      .Kg2 = 2867.5,
      .Kp = 60.0,
      .Kvb = 24.0,
      .GridResistance = 2000.0,
      .ControlGridPlateCapacitance = 1.1e-12,
      .ControlGridCathodeCapacitance = 15.0e-12,
      .PlateCathodeCapacitance = 8.0e-12,
      .ScreenGridCathodeCapacitance = 1.0e-12,
      .MaxPlateVoltage = 800.0,
      .MaxScreenVoltage = 425.0,
      .MaxPlateCurrent = 0.150,
      .MaxScreenPower = 8.0,
      .MaxPlatePower = 25.0},
     ComponentType::PENTODE},
    {"6L6GC",
     "Beam power tetrode, 30 W plate, 500 V, 150 mA",
     "PENTODE_6L6GC",
     {.Mu = 8.7,
      .Exponent = 1.35,
      .Kg1 = 1642.2,
      .Kg2 = 15528.5,
      .Kp = 48.0,
      .Kvb = 12.0,
      .GridResistance = 2000.0,
      .ControlGridPlateCapacitance = 0.6e-12,
      .ControlGridCathodeCapacitance = 10.0e-12,
      .PlateCathodeCapacitance = 6.5e-12,
      .ScreenGridCathodeCapacitance = 1.0e-12,
      .MaxPlateVoltage = 500.0,
      .MaxScreenVoltage = 450.0,
      .MaxPlateCurrent = 0.150,
      .MaxScreenPower = 5.0,
      .MaxPlatePower = 30.0},
     ComponentType::PENTODE},
    {"EL84",
     "6BQ5 miniature power pentode, 12 W plate, 300 V, 65 mA",
     "PENTODE_EL84",
     {.Mu = 19.0,
      .Exponent = 1.35,
      .Kg1 = 711.0,
      .Kg2 = 4107.2,
      .Kp = 110.0,
      .Kvb = 15.0,
      .GridResistance = 2000.0,
      .ControlGridPlateCapacitance = 0.5e-12,
      .ControlGridCathodeCapacitance = 10.8e-12,
      .PlateCathodeCapacitance = 5.5e-12,
      .ScreenGridCathodeCapacitance = 1.0e-12,
      .MaxPlateVoltage = 300.0,
      .MaxScreenVoltage = 300.0,
      .MaxPlateCurrent = 0.065,
      .MaxScreenPower = 2.0,
      .MaxPlatePower = 12.0},
     ComponentType::PENTODE},
    {"6V6GT",
     "Beam power tetrode, 12 W plate, 315 V, 70 mA",
     "PENTODE_6V6GT",
     {.Mu = 9.8,
      .Exponent = 1.35,
      .Kg1 = 2184.8,
      .Kg2 = 14653.6,
      .Kp = 52.0,
      .Kvb = 20.0,
      .GridResistance = 2000.0,
      .ControlGridPlateCapacitance = 0.7e-12,
      .ControlGridCathodeCapacitance = 9.5e-12,
      .PlateCathodeCapacitance = 7.5e-12,
      .ScreenGridCathodeCapacitance = 1.0e-12,
      .MaxPlateVoltage = 315.0,
      .MaxScreenVoltage = 285.0,
      .MaxPlateCurrent = 0.070,
      .MaxScreenPower = 2.0,
      .MaxPlatePower = 12.0},
     ComponentType::PENTODE},
});

} // namespace

/**
 * @brief   Creates a pentode initialized with the default EL34 model.
 */
Pentode::Pentode() : ModeledComponent(ComponentType::PENTODE, GetPentodeModels().front(), "VTCUSTOM_") {
}

/**
 * @brief   Copies the pentode with its name, model and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> Pentode::Clone() const {
    return std::make_unique<Pentode>(*this);
}

/**
 * @brief   Checks whether custom pentode parameters can be simulated safely.
 * @param[in] parameters  Candidate Koren parameters and ratings.
 * @return  True when Mu, Kg1, Kg2, Kp, GridResistance and all ratings are positive, Exponent > 1, and Kvb and all
 *          inter-electrode capacitances are non-negative and finite.
 */
bool Pentode::IsValidParameters(const PentodeParameters &parameters) {
    const bool is_koren_valid = std::isfinite(parameters.Mu) && parameters.Mu > 0.0
                             && std::isfinite(parameters.Exponent) && parameters.Exponent > 1.0
                             && std::isfinite(parameters.Kg1) && parameters.Kg1 > 0.0 && std::isfinite(parameters.Kg2)
                             && parameters.Kg2 > 0.0 && std::isfinite(parameters.Kp) && parameters.Kp > 0.0
                             && std::isfinite(parameters.Kvb) && parameters.Kvb >= 0.0
                             && std::isfinite(parameters.GridResistance) && parameters.GridResistance > 0.0;
    const bool are_capacitances_valid =
        std::isfinite(parameters.ControlGridPlateCapacitance) && parameters.ControlGridPlateCapacitance >= 0.0
        && std::isfinite(parameters.ControlGridCathodeCapacitance) && parameters.ControlGridCathodeCapacitance >= 0.0
        && std::isfinite(parameters.PlateCathodeCapacitance) && parameters.PlateCathodeCapacitance >= 0.0
        && std::isfinite(parameters.ScreenGridCathodeCapacitance) && parameters.ScreenGridCathodeCapacitance >= 0.0;
    const bool are_ratings_valid = std::isfinite(parameters.MaxPlateVoltage) && parameters.MaxPlateVoltage > 0.0
                                && std::isfinite(parameters.MaxScreenVoltage) && parameters.MaxScreenVoltage > 0.0
                                && std::isfinite(parameters.MaxPlateCurrent) && parameters.MaxPlateCurrent > 0.0
                                && std::isfinite(parameters.MaxScreenPower) && parameters.MaxScreenPower > 0.0
                                && std::isfinite(parameters.MaxPlatePower) && parameters.MaxPlatePower > 0.0;
    return is_koren_valid && are_capacitances_valid && are_ratings_valid;
}

/**
 * @brief   Reports whether a component type is a vacuum tube pentode / beam tetrode.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::PENTODE.
 */
bool IsPentode(const ComponentType type) {
    return type == ComponentType::PENTODE;
}

/**
 * @brief   Lists the built-in vacuum tube pentode and beam tetrode models.
 * @return  Available models, default (EL34) first.
 */
std::span<const PentodeModel> GetPentodeModels() {
    return PENTODE_MODELS;
}

/**
 * @brief   Finds a built-in pentode model by name.
 * @param[in] type  Kind of component; only ComponentType::PENTODE has models.
 * @param[in] name  Model name as in PentodeModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const PentodeModel *FindPentodeModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<PentodeModel>(GetModelsOfType<PentodeModel>(PENTODE_MODELS, type), name);
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for a pentode in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_pentode"`.
 */
const char *GetPentodeSubcircuitName() {
    return "imcsim_pentode";
}

/**
 * @brief   Formats the descriptive Norman Koren subcircuit emitted in exported netlists for a pentode.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the pentode natively without parsing this subcircuit, and ngspice refuses it.
 */
std::string FormatPentodeSubcircuit() {
    return ".subckt imcsim_pentode p g1 g2 k params: MU=11 EX=1.35 KG1=630.3 KG2=2867.5 KP=60 KVB=24 RGI=2000 "
           "CG1P=1.1p CG1K=15p CPK=8p CG2K=1p\n"
           "E1 1 0 VALUE={V(g2,k)/KP*LOG(1+EXP(KP*(1/MU+V(g1,k)/V(g2,k))))}\n"
           "G1 p k VALUE={(PWR(V(1),EX)+PWRS(V(1),EX))/KG1*ATAN(V(p,k)/KVB)}\n"
           "G2 g2 k VALUE={(PWR(V(1),EX)+PWRS(V(1),EX))/KG2}\n"
           "R1 p k 1e12\n"
           "R2 g2 k 1e12\n"
           "D3 g1 2 DX\n"
           "R3 2 k {RGI}\n"
           "C1 g1 p {CG1P}\n"
           "C2 g1 k {CG1K}\n"
           "C3 p k {CPK}\n"
           "C4 g2 k {CG2K}\n"
           ".model DX D(IS=1e-9)\n"
           ".ends imcsim_pentode\n";
}

} // namespace Core
