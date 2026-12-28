/**
 * @file    circuit_lowering_comparator.cpp
 * @brief   Lowers analog voltage comparator specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/analog/comparator_device.h"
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

bool IsKnownOutputStage(const ComparatorOutputStage stage) {
    return stage == ComparatorOutputStage::OPEN_COLLECTOR || stage == ComparatorOutputStage::PUSH_PULL;
}

std::optional<std::string> CheckComparator(const ComparatorSpec &spec) {
    const ComparatorParameters &p = spec.Params;
    if (!IsKnownOutputStage(p.OutputStage)) {
        return std::format("{}: comparator output stage is not recognized", spec.Name);
    }
    const std::array positive_fields = {
        p.OpenLoopGain,
        p.InputResistance,
        p.SinkResistance,
        p.MaxSinkCurrent,
        p.PullUpLeakageResistance,
    };
    if (!std::ranges::all_of(positive_fields, IsFinitePositive)) {
        return std::format("{}: comparator gain, max sink current, and resistances must be finite and positive",
                           spec.Name);
    }
    const std::array non_negative_fields = {
        p.NegativeHeadroom,
        p.PositiveHeadroom,
        p.HysteresisVoltage,
        p.PropagationDelaySeconds,
        p.SupplyCurrent,
    };
    if (!std::ranges::all_of(non_negative_fields, IsFiniteNonNegative)) {
        return std::format(
            "{}: comparator headrooms, hysteresis, propagation delay, and supply current must be finite and "
            "non-negative",
            spec.Name);
    }
    return std::nullopt;
}

} // namespace

void CircuitCompiler::Lower(const ComparatorSpec &spec) {
    if (const std::optional<std::string> problem = CheckComparator(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const int in_pos = MapNode(spec.InPos);
    const int in_neg = MapNode(spec.InNeg);
    const int vdd = MapNode(spec.Vdd);
    const int vee = MapNode(spec.Vee);
    const int out = MapNode(spec.Out);

    int state_node = -1;
    if (spec.Params.PropagationDelaySeconds > 0.0 || spec.Params.HysteresisVoltage > 0.0) {
        state_node = AllocateInternalNode();
        MarkDynamic(state_node);
    }
    MarkDynamic(out);

    Device *comparator =
        AddDevice(std::make_unique<ComparatorDevice>(in_pos, in_neg, vdd, vee, out, state_node, spec.Params));
    RegisterElementAlias(spec.Name, comparator);
    AddCurrentReadout(spec.Name + ".INP", {{.Element = comparator, .Terminal = 0}});
    AddCurrentReadout(spec.Name + ".INN", {{.Element = comparator, .Terminal = 1}});
    AddCurrentReadout(spec.Name + ".VDD", {{.Element = comparator, .Terminal = 2}});
    AddCurrentReadout(spec.Name + ".VEE", {{.Element = comparator, .Terminal = 3}});
    AddCurrentReadout(spec.Name + ".OUT", {{.Element = comparator, .Terminal = 4}});
}

} // namespace Nodalys
