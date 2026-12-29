/**
 * @file    charge_pump.cpp
 * @brief   DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044) devices, simulated natively by Nodalys from a built-in
 *          catalog or custom parameters.
 */

#include "circuit/components/charge_pump.h"

#include "circuit/components/model_catalog.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace Core {

namespace {

bool IsPositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

bool IsKnownTopology(const ChargePumpTopology topology) {
    return topology == ChargePumpTopology::DOUBLER || topology == ChargePumpTopology::INVERTER;
}

bool IsKnownSimulationMode(const ChargePumpSimulationMode mode) {
    return mode == ChargePumpSimulationMode::FAST_AVERAGED || mode == ChargePumpSimulationMode::SWITCHED;
}

constexpr auto CHARGE_PUMP_TOPOLOGIES = std::to_array<ChargePumpTopology>({
    ChargePumpTopology::DOUBLER,
    ChargePumpTopology::INVERTER,
});

constexpr auto CHARGE_PUMP_SIMULATION_MODES = std::to_array<ChargePumpSimulationMode>({
    ChargePumpSimulationMode::FAST_AVERAGED,
    ChargePumpSimulationMode::SWITCHED,
});

/// Default model first. Parameters calibrated to LT1054, TC1044SCPA, and MAX1044 datasheets.
constexpr auto CHARGE_PUMP_MODELS = std::to_array<ChargePumpModel>({
    {"LT1054",
     "Switched-capacitor voltage converter, 25 kHz, 100 mA",
     "CP_LT1054",
     {.Topology = ChargePumpTopology::DOUBLER,
      .SimulationMode = ChargePumpSimulationMode::FAST_AVERAGED,
      .SwitchingFrequencyHz = 25.0e3,
      .OutputResistance = 15.0,
      .SwitchResistance = 4.0,
      .DiodeDrop = 0.45,
      .QuiescentCurrent = 2.5e-3,
      .MaxOutputCurrent = 0.10},
     ComponentType::CHARGE_PUMP},
    {"TC1044SCPA",
     "Switched-capacitor voltage converter, 10 kHz, 25 mA",
     "CP_TC1044SCPA",
     {.Topology = ChargePumpTopology::DOUBLER,
      .SimulationMode = ChargePumpSimulationMode::FAST_AVERAGED,
      .SwitchingFrequencyHz = 10.0e3,
      .OutputResistance = 65.0,
      .SwitchResistance = 20.0,
      .DiodeDrop = 0.35,
      .QuiescentCurrent = 160.0e-6,
      .MaxOutputCurrent = 0.025},
     ComponentType::CHARGE_PUMP},
    {"MAX1044",
     "Switched-capacitor voltage converter, 10 kHz, 20 mA",
     "CP_MAX1044",
     {.Topology = ChargePumpTopology::DOUBLER,
      .SimulationMode = ChargePumpSimulationMode::FAST_AVERAGED,
      .SwitchingFrequencyHz = 10.0e3,
      .OutputResistance = 75.0,
      .SwitchResistance = 25.0,
      .DiodeDrop = 0.35,
      .QuiescentCurrent = 200.0e-6,
      .MaxOutputCurrent = 0.020},
     ComponentType::CHARGE_PUMP},
});

} // namespace

/**
 * @brief   Creates a charge pump initialized with the default LT1054 doubler model in fast-averaged mode.
 */
ChargePump::ChargePump() : ModeledComponent(ComponentType::CHARGE_PUMP, GetChargePumpModels().front(), "CPCUSTOM_") {
}

/**
 * @brief   Copies the charge pump with its name, model, topology, simulation mode and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> ChargePump::Clone() const {
    return std::make_unique<ChargePump>(*this);
}

/**
 * @brief   Returns the selected voltage conversion topology.
 * @return  `DOUBLER` or `INVERTER`.
 */
ChargePumpTopology ChargePump::GetTopology() const {
    return m_Topology;
}

