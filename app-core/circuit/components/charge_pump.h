/**
 * @file    charge_pump.h
 * @brief   DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044 / ICL7660S) devices, simulated natively by Nodalys from a
 *          built-in catalog or custom parameters.
 */

#ifndef IMCSIM_CHARGE_PUMP_H
#define IMCSIM_CHARGE_PUMP_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/**
 * @enum    ChargePumpTopology
 * @brief   Voltage conversion topology of a switched-capacitor charge pump.
 */
enum class ChargePumpTopology {
    DOUBLER,  ///< Voltage doubler: VOUT ≈ 2 * VDD - 2 * DiodeDrop (e.g. ~17 V from 9 V).
    INVERTER, ///< Voltage inverter: VOUT ≈ -VDD.
};

/**
 * @enum    ChargePumpSimulationMode
 * @brief   Simulation model used for a DC-DC charge pump.
 */
enum class ChargePumpSimulationMode {
    FAST_AVERAGED, ///< Averaged behavioral model (no switching overhead; ideal for multi-second audio WAV runs).
    SWITCHED,      ///< Real two-phase internal oscillator driving external flying and reservoir capacitors.
};

/**
 * @struct  ChargePumpParameters
 * @brief   Electrical and oscillator parameters for a DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044 / ICL7660S).
 * @details Mirrors `Nodalys::ChargePumpParameters` field-for-field so `Core` stays decoupled from the simulation
 *          engine.
 */
struct ChargePumpParameters {
    ChargePumpTopology Topology = ChargePumpTopology::DOUBLER;
    ChargePumpSimulationMode SimulationMode = ChargePumpSimulationMode::FAST_AVERAGED;
    double SwitchingFrequencyHz = 25.0e3; ///< Oscillator frequency in SWITCHED mode, in Hertz.
    double OutputResistance = 15.0;       ///< Effective output resistance in FAST_AVERAGED mode, in Ohms.
    double SwitchResistance = 4.0;        ///< Internal switch on-resistance in SWITCHED mode, in Ohms.
    double DiodeDrop = 0.45;              ///< Forward voltage drop per rectifier diode stage in DOUBLER mode, Volts.
    double QuiescentCurrent = 2.5e-3;     ///< Quiescent supply current from VDD to GND, in Amperes.
    double MaxOutputCurrent = 0.10;       ///< Output current limit in FAST_AVERAGED mode, in Amperes.

    /**
     * @brief   Compares two ChargePumpParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const ChargePumpParameters &) const = default;
};

/**
 * @struct  ChargePumpModel
 * @brief   A built-in datasheet-calibrated DC-DC charge pump model.
 */
struct ChargePumpModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    ChargePumpParameters Parameters;
    ComponentType Type;
    /// Pump frequency when BOOST (Pin 1 -> V+) is enabled, in Hertz; 0 when the IC has no BOOST pin.
    double BoostedSwitchingFrequencyHz = 0.0;
};

inline constexpr const char *CUSTOM_CHARGE_PUMP_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   ChargePump
 * @brief   A five-terminal DC-DC charge pump with `VDD`, `GND`, `CAP_P`, `CAP_N`, and `VOUT` terminals, in that order.
 * @details Keeps `Topology`, `SimulationMode`, and `BOOST` independently of the selected built-in IC so switching any
 *          of them preserves the active IC model. Only Nodalys simulates it natively; ngspice refuses it.
 */
class ChargePump : public ModeledComponent<ChargePumpModel, ChargePumpParameters> {
public:
    ChargePump();
    ~ChargePump() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Configuration
    ChargePumpTopology GetTopology() const;
    void SetTopology(ChargePumpTopology topology);
    ChargePumpSimulationMode GetSimulationMode() const;
    void SetSimulationMode(ChargePumpSimulationMode mode);
    bool SupportsBoost() const;
    bool IsBoostEnabled() const;
    void SetBoostEnabled(bool is_enabled);
    ChargePumpParameters GetEffectiveParameters() const;

    // Custom parameters
    static bool IsValidParameters(const ChargePumpParameters &parameters);

private:
    ChargePumpTopology m_Topology = ChargePumpTopology::DOUBLER;
    ChargePumpSimulationMode m_SimulationMode = ChargePumpSimulationMode::FAST_AVERAGED;
    bool m_IsBoostEnabled = false;
};

// Charge pump devices
bool IsChargePump(ComponentType type);
std::span<const ChargePumpModel> GetChargePumpModels();
const ChargePumpModel *FindChargePumpModel(ComponentType type, std::string_view name);

// Topologies
std::span<const ChargePumpTopology> GetChargePumpTopologies();
const char *GetChargePumpTopologyName(ChargePumpTopology topology);
const char *GetChargePumpTopologyLabel(ChargePumpTopology topology);
[[nodiscard]] std::optional<ChargePumpTopology> ParseChargePumpTopology(std::string_view text);

// Simulation modes
std::span<const ChargePumpSimulationMode> GetChargePumpSimulationModes();
const char *GetChargePumpSimulationModeName(ChargePumpSimulationMode mode);
const char *GetChargePumpSimulationModeLabel(ChargePumpSimulationMode mode);
[[nodiscard]] std::optional<ChargePumpSimulationMode> ParseChargePumpSimulationMode(std::string_view text);

// Netlist
const char *GetChargePumpSubcircuitName();
std::string FormatChargePumpSubcircuit();

} // namespace Core

#endif // IMCSIM_CHARGE_PUMP_H
