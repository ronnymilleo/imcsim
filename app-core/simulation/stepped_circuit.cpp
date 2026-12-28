/**
 * @file    stepped_circuit.cpp
 * @brief   The circuit one run of a stepped analysis simulates: a part at its stepped value, or a temperature.
 */

#include "simulation/stepped_circuit.h"

#include "circuit/components/capacitor.h"
#include "circuit/components/inductor.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/resistor.h"
#include "circuit/subcircuit.h"
#include <algorithm>
#include <format>
#include <utility>

namespace Core {

namespace {

constexpr double ABSOLUTE_ZERO = -273.15;

/**
 * @brief   Parts a stepped analysis can change: passives stepped by value and potentiometers stepped by wiper.
 */
bool IsSteppable(const ComponentType type) {
    return type == ComponentType::RESISTOR || type == ComponentType::CAPACITOR || type == ComponentType::INDUCTOR
        || IsPotentiometer(type);
}

/**
 * @brief   Validates a stepped value for the target component (wiper in [0, 1], or positive passive value).
 */
std::optional<std::string> ValidateParameterValue(const Component &part, const double value) {
    if (IsPotentiometer(part.GetType())) {
        if (!Potentiometer::IsValidWiper(value)) {
            return std::format("{} wiper must be between 0 and 1", part.GetName());
        }
        return std::nullopt;
    }
    if (value <= 0.0) {
        return std::format("{} must stay positive in every step", part.GetName());
    }
    return std::nullopt;
}

std::unique_ptr<Component> CopyWithValue(const Component &part, const double value) {
    switch (part.GetType()) {
    case ComponentType::RESISTOR: {
        auto copy = std::make_unique<Resistor>(static_cast<const Resistor &>(part));
        copy->SetValue(value);
        return copy;
    }
    case ComponentType::CAPACITOR: {
        auto copy = std::make_unique<Capacitor>(static_cast<const Capacitor &>(part));
        copy->SetValue(value);
        return copy;
    }
    case ComponentType::INDUCTOR: {
        auto copy = std::make_unique<Inductor>(static_cast<const Inductor &>(part));
        copy->SetValue(value);
        return copy;
    }
    case ComponentType::POTENTIOMETER:
    case ComponentType::DUAL_POTENTIOMETER: {
        auto copy = std::make_unique<Potentiometer>(static_cast<const Potentiometer &>(part));
        copy->SetWiper(value);
        return copy;
    }
    default:
        return nullptr;
    }
}

} // namespace

/**
 * @brief   Builds the circuit for one run of a stepped analysis.
 * @param[in] circuit    Circuit to step.
 * @param[in] parameter  The value for this run: a resistor, capacitor, inductor, or potentiometer wiper, or the
 *                       temperature; no value runs the circuit as it is.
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
 * @param[in] parameters  The values for this run, each a resistor, capacitor, inductor, or potentiometer wiper, or
 *                        the temperature; the parts must be distinct and at most one may be the temperature.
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
            return std::unexpected(std::format(
                "The stepped part {} is not a resistor, capacitor, inductor or potentiometer in the circuit",
                parameter.Part));
        }
        if (const std::optional<std::string> problem = ValidateParameterValue(*entry->Part, parameter.Value)) {
            return std::unexpected(*problem);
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
 * @brief   Lists the parts whose value or wiper a stepped analysis can change.
 * @param[in] circuit  Circuit to look in.
 * @return  Names of its resistors, capacitors, inductors and potentiometers, in circuit order.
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
