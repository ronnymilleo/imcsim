/**
 * @file    session_cache.cpp
 * @brief   Keeps one Nodalys live session across runs, reusing the compiled model when only reusable values changed.
 */

#include "backends/nodalys/session_cache.h"

#include "backends/nodalys/compiler.h"
#include "backends/nodalys/nodalys_configs.h"
#include "circuit/circuit.h"
#include "circuit/components/component.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/source.h"
#include "circuit/components/switch.h"
#include <expected>
#include <format>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace Core {

namespace {

/**
 * @brief   The netlist elements whose values the kept Nodalys model can take without recompiling, each with the token
 *          of its line that carries the value.
 * @details Resistors, capacitors, inductors and switches write "name node node value"; a DC voltage source writes
 *          "name node node DC value" and a logic input "name node 0 DC value". A switch is written "R-" plus its
 *          name, while the model knows it by the name alone. A source with an AC or transient waveform, a
 *          potentiometer and every other part are left out: a change to them rebuilds the session, which is always
 *          correct, only slower.
 */
std::map<std::string, std::size_t> ReusableValueTokens(const Circuit &circuit) {
    std::map<std::string, std::size_t> tokens;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const Component &part = *entry.Part;
        const ComponentType type = part.GetType();
        if (type == ComponentType::RESISTOR || type == ComponentType::CAPACITOR || type == ComponentType::INDUCTOR) {
            tokens.emplace(part.GetName(), 3);
        } else if (IsSwitch(type)) {
            tokens.emplace(std::format("R-{}", part.GetName()), 3);
        } else if (type == ComponentType::LOGIC_INPUT
                   || (type == ComponentType::VOLTAGE_SOURCE
                       && static_cast<const Source &>(part).GetSourceType() == Source::SourceType::DC)) {
            tokens.emplace(part.GetName(), 4);
        }
    }
    return tokens;
}

/**
 * @brief   Whether every part of the circuit is one whose compiled model is its netlisted value alone.
 * @details Resistors, capacitors, inductors, sources, supply rails, switches, push buttons and logic inputs compile to
 *          a value the netlist carries in full, so a value-only diff tells the whole change. Every other part may hold
 *          parameters the netlist does not carry (the on-state line, tail and co-packaged diode of an IGBT, the body
 *          diode of a MOSFET), which a diff would miss; a cache that must never run a stale model rebuilds for them.
 */
bool HasOnlyValueParts(const Circuit &circuit) {
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const ComponentType type = entry.Part->GetType();
        const bool is_value_part = type == ComponentType::RESISTOR || type == ComponentType::CAPACITOR
                                || type == ComponentType::INDUCTOR || type == ComponentType::VOLTAGE_SOURCE
                                || type == ComponentType::CURRENT_SOURCE || type == ComponentType::VCC
                                || type == ComponentType::GROUND || IsSwitch(type)
                                || type == ComponentType::LOGIC_INPUT;
        if (!is_value_part) {
            return false;
        }
    }
    return true;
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

/**
 * @brief   The reusable elements whose value token differs, or nothing when any other part of a line differs.
 * @details Only the value token of a reusable element may differ: its name, nodes and every other token must stay,
 *          so a rewired part or a source that gained a waveform rebuilds the session instead of reusing a model whose
 *          topology or kind no longer matches the circuit.
 */
std::optional<std::set<std::string>> ChangedReusableElements(const std::vector<std::string> &old_lines,
                                                             const std::vector<std::string> &new_lines,
                                                             const std::map<std::string, std::size_t> &reusable) {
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
        const auto value_token = reusable.find(new_tokens.front());
        if (value_token == reusable.end() || old_tokens.front() != new_tokens.front()
            || value_token->second >= new_tokens.size()) {
            return std::nullopt;
        }
        for (std::size_t token = 0; token < new_tokens.size(); ++token) {
            if (token != value_token->second && new_tokens[token] != old_tokens[token]) {
                return std::nullopt;
            }
        }
        changed.insert(new_tokens.front());
    }
    return changed;
}

/**
 * @brief   The changes that bring the kept model to the circuit's current values of the changed elements.
 * @details The changes carry the names the Nodalys model knows, which for a switch is the part name without the
 *          netlist's "R-".
 */
std::vector<Nodalys::LiveChange> ValueChangesFor(const Circuit &circuit, const std::set<std::string> &changed) {
    std::vector<Nodalys::LiveChange> changes;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const Component &part = *entry.Part;
        const ComponentType type = part.GetType();
        const std::string &name = part.GetName();
        if (type == ComponentType::RESISTOR && changed.contains(name)) {
            changes.push_back(
                {.Element = name, .Quantity = Nodalys::LiveQuantity::RESISTANCE, .Value = part.GetValue()});
        } else if (type == ComponentType::CAPACITOR && changed.contains(name)) {
            changes.push_back(
                {.Element = name, .Quantity = Nodalys::LiveQuantity::CAPACITANCE, .Value = part.GetValue()});
        } else if (type == ComponentType::INDUCTOR && changed.contains(name)) {
            changes.push_back(
                {.Element = name, .Quantity = Nodalys::LiveQuantity::INDUCTANCE, .Value = part.GetValue()});
        } else if (type == ComponentType::VOLTAGE_SOURCE && changed.contains(name)
                   && static_cast<const Source &>(part).GetSourceType() == Source::SourceType::DC) {
            changes.push_back(
                {.Element = name, .Quantity = Nodalys::LiveQuantity::DC_VOLTAGE, .Value = part.GetValue()});
        } else if (IsSwitch(type) && changed.contains(std::format("R-{}", name))) {
            changes.push_back({.Element = name,
                               .Quantity = Nodalys::LiveQuantity::RESISTANCE,
                               .Value = static_cast<const Switch &>(part).GetResistance()});
        } else if (type == ComponentType::LOGIC_INPUT && changed.contains(name)) {
            changes.push_back({.Element = name,
                               .Quantity = Nodalys::LiveQuantity::DC_VOLTAGE,
                               .Value = static_cast<const LogicInput &>(part).GetVoltage()});
        }
    }
    return changes;
}

/**
 * @brief   The value changes that bring the kept model to the new circuit, or nothing when it cannot be reused.
 */
std::optional<std::vector<Nodalys::LiveChange>>
DiffReusableValues(const std::string &old_netlist, const std::string &new_netlist, const Circuit &circuit) {
    const std::optional<std::set<std::string>> changed =
        ChangedReusableElements(SplitLines(old_netlist), SplitLines(new_netlist), ReusableValueTokens(circuit));
    if (!changed) {
        return std::nullopt;
    }
    return ValueChangesFor(circuit, *changed);
}

} // namespace

/**
 * @brief   Creates a cache, optionally restricted to circuits whose parts are only values.
 * @param[in] only_value_parts  True rebuilds whenever the circuit holds a part whose compiled model is more than its
 *                              netlisted value, since a parameter the netlist does not carry (the figures of an IGBT,
 *                              the body diode of a MOSFET) could change without the netlist showing it. A cache of cold
 *                              batch runs asks for this; the warm interactive cache does not.
 */
NodalysSessionCache::NodalysSessionCache(const bool only_value_parts) : m_OnlyValueParts(only_value_parts) {
}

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
    if (m_Entry && m_Entry->Temperature == temperature_celsius && (!m_OnlyValueParts || HasOnlyValueParts(circuit))) {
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