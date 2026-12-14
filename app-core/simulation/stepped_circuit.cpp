/**
 * @file    stepped_circuit.cpp
 * @brief   The circuit one run of a stepped analysis simulates: a part at its stepped value, or a temperature.
 */

#include "simulation/stepped_circuit.h"

#include "circuit/components/capacitor.h"
#include "circuit/components/inductor.h"
#include "circuit/components/resistor.h"
#include "circuit/subcircuit.h"
#include <algorithm>
#include <format>
#include <utility>

namespace Core {

namespace {

constexpr double ABSOLUTE_ZERO = -273.15;

/**
 * @brief   Parts a stepped analysis can change: those written as one element whose value is all there is to them.
 */
bool IsSteppable(const ComponentType type) {
    return type == ComponentType::RESISTOR || type == ComponentType::CAPACITOR || type == ComponentType::INDUCTOR;
}

std::unique_ptr<Component> CopyWithValue(const Component &part, const double value) {
    std::unique_ptr<Component> copy;
    switch (part.GetType()) {
    case ComponentType::RESISTOR:
        copy = std::make_unique<Resistor>(static_cast<const Resistor &>(part));
        break;
    case ComponentType::CAPACITOR:
        copy = std::make_unique<Capacitor>(static_cast<const Capacitor &>(part));
        break;
    default:
        copy = std::make_unique<Inductor>(static_cast<const Inductor &>(part));
        break;
    }
    copy->SetValue(value);
    return copy;
}

} // namespace

/**
 * @brief   Builds the circuit for one run of a stepped analysis.
 * @param[in] circuit    Circuit to step.
 * @param[in] parameter  The value for this run: a resistor, capacitor or inductor that takes it, or the temperature;
 *                       no value runs the circuit as it is.
 * @return  The circuit to simulate, with a copy of the stepped part at its value in place of the original, so every
 *          reading that uses the value of a part, such as the AC current of a resistor, sees the value the run had;
 *          or the reason the value cannot be used.
 */
std::expected<ParameterCircuit, std::string> ApplyParameter(const Circuit &circuit,
                                                            const std::optional<ParameterValue> &parameter) {
    if (!parameter) {
        return ApplyParameters(circuit, {});
    }
    return ApplyParameters(circuit, std::span<const ParameterValue>(&*parameter, 1));
}

/**
 * @brief   Builds the circuit for one run of a stepped analysis that steps one or two parameters at once.
 * @param[in] circuit     Circuit to step.
 * @param[in] parameters  The values for this run, each a resistor, capacitor or inductor that takes it, or the
 *                        temperature; the parts must be distinct and at most one may be the temperature.
 * @return  The circuit to simulate, with a copy of each stepped part at its value in place of the original, or the
 *          reason a value cannot be used.
 */
std::expected<ParameterCircuit, std::string> ApplyParameters(const Circuit &circuit,
                                                             std::span<const ParameterValue> parameters) {
    ParameterCircuit applied{{}, circuit, std::nullopt};
    std::vector<std::pair<const Component *, const Component *>> replacements;
    for (const ParameterValue &parameter : parameters) {
        if (parameter.Part.empty()) {
            if (applied.Temperature) {
                return std::unexpected("The temperature can only be stepped once in a run");
            }
            if (parameter.Value <= ABSOLUTE_ZERO) {
                return std::unexpected("The temperature must be above absolute zero, -273.15 C");
            }
            applied.Temperature = parameter.Value;
            continue;
        }
        const auto entry = std::ranges::find_if(circuit.GetEntries(), [&parameter](const CircuitEntry &candidate) {
            return candidate.Part->GetName() == parameter.Part && IsSteppable(candidate.Part->GetType());
        });
        if (entry == circuit.GetEntries().end()) {
            return std::unexpected(
                std::format("The stepped part {} is not a resistor, capacitor or inductor in the circuit",
                            parameter.Part));
        }
        if (parameter.Value <= 0.0) {
            return std::unexpected(std::format("{} must stay positive in every step", parameter.Part));
        }
        if (std::ranges::any_of(replacements,
                                [&entry](const auto &replacement) { return replacement.first == entry->Part; })) {
            return std::unexpected(std::format("{} is stepped twice in the same run", parameter.Part));
        }
        applied.Parts.push_back(CopyWithValue(*entry->Part, parameter.Value));
        replacements.emplace_back(entry->Part, applied.Parts.back().get());
    }
    if (replacements.empty()) {
        return applied;
    }
    applied.Simulated = Circuit();
    for (const CircuitEntry &original : circuit.GetEntries()) {
        const auto replacement =
            std::ranges::find_if(replacements, [&original](const auto &pair) { return pair.first == original.Part; });
        applied.Simulated.Add(replacement != replacements.end() ? *replacement->second : *original.Part,
                              original.Nodes);
    }
    applied.Simulated.AddDefinitionsOf(circuit);
    return applied;
}

/**
 * @brief   Lists the parts whose value a stepped analysis can change.
 * @param[in] circuit  Circuit to look in.
 * @return  Names of its resistors, capacitors and inductors, in circuit order.
 */
std::vector<std::string> GetSteppableParts(const Circuit &circuit) {
    std::vector<std::string> names;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (IsSteppable(entry.Part->GetType())) {
            names.push_back(entry.Part->GetName());
        }
    }
    return names;
}

} // namespace Core
