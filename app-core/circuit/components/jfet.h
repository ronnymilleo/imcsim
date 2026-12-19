/**
 * @file    jfet.h
 * @brief   N- and P-channel JFETs, simulated with a model from a fixed list or with custom parameters.
 */

#ifndef IMCSIM_JFET_H
#define IMCSIM_JFET_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/**
 * @struct  JFETParameters
 * @brief   Parameters of the SPICE Shichman-Hodges JFET model (VTO, BETA, LAMBDA, RD, RS, IS, CGS, CGD, PB) and its
 *          ratings, in SI units.
 * @details Defaults follow ngspice. In standard SPICE (both NJF and PJF), `VTO` is negative for depletion-mode
 *          devices: an NJF pinches off at `VGS = VTO`, and a PJF pinches off at `VSG = VTO` (so `VGS = -VTO`). In
 *          saturation, `ID = BETA * (vgs_eff - VTO)^2 * (1 + LAMBDA * vds_eff)`. The ratings are not part of the SPICE
 *          model: the simulator checks the results against them.
 */
struct JFETParameters {
    double ThresholdVoltage = -2.0;       ///< Pinch-off voltage `VTO` in Volts (negative for both NJF and PJF).
    double Beta = 1e-4;                   ///< Transconductance parameter `BETA` in A/V^2.
    double ChannelModulation = 0.0;       ///< Channel-length modulation `LAMBDA` in 1/V.
    double DrainResistance = 0.0;         ///< Ohmic drain resistance `RD` in Ohms.
    double SourceResistance = 0.0;        ///< Ohmic source resistance `RS` in Ohms.
    double GateSaturationCurrent = 1e-14; ///< Gate PN junction saturation current `IS` in Amperes.
    double GateSourceCapacitance = 0.0;   ///< Zero-bias gate-source depletion capacitance `CGS` in Farads.
    double GateDrainCapacitance = 0.0;    ///< Zero-bias gate-drain depletion capacitance `CGD` in Farads.
    double GateJunctionPotential = 1.0;   ///< Gate PN built-in potential `PB` in Volts.
    // Datasheet ratings; defaults are those of a small-signal part
    double MaxDrainSourceVoltage = 30.0;
    double MaxGateSourceVoltage = 30.0;
    double MaxDrainCurrent = 0.05;
    double MaxPower = 0.35;
};

/**
 * @struct  JFETModel
 * @brief   A ready SPICE JFET model, offered for NJF or PJF parts.
 * @details Name identifies the model in files and in the editor; SpiceName names its ".model" line.
 */
struct JFETModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    JFETParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_JFET_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   JFET
 * @brief   A junction field-effect transistor with drain, gate and source terminals, in that order.
 * @details The same class serves NJF and PJF parts; the component type tells which models it can use. It has no
 *          numeric value: a ready model or its own custom parameters set its behavior.
 */
class JFET : public ModeledComponent<JFETModel, JFETParameters> {
public:
    explicit JFET(ComponentType type);
    ~JFET() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Custom parameters
    static bool IsValidParameters(const JFETParameters &parameters);
};

// JFETs
bool IsJFET(ComponentType type);
std::span<const JFETModel> GetJFETModels(ComponentType type);
const JFETModel *FindJFETModel(ComponentType type, std::string_view name);
std::string FormatJFETModel(ComponentType type, std::string_view spice_name, const JFETParameters &parameters);
JFETParameters MakeIdealJFETParameters(const JFETParameters &base);

} // namespace Core

#endif // IMCSIM_JFET_H