/**
 * @brief   Selects the voltage conversion topology without changing the built-in IC model.
 * @param[in] topology  New topology (`DOUBLER` or `INVERTER`).
 */
void ChargePump::SetTopology(const ChargePumpTopology topology) {
    m_Topology = topology;
}

/**
 * @brief   Returns the selected simulation mode.
 * @return  `FAST_AVERAGED` or `SWITCHED`.
 */
ChargePumpSimulationMode ChargePump::GetSimulationMode() const {
    return m_SimulationMode;
}

/**
 * @brief   Selects the simulation mode without changing the built-in IC model.
 * @param[in] mode  New simulation mode (`FAST_AVERAGED` or `SWITCHED`).
 */
void ChargePump::SetSimulationMode(const ChargePumpSimulationMode mode) {
    m_SimulationMode = mode;
}

/**
 * @brief   Returns the complete parameter set combining the active IC/custom figures with the selected topology and
 *          simulation mode.
 * @return  Effective parameters ready for netlist export and Nodalys lowering.
 */
ChargePumpParameters ChargePump::GetEffectiveParameters() const {
    ChargePumpParameters params = GetParameters();
    params.Topology = m_Topology;
    params.SimulationMode = m_SimulationMode;
    return params;
}

/**
 * @brief   Checks whether candidate charge pump parameters satisfy Nodalys's domain constraints.
 * @param[in] parameters  Candidate topology, mode, oscillator, resistance, drop and current parameters.
 * @return  True when all fields are recognized and within valid bounds.
 */
bool ChargePump::IsValidParameters(const ChargePumpParameters &parameters) {
    if (!IsKnownTopology(parameters.Topology) || !IsKnownSimulationMode(parameters.SimulationMode)) {
        return false;
    }
    const std::array positive_fields = {parameters.SwitchingFrequencyHz,
                                        parameters.OutputResistance,
                                        parameters.SwitchResistance,
                                        parameters.MaxOutputCurrent};
    const std::array non_negative_fields = {parameters.DiodeDrop, parameters.QuiescentCurrent};
    return std::ranges::all_of(positive_fields, IsPositive) && std::ranges::all_of(non_negative_fields, IsNonNegative);
}

/**
 * @brief   Reports whether a component type is a DC-DC charge pump.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::CHARGE_PUMP.
 */
bool IsChargePump(const ComponentType type) {
    return type == ComponentType::CHARGE_PUMP;
}

/**
 * @brief   Lists the built-in DC-DC charge pump models.
 * @return  Available models, default (LT1054) first.
 */
std::span<const ChargePumpModel> GetChargePumpModels() {
    return CHARGE_PUMP_MODELS;
}

/**
 * @brief   Finds a built-in charge pump model by name.
 * @param[in] type  Kind of component; only ComponentType::CHARGE_PUMP has models.
 * @param[in] name  Model name as in ChargePumpModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const ChargePumpModel *FindChargePumpModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<ChargePumpModel>(GetModelsOfType<ChargePumpModel>(CHARGE_PUMP_MODELS, type), name);
}

/**
 * @brief   Lists all supported charge pump topologies.
 * @return  Voltage doubler and voltage inverter topologies.
 */
std::span<const ChargePumpTopology> GetChargePumpTopologies() {
    return CHARGE_PUMP_TOPOLOGIES;
}

/**
 * @brief   Returns the serialized identifier for a charge pump topology.
 * @param[in] topology  Topology to serialize.
 * @return  `"doubler"` or `"inverter"`.
 */
const char *GetChargePumpTopologyName(const ChargePumpTopology topology) {
    switch (topology) {
    case ChargePumpTopology::INVERTER:
        return "inverter";
    case ChargePumpTopology::DOUBLER:
    default:
        return "doubler";
    }
}

