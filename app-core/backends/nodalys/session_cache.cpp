/**
 * @file    session_cache.cpp
 * @brief   Keeps one Nodalys live session across runs, reusing the compiled model when only reusable values changed.
 */

#include "backends/nodalys/session_cache.h"

#include "backends/nodalys/compiler.h"
#include "backends/nodalys/nodalys_configs.h"
#include "circuit/circuit.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/component.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/source.h"
#include "circuit/components/switch.h"
#include <algorithm>
#include <expected>
#include <format>
#include <map>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace Core {

namespace {

/// Clamping bound matching `CompilePotentiometer` in Nodalys, so near-end track edits match a cold compile.
constexpr double MIN_POTENTIOMETER_WIPER = 1e-6;

/**
 * @struct  ReusableElements
 * @brief   Netlist element names whose values the kept Nodalys model can update without recompiling.
 */
struct ReusableElements {
    std::map<std::string, std::size_t> ValueTokens;
    std::set<std::string> Potentiometers;
};

/**
 * @brief   The netlist elements whose values the kept Nodalys model can take without recompiling, each with the token
 *          of its line that carries the value.
 * @details Resistors, capacitors, inductors and switches write "name node node value"; a DC voltage source writes
 *          "name node node DC value" and a logic input "name node 0 DC value". A switch is written "R-" plus its
 *          name, while the model knows it by the name alone. A potentiometer writes "R-<name>a", "R-<name>b" and a
 *          comment carrying its total resistance and wiper position. A source with an AC or transient waveform and
 *          every other part are left out: a change to them rebuilds the session, which is always correct, only slower.
 */
ReusableElements CollectReusableElements(const Circuit &circuit) {
    ReusableElements reusable;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const Component &part = *entry.Part;
        const ComponentType type = part.GetType();
        const std::string &name = part.GetName();
        if (type == ComponentType::RESISTOR || type == ComponentType::CAPACITOR || type == ComponentType::INDUCTOR) {
            reusable.ValueTokens.emplace(name, 3);
        } else if (IsSwitch(type)) {
            if (!static_cast<const Switch &>(part).HasTimedWindow()) {
                reusable.ValueTokens.emplace(std::format("R-{}", name), 3);
            }
        } else if (IsChangeoverSwitch(type)) {
            for (const ChangeoverBranch &branch : GetChangeoverBranches(type)) {
                reusable.ValueTokens.emplace(std::format("R-{}{}", name, branch.Suffix), 3);
            }
        } else if (IsPotentiometer(type)) {
            for (const PotentiometerBranch &branch : GetPotentiometerBranches(type)) {
                reusable.ValueTokens.emplace(std::format("R-{}{}", name, branch.Suffix), 3);
            }
            reusable.Potentiometers.insert(name);
        } else if (type == ComponentType::LOGIC_INPUT
                   || (type == ComponentType::VOLTAGE_SOURCE
                       && static_cast<const Source &>(part).GetSourceType() == Source::SourceType::DC)) {
            reusable.ValueTokens.emplace(name, 4);
        }
    }
    return reusable;
}

std::vector<std::string> SplitLines(const std::string &text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        lines.push_back(line);
    }
    return lines;
}

std::vector<std::string> SplitTokens(const std::string &line) {
    std::vector<std::string> tokens;
    std::istringstream stream(line);
    std::string token;
    while (stream >> token) {
        tokens.push_back(std::move(token));
    }
    return tokens;
}

bool IsPotentiometerCommentChange(const std::vector<std::string> &old_tokens,
                                  const std::vector<std::string> &new_tokens,
                                  const std::set<std::string> &potentiometers) {
    return old_tokens.size() == 6 && new_tokens.size() == 6 && old_tokens[0] == "*" && new_tokens[0] == "*"
        && old_tokens[1] == new_tokens[1] && old_tokens[2] == "potentiometer" && new_tokens[2] == "potentiometer"
        && old_tokens[3].starts_with("R=") && new_tokens[3].starts_with("R=") && old_tokens[4].starts_with("WIPER=")
        && new_tokens[4].starts_with("WIPER=") && old_tokens[5].starts_with("TAPER=")
        && new_tokens[5].starts_with("TAPER=") && potentiometers.contains(new_tokens[1]);
}

bool IsSingleTokenValueChange(const std::vector<std::string> &old_tokens,
                              const std::vector<std::string> &new_tokens,
                              const std::map<std::string, std::size_t> &value_tokens) {
    const auto value_token = value_tokens.find(new_tokens.front());
    if (value_token == value_tokens.end() || old_tokens.front() != new_tokens.front()
        || value_token->second >= new_tokens.size()) {
        return false;
    }
    for (std::size_t token = 0; token < new_tokens.size(); ++token) {
        if (token != value_token->second && new_tokens[token] != old_tokens[token]) {
            return false;
        }
    }
    return true;
}

