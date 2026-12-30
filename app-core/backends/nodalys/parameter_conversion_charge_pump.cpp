/**
 * @file    parameter_conversion_charge_pump.cpp
 * @brief   Turns charge pump component parameters into the parameter struct Nodalys's native ChargePumpDevice takes.
 */

#include "backends/nodalys/parameter_conversion.h"

namespace Core {

namespace {

Nodalys::ChargePumpTopology ToNodalysTopology(const ChargePumpTopology topology) {
    switch (topology) {
    case ChargePumpTopology::INVERTER:
        return Nodalys::ChargePumpTopology::INVERTER;
    case ChargePumpTopology::DOUBLER:
    default:
        return Nodalys::ChargePumpTopology::DOUBLER;
    }
}

Nodalys::ChargePumpSimulationMode ToNodalysSimulationMode(const ChargePumpSimulationMode mode) {
    switch (mode) {
    case ChargePumpSimulationMode::SWITCHED:
        return Nodalys::ChargePumpSimulationMode::SWITCHED;
    case ChargePumpSimulationMode::FAST_AVERAGED:
    default:
        return Nodalys::ChargePumpSimulationMode::FAST_AVERAGED;
    }
}

} // namespace

/**
 * @brief   Turns a charge pump component's parameters into those Nodalys's ChargePumpDevice takes.
 * @param[in] parameters  Charge pump topology, simulation mode, oscillator, resistance, drop and current parameters.
 * @return  Equivalent Nodalys charge pump parameters.
 */
Nodalys::ChargePumpParameters ToNodalysChargePumpParameters(const ChargePumpParameters &parameters) {
    return {
        .Topology = ToNodalysTopology(parameters.Topology),
        .SimulationMode = ToNodalysSimulationMode(parameters.SimulationMode),
        .SwitchingFrequencyHz = parameters.SwitchingFrequencyHz,
        .OutputResistance = parameters.OutputResistance,
        .SwitchResistance = parameters.SwitchResistance,
        .DiodeDrop = parameters.DiodeDrop,
        .QuiescentCurrent = parameters.QuiescentCurrent,
        .MaxOutputCurrent = parameters.MaxOutputCurrent,
    };
}

/**
 * @brief   Turns a dual-rail charge pump component's parameters into those Nodalys's DualRailChargePumpDevice takes.
 * @param[in] parameters  Dual-rail charge pump mode, oscillator, resistance, drop, current, capacitance, and coupling
 *                        parameters.
 * @return  Equivalent Nodalys dual-rail charge pump parameters.
 */
Nodalys::DualRailChargePumpParameters
ToNodalysDualRailChargePumpParameters(const DualRailChargePumpParameters &parameters) {
    return {
        .SimulationMode = ToNodalysSimulationMode(parameters.SimulationMode),
        .SwitchingFrequencyHz = parameters.SwitchingFrequencyHz,
        .OutputResistance = parameters.OutputResistance,
        .SwitchResistance = parameters.SwitchResistance,
        .DiodeDrop = parameters.DiodeDrop,
        .QuiescentCurrent = parameters.QuiescentCurrent,
        .MaxOutputCurrent = parameters.MaxOutputCurrent,
        .BoostCapacitance = parameters.BoostCapacitance,
        .CrossCouplingFactor = parameters.CrossCouplingFactor,
    };
}

} // namespace Core
