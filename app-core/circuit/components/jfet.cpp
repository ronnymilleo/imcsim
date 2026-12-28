/**
 * @file    jfet.cpp
 * @brief   N- and P-channel JFETs, simulated with a model from a fixed list or with custom parameters.
 */

#include "circuit/components/jfet.h"

#include "circuit/components/model_catalog.h"
#include <array>
#include <cmath>
#include <format>
#include <memory>

namespace Core {

namespace {

/// Grouped by part, default model first. Shichman-Hodges models with IDSS = BETA * VTO^2 matching typical datasheet
/// ranges: J201 (IDSS ~0.58 mA, VTO -0.6 V, 40 V, 350 mW), 2N5457 (IDSS ~2.2 mA, VTO -1.4 V, 25 V, 310 mW),
/// 2N5458 (IDSS ~4.8 mA, VTO -2.2 V, 25 V, 310 mW), BF245B (IDSS ~10 mA, VTO -2.3 V, 30 V, 300 mW),
/// 2SK30A (IDSS ~4 mA, VTO -2.0 V, 50 V, 100 mW), 2N5952 (onsemi 2N5951/2N5952/D: IDSS ~5 mA, range 4-8 mA,
/// VTO -2.3 V, range -1.3 to -3.5 V, 25 V, 310 mW), J175 (IDSS ~26 mA, VTO -4.2 V, 30 V, 350 mW),
/// 2N5460 (IDSS ~2.4 mA, VTO -2.2 V, 40 V, 310 mW).
constexpr auto JFET_MODELS = std::to_array<JFETModel>({
    {"J201",
     "Low-current N-channel JFET, 40 V, IDSS ~0.6 mA, VTO -0.6 V",
     "JJ201",
     {.ThresholdVoltage = -0.6,
      .Beta = 1.621e-3,
      .ChannelModulation = 2.236e-3,
      .DrainResistance = 1.0,
      .SourceResistance = 1.0,
      .GateSaturationCurrent = 1.145e-13,
      .GateSourceCapacitance = 2.991e-12,
      .GateDrainCapacitance = 2.8e-12,
      .GateJunctionPotential = 1.0,
      .MaxDrainSourceVoltage = 40.0,
      .MaxGateSourceVoltage = 40.0,
      .MaxDrainCurrent = 0.05,
      .MaxPower = 0.35},
     ComponentType::NJF},
    {"2N5457",
     "General-purpose N-channel JFET, 25 V, IDSS ~2.2 mA, VTO -1.4 V",
     "J2N5457",
     {.ThresholdVoltage = -1.4,
      .Beta = 1.125e-3,
      .ChannelModulation = 2.3e-3,
      .DrainResistance = 1.0,
      .SourceResistance = 1.0,
      .GateSaturationCurrent = 3.357e-14,
      .GateSourceCapacitance = 4.627e-12,
      .GateDrainCapacitance = 4.0e-12,
      .GateJunctionPotential = 1.0,
      .MaxDrainSourceVoltage = 25.0,
      .MaxGateSourceVoltage = 25.0,
      .MaxDrainCurrent = 0.05,
      .MaxPower = 0.31},
     ComponentType::NJF},
    {"2N5458",
     "General-purpose N-channel JFET, 25 V, IDSS ~4.8 mA, VTO -2.2 V",
     "J2N5458",
     {.ThresholdVoltage = -2.2,
      .Beta = 1.0e-3,
      .ChannelModulation = 3.0e-3,
      .DrainResistance = 1.0,
      .SourceResistance = 1.0,
      .GateSaturationCurrent = 3.357e-14,
      .GateSourceCapacitance = 4.627e-12,
      .GateDrainCapacitance = 4.0e-12,
      .GateJunctionPotential = 1.0,
      .MaxDrainSourceVoltage = 25.0,
      .MaxGateSourceVoltage = 25.0,
      .MaxDrainCurrent = 0.05,
      .MaxPower = 0.31},
     ComponentType::NJF},
    {"BF245B",
     "VHF/RF N-channel JFET, 30 V, IDSS ~10 mA, VTO -2.3 V",
     "JBF245B",
     {.ThresholdVoltage = -2.3,
      .Beta = 1.9e-3,
      .ChannelModulation = 4.0e-3,
      .DrainResistance = 1.0,
      .SourceResistance = 1.0,
      .GateSaturationCurrent = 1e-14,
      .GateSourceCapacitance = 2.5e-12,
      .GateDrainCapacitance = 2.0e-12,
      .GateJunctionPotential = 1.0,
      .MaxDrainSourceVoltage = 30.0,
      .MaxGateSourceVoltage = 30.0,
      .MaxDrainCurrent = 0.025,
      .MaxPower = 0.3},
     ComponentType::NJF},
    {"2SK30A",
     "Low-noise audio N-channel JFET, 50 V, IDSS ~4 mA, VTO -2.0 V",
     "J2SK30A",
     {.ThresholdVoltage = -2.0,
      .Beta = 1.0e-3,
      .ChannelModulation = 2.5e-3,
      .DrainResistance = 1.0,
      .SourceResistance = 1.0,
      .GateSaturationCurrent = 2e-14,
      .GateSourceCapacitance = 8.2e-12,
      .GateDrainCapacitance = 2.6e-12,
      .GateJunctionPotential = 1.0,
      .MaxDrainSourceVoltage = 50.0,
      .MaxGateSourceVoltage = 50.0,
      .MaxDrainCurrent = 0.01,
      .MaxPower = 0.1},
     ComponentType::NJF},
    {"2N5952",
     "Matched audio N-channel JFET, 25 V, IDSS ~5 mA, VTO -2.3 V",
     "J2N5952",
     {.ThresholdVoltage = -2.3,
      .Beta = 9.45e-4,
      .ChannelModulation = 2.5e-3,
      .DrainResistance = 1.0,
      .SourceResistance = 1.0,
      .GateSaturationCurrent = 3.357e-14,
      .GateSourceCapacitance = 4.6e-12,
      .GateDrainCapacitance = 4.0e-12,
      .GateJunctionPotential = 1.0,
      .MaxDrainSourceVoltage = 25.0,
      .MaxGateSourceVoltage = 25.0,
      .MaxDrainCurrent = 0.05,
      .MaxPower = 0.31},
     ComponentType::NJF},
    {"J175",
     "P-channel JFET switch/amplifier, 30 V, IDSS ~26 mA, VTO -4.2 V",
     "JJ175",
     {.ThresholdVoltage = -4.2,
      .Beta = 1.5e-3,
      .ChannelModulation = 8.0e-3,
      .DrainResistance = 1.0,
      .SourceResistance = 1.0,
      .GateSaturationCurrent = 4.615e-13,
      .GateSourceCapacitance = 8.0e-12,
      .GateDrainCapacitance = 8.0e-12,
      .GateJunctionPotential = 1.0,
      .MaxDrainSourceVoltage = 30.0,
      .MaxGateSourceVoltage = 30.0,
      .MaxDrainCurrent = 0.06,
      .MaxPower = 0.35},
     ComponentType::PJF},
    {"2N5460",
     "Small-signal P-channel JFET, 40 V, IDSS ~2.4 mA, VTO -2.2 V",
     "J2N5460",
     {.ThresholdVoltage = -2.2,
      .Beta = 5.0e-4,
      .ChannelModulation = 5.0e-3,
      .DrainResistance = 1.0,
      .SourceResistance = 1.0,
      .GateSaturationCurrent = 2e-14,
      .GateSourceCapacitance = 4.0e-12,
      .GateDrainCapacitance = 3.5e-12,
      .GateJunctionPotential = 1.0,
      .MaxDrainSourceVoltage = 40.0,
      .MaxGateSourceVoltage = 40.0,
      .MaxDrainCurrent = 0.05,
      .MaxPower = 0.31},
     ComponentType::PJF},
});

} // namespace

/**
 * @brief   Creates a JFET with the default model of its kind.
 * @param[in] type  ComponentType::NJF or PJF.
 */
JFET::JFET(const ComponentType type) : ModeledComponent(type, GetJFETModels(type).front(), "JCUSTOM_") {
}

/**
 * @brief   Copies the component with its name, value and settings.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> JFET::Clone() const {
    return std::make_unique<JFET>(*this);
}

/**
 * @brief   Checks whether custom parameters can be simulated.
 * @param[in] parameters  Candidate parameters.
 * @return  True when BETA, IS, PB and the ratings are positive, VTO is finite, and LAMBDA, RD, RS, CGS and CGD are
 *          not negative.
 */
bool JFET::IsValidParameters(const JFETParameters &parameters) {
    return std::isfinite(parameters.ThresholdVoltage) && parameters.Beta > 0.0 && parameters.ChannelModulation >= 0.0
        && parameters.DrainResistance >= 0.0 && parameters.SourceResistance >= 0.0
        && parameters.GateSaturationCurrent > 0.0 && parameters.GateSourceCapacitance >= 0.0
        && parameters.GateDrainCapacitance >= 0.0 && parameters.GateJunctionPotential > 0.0
        && parameters.MaxDrainSourceVoltage > 0.0 && parameters.MaxGateSourceVoltage > 0.0
        && parameters.MaxDrainCurrent > 0.0 && parameters.MaxPower > 0.0;
}

/**
 * @brief   Tells whether a kind of component is a JFET, so it can be cast to one.
 * @param[in] type  Kind of component.
 * @return  True for NJF and PJF transistors.
 */
bool IsJFET(const ComponentType type) {
    return type == ComponentType::NJF || type == ComponentType::PJF;
}

/**
 * @brief   Returns the ready models a kind of JFET can use.
 * @param[in] type  Kind of component.
 * @return  The models of that part, default first; empty for components that are not JFETs.
 */
std::span<const JFETModel> GetJFETModels(const ComponentType type) {
    return GetModelsOfType<JFETModel>(JFET_MODELS, type);
}

/**
 * @brief   Finds a ready model of a kind of JFET by name.
 * @param[in] type  Kind of component.
 * @param[in] name  Model name as in JFETModel::Name, case sensitive.
 * @return  The model, or nullptr when that part has no model with that name.
 */
const JFETModel *FindJFETModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<JFETModel>(GetJFETModels(type), name);
}

