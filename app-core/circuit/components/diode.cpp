/**
 * @file    diode.cpp
 * @brief   Diodes, Zener diodes and LEDs, simulated with a model from a fixed list or with custom parameters.
 */

#include "circuit/components/diode.h"

#include "circuit/components/model_catalog.h"
#include "circuit/library_model.h"
#include <array>
#include <format>
#include <memory>

namespace Core {

namespace {

/// Sharp ideal emission coefficient giving a ~20-45 mV turn-on knee while keeping Newton steps well-conditioned.
constexpr double IDEAL_DIODE_EMISSION_COEFFICIENT = 0.05;
/// High reverse breakdown voltage so idealized non-Zener diodes and LEDs never break down unexpectedly.
constexpr double IDEAL_DIODE_BREAKDOWN_VOLTAGE = 1e6;

/// Grouped by part, default model first. LEDs are tuned for the typical forward voltage at 20 mA of their datasheets
/// below (1.85 V red, 2.2 V green, 3.3 V blue). Generic Zeners (3V3/5V1/12V/18V) break down at their voltage at 5 mA;
/// 1N4742A breaks down at 12 V at its datasheet IZT of 21 mA. Ratings are the average forward current and the power
/// dissipation of these datasheets: onsemi 1N914/D Rev. 6 (1N4148 and 1N914: 200 mA, 500 mW, VRRM 100 V with 75 V
/// continuous VR on 1N914; shared SPICE electrical parameters with distinct catalog identity and ratings); Diodes Inc
/// DS28002 Rev. 11 (1N4001-1N4007: 1 A, and 1.25 W from its 100 K/W to ambient and 150 C junction; 1N4001 50 V and
/// 1N4002 100 V share 1N4007 forward/capacitance parameters with distinct BV); onsemi 1N5817/D (1N5819: 1 A, and
/// 1.25 W from its 80 C/W and 125 C junction); Central/NTE 1N34A (Ge point-contact: 60 V, 50 mA, 80 mW, ~0.31 V at
/// 1 mA); NTE/BKC 1N270 (Ge gold-bonded: 100 V min at 1 mA, 40 mA average, 80 mW per NTE109, <=1.0 V at 200 mA,
/// <=100 uA at 50 V, ~0.8 pF at 1 V; IS/N/RS fitted to ~0.34 V at 1 mA, VJ 0.3 V assumed); ST BAT41 DS0845 (Schottky:
/// 100 V, 100 mA, 400 mW, 0.45 V max at 1 mA and 1.0 V max at 200 mA); Vishay BZX55 document 85604 Rev. 2.0
/// (3V3/5V1/12V: 500 mW; it gives no forward current limit, so the 200 mA its forward voltage is specified at stands
/// in); onsemi 1N4746A/D (18V: 1 W); onsemi/Vishay 1N4742A (12 V +/-5%, 1 W, IZT 21 mA, ZZT <= 9 Ohm, ZZK <= 700 Ohm
/// at 0.25 mA, VF <= 1.2 V at 200 mA, IR <= 5 uA at 9.1 V; N=1.5 and RS=1 Ohm give ~2.85 Ohm at 21 mA); Kingbright
/// WP7113SRD/D V.9A (red: 30 mA, 75 mW), WP7113SGD V.11B (green: 25 mA, 62.5 mW) and WP7113QBC/D V.18B (blue: 30 mA,
/// 120 mW).
constexpr auto DIODE_MODELS = std::to_array<DiodeModel>({
    {"1N4148",
     "Small-signal switching diode, 100 V",
     "D1N4148",
     {.SaturationCurrent = 2.52e-9,
      .EmissionCoefficient = 1.752,
      .SeriesResistance = 0.568,
      .BreakdownVoltage = 100.0,
      .BreakdownCurrent = 100e-6,
      .JunctionCapacitance = 4e-12,
      .GradingCoefficient = 0.4,
      .TransitTime = 20e-9,
      .MaxForwardCurrent = 0.2,
      .MaxPower = 0.5},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"1N914",
     "Small-signal switching diode, 100 V (75 V DC)",
     "D1N914",
     {.SaturationCurrent = 2.52e-9,
      .EmissionCoefficient = 1.752,
      .SeriesResistance = 0.568,
      .BreakdownVoltage = 100.0,
      .BreakdownCurrent = 100e-6,
      .JunctionCapacitance = 4e-12,
      .GradingCoefficient = 0.4,
      .TransitTime = 20e-9,
      .MaxForwardCurrent = 0.2,
      .MaxPower = 0.5},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"1N4001",
     "Rectifier diode, 50 V 1 A",
     "D1N4001",
     {.SaturationCurrent = 7.02767e-9,
      .EmissionCoefficient = 1.80803,
      .SeriesResistance = 0.0341512,
      .BreakdownVoltage = 50.0,
      .BreakdownCurrent = 5e-6,
      .JunctionCapacitance = 10e-12,
      .JunctionPotential = 0.7,
      .TransitTime = 100e-9,
      .MaxForwardCurrent = 1.0,
      .MaxPower = 1.25},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"1N4002",
     "Rectifier diode, 100 V 1 A",
     "D1N4002",
     {.SaturationCurrent = 7.02767e-9,
      .EmissionCoefficient = 1.80803,
      .SeriesResistance = 0.0341512,
      .BreakdownVoltage = 100.0,
      .BreakdownCurrent = 5e-6,
      .JunctionCapacitance = 10e-12,
      .JunctionPotential = 0.7,
      .TransitTime = 100e-9,
      .MaxForwardCurrent = 1.0,
      .MaxPower = 1.25},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"1N4007",
     "Rectifier diode, 1000 V 1 A",
     "D1N4007",
     {.SaturationCurrent = 7.02767e-9,
      .EmissionCoefficient = 1.80803,
      .SeriesResistance = 0.0341512,
      .BreakdownVoltage = 1000.0,
      .BreakdownCurrent = 5e-6,
      .JunctionCapacitance = 10e-12,
      .JunctionPotential = 0.7,
      .TransitTime = 100e-9,
      .MaxForwardCurrent = 1.0,
      .MaxPower = 1.25},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"1N5819",
     "Schottky rectifier, 40 V 1 A",
     "D1N5819",
     {.SaturationCurrent = 31.7e-6,
      .EmissionCoefficient = 1.373,
      .SeriesResistance = 0.051,
      .BreakdownVoltage = 40.0,
      .BreakdownCurrent = 1e-3,
      .JunctionCapacitance = 110e-12,
      .JunctionPotential = 0.3,
      .GradingCoefficient = 0.35,
      .MaxForwardCurrent = 1.0,
      .MaxPower = 1.25},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"1N5817",
     "Schottky rectifier, 20 V 1 A",
     "D1N5817",
     {.SaturationCurrent = 31.7e-6,
      .EmissionCoefficient = 1.15,
      .SeriesResistance = 0.042,
      .BreakdownVoltage = 20.0,
      .BreakdownCurrent = 1e-3,
      .JunctionCapacitance = 110e-12,
      .JunctionPotential = 0.3,
      .GradingCoefficient = 0.35,
      .MaxForwardCurrent = 1.0,
      .MaxPower = 1.25},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"1N34A",
     "Germanium point-contact diode, 60 V 50 mA",
     "D1N34A",
     {.SaturationCurrent = 2.6e-6,
      .EmissionCoefficient = 1.6,
      .SeriesResistance = 65.0,
      .BreakdownVoltage = 60.0,
      .BreakdownCurrent = 1e-3,
      .JunctionCapacitance = 1e-12,
      .JunctionPotential = 0.3,
      .MaxForwardCurrent = 0.05,
      .MaxPower = 0.08},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"1N270",
     "Germanium gold-bonded diode, 100 V 40 mA",
     "D1N270",
     {.SaturationCurrent = 300e-9,
      .EmissionCoefficient = 1.6,
      .SeriesResistance = 2.0,
      .BreakdownVoltage = 100.0,
      .BreakdownCurrent = 1e-3,
      .JunctionCapacitance = 0.8e-12,
      .JunctionPotential = 0.3,
      .MaxForwardCurrent = 0.04,
      .MaxPower = 0.08},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"BAT41",
     "Small-signal Schottky diode, 100 V 100 mA",
     "DBAT41",
     {.SaturationCurrent = 1e-8,
      .EmissionCoefficient = 1.05,
      .SeriesResistance = 2.5,
      .BreakdownVoltage = 100.0,
      .BreakdownCurrent = 100e-6,
      .JunctionCapacitance = 10e-12,
      .JunctionPotential = 0.3,
      .GradingCoefficient = 0.35,
      .MaxForwardCurrent = 0.1,
      .MaxPower = 0.4},
     ComponentType::DIODE,
     LEDColor::NONE},
    {"5V1",
     "Zener diode, 5.1 V",
     "DZ5V1",
     {.SaturationCurrent = 1e-9,
      .EmissionCoefficient = 1.5,
      .SeriesResistance = 1.0,
      .BreakdownVoltage = 5.1,
      .BreakdownCurrent = 5e-3,
      .JunctionCapacitance = 100e-12,
      .MaxForwardCurrent = 0.2,
      .MaxPower = 0.5},
     ComponentType::ZENER_DIODE,
     LEDColor::NONE},
    {"3V3",
     "Zener diode, 3.3 V",
     "DZ3V3",
     {.SaturationCurrent = 1e-9,
      .EmissionCoefficient = 1.5,
      .SeriesResistance = 1.0,
      .BreakdownVoltage = 3.3,
      .BreakdownCurrent = 5e-3,
      .JunctionCapacitance = 100e-12,
      .MaxForwardCurrent = 0.2,
      .MaxPower = 0.5},
     ComponentType::ZENER_DIODE,
     LEDColor::NONE},
    {"12V",
     "Zener diode, 12 V",
     "DZ12V",
     {.SaturationCurrent = 1e-9,
      .EmissionCoefficient = 1.5,
      .SeriesResistance = 1.0,
      .BreakdownVoltage = 12.0,
      .BreakdownCurrent = 5e-3,
      .JunctionCapacitance = 100e-12,
      .MaxForwardCurrent = 0.2,
      .MaxPower = 0.5},
     ComponentType::ZENER_DIODE,
     LEDColor::NONE},
    {"18V",
     "Zener diode, 18 V 1 W (1N4746A)",
     "DZ18V",
     {.SaturationCurrent = 1e-9,
      .EmissionCoefficient = 1.5,
      .SeriesResistance = 1.0,
      .BreakdownVoltage = 18.0,
      .BreakdownCurrent = 5e-3,
      .JunctionCapacitance = 100e-12,
      .MaxForwardCurrent = 0.2,
      .MaxPower = 1.0},
     ComponentType::ZENER_DIODE,
     LEDColor::NONE},
    {"1N4742A",
     "Zener diode, 12 V 1 W",
     "D1N4742A",
     {.SaturationCurrent = 1e-9,
      .EmissionCoefficient = 1.5,
      .SeriesResistance = 1.0,
      .BreakdownVoltage = 12.0,
      .BreakdownCurrent = 21e-3,
      .JunctionCapacitance = 100e-12,
      .MaxForwardCurrent = 0.2,
      .MaxPower = 1.0},
     ComponentType::ZENER_DIODE,
     LEDColor::NONE},
    {"Red",
     "Red LED, 1.85 V at 20 mA",
     "DLEDRED",
     {.SaturationCurrent = 1.255e-17,
      .EmissionCoefficient = 2.0,
      .SeriesResistance = 2.0,
      .BreakdownVoltage = 5.0,
      .BreakdownCurrent = 10e-6,
      .JunctionCapacitance = 40e-12,
      .MaxForwardCurrent = 30e-3,
      .MaxPower = 75e-3},
     ComponentType::LED,
     LEDColor::RED},
    {"Green",
     "Green LED, 2.2 V at 20 mA",
     "DLEDGREEN",
     {.SaturationCurrent = 1.436e-20,
      .EmissionCoefficient = 2.0,
      .SeriesResistance = 2.0,
      .BreakdownVoltage = 5.0,
      .BreakdownCurrent = 10e-6,
      .JunctionCapacitance = 40e-12,
      .MaxForwardCurrent = 25e-3,
      .MaxPower = 62.5e-3},
     ComponentType::LED,
     LEDColor::GREEN},
    {"Blue",
     "Blue LED, 3.3 V at 20 mA",
     "DLEDBLUE",
     {.SaturationCurrent = 1.109e-20,
      .EmissionCoefficient = 3.0,
      .SeriesResistance = 2.0,
      .BreakdownVoltage = 5.0,
      .BreakdownCurrent = 10e-6,
      .JunctionCapacitance = 40e-12,
      .MaxForwardCurrent = 30e-3,
      .MaxPower = 0.12},
     ComponentType::LED,
     LEDColor::BLUE},
});

} // namespace

/**
 * @brief   Creates a diode part with the default model of its kind.
 * @param[in] type  ComponentType::Diode, ZenerDiode or LED.
 */
Diode::Diode(const ComponentType type) : ModeledComponent(type, GetDiodeModels(type).front(), "DCUSTOM_") {
}

/**
 * @brief   Copies the component with its name, value and settings.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> Diode::Clone() const {
    return std::make_unique<Diode>(*this);
}

/**
 * @brief   Checks whether custom parameters can be simulated.
 * @param[in] parameters  Candidate parameters.
 * @return  True when IS, N, BV, IBV and VJ are positive, RS, CJO and TT are not negative, and M is above 0 and
 *          at most 0.9, the largest grading coefficient ngspice accepts, and the forward current and power
 *          ratings are positive.
 */
bool Diode::IsValidParameters(const DiodeParameters &parameters) {
    return parameters.SaturationCurrent > 0.0 && parameters.EmissionCoefficient > 0.0
        && parameters.SeriesResistance >= 0.0 && parameters.BreakdownVoltage > 0.0 && parameters.BreakdownCurrent > 0.0
        && parameters.JunctionCapacitance >= 0.0 && parameters.JunctionPotential > 0.0
        && parameters.GradingCoefficient > 0.0 && parameters.GradingCoefficient <= MAX_GRADING_COEFFICIENT
        && parameters.TransitTime >= 0.0 && parameters.MaxForwardCurrent > 0.0 && parameters.MaxPower > 0.0;
}

/**
 * @brief   Tells whether a kind of component is a Diode, so it can be cast to one.
 * @param[in] type  Kind of component.
 * @return  True for diodes, Zener diodes and LEDs.
 */
bool IsDiode(const ComponentType type) {
    return type == ComponentType::DIODE || type == ComponentType::ZENER_DIODE || type == ComponentType::LED;
}

/**
 * @brief   Returns the ready models a kind of diode part can use.
 * @param[in] type  Kind of component.
 * @return  The models of that part, default first; empty for components that are not diodes.
 */
std::span<const DiodeModel> GetDiodeModels(const ComponentType type) {
    return GetModelsOfType<DiodeModel>(DIODE_MODELS, type);
}

/**
 * @brief   Finds a ready model of a kind of diode part by name.
 * @param[in] type  Kind of component.
 * @param[in] name  Model name as in DiodeModel::Name, case sensitive.
 * @return  The model, or nullptr when that part has no model with that name.
 */
const DiodeModel *FindDiodeModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<DiodeModel>(GetDiodeModels(type), name);
}

