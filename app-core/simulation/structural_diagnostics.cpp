/**
 * @file    structural_diagnostics.cpp
 * @brief   Pure pre-solve structural checks that point at offending schematic nodes and components.
 */

#include "simulation/structural_diagnostics.h"

#include "circuit/components/component.h"
#include "circuit/components/logic_part.h"
#include "simulation/circuit_checks.h"
#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Core {

namespace {

struct NodeConnectionInfo {
    std::size_t ConnectionCount = 0;
    bool HasSinglePinPart = false;
    std::vector<std::string> ComponentNames;
};

struct VoltageEdge {
    int NodeA = 0;
    int NodeB = 0;
    std::string Name;
};

class DisjointSet {
public:
    explicit DisjointSet(const std::size_t size) : m_Parent(size) { std::iota(m_Parent.begin(), m_Parent.end(), 0); }

    int Find(const int node) {
        auto index = static_cast<std::size_t>(node);
        while (m_Parent[index] != index) {
            m_Parent[index] = m_Parent[m_Parent[index]];
            index = m_Parent[index];
        }
        return static_cast<int>(index);
    }

    bool Unite(const int node_a, const int node_b) {
        const int root_a = Find(node_a);
        const int root_b = Find(node_b);
        if (root_a == root_b) {
            return false;
        }
        m_Parent[static_cast<std::size_t>(root_b)] = static_cast<std::size_t>(root_a);
        return true;
    }

private:
    std::vector<std::size_t> m_Parent;
};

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

bool IsIntentionalSinglePinPart(const ComponentType type) {
    switch (type) {
    case ComponentType::GROUND:
    case ComponentType::VCC:
    case ComponentType::CLOCK:
    case ComponentType::LOGIC_INPUT:
    case ComponentType::LOGIC_OUTPUT:
    case ComponentType::PIN:
        return true;
    default:
        return false;
    }
}

bool IsInternalGroundSinglePinSource(const ComponentType type) {
    switch (type) {
    case ComponentType::VCC:
    case ComponentType::CLOCK:
    case ComponentType::LOGIC_INPUT:
        return true;
    default:
        return false;
    }
}

bool IsNonElectricalMarker(const ComponentType type) {
    return GetFamily(type) == ComponentFamily::MARKER;
}

std::vector<StructuralDiagnostic> FindFloatingNodes(const Circuit &circuit) {
    std::map<int, NodeConnectionInfo> info_by_node;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const ComponentType type = entry.Part->GetType();
        if (type == ComponentType::PIN) {
            for (const int node : entry.Nodes) {
                if (node > 0) {
                    info_by_node[node].HasSinglePinPart = true;
                }
            }
            continue;
        }
        if (IsNonElectricalMarker(type)) {
            continue;
        }
        const bool is_single_pin = IsIntentionalSinglePinPart(type) || IsLogicPart(type);
        const std::string &name = entry.Part->GetName();
        for (const int node : entry.Nodes) {
            if (node <= 0) {
                continue;
            }
            NodeConnectionInfo &info = info_by_node[node];
            ++info.ConnectionCount;
            info.HasSinglePinPart = info.HasSinglePinPart || is_single_pin;
            AddUniqueName(info.ComponentNames, name);
        }
    }
    // RF S-parameter ports terminate their node to ground through their reference impedance
    for (const CircuitPort &port : circuit.GetPorts()) {
        if (port.Node > 0) {
            ++info_by_node[port.Node].ConnectionCount;
        }
    }

    std::vector<StructuralDiagnostic> diagnostics;
    for (const auto &[node, info] : info_by_node) {
        if (info.ConnectionCount != 1 || info.HasSinglePinPart || circuit.IsObservedNode(node)) {
            continue;
        }
        const std::string node_label = DescribeCircuitNode(circuit, node);
        const std::string message =
            info.ComponentNames.empty()
                ? std::format("Floating {}: only one connection", node_label)
                : std::format("Floating {}: only connected to {}", node_label, JoinNames(info.ComponentNames));
        diagnostics.push_back({.Kind = StructuralDiagnosticKind::FLOATING_NODE,
                               .Message = message,
                               .Node = node,
                               .ComponentNames = info.ComponentNames});
    }
    return diagnostics;
}

