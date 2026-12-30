/**
 * @file    dual_rail_charge_pump.h
 * @brief   Single-converter six-terminal dual-rail DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044 / ICL7660S)
 *          devices, simulated natively by Nodalys from the shared built-in catalog or custom parameters.
 */

#ifndef IMCSIM_DUAL_RAIL_CHARGE_PUMP_H
#define IMCSIM_DUAL_RAIL_CHARGE_PUMP_H

#include "circuit/components/charge_pump.h"
#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/// Default internal positive multiplier flying capacitance in SWITCHED mode, in Farads.
constexpr double DEFAULT_DUAL_RAIL_BOOST_CAPACITANCE = 10.0e-6;
/// Default symmetric cross-rail coupling factor (`R_cross = CrossCouplingFactor * OutputResistance`).
constexpr double DEFAULT_DUAL_RAIL_CROSS_COUPLING_FACTOR = 0.5;
/// Exclusive upper bound preventing a singular `2x2` output resistance matrix when `CrossCouplingFactor -> 1`.
constexpr double MAX_DUAL_RAIL_CROSS_COUPLING_FACTOR = 0.95;

/**
 * @struct  DualRailChargePumpParameters
 * @brief   Electrical and oscillator parameters for a single-converter dual-rail DC-DC charge pump.
 * @details Mirrors `Nodalys::DualRailChargePumpParameters` field-for-field so `Core` stays decoupled from the
 *          simulation engine. Generates both `VOUT_NEG ≈ -VDD` and `VOUT_POS ≈ 2 * VDD - 2 * DiodeDrop` from a
 *          shared oscillator and `CAP_P` node.
 */
struct DualRailChargePumpParameters {
    ChargePumpSimulationMode SimulationMode = ChargePumpSimulationMode::FAST_AVERAGED;
    double SwitchingFrequencyHz = 25.0e3; ///< Pump oscillator frequency in SWITCHED mode, in Hertz.
    double OutputResistance = 15.0;       ///< Per-rail self output resistance in FAST_AVERAGED mode, in Ohms.
    double SwitchResistance = 4.0;        ///< Internal switch on-resistance in SWITCHED mode, in Ohms.
    double DiodeDrop = 0.45;              ///< Forward voltage drop per positive rectifier diode stage, Volts.
    double QuiescentCurrent = 2.5e-3;     ///< Single quiescent supply current from VDD to GND, in Amperes.
    double MaxOutputCurrent = 0.10;       ///< Per-rail output current limit in FAST_AVERAGED mode, in Amperes.
    /// Internal positive multiplier flying capacitance in SWITCHED mode, in Farads.
    double BoostCapacitance = DEFAULT_DUAL_RAIL_BOOST_CAPACITANCE;
    /// Symmetric cross-rail coupling factor in `[0.0, 0.95)`.
    double CrossCouplingFactor = DEFAULT_DUAL_RAIL_CROSS_COUPLING_FACTOR;

    /**
     * @brief   Compares two DualRailChargePumpParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const DualRailChargePumpParameters &) const = default;
};

/**
 * @struct  DualRailChargePumpModel
 * @brief   A built-in dual-rail charge pump model derived at compile time from `CHARGE_PUMP_MODELS`.
 */
struct DualRailChargePumpModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    DualRailChargePumpParameters Parameters;
    ComponentType Type;
    /// Pump frequency when BOOST (Pin 1 -> V+) is enabled, in Hertz; 0 when the IC has no BOOST pin.
    double BoostedSwitchingFrequencyHz = 0.0;
};

inline constexpr const char *CUSTOM_DUAL_RAIL_CHARGE_PUMP_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   DualRailChargePump
 * @brief   A six-terminal single-converter dual-rail DC-DC charge pump with `VDD`, `GND`, `CAP_P`, `CAP_N`,
 *          `VOUT_NEG`, and `VOUT_POS` terminals, in that order.
 * @details Keeps `SimulationMode` and `BOOST` independently of the selected built-in IC so switching either preserves
 *          the active IC model. Only Nodalys simulates it natively; ngspice refuses it.
 */
class DualRailChargePump : public ModeledComponent<DualRailChargePumpModel, DualRailChargePumpParameters> {
public:
    DualRailChargePump();
    ~DualRailChargePump() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Configuration
    ChargePumpSimulationMode GetSimulationMode() const;
    void SetSimulationMode(ChargePumpSimulationMode mode);
    bool SupportsBoost() const;
    bool IsBoostEnabled() const;
    void SetBoostEnabled(bool is_enabled);
    DualRailChargePumpParameters GetEffectiveParameters() const;

    // Custom parameters
    static bool IsValidParameters(const DualRailChargePumpParameters &parameters);

private:
    ChargePumpSimulationMode m_SimulationMode = ChargePumpSimulationMode::FAST_AVERAGED;
    bool m_IsBoostEnabled = false;
};

// Dual-rail charge pump devices
bool IsDualRailChargePump(ComponentType type);
std::span<const DualRailChargePumpModel> GetDualRailChargePumpModels();
const DualRailChargePumpModel *FindDualRailChargePumpModel(ComponentType type, std::string_view name);

// Netlist
const char *GetDualRailChargePumpSubcircuitName();
std::string FormatDualRailChargePumpSubcircuit();

} // namespace Core

#endif // IMCSIM_DUAL_RAIL_CHARGE_PUMP_H