/**
 * @brief   The reusable elements whose value token differs, or nothing when any other part of a line differs.
 * @details Only the value token of a reusable element (or the `R=` / `WIPER=` / `TAPER=` metadata of a potentiometer)
 *          may differ: its name, nodes and every other token must stay, so a rewired part or a source that gained a
 *          waveform rebuilds the session instead of reusing a model whose topology or kind no longer matches the
 *          circuit.
 */
std::optional<std::set<std::string>> ChangedReusableElements(const std::vector<std::string> &old_lines,
                                                             const std::vector<std::string> &new_lines,
                                                             const ReusableElements &reusable) {
    if (old_lines.size() != new_lines.size()) {
        return std::nullopt;
    }
    std::set<std::string> changed;
    for (std::size_t index = 0; index < new_lines.size(); ++index) {
        if (old_lines[index] == new_lines[index]) {
            continue;
        }
        const std::vector<std::string> new_tokens = SplitTokens(new_lines[index]);
        const std::vector<std::string> old_tokens = SplitTokens(old_lines[index]);
        if (new_tokens.empty() || old_tokens.size() != new_tokens.size()) {
            return std::nullopt;
        }
        if (IsPotentiometerCommentChange(old_tokens, new_tokens, reusable.Potentiometers)) {
            changed.insert(new_tokens[1]);
            continue;
        }
        if (!IsSingleTokenValueChange(old_tokens, new_tokens, reusable.ValueTokens)) {
            return std::nullopt;
        }
        changed.insert(new_tokens.front());
    }
    return changed;
}

std::optional<Nodalys::LiveQuantity> DirectValueQuantity(const ComponentType type) {
    switch (type) {
    case ComponentType::RESISTOR:
        return Nodalys::LiveQuantity::RESISTANCE;
    case ComponentType::CAPACITOR:
        return Nodalys::LiveQuantity::CAPACITANCE;
    case ComponentType::INDUCTOR:
        return Nodalys::LiveQuantity::INDUCTANCE;
    default:
        return std::nullopt;
    }
}

void AppendPotentiometerChanges(const Potentiometer &pot,
                                const std::set<std::string> &changed,
                                std::vector<Nodalys::LiveChange> &changes) {
    const std::string &name = pot.GetName();
    const std::span<const PotentiometerBranch> branches = GetPotentiometerBranches(pot.GetType());
    const bool is_changed =
        changed.contains(name) || std::ranges::any_of(branches, [&name, &changed](const PotentiometerBranch &branch) {
            return changed.contains(std::format("R-{}{}", name, branch.Suffix));
        });
    if (!is_changed) {
        return;
    }
    double first = 0.0;
    double second = 0.0;
    if (IsDualPotentiometer(pot.GetType())) {
        first = pot.GetFirstTrackResistance();
        second = pot.GetSecondTrackResistance();
    } else {
        const double frac =
            std::clamp(pot.GetEffectiveWiperFraction(), MIN_POTENTIOMETER_WIPER, 1.0 - MIN_POTENTIOMETER_WIPER);
        first = pot.GetValue() * frac;
        second = pot.GetValue() * (1.0 - frac);
    }
    for (const PotentiometerBranch &branch : branches) {
        changes.push_back({.Element = std::format("R-{}{}", name, branch.Suffix),
                           .Quantity = Nodalys::LiveQuantity::RESISTANCE,
                           .Value = branch.IsSecondTrack ? second : first});
    }
}

void AppendChangeoverSwitchChanges(const ChangeoverSwitch &changeover,
                                   const std::set<std::string> &changed,
                                   std::vector<Nodalys::LiveChange> &changes) {
    const std::string &name = changeover.GetName();
    for (const ChangeoverBranch &branch : GetChangeoverBranches(changeover.GetType())) {
        std::string element = std::format("R-{}{}", name, branch.Suffix);
        if (changed.contains(element)) {
            const double value = branch.IsThrowB ? changeover.GetThrowBResistance() : changeover.GetThrowAResistance();
            changes.push_back(
                {.Element = std::move(element), .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = value});
        }
    }
}