void AddEdge(std::vector<std::vector<int>> &adjacency, const int node_a, const int node_b) {
    const auto limit = static_cast<int>(adjacency.size());
    if (node_a < 0 || node_b < 0 || node_a >= limit || node_b >= limit || node_a == node_b) {
        return;
    }
    adjacency[static_cast<std::size_t>(node_a)].push_back(node_b);
    adjacency[static_cast<std::size_t>(node_b)].push_back(node_a);
}

void ConnectAllTerminals(std::vector<std::vector<int>> &adjacency, const std::vector<int> &nodes) {
    for (std::size_t index = 1; index < nodes.size(); ++index) {
        AddEdge(adjacency, nodes[0], nodes[index]);
    }
}

void AddDcEdges(std::vector<std::vector<int>> &adjacency, const CircuitEntry &entry) {
    const ComponentType type = entry.Part->GetType();
    const std::vector<int> &nodes = entry.Nodes;
    if (IsNonElectricalMarker(type) || nodes.empty()) {
        return;
    }
    if (IsInternalGroundSinglePinSource(type)) {
        AddEdge(adjacency, nodes[0], 0);
        return;
    }
    if (IsLogicPart(type)) {
        // Logic gates and flip-flops bridge every terminal to ground through finite input/output resistances
        for (const int node : nodes) {
            AddEdge(adjacency, node, 0);
        }
        return;
    }
    switch (type) {
    // Open at DC: ideal capacitors, current sources, read-only displays
    case ComponentType::CAPACITOR:
    case ComponentType::CURRENT_SOURCE:
    case ComponentType::BEHAVIORAL_CURRENT:
    case ComponentType::VCCS:
    case ComponentType::CCCS:
    case ComponentType::LOGIC_OUTPUT:
    case ComponentType::SEVEN_SEGMENT:
        return;
    // Two-terminal DC-conductive elements
    case ComponentType::RESISTOR:
    case ComponentType::INDUCTOR:
    case ComponentType::VOLTAGE_SOURCE:
    case ComponentType::BEHAVIORAL_VOLTAGE:
    case ComponentType::DIODE:
    case ComponentType::ZENER_DIODE:
    case ComponentType::LED:
    case ComponentType::SWITCH:
    case ComponentType::PUSH_BUTTON:
    case ComponentType::FUSE:
    case ComponentType::DIAC:
    case ComponentType::LOOP_PROBE:
    case ComponentType::TOUCHSTONE_ONE_PORT:
    case ComponentType::CCVS:
        if (nodes.size() >= 2) {
            AddEdge(adjacency, nodes[0], nodes[1]);
        }
        return;
    // Controlled/switched elements whose sensing or control terminals are isolated from the output/contact
    case ComponentType::VCVS:
    case ComponentType::V_SWITCH:
        if (nodes.size() >= 2) {
            AddEdge(adjacency, nodes[0], nodes[1]);
        }
        return;
    // Galvanically isolated two-winding or coil/contact pairs
    case ComponentType::TRANSFORMER:
    case ComponentType::RELAY:
        if (nodes.size() >= 4) {
            AddEdge(adjacency, nodes[0], nodes[1]);
            AddEdge(adjacency, nodes[2], nodes[3]);
        }
        return;
    // Transmission line conducts DC along each conductor from port 1 to port 2
    case ComponentType::TRANSMISSION_LINE:
        if (nodes.size() >= 4) {
            AddEdge(adjacency, nodes[0], nodes[2]);
            AddEdge(adjacency, nodes[1], nodes[3]);
        }
        return;
    // Insulated-gate MOSFETs and vacuum tubes conduct channel/plate-to-cathode at DC, leaving the gate isolated
    case ComponentType::NMOS:
    case ComponentType::PMOS:
        if (nodes.size() >= 3) {
            AddEdge(adjacency, nodes[0], nodes[2]);
        }
        return;
    case ComponentType::TRIODE:
        if (nodes.size() >= 3) {
            AddEdge(adjacency, nodes[0], nodes[2]);
        }
        return;
    case ComponentType::PENTODE:
        if (nodes.size() >= 4) {
            AddEdge(adjacency, nodes[0], nodes[3]);
        }
        return;
    // Op-amps tie output to supply rails; inputs are high-Z unless biased externally
    case ComponentType::OP_AMP:
        if (nodes.size() >= 5) {
            AddEdge(adjacency, nodes[0], nodes[3]);
            AddEdge(adjacency, nodes[3], nodes[4]);
        }
        return;
    case ComponentType::DPDT:
        if (nodes.size() >= 6) {
            AddEdge(adjacency, nodes[0], nodes[1]);
            AddEdge(adjacency, nodes[0], nodes[2]);
            AddEdge(adjacency, nodes[3], nodes[4]);
            AddEdge(adjacency, nodes[3], nodes[5]);
        }
        return;
    default:
        ConnectAllTerminals(adjacency, nodes);
        return;
    }
}

