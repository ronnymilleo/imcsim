/**
 * @file    mosfet.cpp
 * @brief   N- and P-channel MOSFETs, simulated with a model from a fixed list or with custom parameters.
 */

#include "circuit/components/mosfet.h"

#include "circuit/components/diode.h"
#include "circuit/components/model_catalog.h"
#include "circuit/library_model.h"
#include <array>
#include <format>
#include <memory>

namespace Core {

namespace {

/// Grouped by part, default model first. Level 1 approximations: VTO is the typical threshold, KP sets the
/// datasheet RDS(on) at |VGS| = 10 V, and the overlaps, in F per meter of width, give the typical input and reverse
/// transfer capacitances with the default 100 um width (20 pF is 2e-7 F/m). Ratings are the absolute maximum VDS, VGS
/// and continuous ID, and the dissipation in free air, or with an ideal heatsink for the power parts, from these
/// datasheets: onsemi 2N7000TA/D Rev. 1 (60 V, 30 V, 200 mA, 400 mW), onsemi BS170/D Rev. 7 (60 V, 20 V, 500 mA,
/// 350 mW), Fairchild IRF540N Rev. C (100 V, 20 V, 33 A, 120 W), Philips BS250 of April 1995 (45 V, 250 mA,
/// 830 mW). The IRF9540N ratings are those of International Rectifier's PD-91437B, not checked against a copy.
constexpr auto MOSFET_MODELS = std::to_array<MOSFETModel>({
    {"2N7000",
     "Small-signal N-channel, 60 V 200 mA, 1.8 Ohm",
     "M2N7000",
     {.ThresholdVoltage = 2.1,
      .Transconductance = 0.0703,
      .ChannelModulation = 0.01,
      .GateSourceOverlap = 2e-07,
      .GateDrainOverlap = 5e-08,
      .MaxDrainSourceVoltage = 60.0,
      .MaxGateSourceVoltage = 30.0,
      .MaxDrainCurrent = 0.2,
      .MaxPower = 0.4},
     ComponentType::NMOS},
    {"BS170",
     "Small-signal N-channel, 60 V 500 mA, 1.2 Ohm",
     "MBS170",
     {.ThresholdVoltage = 2.1,
      .Transconductance = 0.105,
      .ChannelModulation = 0.01,
      .GateSourceOverlap = 2.4e-07,
      .GateDrainOverlap = 5e-08,
      .MaxDrainSourceVoltage = 60.0,
      .MaxGateSourceVoltage = 20.0,
      .MaxDrainCurrent = 0.5,
      .MaxPower = 0.35},
     ComponentType::NMOS},
    {"IRF540N",
     "Power N-channel, 100 V 33 A, 44 mOhm, simplified body diode",
     "MIRF540N",
     {.ThresholdVoltage = 3.0,
      .Transconductance = 3.25,
      .ChannelModulation = 0.002,
      .GateSourceOverlap = 1.96e-05,
      .GateDrainOverlap = 4e-07,
      .MaxDrainSourceVoltage = 100.0,
      .MaxGateSourceVoltage = 20.0,
      .MaxDrainCurrent = 33,
      .MaxPower = 120.0},
     ComponentType::NMOS},
    {"2N7002",
     "Logic-level N-channel VDMOS, 60 V 300 mA, ~1.8 Ohm (Nodalys VDMOS)",
     "M2N7002",
     {.ThresholdVoltage = 1.6,
      .Transconductance = 0.25,
      .ChannelModulation = 0.01,
      .DrainResistance = 0.6,
      .SourceResistance = 0.4,
      .BodySaturationCurrent = 1e-12,
      .BodyEmissionCoefficient = 1.1,
      .BodySeriesResistance = 1.0,
      .BodyJunctionCapacitance = 15e-12,
      .BodyJunctionPotential = 0.75,
      .BodyGradingCoefficient = 0.45,
      .BodyTransitTime = 30e-9,
      .MaxDrainSourceVoltage = 60.0,
      .MaxGateSourceVoltage = 20.0,
      .MaxDrainCurrent = 0.3,
      .MaxPower = 0.35,
      .IsVdmos = true,
      .GateResistance = 10.0,
      .GateSourceCapacitance = 22e-12,
      .GateDrainMinCapacitance = 2e-12,
      .GateDrainMaxCapacitance = 25e-12,
      .MillerShapeA = 0.8},
     ComponentType::NMOS},
    {"BSS138",
     "Logic-level N-channel VDMOS, 50 V 220 mA, ~2.7 Ohm (Nodalys VDMOS)",
     "MBSS138",
     {.ThresholdVoltage = 1.25,
      .Transconductance = 0.22,
      .ChannelModulation = 0.01,
      .DrainResistance = 0.7,
      .SourceResistance = 0.5,
      .BodySaturationCurrent = 1e-12,
      .BodyEmissionCoefficient = 1.1,
      .BodySeriesResistance = 1.2,
      .BodyJunctionCapacitance = 14e-12,
      .BodyJunctionPotential = 0.75,
      .BodyGradingCoefficient = 0.45,
      .BodyTransitTime = 25e-9,
      .MaxDrainSourceVoltage = 50.0,
      .MaxGateSourceVoltage = 20.0,
      .MaxDrainCurrent = 0.22,
      .MaxPower = 0.36,
      .IsVdmos = true,
      .GateResistance = 12.0,
      .GateSourceCapacitance = 27e-12,
      .GateDrainMinCapacitance = 3e-12,
      .GateDrainMaxCapacitance = 30e-12,
      .MillerShapeA = 0.8},
     ComponentType::NMOS},
    {"AO3400",
     "Logic-level N-channel power VDMOS, 30 V 5.7 A, ~27 mOhm (Nodalys VDMOS)",
     "MAO3400",
     {.ThresholdVoltage = 1.05,
      .Transconductance = 18.0,
      .ChannelModulation = 0.005,
      .DrainResistance = 0.012,
      .SourceResistance = 0.006,
      .BodySaturationCurrent = 5e-11,
      .BodyEmissionCoefficient = 1.1,
      .BodySeriesResistance = 0.05,
      .BodyJunctionCapacitance = 110e-12,
      .BodyJunctionPotential = 0.75,
      .BodyGradingCoefficient = 0.45,
      .BodyTransitTime = 18e-9,
      .MaxDrainSourceVoltage = 30.0,
      .MaxGateSourceVoltage = 12.0,
      .MaxDrainCurrent = 5.7,
      .MaxPower = 1.4,
      .IsVdmos = true,
      .GateResistance = 3.0,
      .GateSourceCapacitance = 520e-12,
      .GateDrainMinCapacitance = 25e-12,
      .GateDrainMaxCapacitance = 350e-12,
      .MillerShapeA = 1.0},
     ComponentType::NMOS},
    {"IRLZ44N",
     "Logic-level N-channel power VDMOS, 55 V 47 A, ~22 mOhm (Nodalys VDMOS)",
     "MIRLZ44N",
     {.ThresholdVoltage = 1.5,
      .Transconductance = 20.0,
      .ChannelModulation = 0.003,
      .DrainResistance = 0.012,
      .SourceResistance = 0.004,
      .BodySaturationCurrent = 2e-10,
      .BodyEmissionCoefficient = 1.15,
      .BodySeriesResistance = 0.02,
      .BodyJunctionCapacitance = 400e-12,
      .BodyJunctionPotential = 0.75,
      .BodyGradingCoefficient = 0.45,
      .BodyTransitTime = 55e-9,
      .MaxDrainSourceVoltage = 55.0,
      .MaxGateSourceVoltage = 16.0,
      .MaxDrainCurrent = 47.0,
      .MaxPower = 110.0,
      .IsVdmos = true,
      .GateResistance = 2.0,
      .GateSourceCapacitance = 1400e-12,
      .GateDrainMinCapacitance = 45e-12,
      .GateDrainMaxCapacitance = 1100e-12,
      .MillerShapeA = 0.6},
     ComponentType::NMOS},
    {"BS250",
     "Small-signal P-channel, 45 V 250 mA, 14 Ohm",
     "MBS250",
     {.ThresholdVoltage = -2.0,
      .Transconductance = 0.0089,
      .ChannelModulation = 0.01,
      .GateSourceOverlap = 6e-07,
      .GateDrainOverlap = 1e-07,
      .MaxDrainSourceVoltage = 45.0,
      .MaxGateSourceVoltage = 20.0,
      .MaxDrainCurrent = 0.25,
      .MaxPower = 0.83},
     ComponentType::PMOS},
    {"IRF9540N",
     "Power P-channel, 100 V 23 A, 117 mOhm, simplified body diode",
     "MIRF9540N",
     {.ThresholdVoltage = -3.0,
      .Transconductance = 1.22,
      .ChannelModulation = 0.002,
      .GateSourceOverlap = 1.3e-05,
      .GateDrainOverlap = 3e-07,
      .MaxDrainSourceVoltage = 100.0,
      .MaxGateSourceVoltage = 20.0,
      .MaxDrainCurrent = 23,
      .MaxPower = 140.0},
     ComponentType::PMOS},
    {"BSS84",
     "Logic-level P-channel VDMOS, 50 V 130 mA, ~5.7 Ohm (Nodalys VDMOS)",
     "MBSS84",
     {.ThresholdVoltage = -1.5,
      .Transconductance = 0.09,
      .ChannelModulation = 0.01,
      .DrainResistance = 1.5,
      .SourceResistance = 1.0,
      .BodySaturationCurrent = 1e-12,
      .BodyEmissionCoefficient = 1.1,
      .BodySeriesResistance = 1.5,
      .BodyJunctionCapacitance = 12e-12,
      .BodyJunctionPotential = 0.75,
      .BodyGradingCoefficient = 0.45,
      .BodyTransitTime = 30e-9,
      .MaxDrainSourceVoltage = 50.0,
      .MaxGateSourceVoltage = 20.0,
      .MaxDrainCurrent = 0.13,
      .MaxPower = 0.36,
      .IsVdmos = true,
      .GateResistance = 15.0,
      .GateSourceCapacitance = 28e-12,
      .GateDrainMinCapacitance = 3e-12,
      .GateDrainMaxCapacitance = 25e-12,
      .MillerShapeA = 0.8},
     ComponentType::PMOS},
    {"AO3401",
     "Logic-level P-channel power VDMOS, 30 V 4.0 A, ~50 mOhm (Nodalys VDMOS)",
     "MAO3401",
     {.ThresholdVoltage = -1.0,
      .Transconductance = 10.0,
      .ChannelModulation = 0.005,
      .DrainResistance = 0.020,
      .SourceResistance = 0.010,
      .BodySaturationCurrent = 5e-11,
      .BodyEmissionCoefficient = 1.1,
      .BodySeriesResistance = 0.06,
      .BodyJunctionCapacitance = 130e-12,
      .BodyJunctionPotential = 0.75,
      .BodyGradingCoefficient = 0.45,
      .BodyTransitTime = 20e-9,
      .MaxDrainSourceVoltage = 30.0,
      .MaxGateSourceVoltage = 12.0,
      .MaxDrainCurrent = 4.0,
      .MaxPower = 1.4,
      .IsVdmos = true,
      .GateResistance = 4.5,
      .GateSourceCapacitance = 580e-12,
      .GateDrainMinCapacitance = 30e-12,
      .GateDrainMaxCapacitance = 380e-12,
      .MillerShapeA = 1.0},
     ComponentType::PMOS},
    {"IRF9Z34N",
     "Power P-channel VDMOS, 55 V 19 A, ~92 mOhm (Nodalys VDMOS)",
     "MIRF9Z34N",
     {.ThresholdVoltage = -3.0,
      .Transconductance = 4.5,
      .ChannelModulation = 0.003,
      .DrainResistance = 0.045,
      .SourceResistance = 0.015,
      .BodySaturationCurrent = 1.5e-10,
      .BodyEmissionCoefficient = 1.15,
      .BodySeriesResistance = 0.03,
      .BodyJunctionCapacitance = 250e-12,
      .BodyJunctionPotential = 0.75,
      .BodyGradingCoefficient = 0.45,
      .BodyTransitTime = 60e-9,
      .MaxDrainSourceVoltage = 55.0,
      .MaxGateSourceVoltage = 20.0,
      .MaxDrainCurrent = 19.0,
      .MaxPower = 68.0,
      .IsVdmos = true,
      .GateResistance = 3.0,
      .GateSourceCapacitance = 500e-12,
      .GateDrainMinCapacitance = 30e-12,
      .GateDrainMaxCapacitance = 420e-12,
      .MillerShapeA = 0.6},
     ComponentType::PMOS},
});

/**
 * @struct  BodyDiodeFigure
 * @brief   A figure of the body diode, by the name of its card parameter.
 */
struct BodyDiodeFigure {
    const char *Name;
    double MOSFETParameters::*Field;
};

/// The body diode figures the level 1 MOSFET of ngspice has no parameter for: its drain junction has an emission
/// coefficient of 1, no series resistance and no transit time.
constexpr auto BODY_DIODE_FIGURES_WITHOUT_LEVEL1 = std::to_array<BodyDiodeFigure>({
    {"N", &MOSFETParameters::BodyEmissionCoefficient},
    {"RB", &MOSFETParameters::BodySeriesResistance},
    {"TT", &MOSFETParameters::BodyTransitTime},
});

/**
 * @brief   Whether the body diode can be simulated: IS, N and VJ positive, RB, CJO and TT not negative, and M above
 *          zero and at most the largest grading coefficient ngspice accepts.
 */
bool IsValidBodyDiode(const MOSFETParameters &parameters) {
    return parameters.BodySaturationCurrent > 0.0 && parameters.BodyEmissionCoefficient > 0.0
        && parameters.BodySeriesResistance >= 0.0 && parameters.BodyJunctionCapacitance >= 0.0
        && parameters.BodyJunctionPotential > 0.0 && parameters.BodyGradingCoefficient > 0.0
        && parameters.BodyGradingCoefficient <= MAX_GRADING_COEFFICIENT && parameters.BodyTransitTime >= 0.0;
}

/**
 * @brief   Whether the VDMOS gate resistance, gate capacitances and Miller slope are valid.
 */
bool IsValidVdmos(const MOSFETParameters &parameters) {
    return parameters.GateResistance >= 0.0 && parameters.GateSourceCapacitance >= 0.0
        && parameters.GateDrainMinCapacitance >= 0.0
        && parameters.GateDrainMaxCapacitance >= parameters.GateDrainMinCapacitance && parameters.MillerShapeA > 0.0;
}

} // namespace

/**
 * @brief   Creates a MOSFET with the default model of its kind.
 * @param[in] type  ComponentType::NMOS or PMOS.
 */
MOSFET::MOSFET(const ComponentType type) : ModeledComponent(type, GetMOSFETModels(type).front(), "MCUSTOM_") {
}

/**
 * @brief   Copies the component with its name, value and settings.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> MOSFET::Clone() const {
    return std::make_unique<MOSFET>(*this);
}

/**
 * @brief   Checks whether custom parameters can be simulated.
 * @param[in] parameters  Candidate parameters.
 * @return  True when KP, W, L and the ratings are positive and LAMBDA, RD, RS, CGSO and CGDO are not negative, and
 *          the body diode is valid. VTO may have either sign, so depletion parts can be modeled too.
 */
bool MOSFET::IsValidParameters(const MOSFETParameters &parameters) {
    return parameters.Transconductance > 0.0 && parameters.ChannelModulation >= 0.0 && parameters.DrainResistance >= 0.0
        && parameters.SourceResistance >= 0.0 && parameters.GateSourceOverlap >= 0.0
        && parameters.GateDrainOverlap >= 0.0 && parameters.Width > 0.0 && parameters.Length > 0.0
        && IsValidBodyDiode(parameters) && IsValidVdmos(parameters) && parameters.MaxDrainSourceVoltage > 0.0
        && parameters.MaxGateSourceVoltage > 0.0 && parameters.MaxDrainCurrent > 0.0 && parameters.MaxPower > 0.0;
}

/**
 * @brief   Tells whether a kind of component is a MOSFET, so it can be cast to one.
 * @param[in] type  Kind of component.
 * @return  True for NMOS and PMOS transistors.
 */
bool IsMOSFET(const ComponentType type) {
    return type == ComponentType::NMOS || type == ComponentType::PMOS;
}

/**
 * @brief   Returns the ready models a kind of MOSFET can use.
 * @param[in] type  Kind of component.
 * @return  The models of that part, default first; empty for components that are not MOSFETs.
 */
std::span<const MOSFETModel> GetMOSFETModels(const ComponentType type) {
    return GetModelsOfType<MOSFETModel>(MOSFET_MODELS, type);
}

/**
 * @brief   Finds a ready model of a kind of MOSFET by name.
 * @param[in] type  Kind of component.
 * @param[in] name  Model name as in MOSFETModel::Name, case sensitive.
 * @return  The model, or nullptr when that part has no model with that name.
 */
const MOSFETModel *FindMOSFETModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<MOSFETModel>(GetMOSFETModels(type), name);
}

