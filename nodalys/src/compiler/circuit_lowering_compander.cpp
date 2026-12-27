/**
 * @file    circuit_lowering_compander.cpp
 * @brief   Lowers dual compander specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/audio/compander_device.h"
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

std::optional<std::string> CheckCompander(const CompanderSpec &spec) {
    const CompanderParameters &p = spec.Params;
    const bool has_valid_mode = p.Mode == CompanderMode::COMPRESSOR || p.Mode == CompanderMode::EXPANDER;
    if (!has_valid_mode) {
        return std::format("{}: compander mode is not recognized", spec.Name);
    }
    const std::array positive_fields = {
        p.ReferenceVoltage,
        p.RectifierResistance,
        p.InputResistance,
        p.OutputResistance,
    };
    if (!std::ranges::all_of(positive_fields, IsFinitePositive)) {
        return std::format("{}: compander reference voltage and resistances must be finite and positive", spec.Name);
    }
    if (!std::isfinite(p.MaxGain) || p.MaxGain < 1.0) {
        return std::format("{}: compander MaxGain must be finite and >= 1", spec.Name);
    }
    if (!std::isfinite(p.BiasRatio) || p.BiasRatio <= 0.0 || p.BiasRatio >= 1.0) {
        return std::format("{}: compander BiasRatio must lie strictly in (0, 1)", spec.Name);
    }
    if (!IsFiniteNonNegative(p.Headroom) || !IsFiniteNonNegative(p.SupplyCurrent)) {
        return std::format("{}: compander headroom and supply current must be finite and non-negative", spec.Name);
    }
    return std::nullopt;
}

} // namespace

void CircuitCompiler::Lower(const CompanderSpec &spec) {
    if (const std::optional<std::string> problem = CheckCompander(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const int in_node = MapNode(spec.In);
    const int crect_node = MapNode(spec.Crect);
    const int vdd_node = MapNode(spec.Vdd);
    const int gnd_node = MapNode(spec.Gnd);
    const int out_node = MapNode(spec.Out);
    const int vref_node = MapNode(spec.Vref);

    MarkDynamic(crect_node);
    MarkDynamic(out_node);

    Device *compander = AddDevice(
        std::make_unique<CompanderDevice>(in_node, crect_node, vdd_node, gnd_node, out_node, vref_node, spec.Params));
    RegisterElementAlias(spec.Name, compander);
    AddCurrentReadout(spec.Name + ".IN", {{.Element = compander, .Terminal = 0}});
    AddCurrentReadout(spec.Name + ".CRECT", {{.Element = compander, .Terminal = 1}});
    AddCurrentReadout(spec.Name + ".VDD", {{.Element = compander, .Terminal = 2}});
    AddCurrentReadout(spec.Name + ".GND", {{.Element = compander, .Terminal = 3}});
    AddCurrentReadout(spec.Name + ".OUT", {{.Element = compander, .Terminal = 4}});
    AddCurrentReadout(spec.Name + ".VREF", {{.Element = compander, .Terminal = 5}});
}

} // namespace Nodalys