std::vector<StructuralDiagnostic> FindNodesWithoutDcPath(const Circuit &circuit) {
    // Skip when there is no ground reference (groundless purely-digital circuits are valid, and analog circuits
    // without ground are already refused by CheckCircuit)
    if (!circuit.HasGround() || IsDigitalOnly(circuit)) {
        return {};
    }
    const int node_count = circuit.GetNodeCount();
    if (node_count <= 1) {
        return {};
    }
    std::vector<std::vector<int>> adjacency(static_cast<std::size_t>(node_count));
    std::map<int, std::vector<std::string>> parts_by_node;
    std::set<int> active_nodes;
    // RF S-parameter ports terminate their node to ground through their reference impedance
    for (const CircuitPort &port : circuit.GetPorts()) {
        if (port.Node > 0 && port.Node < node_count) {
            AddEdge(adjacency, port.Node, 0);
            active_nodes.insert(port.Node);
        }
    }
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (IsNonElectricalMarker(entry.Part->GetType())) {
            continue;
        }
        AddDcEdges(adjacency, entry);
        for (const int node : entry.Nodes) {
            if (node > 0 && node < node_count) {
                active_nodes.insert(node);
                AddUniqueName(parts_by_node[node], entry.Part->GetName());
            }
        }
    }

    std::vector<bool> reachable(static_cast<std::size_t>(node_count), false);
    std::queue<int> queue;
    reachable[0] = true;
    queue.push(0);
    while (!queue.empty()) {
        const int current = queue.front();
        queue.pop();
        for (const int next : adjacency[static_cast<std::size_t>(current)]) {
            if (!reachable[static_cast<std::size_t>(next)]) {
                reachable[static_cast<std::size_t>(next)] = true;
                queue.push(next);
            }
        }
    }

    std::vector<StructuralDiagnostic> diagnostics;
    for (const int node : active_nodes) {
        if (reachable[static_cast<std::size_t>(node)]) {
            continue;
        }
        const std::vector<std::string> &parts = parts_by_node[node];
        const std::string node_label = DescribeCircuitNode(circuit, node);
        const std::string message =
            parts.empty() ? std::format("{} has no DC path to ground", node_label)
                          : std::format("{} has no DC path to ground (connected to {})", node_label, JoinNames(parts));
        diagnostics.push_back({.Kind = StructuralDiagnosticKind::NO_DC_PATH_TO_GROUND,
                               .Message = message,
                               .Node = node,
                               .ComponentNames = parts});
    }
    return diagnostics;
}

std::vector<VoltageEdge> CollectVoltageSourceEdges(const Circuit &circuit) {
    std::vector<VoltageEdge> edges;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const ComponentType type = entry.Part->GetType();
        if (IsInternalGroundSinglePinSource(type) && !entry.Nodes.empty()) {
            edges.push_back({.NodeA = entry.Nodes[0], .NodeB = 0, .Name = entry.Part->GetName()});
            continue;
        }
        switch (type) {
        case ComponentType::VOLTAGE_SOURCE:
        case ComponentType::VCVS:
        case ComponentType::CCVS:
        case ComponentType::BEHAVIORAL_VOLTAGE:
            if (entry.Nodes.size() >= 2) {
                edges.push_back({.NodeA = entry.Nodes[0], .NodeB = entry.Nodes[1], .Name = entry.Part->GetName()});
            }
            break;
        default:
            break;
        }
    }
    return edges;
}