/**
 * @brief   Writes the ".model" line of a MOSFET model.
 * @param[in] type        ComponentType::NMOS or PMOS, which sets the model kind.
 * @param[in] spice_name  Name the MOSFET lines refer to.
 * @param[in] parameters  Model parameters; W and L go on the MOSFET line instead, since SPICE sets them per part.
 * @return  The line, newline included, with values in exponent notation and six significant digits.
 * @details The body diode is the drain junction of level 1, with the body on the source: IS is its saturation
 *          current, CBD its zero-bias capacitance, PB its potential and MJ its grading coefficient, each the same
 *          figure, in the same unit, as IS, CJO, VJ and M of the part. N, RB and TT have no level 1 parameter, so
 *          ngspice leaves them at the default and warns; they are written only when set away from that default, so
 *          the netlist still carries every figure the native Nodalys device compiles from (see
 *          ListBodyDiodeFiguresWithoutLevel1()). A VDMOS part also carries RG, CGS, CGDMIN, CGDMAX and A, which
 *          Nodalys simulates natively while ngspice approximates the part as level 1 and ignores them.
 */
std::string
FormatMOSFETModel(const ComponentType type, const std::string_view spice_name, const MOSFETParameters &parameters) {
    const double cgso = parameters.IsVdmos && parameters.GateSourceOverlap == 0.0
                          ? parameters.GateSourceCapacitance / parameters.Width
                          : parameters.GateSourceOverlap;
    const double cgdo = parameters.IsVdmos && parameters.GateDrainOverlap == 0.0
                          ? parameters.GateDrainMinCapacitance / parameters.Width
                          : parameters.GateDrainOverlap;
    std::string card = std::format(".model {} {}(LEVEL=1 VTO={:.6g} KP={:.6g} LAMBDA={:.6g} RD={:.6g} RS={:.6g} "
                                   "CGSO={:.6g} CGDO={:.6g} IS={:.6g} CBD={:.6g} PB={:.6g} MJ={:.6g}",
                                   spice_name,
                                   type == ComponentType::PMOS ? "PMOS" : "NMOS",
                                   parameters.ThresholdVoltage,
                                   parameters.Transconductance,
                                   parameters.ChannelModulation,
                                   parameters.DrainResistance,
                                   parameters.SourceResistance,
                                   cgso,
                                   cgdo,
                                   parameters.BodySaturationCurrent,
                                   parameters.BodyJunctionCapacitance,
                                   parameters.BodyJunctionPotential,
                                   parameters.BodyGradingCoefficient);
    // The body diode figures level 1 has no parameter for, written only when set away from the default it keeps
    const MOSFETParameters defaults;
    if (parameters.BodyEmissionCoefficient != defaults.BodyEmissionCoefficient) {
        card += std::format(" N={:.6g}", parameters.BodyEmissionCoefficient);
    }
    if (parameters.BodySeriesResistance != defaults.BodySeriesResistance) {
        card += std::format(" RB={:.6g}", parameters.BodySeriesResistance);
    }
    if (parameters.BodyTransitTime != defaults.BodyTransitTime) {
        card += std::format(" TT={:.6g}", parameters.BodyTransitTime);
    }
    if (parameters.IsVdmos) {
        card += std::format(" RG={:.6g} CGS={:.6g} CGDMIN={:.6g} CGDMAX={:.6g} A={:.6g}",
                            parameters.GateResistance,
                            parameters.GateSourceCapacitance,
                            parameters.GateDrainMinCapacitance,
                            parameters.GateDrainMaxCapacitance,
                            parameters.MillerShapeA);
    }
    return card + ")\n";
}

