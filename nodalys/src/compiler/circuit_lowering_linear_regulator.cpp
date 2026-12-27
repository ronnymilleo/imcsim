/**
 * @file    circuit_lowering_linear_regulator.cpp
 * @brief   Lowers linear voltage regulator specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/power/linear_regulator_device.h"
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

std::optional<std::string> CheckLinearRegulator(const LinearRegulatorSpec &spec) {
    const LinearRegulatorParameters &p = spec.Params;
    if (!std::isfinite(p.RegulatedVoltage) || p.RegulatedVoltage == 0.0) {
        return std::format("{}: linear regulator RegulatedVoltage must be finite and non-zero", spec.Name);
    }
    const std::array positive_fields = {p.OutputResistance, p.CurrentLimit};
    if (!std::ranges::all_of(positive_fields, IsFinitePositive)) {
        return std::format("{}: linear regulator OutputResistance and CurrentLimit must be positive", spec.Name);
    }
    const std::array non_negative_fields = {p.DropoutVoltage, p.QuiescentCurrent, p.PsrrDecibels};
    if (!std::ranges::all_of(non_negative_fields, IsFiniteNonNegative)) {
        return std::format("{}: linear regulator DropoutVoltage, QuiescentCurrent, and PsrrDecibels must be "
                           "non-negative",
                           spec.Name);
    }
    return std::nullopt;
}

} // namespace

void CircuitCompiler::Lower(const LinearRegulatorSpec &spec) {
    if (const std::optional<std::string> problem = CheckLinearRegulator(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const int in_node = MapNode(spec.In);
    const int ref_node = MapNode(spec.Ref);
    const int out_node = MapNode(spec.Out);

    MarkDynamic(out_node);

    Device *regulator = AddDevice(std::make_unique<LinearRegulatorDevice>(in_node, ref_node, out_node, spec.Params));
    RegisterElementAlias(spec.Name, regulator);
    AddCurrentReadout(spec.Name + ".IN", {{.Element = regulator, .Terminal = 0}});
    AddCurrentReadout(spec.Name + ".REF", {{.Element = regulator, .Terminal = 1}});
    AddCurrentReadout(spec.Name + ".OUT", {{.Element = regulator, .Terminal = 2}});
}

} // namespace Nodalys
