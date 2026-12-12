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
#include "circuit/components/switch.h"
#include <expected>
#include <format>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace Core {

namespace {

/**
 * @brief   The netlist element names whose values the kept Nodalys model can take without recompiling.
 * @details A switch is written "R-" plus its name, while the model knows it by the name alone; a potentiometer's
 *          tracks are not live-changeable in the model, so a potentiometer edit rebuilds the session.
 */
std::set<std::string> ReusableElementNames(const Circuit &circuit) {
    std::set<std::string> names;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const Component &part = *entry.Part;
        const ComponentType type = part.GetType();
        if (type == ComponentType::RESISTOR || type == ComponentType::LOGIC_INPUT) {
            names.insert(part.GetName());
        } else if (IsSwitch(type)) {
            names.insert(std::format("R-{}", part.GetName()));
        }
    }
    return names;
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

std::string FirstToken(const std::string &line) {
    const std::size_t end = line.find_first_of(" \t");
    return line.substr(0, end);
}

/**
 * @brief   The reusable elements whose netlist lines differ, or nothing when a line the model cannot take differs.
 * @details Only element lines of reusable parts may differ, and the element must be the same on both sides. Any other
 *          difference (topology, models, subcircuits, options, markers, sources, capacitors, potentiometers) means a
 *          rebuild, which is always correct, only slower.
 */
std::optional<std::set<std::string>> ChangedReusableElements(const std::vector<std::string> &old_lines,
                                                             const std::vector<std::string> &new_lines,
                                                             const std::set<std::string> &reusable) {
    if (old_lines.size() != new_lines.size()) {
        return std::nullopt;
    }
    std::set<std::string> changed;
    for (std::size_t index = 0; index < new_lines.size(); ++index) {
        if (old_lines[index] == new_lines[index]) {
            continue;
        }
        const std::string element = FirstToken(new_lines[index]);
        if (element.empty() || element.front() == '.' || element.front() == '+' || element.front() == '*'
            || FirstToken(old_lines[index]) != element || !reusable.contains(element)) {
            return std::nullopt;
        }
        changed.insert(element);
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
        ChangedReusableElements(SplitLines(old_netlist), SplitLines(new_netlist), ReusableElementNames(circuit));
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