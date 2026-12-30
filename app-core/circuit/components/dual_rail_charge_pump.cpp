/**
 * @file    dual_rail_charge_pump.cpp
 * @brief   Single-converter six-terminal dual-rail DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044 / ICL7660S)
 *          devices, simulated natively by Nodalys from the shared built-in catalog or custom parameters.
 */

#include "circuit/components/dual_rail_charge_pump.h"

#include "circuit/components/model_catalog.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <utility>

namespace Core {

namespace {

bool IsPositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

bool IsKnownSimulationMode(const ChargePumpSimulationMode mode) {
    return mode == ChargePumpSimulationMode::FAST_AVERAGED || mode == ChargePumpSimulationMode::SWITCHED;
}

constexpr DualRailChargePumpModel ToDualRailChargePumpModel(const ChargePumpModel &model) {
    return {
        .Name = model.Name,
        .Description = model.Description,
        .SpiceName = model.SpiceName,
        .Parameters =
            {
                .SimulationMode = model.Parameters.SimulationMode,
                .SwitchingFrequencyHz = model.Parameters.SwitchingFrequencyHz,
                .OutputResistance = model.Parameters.OutputResistance,
                .SwitchResistance = model.Parameters.SwitchResistance,
                .DiodeDrop = model.Parameters.DiodeDrop,
                .QuiescentCurrent = model.Parameters.QuiescentCurrent,
                .MaxOutputCurrent = model.Parameters.MaxOutputCurrent,
                .BoostCapacitance = DEFAULT_DUAL_RAIL_BOOST_CAPACITANCE,
                .CrossCouplingFactor = DEFAULT_DUAL_RAIL_CROSS_COUPLING_FACTOR,
            },
        .Type = ComponentType::DUAL_RAIL_CHARGE_PUMP,
        .BoostedSwitchingFrequencyHz = model.BoostedSwitchingFrequencyHz,
    };
}

template <std::size_t... Indices>
constexpr std::array<DualRailChargePumpModel, sizeof...(Indices)>
BuildDualRailChargePumpModels(std::index_sequence<Indices...>) {
    return {{ToDualRailChargePumpModel(CHARGE_PUMP_MODELS[Indices])...}};
}

/// Derived at compile time from `CHARGE_PUMP_MODELS` so both catalogs share identical IC datasheet figures.
constexpr auto DUAL_RAIL_CHARGE_PUMP_MODELS =
    BuildDualRailChargePumpModels(std::make_index_sequence<CHARGE_PUMP_MODELS.size()>{});

} // namespace

/**
 * @brief   Creates a dual-rail charge pump initialized with the default LT1054 model in fast-averaged mode.
 */
DualRailChargePump::DualRailChargePump()
    : ModeledComponent(ComponentType::DUAL_RAIL_CHARGE_PUMP, GetDualRailChargePumpModels().front(), "DRCPCUSTOM_") {
}

/**
 * @brief   Copies the dual-rail charge pump with its name, model, simulation mode, boost flag, and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> DualRailChargePump::Clone() const {
    return std::make_unique<DualRailChargePump>(*this);
}

/**
 * @brief   Returns the selected simulation mode.
 * @return  `FAST_AVERAGED` or `SWITCHED`.
 */
ChargePumpSimulationMode DualRailChargePump::GetSimulationMode() const {
    return m_SimulationMode;
}

/**
 * @brief   Selects the simulation mode without changing the built-in IC model.
 * @param[in] mode  New simulation mode (`FAST_AVERAGED` or `SWITCHED`).
 */
void DualRailChargePump::SetSimulationMode(const ChargePumpSimulationMode mode) {
    m_SimulationMode = mode;
}

/**
 * @brief   Reports whether the active built-in model provides a hardware BOOST pin (Pin 1 -> V+).
 * @return  True when a built-in model with a positive boosted switching frequency is selected.
 */
bool DualRailChargePump::SupportsBoost() const {
    const DualRailChargePumpModel *model = GetModel();
    return model != nullptr && model->BoostedSwitchingFrequencyHz > 0.0;
}

/**
 * @brief   Reports whether frequency boost is currently active for the selected model.
 * @return  True only when boost is enabled and supported by the active model.
 */
bool DualRailChargePump::IsBoostEnabled() const {
    return m_IsBoostEnabled && SupportsBoost();
}

/**
 * @brief   Enables or disables the hardware BOOST pin without changing the built-in IC model.
 * @param[in] is_enabled  Requested boost state; forced false when the active model lacks BOOST.
 */
void DualRailChargePump::SetBoostEnabled(const bool is_enabled) {
    m_IsBoostEnabled = is_enabled && SupportsBoost();
}

/**
 * @brief   Returns the complete parameter set combining the active IC/custom figures with the selected simulation
 *          mode and BOOST state.
 * @return  Effective parameters ready for netlist export and Nodalys lowering.
 */
DualRailChargePumpParameters DualRailChargePump::GetEffectiveParameters() const {
    DualRailChargePumpParameters params = GetParameters();
    params.SimulationMode = m_SimulationMode;
    if (m_IsBoostEnabled) {
        if (const DualRailChargePumpModel *model = GetModel();
            model != nullptr && model->BoostedSwitchingFrequencyHz > 0.0) {
            params.SwitchingFrequencyHz = model->BoostedSwitchingFrequencyHz;
        }
    }
    return params;
}

/**
 * @brief   Checks whether candidate dual-rail charge pump parameters satisfy Nodalys's domain constraints.
 * @param[in] parameters  Candidate mode, oscillator, resistance, drop, current, capacitance, and coupling parameters.
 * @return  True when all fields are recognized and within valid bounds.
 */
bool DualRailChargePump::IsValidParameters(const DualRailChargePumpParameters &parameters) {
    if (!IsKnownSimulationMode(parameters.SimulationMode)) {
        return false;
    }
    const std::array positive_fields = {parameters.SwitchingFrequencyHz,
                                        parameters.OutputResistance,
                                        parameters.SwitchResistance,
                                        parameters.MaxOutputCurrent,
                                        parameters.BoostCapacitance};
    const std::array non_negative_fields = {parameters.DiodeDrop, parameters.QuiescentCurrent};
    const bool has_valid_coupling = std::isfinite(parameters.CrossCouplingFactor)
                                 && parameters.CrossCouplingFactor >= 0.0
                                 && parameters.CrossCouplingFactor < MAX_DUAL_RAIL_CROSS_COUPLING_FACTOR;
    return std::ranges::all_of(positive_fields, IsPositive) && std::ranges::all_of(non_negative_fields, IsNonNegative)
        && has_valid_coupling;
}

/**
 * @brief   Reports whether a component type is a single-converter dual-rail DC-DC charge pump.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::DUAL_RAIL_CHARGE_PUMP.
 */
bool IsDualRailChargePump(const ComponentType type) {
    return type == ComponentType::DUAL_RAIL_CHARGE_PUMP;
}

/**
 * @brief   Lists the built-in dual-rail DC-DC charge pump models.
 * @return  Available models, default (LT1054) first.
 */
std::span<const DualRailChargePumpModel> GetDualRailChargePumpModels() {
    return DUAL_RAIL_CHARGE_PUMP_MODELS;
}

/**
 * @brief   Finds a built-in dual-rail charge pump model by name.
 * @param[in] type  Kind of component; only ComponentType::DUAL_RAIL_CHARGE_PUMP has models.
 * @param[in] name  Model name as in DualRailChargePumpModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const DualRailChargePumpModel *FindDualRailChargePumpModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<DualRailChargePumpModel>(
        GetModelsOfType<DualRailChargePumpModel>(DUAL_RAIL_CHARGE_PUMP_MODELS, type),
        name);
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for a dual-rail charge pump in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_charge_pump_dual_rail"`.
 */
const char *GetDualRailChargePumpSubcircuitName() {
    return "imcsim_charge_pump_dual_rail";
}

/**
 * @brief   Formats the descriptive subcircuit block emitted in exported netlists for a dual-rail charge pump.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the dual-rail charge pump natively without parsing this subcircuit, and ngspice refuses
 *          it.
 */
std::string FormatDualRailChargePumpSubcircuit() {
    return ".subckt imcsim_charge_pump_dual_rail vdd gnd cap_p cap_n vout_neg vout_pos params: MODE=fast_averaged "
           "BOOST=0 FSW=25k ROUT=15 RSW=4 VD=0.45 IQ=2.5m IMAX=0.1 CBOOST=10u KCROSS=0.5\n"
           "* Descriptive placeholder; simulated natively by Nodalys only.\n"
           "Rcapp cap_p gnd 1Meg\n"
           "Rcapn cap_n gnd 1Meg\n"
           "Rneg vout_neg gnd {ROUT}\n"
           "Rpos vout_pos gnd {ROUT}\n"
           "Iq vdd gnd {IQ}\n"
           ".ends imcsim_charge_pump_dual_rail\n";
}

} // namespace Core