void AppendPartValueChanges(const Component &part,
                            const std::set<std::string> &changed,
                            std::vector<Nodalys::LiveChange> &changes) {
    const ComponentType type = part.GetType();
    const std::string &name = part.GetName();
    if (const std::optional<Nodalys::LiveQuantity> direct = DirectValueQuantity(type)) {
        if (changed.contains(name)) {
            changes.push_back({.Element = name, .Quantity = *direct, .Value = part.GetValue()});
        }
        return;
    }
    if (type == ComponentType::VOLTAGE_SOURCE && changed.contains(name)
        && static_cast<const Source &>(part).GetSourceType() == Source::SourceType::DC) {
        changes.push_back({.Element = name, .Quantity = Nodalys::LiveQuantity::DC_VOLTAGE, .Value = part.GetValue()});
    } else if (IsSwitch(type) && !static_cast<const Switch &>(part).HasTimedWindow()
               && changed.contains(std::format("R-{}", name))) {
        changes.push_back({.Element = name,
                           .Quantity = Nodalys::LiveQuantity::RESISTANCE,
                           .Value = static_cast<const Switch &>(part).GetResistance()});
    } else if (IsChangeoverSwitch(type)) {
        AppendChangeoverSwitchChanges(static_cast<const ChangeoverSwitch &>(part), changed, changes);
    } else if (type == ComponentType::LOGIC_INPUT && changed.contains(name)) {
        changes.push_back({.Element = name,
                           .Quantity = Nodalys::LiveQuantity::DC_VOLTAGE,
                           .Value = static_cast<const LogicInput &>(part).GetVoltage()});
    } else if (IsPotentiometer(type)) {
        AppendPotentiometerChanges(static_cast<const Potentiometer &>(part), changed, changes);
    }
}

/**
 * @brief   The changes that bring the kept model to the circuit's current values of the changed elements.
 * @details The changes carry the names the Nodalys model knows, which for a switch is the part name without the
 *          netlist's "R-".
 */
std::vector<Nodalys::LiveChange> ValueChangesFor(const Circuit &circuit, const std::set<std::string> &changed) {
    std::vector<Nodalys::LiveChange> changes;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        AppendPartValueChanges(*entry.Part, changed, changes);
    }
    return changes;
}

/**
 * @brief   The value changes that bring the kept model to the new circuit, or nothing when it cannot be reused.
 */
std::optional<std::vector<Nodalys::LiveChange>>
DiffReusableValues(const std::string &old_netlist, const std::string &new_netlist, const Circuit &circuit) {
    const std::optional<std::set<std::string>> changed =
        ChangedReusableElements(SplitLines(old_netlist), SplitLines(new_netlist), CollectReusableElements(circuit));
    if (!changed) {
        return std::nullopt;
    }
    return ValueChangesFor(circuit, *changed);
}

} // namespace

/**
 * @brief   Returns the session for a circuit, reusing the kept model when only reusable values changed.
 * @param[in]     circuit              Circuit to simulate, already checked.
 * @param[in]     temperature_celsius  Simulation temperature in degrees Celsius, or none for the nominal one.
 * @param[out]    messages             Receives the compile warnings of a rebuild; may be null.
 * @return  The session to run on, or the reason the circuit cannot be compiled.
 */
std::expected<Nodalys::LiveSession *, std::string>
NodalysSessionCache::Acquire(const Circuit &circuit,
                             const std::optional<double> &temperature_celsius,
                             std::vector<SimulatorMessage> *messages) {
    const std::string netlist = circuit.ToSpiceNetlist();
    if (m_Entry && m_Entry->Temperature == temperature_celsius) {
        if (const std::optional<std::vector<Nodalys::LiveChange>> changes =
                DiffReusableValues(m_Entry->Netlist, netlist, circuit)) {
            if (m_Entry->Session.ApplyChanges(*changes).empty()) {
                m_Entry->Netlist = netlist;
                ++m_Reuses;
                return &m_Entry->Session;
            }
        }
    }
    std::vector<std::string> warnings;
    std::expected<Nodalys::Circuit, std::string> compiled = CompileCircuit(circuit, &warnings);
    if (!compiled) {
        return std::unexpected(compiled.error());
    }
    if (messages != nullptr) {
        for (std::string &warning : warnings) {
            messages->push_back({std::move(warning), false});
        }
    }
    ApplyRunTemperature(*compiled, circuit, temperature_celsius);
    std::expected<Nodalys::LiveSession, std::string> session = Nodalys::LiveSession::Create(*compiled);
    if (!session) {
        return std::unexpected(session.error());
    }
    m_Entry = Entry{.Netlist = netlist, .Temperature = temperature_celsius, .Session = std::move(*session)};
    ++m_Rebuilds;
    return &m_Entry->Session;
}

/**
 * @brief   How many runs reused the kept model since the cache was made.
 * @return  The reuse count.
 */
std::size_t NodalysSessionCache::GetReuseCount() const {
    return m_Reuses;
}

/**
 * @brief   How many runs compiled a new model since the cache was made.
 * @return  The rebuild count.
 */
std::size_t NodalysSessionCache::GetRebuildCount() const {
    return m_Rebuilds;
}

} // namespace Core