/**
 * @brief   Lists the body diode figures of a part that the level 1 model cannot carry, so a run on ngspice can say it
 *          leaves them out.
 * @param[in] parameters  Model parameters.
 * @return  The card names, such as "N" or "TT", of the figures set away from their default, in a fixed order; empty
 *          when the level 1 junction carries the whole body diode.
 */
std::vector<std::string_view> ListBodyDiodeFiguresWithoutLevel1(const MOSFETParameters &parameters) {
    const MOSFETParameters defaults;
    std::vector<std::string_view> names;
    for (const BodyDiodeFigure &figure : BODY_DIODE_FIGURES_WITHOUT_LEVEL1) {
        if (parameters.*figure.Field != defaults.*figure.Field) {
            names.emplace_back(figure.Name);
        }
    }
    return names;
}

/**
 * @brief   Strips channel-length modulation, terminal resistances, overlap/gate/Miller capacitances, VDMOS mode,
 *          and body-diode parasitics for ideal level-1 quadratic MOSFET simulation.
 * @param[in] base  Underlying real model or custom parameters.
 * @return  Idealized level-1 MOSFET parameters keeping `ThresholdVoltage`, `Transconductance`, `Width`, `Length`,
 *          body junction DC conduction (`BodyEmissionCoefficient = 1.0`), and datasheet ratings.
 */
MOSFETParameters MakeIdealMOSFETParameters(const MOSFETParameters &base) {
    MOSFETParameters ideal = base;
    ideal.ChannelModulation = 0.0;
    ideal.DrainResistance = 0.0;
    ideal.SourceResistance = 0.0;
    ideal.GateSourceOverlap = 0.0;
    ideal.GateDrainOverlap = 0.0;
    ideal.BodyEmissionCoefficient = 1.0;
    ideal.BodySeriesResistance = 0.0;
    ideal.BodyJunctionCapacitance = 0.0;
    ideal.BodyTransitTime = 0.0;
    ideal.IsVdmos = false;
    ideal.GateResistance = 0.0;
    ideal.GateSourceCapacitance = 0.0;
    ideal.GateDrainMinCapacitance = 0.0;
    ideal.GateDrainMaxCapacitance = 0.0;
    return ideal;
}

} // namespace Core
