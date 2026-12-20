/**
 * @file    pentode.h
 * @brief   Vacuum tube power pentodes and beam tetrodes, simulated by Nodalys using the Norman Koren model from a
 *          built-in list or custom parameters.
 */

#ifndef IMCSIM_PENTODE_H
#define IMCSIM_PENTODE_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/**
 * @struct  PentodeParameters
 * @brief   Norman Koren pentode / beam-tetrode model parameters, inter-electrode capacitances, and absolute maximum
 *          ratings.
 */
struct PentodeParameters {
    double Mu = 11.0;                                ///< Screen-to-control-grid amplification factor \f$\mu\f$.
    double Exponent = 1.35;                          ///< Space-charge exponent \f$E_x\f$.
    double Kg1 = 630.3;                              ///< Plate current scaling constant \f$K_{g1}\f$.
    double Kg2 = 2867.5;                             ///< Screen current scaling constant \f$K_{g2}\f$.
    double Kp = 60.0;                                ///< Low-current cutoff sharpness constant \f$K_p\f$.
    double Kvb = 24.0;                               ///< Plate knee voltage parameter \f$K_{vb}\f$, in Volts.
    double GridResistance = 2000.0;                  ///< Forward control-grid resistance \f$R_{gi}\f$, in Ohms.
    double ControlGridPlateCapacitance = 1.1e-12;    ///< Control-grid-to-plate capacitance \f$C_{g1p}\f$, in Farads.
    double ControlGridCathodeCapacitance = 15.0e-12; ///< Control-grid-to-cathode capacitance \f$C_{g1k}\f$, in Farads.
    double PlateCathodeCapacitance = 8.0e-12;        ///< Plate-to-cathode capacitance \f$C_{pk}\f$, in Farads.
    double ScreenGridCathodeCapacitance = 1.0e-12;   ///< Screen-grid-to-cathode capacitance \f$C_{g2k}\f$, in Farads.
    // Datasheet ratings
    double MaxPlateVoltage = 800.0;  ///< Maximum plate voltage \f$V_a\f$, in Volts.
    double MaxScreenVoltage = 425.0; ///< Maximum screen grid voltage \f$V_{g2}\f$, in Volts.
    double MaxPlateCurrent = 0.150;  ///< Maximum continuous plate current \f$I_a\f$, in Amperes.
    double MaxScreenPower = 8.0;     ///< Maximum screen grid dissipation \f$P_{g2}\f$, in Watts.
    double MaxPlatePower = 25.0;     ///< Maximum plate dissipation \f$P_a\f$, in Watts.
};

/**
 * @struct  PentodeModel
 * @brief   A ready vacuum tube power pentode or beam tetrode model.
 */
struct PentodeModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    PentodeParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_PENTODE_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   Pentode
 * @brief   A four-terminal vacuum tube pentode / beam tetrode with plate, control grid, screen grid and cathode
 *          terminals, in that order.
 * @details Only Nodalys simulates it natively using the Norman Koren model; ngspice refuses it, and exported netlists
 *          show an instance of the descriptive `imcsim_pentode` subcircuit.
 */
class Pentode : public ModeledComponent<PentodeModel, PentodeParameters> {
public:
    Pentode();
    ~Pentode() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Custom parameters
    static bool IsValidParameters(const PentodeParameters &parameters);
};

// Pentodes
bool IsPentode(ComponentType type);
std::span<const PentodeModel> GetPentodeModels();
const PentodeModel *FindPentodeModel(ComponentType type, std::string_view name);

// Netlist
const char *GetPentodeSubcircuitName();
std::string FormatPentodeSubcircuit();

} // namespace Core

#endif // IMCSIM_PENTODE_H
