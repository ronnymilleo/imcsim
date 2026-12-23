/**
 * @file    nodalys_diagnostics.cpp
 * @brief   Maps Nodalys diagnostic node and element targets back to schematic components.
 */

#include "backends/nodalys/nodalys_diagnostics.h"

#include "circuit/components/component.h"
#include <algorithm>
#include <cctype>
#include <format>
#include <optional>
#include <string_view>
#include <utility>

namespace Core {

namespace {

bool EqualsIgnoreCase(const std::string_view left, const std::string_view right) {
    return std::ranges::equal(left, right, [](const unsigned char a, const unsigned char b) {
        return std::tolower(a) == std::tolower(b);
    });
}

void AddUniqueName(std::vector<std::string> &names, const std::string &name) {
    if (!name.empty() && !std::ranges::contains(names, name)) {
        names.push_back(name);
    }
}

std::string JoinNames(const std::vector<std::string> &names) {
    std::string joined;
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (index > 0) {
            joined += ", ";
        }
        joined += names[index];
    }
    return joined;
}

std::vector<std::string> FindComponentsOnNode(const Circuit &circuit, const int node) {
    std::vector<std::string> names;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (GetFamily(entry.Part->GetType()) == ComponentFamily::MARKER) {
            continue;
        }
        if (std::ranges::contains(entry.Nodes, node)) {
            AddUniqueName(names, entry.Part->GetName());
        }
    }
    return names;
}

std::string FindCanonicalComponentName(const Circuit &circuit, const std::string_view element) {
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const std::string &name = entry.Part->GetName();
        if (!name.empty() && EqualsIgnoreCase(name, element)) {
            return name;
        }
    }
    return std::string(element);
}

} // namespace

/**
 * @brief   Converts Nodalys diagnostic messages and maps node or element targets back to schematic components.
 * @param[in]     circuit       Schematic circuit that was compiled for the run.
 * @param[in]     messages      Raw diagnostics produced by Nodalys.
 * @param[in,out] out_messages  Destination message list receiving the mapped diagnostics.
 */
void AppendNodalysDiagnostics(const Circuit &circuit,
                              std::vector<Nodalys::DiagnosticMessage> messages,
                              std::vector<SimulatorMessage> &out_messages) {
    for (Nodalys::DiagnosticMessage &message : messages) {
        std::vector<std::string> component_names;
        std::optional<int> node;
        if (message.Node && *message.Node > 0 && *message.Node < circuit.GetNodeCount()) {
            node = message.Node;
            component_names = FindComponentsOnNode(circuit, *message.Node);
        }
        if (!message.Element.empty()) {
            AddUniqueName(component_names, FindCanonicalComponentName(circuit, message.Element));
        }
        if (!component_names.empty() && message.IsError) {
            message.Text += std::format(" (connected to {})", JoinNames(component_names));
        }
        out_messages.push_back({.Text = std::move(message.Text),
                                .FromErrorStream = message.IsError,
                                .Node = node,
                                .ComponentNames = std::move(component_names)});
    }
}

/**
 * @brief   Adds connected schematic component names to a Nodalys failure message when an error diagnostic names them.
 * @param[in] error     Original error string returned by Nodalys.
 * @param[in] messages  Mapped diagnostics collected from the run.
 * @return  Error string enriched with the offending component names when available.
 */
std::string EnrichNodalysFailure(std::string error, const std::vector<SimulatorMessage> &messages) {
    for (const SimulatorMessage &message : messages) {
        if (message.FromErrorStream && !message.ComponentNames.empty()) {
            const std::string parts = JoinNames(message.ComponentNames);
            if (!error.contains(parts)) {
                error += std::format(" (connected to {})", parts);
            }
            break;
        }
    }
    return error;
}

} // namespace Core
