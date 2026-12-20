/**
 * @file    triode.h
 * @brief   Vacuum tube triodes, simulated by Nodalys using the Norman Koren model from a built-in list or custom
 *          parameters.
 */

#ifndef IMCSIM_TRIODE_H
#define IMCSIM_TRIODE_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/**
 * @struct  TriodeParameters
 * @brief   Norman Koren triode model parameters, inter-electrode capacitances, and absolute maximum ratings.
 */
struct TriodeParameters {
    double Mu = 104.3;                         ///< Amplification factor \f$\mu\f$.
    double Exponent = 1.138;                   ///< Space-charge exponent \f$E_x\f$.
    double Kg1 = 937.9;                        ///< Plate current scaling constant \f$K_{g1}\f$.
    double Kp = 665.5;                         ///< Low-current shaping constant \f$K_p\f$.
    double Kvb = 9332.2;                       ///< Knee voltage parameter \f$K_{vb}\f$.
    double GridResistance = 2000.0;            ///< Forward grid-cathode resistance \f$R_{gi}\f$, in Ohms.
    double GridPlateCapacitance = 1.7e-12;     ///< Grid-plate (Miller) capacitance \f$C_{gp}\f$, in Farads.
    double GridCathodeCapacitance = 1.6e-12;   ///< Grid-cathode capacitance \f$C_{gk}\f$, in Farads.
    double PlateCathodeCapacitance = 0.46e-12; ///< Plate-cathode capacitance \f$C_{pk}\f$, in Farads.
    // Datasheet ratings
    double MaxPlateVoltage = 300.0; ///< Maximum plate voltage \f$V_a\f$, in Volts.
    double MaxPlateCurrent = 0.008; ///< Maximum continuous plate current \f$I_a\f$, in Amperes.
    double MaxPlatePower = 1.2;     ///< Maximum plate dissipation \f$P_a\f$, in Watts.
};

/**
 * @struct  TriodeModel
 * @brief   A ready vacuum tube triode model.
 */
struct TriodeModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    TriodeParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_TRIODE_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   Triode
 * @brief   A three-terminal vacuum tube triode with plate, grid and cathode terminals, in that order.
 * @details Only Nodalys simulates it natively using the Norman Koren model; ngspice refuses it, and exported netlists
 *          show an instance of the descriptive `imcsim_triode` subcircuit.
 */
class Triode : public ModeledComponent<TriodeModel, TriodeParameters> {
public:
    Triode();
    ~Triode() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Custom parameters
    static bool IsValidParameters(const TriodeParameters &parameters);
};

// Triodes
bool IsTriode(ComponentType type);
std::span<const TriodeModel> GetTriodeModels();
const TriodeModel *FindTriodeModel(ComponentType type, std::string_view name);

// Netlist
const char *GetTriodeSubcircuitName();
std::string FormatTriodeSubcircuit();

} // namespace Core

#endif // IMCSIM_TRIODE_H