/**
 * @brief   Writes the ".model" line of a JFET model.
 * @param[in] type        ComponentType::NJF or PJF, which sets the model kind.
 * @param[in] spice_name  Name the JFET lines refer to.
 * @param[in] parameters  Model parameters.
 * @return  The line, newline included, with every compile-relevant parameter in six significant digits.
 */
std::string
FormatJFETModel(const ComponentType type, const std::string_view spice_name, const JFETParameters &parameters) {
    return std::format(".model {} {}(VTO={:.6g} BETA={:.6g} LAMBDA={:.6g} RD={:.6g} RS={:.6g} "
                       "IS={:.6g} CGS={:.6g} CGD={:.6g} PB={:.6g})\n",
                       spice_name,
                       type == ComponentType::PJF ? "PJF" : "NJF",
                       parameters.ThresholdVoltage,
                       parameters.Beta,
                       parameters.ChannelModulation,
                       parameters.DrainResistance,
                       parameters.SourceResistance,
                       parameters.GateSaturationCurrent,
                       parameters.GateSourceCapacitance,
                       parameters.GateDrainCapacitance,
                       parameters.GateJunctionPotential);
}

/**
 * @brief   Strips channel-length modulation, terminal resistances, and gate depletion capacitances for ideal
 *          Shichman-Hodges JFET simulation.
 * @param[in] base  Underlying real model or custom parameters.
 * @return  Idealized JFET parameters keeping `ThresholdVoltage`, `Beta`, `GateSaturationCurrent`,
 *          `GateJunctionPotential`, and datasheet ratings.
 */
JFETParameters MakeIdealJFETParameters(const JFETParameters &base) {
    JFETParameters ideal = base;
    ideal.ChannelModulation = 0.0;
    ideal.DrainResistance = 0.0;
    ideal.SourceResistance = 0.0;
    ideal.GateSourceCapacitance = 0.0;
    ideal.GateDrainCapacitance = 0.0;
    return ideal;
}

} // namespace Core