/**
 * @brief   Writes the ".model" line of a diode model.
 * @param[in] spice_name  Name the diode lines refer to.
 * @param[in] parameters  Model parameters.
 * @return  The line, newline included. Values use plain exponent notation with six significant digits, since
 *          saturation currents go far below the smallest SPICE suffix.
 */
std::string FormatDiodeModel(const std::string_view spice_name, const DiodeParameters &parameters) {
    return std::format(".model {} D(IS={:.6g} N={:.6g} RS={:.6g} BV={:.6g} IBV={:.6g} CJO={:.6g} VJ={:.6g} M={:.6g} "
                       "TT={:.6g})\n",
                       spice_name,
                       parameters.SaturationCurrent,
                       parameters.EmissionCoefficient,
                       parameters.SeriesResistance,
                       parameters.BreakdownVoltage,
                       parameters.BreakdownCurrent,
                       parameters.JunctionCapacitance,
                       parameters.JunctionPotential,
                       parameters.GradingCoefficient,
                       parameters.TransitTime);
}

/**
 * @brief   Strips parasitic resistance, junction capacitance, and reverse-recovery transit time for ideal simulation.
 * @param[in] type  Kind of diode (`DIODE`, `ZENER_DIODE`, or `LED`).
 * @param[in] base  Underlying real model or custom parameters.
 * @return  Idealized diode parameters with `SeriesResistance`, `JunctionCapacitance`, and `TransitTime` set to
 *          zero, a sharp junction (`EmissionCoefficient = 0.05`), and preserved datasheet ratings. Zener diodes keep
 *          their `BreakdownVoltage` and `BreakdownCurrent` so regulation remains intact, while normal diodes and LEDs
 *          raise `BreakdownVoltage` to 1 MV so reverse breakdown does not trigger unexpectedly.
 */
DiodeParameters MakeIdealDiodeParameters(const ComponentType type, const DiodeParameters &base) {
    DiodeParameters ideal = base;
    ideal.EmissionCoefficient = IDEAL_DIODE_EMISSION_COEFFICIENT;
    ideal.SeriesResistance = 0.0;
    ideal.JunctionCapacitance = 0.0;
    ideal.TransitTime = 0.0;
    if (type != ComponentType::ZENER_DIODE) {
        ideal.BreakdownVoltage = IDEAL_DIODE_BREAKDOWN_VOLTAGE;
    }
    return ideal;
}

} // namespace Core