/**
 * @brief   Returns the human-readable combo label for a charge pump topology.
 * @param[in] topology  Topology to display.
 * @return  `"Doubler (2x VDD)"` or `"Inverter (-VDD)"`.
 */
const char *GetChargePumpTopologyLabel(const ChargePumpTopology topology) {
    switch (topology) {
    case ChargePumpTopology::INVERTER:
        return "Inverter (-VDD)";
    case ChargePumpTopology::DOUBLER:
    default:
        return "Doubler (2x VDD)";
    }
}

/**
 * @brief   Parses a serialized charge pump topology name.
 * @param[in] text  Text returned by GetChargePumpTopologyName(), case sensitive.
 * @return  Matching topology, or no value for an unknown string.
 */
std::optional<ChargePumpTopology> ParseChargePumpTopology(const std::string_view text) {
    if (text == "doubler") {
        return ChargePumpTopology::DOUBLER;
    }
    if (text == "inverter") {
        return ChargePumpTopology::INVERTER;
    }
    return std::nullopt;
}

/**
 * @brief   Lists all supported charge pump simulation modes.
 * @return  Fast averaged and switched modes.
 */
std::span<const ChargePumpSimulationMode> GetChargePumpSimulationModes() {
    return CHARGE_PUMP_SIMULATION_MODES;
}

/**
 * @brief   Returns the serialized identifier for a charge pump simulation mode.
 * @param[in] mode  Simulation mode to serialize.
 * @return  `"fast_averaged"` or `"switched"`.
 */
const char *GetChargePumpSimulationModeName(const ChargePumpSimulationMode mode) {
    switch (mode) {
    case ChargePumpSimulationMode::SWITCHED:
        return "switched";
    case ChargePumpSimulationMode::FAST_AVERAGED:
    default:
        return "fast_averaged";
    }
}

/**
 * @brief   Returns the human-readable combo label for a charge pump simulation mode.
 * @param[in] mode  Simulation mode to display.
 * @return  `"Fast Averaged"` or `"Switched (Oscillator)"`.
 */
const char *GetChargePumpSimulationModeLabel(const ChargePumpSimulationMode mode) {
    switch (mode) {
    case ChargePumpSimulationMode::SWITCHED:
        return "Switched (Oscillator)";
    case ChargePumpSimulationMode::FAST_AVERAGED:
    default:
        return "Fast Averaged";
    }
}

/**
 * @brief   Parses a serialized charge pump simulation mode name.
 * @param[in] text  Text returned by GetChargePumpSimulationModeName(), case sensitive.
 * @return  Matching mode, or no value for an unknown string.
 */
std::optional<ChargePumpSimulationMode> ParseChargePumpSimulationMode(const std::string_view text) {
    if (text == "fast_averaged") {
        return ChargePumpSimulationMode::FAST_AVERAGED;
    }
    if (text == "switched") {
        return ChargePumpSimulationMode::SWITCHED;
    }
    return std::nullopt;
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for a charge pump in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_charge_pump"`.
 */
const char *GetChargePumpSubcircuitName() {
    return "imcsim_charge_pump";
}

/**
 * @brief   Formats the descriptive subcircuit block emitted in exported netlists for a charge pump.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the charge pump natively without parsing this subcircuit, and ngspice refuses it.
 */
std::string FormatChargePumpSubcircuit() {
    return ".subckt imcsim_charge_pump vdd gnd cap_p cap_n vout params: TOPO=doubler MODE=fast_averaged FSW=25k "
           "ROUT=15 RSW=4 VD=0.45 IQ=2.5m IMAX=0.1\n"
           "* Descriptive placeholder; simulated natively by Nodalys only.\n"
           "Rcapp cap_p gnd 1Meg\n"
           "Rcapn cap_n gnd 1Meg\n"
           "Rout vout gnd {ROUT}\n"
           "Iq vdd gnd {IQ}\n"
           ".ends imcsim_charge_pump\n";
}

} // namespace Core