std::vector<std::string> FindTreePathComponents(const std::vector<std::vector<std::pair<int, std::string>>> &tree,
                                                const int start,
                                                const int goal) {
    const std::size_t count = tree.size();
    std::vector<int> parent_node(count, -1);
    std::vector<std::string> parent_name(count);
    std::vector<bool> visited(count, false);
    std::queue<int> queue;
    visited[static_cast<std::size_t>(start)] = true;
    queue.push(start);
    while (!queue.empty()) {
        const int current = queue.front();
        queue.pop();
        if (current == goal) {
            break;
        }
        for (const auto &[next, name] : tree[static_cast<std::size_t>(current)]) {
            if (!visited[static_cast<std::size_t>(next)]) {
                visited[static_cast<std::size_t>(next)] = true;
                parent_node[static_cast<std::size_t>(next)] = current;
                parent_name[static_cast<std::size_t>(next)] = name;
                queue.push(next);
            }
        }
    }
    std::vector<std::string> names;
    int node = goal;
    while (node != start && node >= 0) {
        AddUniqueName(names, parent_name[static_cast<std::size_t>(node)]);
        node = parent_node[static_cast<std::size_t>(node)];
    }
    return names;
}

std::vector<StructuralDiagnostic> FindVoltageSourceLoops(const Circuit &circuit) {
    const int node_count = circuit.GetNodeCount();
    if (node_count <= 0) {
        return {};
    }
    const std::vector<VoltageEdge> edges = CollectVoltageSourceEdges(circuit);
    DisjointSet components(static_cast<std::size_t>(node_count));
    std::vector<std::vector<std::pair<int, std::string>>> tree(static_cast<std::size_t>(node_count));
    std::vector<StructuralDiagnostic> diagnostics;

    for (const VoltageEdge &edge : edges) {
        if (edge.NodeA < 0 || edge.NodeB < 0 || edge.NodeA >= node_count || edge.NodeB >= node_count) {
            continue;
        }
        const std::optional<int> target_node = edge.NodeA > 0 ? std::optional<int>(edge.NodeA)
                                             : edge.NodeB > 0 ? std::optional<int>(edge.NodeB)
                                                              : std::nullopt;
        if (edge.NodeA == edge.NodeB) {
            const std::vector<std::string> names =
                edge.Name.empty() ? std::vector<std::string>{} : std::vector<std::string>{edge.Name};
            diagnostics.push_back({.Kind = StructuralDiagnosticKind::VOLTAGE_SOURCE_LOOP,
                                   .Message = std::format("Ideal voltage-source loop: {} is shorted across itself",
                                                          edge.Name.empty() ? "source" : edge.Name),
                                   .Node = target_node,
                                   .ComponentNames = names});
            continue;
        }
        if (components.Unite(edge.NodeA, edge.NodeB)) {
            tree[static_cast<std::size_t>(edge.NodeA)].emplace_back(edge.NodeB, edge.Name);
            tree[static_cast<std::size_t>(edge.NodeB)].emplace_back(edge.NodeA, edge.Name);
            continue;
        }
        std::vector<std::string> loop_parts = FindTreePathComponents(tree, edge.NodeA, edge.NodeB);
        AddUniqueName(loop_parts, edge.Name);
        diagnostics.push_back({.Kind = StructuralDiagnosticKind::VOLTAGE_SOURCE_LOOP,
                               .Message = std::format("Ideal voltage-source loop involving {}", JoinNames(loop_parts)),
                               .Node = target_node,
                               .ComponentNames = std::move(loop_parts)});
    }
    return diagnostics;
}

} // namespace

/**
 * @brief   Checks a circuit for structural issues that cause singular matrices, floating nets, or impossible loops.
 * @param[in] circuit  Circuit topology to inspect.
 * @return  List of diagnostics pointing to the offending schematic nodes and/or component names; empty when none are
 *          found.
 */
std::vector<StructuralDiagnostic> DiagnoseCircuitStructure(const Circuit &circuit) {
    std::vector<StructuralDiagnostic> diagnostics = FindFloatingNodes(circuit);
    std::vector<StructuralDiagnostic> no_dc_path = FindNodesWithoutDcPath(circuit);
    std::vector<StructuralDiagnostic> loops = FindVoltageSourceLoops(circuit);
    diagnostics.insert(diagnostics.end(),
                       std::make_move_iterator(no_dc_path.begin()),
                       std::make_move_iterator(no_dc_path.end()));
    diagnostics.insert(diagnostics.end(), std::make_move_iterator(loops.begin()), std::make_move_iterator(loops.end()));
    return diagnostics;
}

} // namespace Core
