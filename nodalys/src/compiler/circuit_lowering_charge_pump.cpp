/**
 * @file    circuit_lowering_charge_pump.cpp
 * @brief   Lowers DC-DC charge pump specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/power/charge_pump_device.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <optional>
#include <string>

namespace Nodalys {

namespace {

bool IsFinitePositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsFiniteNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

std::optional<std::string> CheckChargePump(const ChargePumpSpec &spec) {
    const ChargePumpParameters &p = spec.Params;
    const bool has_valid_topology =
        p.Topology == ChargePumpTopology::DOUBLER || p.Topology == ChargePumpTopology::INVERTER;
    if (!has_valid_topology) {
        return std::format("{}: charge pump topology is not recognized", spec.Name);
    }
    const bool has_valid_mode = p.SimulationMode == ChargePumpSimulationMode::FAST_AVERAGED
                             || p.SimulationMode == ChargePumpSimulationMode::SWITCHED;
    if (!has_valid_mode) {
        return std::format("{}: charge pump simulation mode is not recognized", spec.Name);
    }
    const std::array positive_fields = {p.SwitchingFrequencyHz,
                                        p.OutputResistance,
                                        p.SwitchResistance,
                                        p.MaxOutputCurrent};
    if (!std::ranges::all_of(positive_fields, IsFinitePositive)) {
        return std::format(
            "{}: charge pump requires positive SwitchingFrequencyHz, OutputResistance, SwitchResistance, and "
            "MaxOutputCurrent",
            spec.Name);
    }
    const std::array non_negative_fields = {p.DiodeDrop, p.QuiescentCurrent};
    if (!std::ranges::all_of(non_negative_fields, IsFiniteNonNegative)) {
        return std::format("{}: charge pump requires non-negative DiodeDrop and QuiescentCurrent", spec.Name);
    }
    return std::nullopt;
}

} // namespace

void CircuitCompiler::Lower(const ChargePumpSpec &spec) {
    if (const std::optional<std::string> problem = CheckChargePump(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const int vdd_node = MapNode(spec.Vdd);
    const int gnd_node = MapNode(spec.Gnd);
    const int cap_p_node = MapNode(spec.CapP);
    const int cap_n_node = MapNode(spec.CapN);
    const int vout_node = MapNode(spec.Vout);

    MarkDynamic(cap_p_node);
    MarkDynamic(cap_n_node);
    MarkDynamic(vout_node);

    Device *pump = AddDevice(
        std::make_unique<ChargePumpDevice>(vdd_node, gnd_node, cap_p_node, cap_n_node, vout_node, spec.Params));
    RegisterElementAlias(spec.Name, pump);
    AddCurrentReadout(spec.Name + ".VDD", {{.Element = pump, .Terminal = 0}});
    AddCurrentReadout(spec.Name + ".GND", {{.Element = pump, .Terminal = 1}});
    AddCurrentReadout(spec.Name + ".CAP_P", {{.Element = pump, .Terminal = 2}});
    AddCurrentReadout(spec.Name + ".CAP_N", {{.Element = pump, .Terminal = 3}});
    AddCurrentReadout(spec.Name + ".VOUT", {{.Element = pump, .Terminal = 4}});
}

} // namespace Nodalys
