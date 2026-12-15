/**
 * @file    mosfet.h
 * @brief   N- and P-channel MOSFETs, simulated with a model from a fixed list or with custom parameters.
 */

#ifndef IMCSIM_MOSFET_H
#define IMCSIM_MOSFET_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Core {

/**
 * @struct  MOSFETParameters
 * @brief   Parameters of the SPICE level 1 MOSFET model (VTO, KP, LAMBDA, RD, RS, CGSO, CGDO), the channel size
 *          (W, L) and the body diode (IS, N, RB, CJO, VJ, M, TT), in SI units.
 * @details Defaults follow ngspice. The drain current in saturation is KP/2 * W/L * (VGS - VTO)^2, so only the
 *          ratio W/L matters for it; W also scales the gate overlap capacitances, given per meter of width. With
 *          the body tied to the source, the body-drain junction acts as the body diode; its defaults are those of the
 *          level 1 junction, with no series resistance, junction capacitance or reverse recovery. The ngspice level 1
 *          model reads IS, CJO, VJ and M as the IS, CBD, PB and MJ of its drain junction, but has no N, RB or TT, which
 *          only Nodalys simulates. The ratings are not part of the SPICE model: the simulator checks the results
 *          against them.
 */
struct MOSFETParameters {
    double ThresholdVoltage = 0.0;
    double Transconductance = 2e-5;
    double ChannelModulation = 0.0;
    double DrainResistance = 0.0;
    double SourceResistance = 0.0;
    double GateSourceOverlap = 0.0;
    double GateDrainOverlap = 0.0;
    double Width = 100e-6;
    double Length = 100e-6;
    // Body diode, named after the parameters of a VDMOS card
    double BodySaturationCurrent = 1e-14;
    double BodyEmissionCoefficient = 1.0;
    double BodySeriesResistance = 0.0;
    double BodyJunctionCapacitance = 0.0;
    double BodyJunctionPotential = 0.8;
    double BodyGradingCoefficient = 0.5;
    double BodyTransitTime = 0.0; ///< Sets the charge a reverse recovery sweeps out, TT times the forward current.
    // Datasheet ratings; the defaults are those of a small-signal part
    double MaxDrainSourceVoltage = 60.0;
    double MaxGateSourceVoltage = 20.0;
    double MaxDrainCurrent = 0.2;
    double MaxPower = 0.4;
    // Power VDMOS parameters (simulated natively by Nodalys; ngspice approximates as level 1 with a warning)
    bool IsVdmos = false;                 ///< True to simulate with Nodalys VDMOS (RG and nonlinear Miller CGD).
    double GateResistance = 0.0;          ///< Internal series gate resistance RG, in Ohms.
    double GateSourceCapacitance = 0.0;   ///< Linear gate-source capacitance CGS, in Farads.
    double GateDrainMinCapacitance = 0.0; ///< Minimum high-VDS Miller capacitance CGDMIN, in Farads.
    double GateDrainMaxCapacitance = 0.0; ///< Zero/forward-bias Miller capacitance CGDMAX, in Farads.
    double MillerShapeA = 1.0;            ///< Arctangent Miller transition slope factor A, in 1/V.
};

/**
 * @struct  MOSFETModel
 * @brief   A ready SPICE MOSFET model, offered for NMOS or PMOS parts.
 * @details Name identifies the model in files and in the editor; SpiceName names its ".model" line.
 */
struct MOSFETModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    MOSFETParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_MOSFET_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   MOSFET
 * @brief   An enhancement MOSFET with drain, gate and source terminals, in that order, and its body tied to the
 *          source.
 * @details The same class serves NMOS and PMOS parts; the component type tells which models it can use. It has no
 *          numeric value: a ready model or its own custom parameters set its behavior.
 */
class MOSFET : public ModeledComponent<MOSFETModel, MOSFETParameters> {
public:
    explicit MOSFET(ComponentType type);
    ~MOSFET() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Custom parameters
    static bool IsValidParameters(const MOSFETParameters &parameters);
};

// MOSFETs
bool IsMOSFET(ComponentType type);
std::span<const MOSFETModel> GetMOSFETModels(ComponentType type);
const MOSFETModel *FindMOSFETModel(ComponentType type, std::string_view name);
std::string FormatMOSFETModel(ComponentType type, std::string_view spice_name, const MOSFETParameters &parameters);
std::vector<std::string_view> ListBodyDiodeFiguresWithoutLevel1(const MOSFETParameters &parameters);
MOSFETParameters MakeIdealMOSFETParameters(const MOSFETParameters &base);

} // namespace Core

#endif // IMCSIM_MOSFET_H
