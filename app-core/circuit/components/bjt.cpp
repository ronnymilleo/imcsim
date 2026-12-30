/**
 * @file    bjt.cpp
 * @brief   NPN and PNP bipolar transistors, simulated with a model from a fixed list or with custom parameters.
 */

#include "circuit/components/bjt.h"

#include "circuit/components/model_catalog.h"
#include "circuit/library_model.h"
#include <array>
#include <format>
#include <memory>

namespace Core {

namespace {

/// Grouped by part, default model first. Common vendor cards reduced to the parameters of BJTParameters; the gain
/// stays within the datasheet range at the test currents of each part. Ratings are the absolute maximum VCEO and
/// IC and the dissipation at 25 C in free air of the TO-92 onsemi datasheets: 2N3904/D Rev. 3, P2N2222A/D Rev. 7,
/// BC546/D Rev. 8, 2N5088/2N5089/D (2N5088: 30 V, 50 mA; 2N5089: 25 V, 50 mA), 2N3906/D Rev. 4, P2N2907A/D Rev. 6,
/// BC556B/D Rev. 3 and 2N5086/2N5087/D (2N5087: 50 V, 50 mA), all 625 mW. 2SC1849 (Matsushita/Panasonic TO-92 NPN;
/// historical Dyna Comp / Ross Compressor stages, no noise claims): VCEO 25 V (VCBO 30 V, VEBO 5 V; some secondary
/// catalogs list 30 V VCEO), IC 100 mA continuous (some list 200 mA peak), PC 350 mW at 25 C. Calibrated to R rank
/// (hFE 210-420 at VCE = 6 V, IC = 2 mA; O 90-180, P 120-240, Q 160-320, R 210-420), targeting hFE ~300,
/// VCE(sat) <= 0.3 V at IC = 100 mA / IB = 10 mA, typical fT ~150 MHz and Cob ~3.5 pF. BF/IS/VAF/IKF/ISE/NE/BR/RB/
/// RC/RE/CJE/TF are fitted or assumed typical small-signal silicon values; CJC uses typical Cob as nominal
/// zero-bias capacitance.
constexpr auto BJT_MODELS = std::to_array<BJTModel>({
    {"2N3904",
     "General-purpose NPN, 40 V 200 mA",
     "Q2N3904",
     {.SaturationCurrent = 6.734e-15,
      .ForwardBeta = 416.4,
      .ReverseBeta = 0.7371,
      .EarlyVoltage = 74.03,
      .ForwardKneeCurrent = 66.78e-3,
      .LeakageSaturationCurrent = 6.734e-15,
      .LeakageEmissionCoefficient = 1.259,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.0,
      .EmitterCapacitance = 4.493e-12,
      .CollectorCapacitance = 3.638e-12,
      .TransitTime = 301.2e-12,
      .MaxCollectorEmitterVoltage = 40.0,
      .MaxCollectorCurrent = 0.2,
      .MaxPower = 0.625},
     ComponentType::NPN},
    {"2N2222A",
     "General-purpose NPN, 40 V 600 mA",
     "Q2N2222A",
     {.SaturationCurrent = 14.34e-15,
      .ForwardBeta = 255.9,
      .ReverseBeta = 6.092,
      .EarlyVoltage = 74.03,
      .ForwardKneeCurrent = 0.2847,
      .LeakageSaturationCurrent = 14.34e-15,
      .LeakageEmissionCoefficient = 1.307,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.0,
      .EmitterCapacitance = 22.01e-12,
      .CollectorCapacitance = 7.306e-12,
      .TransitTime = 411.1e-12,
      .MaxCollectorEmitterVoltage = 40.0,
      .MaxCollectorCurrent = 0.6,
      .MaxPower = 0.625},
     ComponentType::NPN},
    {"BC547B",
     "Small-signal NPN, 45 V 100 mA, high gain",
     "QBC547B",
     {.SaturationCurrent = 23.9e-15,
      .ForwardBeta = 294.3,
      .ReverseBeta = 7.946,
      .EarlyVoltage = 63.2,
      .ForwardKneeCurrent = 0.1357,
      .LeakageSaturationCurrent = 3.545e-15,
      .LeakageEmissionCoefficient = 1.541,
      .BaseResistance = 1.0,
      .CollectorResistance = 0.85,
      .EmitterResistance = 0.4683,
      .EmitterCapacitance = 13.58e-12,
      .CollectorCapacitance = 3.728e-12,
      .TransitTime = 439.1e-12,
      .MaxCollectorEmitterVoltage = 45.0,
      .MaxCollectorCurrent = 0.1,
      .MaxPower = 0.625},
     ComponentType::NPN},
    {"2N5088",
     "High-gain low-noise NPN, 30 V 50 mA",
     "Q2N5088",
     {.SaturationCurrent = 5.911e-15,
      .ForwardBeta = 650.0,
      .ReverseBeta = 1.0,
      .EarlyVoltage = 62.37,
      .ForwardKneeCurrent = 11.22e-3,
      .LeakageSaturationCurrent = 5.911e-15,
      .LeakageEmissionCoefficient = 1.4,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.61,
      .EmitterCapacitance = 4.973e-12,
      .CollectorCapacitance = 4.017e-12,
      .TransitTime = 350e-12,
      .MaxCollectorEmitterVoltage = 30.0,
      .MaxCollectorCurrent = 0.05,
      .MaxPower = 0.625},
     ComponentType::NPN},
    {"2N5089",
     "Ultra-high-gain low-noise NPN, 25 V 50 mA",
     "Q2N5089",
     {.SaturationCurrent = 5.911e-15,
      .ForwardBeta = 800.0,
      .ReverseBeta = 1.0,
      .EarlyVoltage = 62.37,
      .ForwardKneeCurrent = 15e-3,
      .LeakageSaturationCurrent = 1.5e-15,
      .LeakageEmissionCoefficient = 1.4,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.61,
      .EmitterCapacitance = 4.973e-12,
      .CollectorCapacitance = 4.017e-12,
      .TransitTime = 350e-12,
      .MaxCollectorEmitterVoltage = 25.0,
      .MaxCollectorCurrent = 0.05,
      .MaxPower = 0.625},
     ComponentType::NPN},
    {"BC549C",
     "Low-noise high-gain NPN, 30 V 100 mA",
     "QBC549C",
     {.SaturationCurrent = 7.049e-15,
      .ForwardBeta = 520.0,
      .ReverseBeta = 5.0,
      .EarlyVoltage = 62.79,
      .ForwardKneeCurrent = 85.9e-3,
      .LeakageSaturationCurrent = 3.5e-15,
      .LeakageEmissionCoefficient = 1.5,
      .BaseResistance = 1.0,
      .CollectorResistance = 0.85,
      .EmitterResistance = 0.45,
      .EmitterCapacitance = 12.0e-12,
      .CollectorCapacitance = 3.5e-12,
      .TransitTime = 450e-12,
      .MaxCollectorEmitterVoltage = 30.0,
      .MaxCollectorCurrent = 0.1,
      .MaxPower = 0.625},
     ComponentType::NPN},
    {"2SC732",
     "Low-noise audio NPN, 30 V 100 mA",
     "Q2SC732",
     {.SaturationCurrent = 10e-15,
      .ForwardBeta = 350.0,
      .ReverseBeta = 3.0,
      .EarlyVoltage = 60.0,
      .ForwardKneeCurrent = 50e-3,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.0,
      .EmitterCapacitance = 10e-12,
      .CollectorCapacitance = 3.0e-12,
      .TransitTime = 500e-12,
      .MaxCollectorEmitterVoltage = 30.0,
      .MaxCollectorCurrent = 0.1,
      .MaxPower = 0.4},
     ComponentType::NPN},
    {"2SC945",
     "General-purpose audio NPN, 50 V 150 mA",
     "Q2SC945",
     {.SaturationCurrent = 12e-15,
      .ForwardBeta = 250.0,
      .ReverseBeta = 3.0,
      .EarlyVoltage = 70.0,
      .ForwardKneeCurrent = 80e-3,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.0,
      .EmitterCapacitance = 12e-12,
      .CollectorCapacitance = 3.0e-12,
      .TransitTime = 450e-12,
      .MaxCollectorEmitterVoltage = 50.0,
      .MaxCollectorCurrent = 0.15,
      .MaxPower = 0.25},
     ComponentType::NPN},
    {"2SC2240",
     "Low-noise high-voltage audio NPN, 120 V 100 mA",
     "Q2SC2240",
     {.SaturationCurrent = 15e-15,
      .ForwardBeta = 350.0,
      .ReverseBeta = 5.0,
      .EarlyVoltage = 100.0,
      .ForwardKneeCurrent = 60e-3,
      .LeakageSaturationCurrent = 2e-15,
      .LeakageEmissionCoefficient = 1.5,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.0,
      .EmitterResistance = 0.5,
      .EmitterCapacitance = 12e-12,
      .CollectorCapacitance = 3.0e-12,
      .TransitTime = 1.0e-9,
      .MaxCollectorEmitterVoltage = 120.0,
      .MaxCollectorCurrent = 0.1,
      .MaxPower = 0.3},
     ComponentType::NPN},
    {"2SC1815",
     "General-purpose audio NPN, 50 V 150 mA",
     "Q2SC1815",
     {.SaturationCurrent = 16e-15,
      .ForwardBeta = 260.0,
      .ReverseBeta = 5.0,
      .EarlyVoltage = 80.0,
      .ForwardKneeCurrent = 100e-3,
      .LeakageSaturationCurrent = 3e-15,
      .LeakageEmissionCoefficient = 1.5,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.0,
      .EmitterResistance = 0.5,
      .EmitterCapacitance = 12e-12,
      .CollectorCapacitance = 3.5e-12,
      .TransitTime = 1.2e-9,
      .MaxCollectorEmitterVoltage = 50.0,
      .MaxCollectorCurrent = 0.15,
      .MaxPower = 0.4},
     ComponentType::NPN},
    {"2SC1849",
     "Audio NPN, 25 V 100 mA",
     "Q2SC1849",
     {.SaturationCurrent = 15e-15,
      .ForwardBeta = 290.0,
      .ReverseBeta = 4.0,
      .EarlyVoltage = 70.0,
      .ForwardKneeCurrent = 80e-3,
      .LeakageSaturationCurrent = 3.0e-15,
      .LeakageEmissionCoefficient = 1.5,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.0,
      .EmitterResistance = 0.5,
      .EmitterCapacitance = 12e-12,
      .CollectorCapacitance = 3.5e-12,
      .TransitTime = 850e-12,
      .MaxCollectorEmitterVoltage = 25.0,
      .MaxCollectorCurrent = 0.1,
      .MaxPower = 0.35},
     ComponentType::NPN},
    {"2N3906",
     "General-purpose PNP, 40 V 200 mA",
     "Q2N3906",
     {.SaturationCurrent = 1.41e-15,
      .ForwardBeta = 180.7,
      .ReverseBeta = 4.977,
      .EarlyVoltage = 18.7,
      .ForwardKneeCurrent = 80e-3,
      .BaseResistance = 10.0,
      .CollectorResistance = 2.5,
      .EmitterCapacitance = 8.063e-12,
      .CollectorCapacitance = 9.728e-12,
      .TransitTime = 179.3e-12,
      .MaxCollectorEmitterVoltage = 40.0,
      .MaxCollectorCurrent = 0.2,
      .MaxPower = 0.625},
     ComponentType::PNP},
    {"2N2907A",
     "General-purpose PNP, 60 V 600 mA",
     "Q2N2907A",
     {.SaturationCurrent = 650.6e-18,
      .ForwardBeta = 231.7,
      .ReverseBeta = 3.563,
      .EarlyVoltage = 115.7,
      .ForwardKneeCurrent = 1.079,
      .LeakageSaturationCurrent = 54.81e-15,
      .LeakageEmissionCoefficient = 1.829,
      .BaseResistance = 10.0,
      .CollectorResistance = 0.715,
      .EmitterCapacitance = 19.82e-12,
      .CollectorCapacitance = 14.76e-12,
      .TransitTime = 603.7e-12,
      .MaxCollectorEmitterVoltage = 60.0,
      .MaxCollectorCurrent = 0.6,
      .MaxPower = 0.625},
     ComponentType::PNP},
    {"BC557B",
     "Small-signal PNP, 45 V 100 mA, high gain",
     "QBC557B",
     {.SaturationCurrent = 38.3e-15,
      .ForwardBeta = 344.4,
      .ReverseBeta = 14.84,
      .EarlyVoltage = 21.11,
      .ForwardKneeCurrent = 80.39e-3,
      .LeakageSaturationCurrent = 12.2e-15,
      .LeakageEmissionCoefficient = 1.528,
      .BaseResistance = 1.0,
      .CollectorResistance = 0.5713,
      .EmitterResistance = 0.6202,
      .EmitterCapacitance = 12.3e-12,
      .CollectorCapacitance = 10.8e-12,
      .TransitTime = 636e-12,
      .MaxCollectorEmitterVoltage = 45.0,
      .MaxCollectorCurrent = 0.1,
      .MaxPower = 0.625},
     ComponentType::PNP},
    {"2N5087",
     "High-gain low-noise PNP, 50 V 50 mA",
     "Q2N5087",
     {.SaturationCurrent = 5.911e-15,
      .ForwardBeta = 450.0,
      .ReverseBeta = 1.0,
      .EarlyVoltage = 62.37,
      .ForwardKneeCurrent = 25e-3,
      .LeakageSaturationCurrent = 1.5e-15,
      .LeakageEmissionCoefficient = 1.5,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.61,
      .EmitterCapacitance = 4.973e-12,
      .CollectorCapacitance = 4.017e-12,
      .TransitTime = 350e-12,
      .MaxCollectorEmitterVoltage = 50.0,
      .MaxCollectorCurrent = 0.05,
      .MaxPower = 0.625},
     ComponentType::PNP},
    {"2SA733",
     "General-purpose audio PNP, 50 V 150 mA",
     "Q2SA733",
     {.SaturationCurrent = 12e-15,
      .ForwardBeta = 220.0,
      .ReverseBeta = 4.0,
      .EarlyVoltage = 50.0,
      .ForwardKneeCurrent = 80e-3,
      .LeakageSaturationCurrent = 3e-15,
      .LeakageEmissionCoefficient = 1.5,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.2,
      .EmitterResistance = 0.5,
      .EmitterCapacitance = 14e-12,
      .CollectorCapacitance = 4.5e-12,
      .TransitTime = 800e-12,
      .MaxCollectorEmitterVoltage = 50.0,
      .MaxCollectorCurrent = 0.15,
      .MaxPower = 0.25},
     ComponentType::PNP},
    {"2SA1015",
     "General-purpose audio PNP, 50 V 150 mA",
     "Q2SA1015",
     {.SaturationCurrent = 15e-15,
      .ForwardBeta = 240.0,
      .ReverseBeta = 5.0,
      .EarlyVoltage = 55.0,
      .ForwardKneeCurrent = 100e-3,
      .LeakageSaturationCurrent = 4e-15,
      .LeakageEmissionCoefficient = 1.5,
      .BaseResistance = 10.0,
      .CollectorResistance = 1.0,
      .EmitterResistance = 0.5,
      .EmitterCapacitance = 15e-12,
      .CollectorCapacitance = 4.0e-12,
      .TransitTime = 1.4e-9,
      .MaxCollectorEmitterVoltage = 50.0,
      .MaxCollectorCurrent = 0.15,
      .MaxPower = 0.4},
     ComponentType::PNP},
});

/**
 * @brief   The Gummel-Poon DC parameters: saturation current, gains, Early voltage, knee and leakage.
 */
bool AreValidDCParameters(const BJTParameters &parameters) {
    return parameters.SaturationCurrent > 0.0 && parameters.ForwardBeta > 0.0 && parameters.ReverseBeta > 0.0
        && parameters.EarlyVoltage >= 0.0 && parameters.ForwardKneeCurrent >= 0.0
        && parameters.LeakageSaturationCurrent >= 0.0 && parameters.LeakageEmissionCoefficient > 0.0;
}

/**
 * @brief   The resistances, capacitances and transit time, none of them negative.
 */
bool AreValidParasitics(const BJTParameters &parameters) {
    return parameters.BaseResistance >= 0.0 && parameters.CollectorResistance >= 0.0
        && parameters.EmitterResistance >= 0.0 && parameters.EmitterCapacitance >= 0.0
        && parameters.CollectorCapacitance >= 0.0 && parameters.TransitTime >= 0.0;
}

bool AreValidRatings(const BJTParameters &parameters) {
    return parameters.MaxCollectorEmitterVoltage > 0.0 && parameters.MaxCollectorCurrent > 0.0
        && parameters.MaxPower > 0.0;
}

} // namespace

/**
 * @brief   Creates a transistor with the default model of its kind.
 * @param[in] type  ComponentType::NPN or PNP.
 */
BJT::BJT(const ComponentType type) : ModeledComponent(type, GetBJTModels(type).front(), "QCUSTOM_") {
}

/**
 * @brief   Copies the component with its name, value and settings.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> BJT::Clone() const {
    return std::make_unique<BJT>(*this);
}

/**
 * @brief   Checks whether custom parameters can be simulated.
 * @param[in] parameters  Candidate parameters.
 * @return  True when IS, BF, BR, NE and the ratings are positive and everything else is not negative.
 */
bool BJT::IsValidParameters(const BJTParameters &parameters) {
    return AreValidDCParameters(parameters) && AreValidParasitics(parameters) && AreValidRatings(parameters);
}

/**
 * @brief   Tells whether a kind of component is a BJT, so it can be cast to one.
 * @param[in] type  Kind of component.
 * @return  True for NPN and PNP transistors.
 */
bool IsBJT(const ComponentType type) {
    return type == ComponentType::NPN || type == ComponentType::PNP;
}

/**
 * @brief   Returns the ready models a kind of bipolar transistor can use.
 * @param[in] type  Kind of component.
 * @return  The models of that part, default first; empty for components that are not bipolar transistors.
 */
std::span<const BJTModel> GetBJTModels(const ComponentType type) {
    return GetModelsOfType<BJTModel>(BJT_MODELS, type);
}

/**
 * @brief   Finds a ready model of a kind of bipolar transistor by name.
 * @param[in] type  Kind of component.
 * @param[in] name  Model name as in BJTModel::Name, case sensitive.
 * @return  The model, or nullptr when that part has no model with that name.
 */
const BJTModel *FindBJTModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<BJTModel>(GetBJTModels(type), name);
}

