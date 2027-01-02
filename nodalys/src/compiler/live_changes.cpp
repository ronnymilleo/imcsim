/**
 * @file    live_changes.cpp
 * @brief   Compares circuit inputs to find changes an existing session can apply.
 */

#include "compiler/live_changes.h"

#include "compiler/circuit_description.h"
#include "compiler/macromodels/electromechanical_macromodels.h"
#include <cstddef>
#include <type_traits>
#include <variant>

namespace Nodalys {

namespace {

template <typename Spec>
bool AppendScalarChange(const Spec &previous,
                        const Spec &requested,
                        double Spec::*value,
                        const LiveQuantity quantity,
                        std::vector<LiveChange> &changes) {
    Spec adjusted = previous;
    adjusted.*value = requested.*value;
    if (adjusted != requested) {
        return false;
    }
    if (previous.*value != requested.*value) {
        changes.push_back({.Element = requested.Name, .Quantity = quantity, .Value = requested.*value});
    }
    return true;
}

bool CompareDcSource(const IndependentSourceSpec &previous,
                     const IndependentSourceSpec &requested,
                     std::vector<LiveChange> &changes) {
    if (!requested.IsVoltage || !std::holds_alternative<std::monostate>(requested.Spec.Parameters)
        || !std::holds_alternative<std::monostate>(previous.Spec.Parameters)) {
        return previous == requested;
    }
    IndependentSourceSpec adjusted = previous;
    adjusted.Spec.Dc = requested.Spec.Dc;
    if (adjusted != requested) {
        return false;
    }
    if (previous.Spec.Dc != requested.Spec.Dc) {
        changes.push_back(
            {.Element = requested.Name, .Quantity = LiveQuantity::DC_VOLTAGE, .Value = requested.Spec.Dc});
    }
    return true;
}

bool ComparePotentiometer(const PotentiometerSpec &previous,
                          const PotentiometerSpec &requested,
                          std::vector<LiveChange> &changes) {
    const std::array<ResistorSpec, 2> previous_branches = GetPotentiometerResistors(previous);
    const std::array<ResistorSpec, 2> requested_branches = GetPotentiometerResistors(requested);
    for (std::size_t index = 0; index < requested_branches.size(); ++index) {
        if (!AppendScalarChange(previous_branches[index],
                                requested_branches[index],
                                &ResistorSpec::Resistance,
                                LiveQuantity::RESISTANCE,
                                changes)) {
            return false;
        }
    }
    return true;
}

template <typename Spec>
bool CompareSpec(const Spec &previous, const Spec &requested, std::vector<LiveChange> &) {
    if constexpr (requires { previous == requested; }) {
        return previous == requested;
    } else {
        // Opaque inputs such as parsed behavioral programs require a rebuild
        return false;
    }
}

bool CompareSpec(const CapacitorSpec &previous, const CapacitorSpec &requested, std::vector<LiveChange> &changes) {
    return AppendScalarChange(previous, requested, &CapacitorSpec::Capacitance, LiveQuantity::CAPACITANCE, changes);
}

bool CompareSpec(const IndependentSourceSpec &previous,
                 const IndependentSourceSpec &requested,
                 std::vector<LiveChange> &changes) {
    return CompareDcSource(previous, requested, changes);
}

bool CompareSpec(const InductorSpec &previous, const InductorSpec &requested, std::vector<LiveChange> &changes) {
    return AppendScalarChange(previous, requested, &InductorSpec::Inductance, LiveQuantity::INDUCTANCE, changes);
}

bool CompareSpec(const PotentiometerSpec &previous,
                 const PotentiometerSpec &requested,
                 std::vector<LiveChange> &changes) {
    return ComparePotentiometer(previous, requested, changes);
}

bool CompareSpec(const ResistorSpec &previous, const ResistorSpec &requested, std::vector<LiveChange> &changes) {
    return AppendScalarChange(previous, requested, &ResistorSpec::Resistance, LiveQuantity::RESISTANCE, changes);
}

bool CompareElement(const CircuitElementSpec &previous,
                    const CircuitElementSpec &requested,
                    std::vector<LiveChange> &changes) {
    if (previous.index() != requested.index()) {
        return false;
    }
    return std::visit(
        [&](const auto &spec) { return CompareSpec(std::get<std::decay_t<decltype(spec)>>(previous), spec, changes); },
        requested);
}

} // namespace

/**
 * @brief   Computes the value changes between two ordered circuit descriptions.
 * @param[in] previous   Inputs used to compile or update the kept session.
 * @param[in] requested  Inputs for the next run.
 * @return  A list of changes, possibly empty, or nothing when the inputs require a rebuild.
 */
std::optional<std::vector<LiveChange>> FindLiveChanges(const CircuitDescription &previous,
                                                       const CircuitDescription &requested) {
    if (previous.CircuitNodeCount != requested.CircuitNodeCount || previous.MaxNode != requested.MaxNode
        || previous.Thermal != requested.Thermal || previous.Ports != requested.Ports
        || previous.HasInitialConditions != requested.HasInitialConditions || !requested.Errors.empty()
        || previous.Elements.size() != requested.Elements.size()) {
        return std::nullopt;
    }
    std::vector<LiveChange> changes;
    for (std::size_t index = 0; index < requested.Elements.size(); ++index) {
        if (!CompareElement(previous.Elements[index], requested.Elements[index], changes)) {
            return std::nullopt;
        }
    }
    return changes;
}

} // namespace Nodalys