/**
 * @brief   Writes the ".model" line of a bipolar transistor model.
 * @param[in] type        ComponentType::NPN or PNP, which sets the model kind.
 * @param[in] spice_name  Name the transistor lines refer to.
 * @param[in] parameters  Model parameters.
 * @return  The line, newline included, with values in exponent notation and six significant digits.
 */
std::string
FormatBJTModel(const ComponentType type, const std::string_view spice_name, const BJTParameters &parameters) {
    return std::format(".model {} {}(IS={:.6g} BF={:.6g} BR={:.6g} VAF={:.6g} IKF={:.6g} ISE={:.6g} NE={:.6g} "
                       "RB={:.6g} RC={:.6g} RE={:.6g} CJE={:.6g} CJC={:.6g} TF={:.6g})\n",
                       spice_name,
                       type == ComponentType::PNP ? "PNP" : "NPN",
                       parameters.SaturationCurrent,
                       parameters.ForwardBeta,
                       parameters.ReverseBeta,
                       parameters.EarlyVoltage,
                       parameters.ForwardKneeCurrent,
                       parameters.LeakageSaturationCurrent,
                       parameters.LeakageEmissionCoefficient,
                       parameters.BaseResistance,
                       parameters.CollectorResistance,
                       parameters.EmitterResistance,
                       parameters.EmitterCapacitance,
                       parameters.CollectorCapacitance,
                       parameters.TransitTime);
}

/**
 * @brief   Strips Early effect, high-current roll-off, base-emitter leakage, terminal resistances, junction
 *          capacitances, and forward transit time for ideal Ebers-Moll simulation.
 * @param[in] base  Underlying real model or custom parameters.
 * @return  Idealized BJT parameters keeping `SaturationCurrent`, `ForwardBeta`, `ReverseBeta`, and datasheet ratings.
 */
BJTParameters MakeIdealBJTParameters(const BJTParameters &base) {
    BJTParameters ideal = base;
    ideal.EarlyVoltage = 0.0;
    ideal.ForwardKneeCurrent = 0.0;
    ideal.LeakageSaturationCurrent = 0.0;
    ideal.BaseResistance = 0.0;
    ideal.CollectorResistance = 0.0;
    ideal.EmitterResistance = 0.0;
    ideal.EmitterCapacitance = 0.0;
    ideal.CollectorCapacitance = 0.0;
    ideal.TransitTime = 0.0;
    return ideal;
}

} // namespace Core
