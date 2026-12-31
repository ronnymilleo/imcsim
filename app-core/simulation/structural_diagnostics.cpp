/**
 * @file    structural_diagnostics.cpp
 * @brief   Pure pre-solve structural checks that point at offending schematic nodes and components.
 */

#include "simulation/structural_diagnostics.h"

#include "circuit/components/component.h"
#include "circuit/components/logic_part.h"
#include "simulation/circuit_checks.h"
#include <algorithm>
#include <array>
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

struct DcEdgePattern {
    std::size_t MinNodes = 0;
    std::size_t PairCount = 0;
    std::array<std::pair<std::size_t, std::size_t>, 6> Pairs{};
};

struct DcEdgeRule {
    ComponentType Type;
    DcEdgePattern Pattern;
};

struct DcGraph {
    std::vector<std::vector<int>> Adjacency;
    std::map<int, std::vector<std::string>> PartsByNode;
    std::set<int> ActiveNodes;
};

constexpr DcEdgePattern DC_OPEN{};
constexpr DcEdgePattern DC_TWO_TERMINAL{.MinNodes = 2, .PairCount = 1, .Pairs = {{{0, 1}}}};
constexpr DcEdgePattern DC_ISOLATED_PAIRS{.MinNodes = 4, .PairCount = 2, .Pairs = {{{0, 1}, {2, 3}}}};
constexpr DcEdgePattern DC_PARALLEL_LINES{.MinNodes = 4, .PairCount = 2, .Pairs = {{{0, 2}, {1, 3}}}};
constexpr DcEdgePattern DC_CHANNEL_0_2{.MinNodes = 3, .PairCount = 1, .Pairs = {{{0, 2}}}};
constexpr DcEdgePattern DC_CHANNEL_0_3{.MinNodes = 4, .PairCount = 1, .Pairs = {{{0, 3}}}};
constexpr DcEdgePattern DC_OP_AMP_RAILS{.MinNodes = 5, .PairCount = 2, .Pairs = {{{0, 3}, {3, 4}}}};
constexpr DcEdgePattern DC_DPDT_CONTACTS{.MinNodes = 6, .PairCount = 4, .Pairs = {{{0, 1}, {0, 2}, {3, 4}, {3, 5}}}};
constexpr DcEdgePattern DC_TPDT_CONTACTS{
    .MinNodes = 9,
    .PairCount = 6,
    .Pairs = {{{0, 1}, {0, 2}, {3, 4}, {3, 5}, {6, 7}, {6, 8}}},
};
constexpr DcEdgePattern DC_BBD_PATHS{.MinNodes = 6, .PairCount = 4, .Pairs = {{{0, 3}, {2, 3}, {4, 3}, {5, 3}}}};
constexpr DcEdgePattern DC_BBD_CLOCK_PATHS{.MinNodes = 7, .PairCount = 4, .Pairs = {{{2, 3}, {4, 3}, {5, 3}, {6, 3}}}};
constexpr DcEdgePattern DC_COMPANDER_PATHS{.MinNodes = 6,
                                           .PairCount = 5,
                                           .Pairs = {{{0, 5}, {1, 3}, {2, 3}, {4, 3}, {5, 3}}}};
constexpr DcEdgePattern DC_OTA_PATHS{.MinNodes = 6,
                                     .PairCount = 5,
                                     .Pairs = {{{0, 1}, {2, 4}, {3, 4}, {5, 3}, {5, 4}}}};
constexpr DcEdgePattern DC_OTA_BUFFER_PATHS{.MinNodes = 3, .PairCount = 2, .Pairs = {{{0, 2}, {1, 2}}}};
constexpr DcEdgePattern DC_COMPARATOR_PATHS{.MinNodes = 5, .PairCount = 3, .Pairs = {{{0, 1}, {2, 3}, {4, 3}}}};
constexpr DcEdgePattern DC_LINEAR_REGULATOR_PATHS{.MinNodes = 3, .PairCount = 2, .Pairs = {{{0, 1}, {2, 1}}}};
constexpr DcEdgePattern DC_CHARGE_PUMP_PATHS{.MinNodes = 5,
                                             .PairCount = 4,
                                             .Pairs = {{{0, 1}, {2, 1}, {3, 1}, {4, 1}}}};
constexpr DcEdgePattern DC_DUAL_RAIL_CHARGE_PUMP_PATHS{.MinNodes = 6,
                                                       .PairCount = 5,
                                                       .Pairs = {{{0, 1}, {2, 1}, {3, 1}, {4, 1}, {5, 1}}}};
constexpr DcEdgePattern DC_DUAL_POTENTIOMETER_PATHS{.MinNodes = 6,
                                                    .PairCount = 4,
                                                    .Pairs = {{{0, 2}, {2, 1}, {3, 5}, {5, 4}}}};

constexpr auto DC_EDGE_RULES = std::to_array<DcEdgeRule>({
    // Open at DC: ideal capacitors, current sources, read-only displays
    {.Type = ComponentType::CAPACITOR, .Pattern = DC_OPEN},
    {.Type = ComponentType::CURRENT_SOURCE, .Pattern = DC_OPEN},
    {.Type = ComponentType::BEHAVIORAL_CURRENT, .Pattern = DC_OPEN},
    {.Type = ComponentType::VCCS, .Pattern = DC_OPEN},
    {.Type = ComponentType::CCCS, .Pattern = DC_OPEN},
    {.Type = ComponentType::LOGIC_OUTPUT, .Pattern = DC_OPEN},
    {.Type = ComponentType::SEVEN_SEGMENT, .Pattern = DC_OPEN},
    // Two-terminal DC-conductive elements
    {.Type = ComponentType::RESISTOR, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::INDUCTOR, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::VOLTAGE_SOURCE, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::BEHAVIORAL_VOLTAGE, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::DIODE, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::ZENER_DIODE, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::LED, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::SWITCH, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::PUSH_BUTTON, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::FUSE, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::DIAC, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::LOOP_PROBE, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::TOUCHSTONE_ONE_PORT, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::CCVS, .Pattern = DC_TWO_TERMINAL},
    // Controlled/switched elements whose sensing or control terminals are isolated from the output/contact
    {.Type = ComponentType::VCVS, .Pattern = DC_TWO_TERMINAL},
    {.Type = ComponentType::V_SWITCH, .Pattern = DC_TWO_TERMINAL},
    // Galvanically isolated two-winding or coil/contact pairs
    {.Type = ComponentType::TRANSFORMER, .Pattern = DC_ISOLATED_PAIRS},
    {.Type = ComponentType::RELAY, .Pattern = DC_ISOLATED_PAIRS},
    // Transmission line conducts DC along each conductor from port 1 to port 2
    {.Type = ComponentType::TRANSMISSION_LINE, .Pattern = DC_PARALLEL_LINES},
    // Insulated-gate MOSFETs and vacuum tubes conduct channel/plate-to-cathode at DC, leaving the gate isolated
    {.Type = ComponentType::NMOS, .Pattern = DC_CHANNEL_0_2},
    {.Type = ComponentType::PMOS, .Pattern = DC_CHANNEL_0_2},
    {.Type = ComponentType::TRIODE, .Pattern = DC_CHANNEL_0_2},
    {.Type = ComponentType::PENTODE, .Pattern = DC_CHANNEL_0_3},
    // Op-amps tie output to supply rails; inputs are high-Z unless biased externally
    {.Type = ComponentType::OP_AMP, .Pattern = DC_OP_AMP_RAILS},
    // BBD conducts DC from IN, VDD, OUT1, and OUT2 to GND; CTRL is high-Z
    {.Type = ComponentType::BBD, .Pattern = DC_BBD_PATHS},
    // BBD clock driver conducts DC from VDD, CP1, CP2, and VGG to GND; MOD is high-Z and OSC is high-Z in FAST_CV
    {.Type = ComponentType::BBD_CLOCK_DRIVER, .Pattern = DC_BBD_CLOCK_PATHS},
    // Compander conducts DC from IN to VREF and from CRECT, VDD, OUT, and VREF to GND
    {.Type = ComponentType::COMPANDER, .Pattern = DC_COMPANDER_PATHS},
    // OTA conducts DC between IN+/IN-, from I_ABC and VDD to VEE, and symmetrically from OUT to VDD and VEE
    {.Type = ComponentType::OTA, .Pattern = DC_OTA_PATHS},
    // OTA Darlington buffer conducts DC from IN and VDD to OUT through the NPN Darlington pair
    {.Type = ComponentType::OTA_BUFFER, .Pattern = DC_OTA_BUFFER_PATHS},
    // Comparator conducts DC between IN+/IN-, from VDD to VEE, and via pull-up leakage from OUT to VEE
    {.Type = ComponentType::COMPARATOR, .Pattern = DC_COMPARATOR_PATHS},
    // Linear regulator conducts DC between IN, OUT, and REF (GND or ADJ)
    {.Type = ComponentType::LINEAR_REGULATOR, .Pattern = DC_LINEAR_REGULATOR_PATHS},
    // Charge pump ties VDD, CAP_P, CAP_N, and VOUT to GND via supply, bleed, or switch paths
    {.Type = ComponentType::CHARGE_PUMP, .Pattern = DC_CHARGE_PUMP_PATHS},
    // Dual-rail charge pump ties VDD, CAP_P, CAP_N, VOUT_NEG, and VOUT_POS to GND via supply, bleed, or switch paths
    {.Type = ComponentType::DUAL_RAIL_CHARGE_PUMP, .Pattern = DC_DUAL_RAIL_CHARGE_PUMP_PATHS},
    {.Type = ComponentType::DPDT, .Pattern = DC_DPDT_CONTACTS},
    {.Type = ComponentType::TPDT, .Pattern = DC_TPDT_CONTACTS},
    {.Type = ComponentType::DUAL_POTENTIOMETER, .Pattern = DC_DUAL_POTENTIOMETER_PATHS},
});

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

void RecordEntryConnections(const CircuitEntry &entry, std::map<int, NodeConnectionInfo> &info_by_node) {
    const ComponentType type = entry.Part->GetType();
    if (type == ComponentType::PIN) {
        for (const int node : entry.Nodes) {
            if (node > 0) {
                info_by_node[node].HasSinglePinPart = true;
            }
        }
        return;
    }
    if (IsNonElectricalMarker(type)) {
        return;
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

std::map<int, NodeConnectionInfo> CollectNodeConnections(const Circuit &circuit) {
    std::map<int, NodeConnectionInfo> info_by_node;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        RecordEntryConnections(entry, info_by_node);
    }
    // RF S-parameter ports terminate their node to ground through their reference impedance
    for (const CircuitPort &port : circuit.GetPorts()) {
        if (port.Node > 0) {
            ++info_by_node[port.Node].ConnectionCount;
        }
    }
    return info_by_node;
}

std::vector<StructuralDiagnostic> FindFloatingNodes(const Circuit &circuit) {
    const std::map<int, NodeConnectionInfo> info_by_node = CollectNodeConnections(circuit);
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

const DcEdgePattern *FindDcEdgePattern(const ComponentType type) {
    const auto found = std::ranges::find(DC_EDGE_RULES, type, &DcEdgeRule::Type);
    return found == DC_EDGE_RULES.end() ? nullptr : &found->Pattern;
}

void ApplyDcEdgePattern(std::vector<std::vector<int>> &adjacency,
                        const std::vector<int> &nodes,
                        const DcEdgePattern &pattern) {
    if (nodes.size() < pattern.MinNodes) {
        return;
    }
    for (std::size_t index = 0; index < pattern.PairCount; ++index) {
        const auto [first, second] = pattern.Pairs[index];
        AddEdge(adjacency, nodes[first], nodes[second]);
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
    if (const DcEdgePattern *const pattern = FindDcEdgePattern(type)) {
        ApplyDcEdgePattern(adjacency, nodes, *pattern);
        return;
    }
    ConnectAllTerminals(adjacency, nodes);
}

DcGraph BuildDcGraph(const Circuit &circuit, const int node_count) {
    DcGraph graph{.Adjacency = std::vector<std::vector<int>>(static_cast<std::size_t>(node_count))};
    // RF S-parameter ports terminate their node to ground through their reference impedance
    for (const CircuitPort &port : circuit.GetPorts()) {
        if (port.Node > 0 && port.Node < node_count) {
            AddEdge(graph.Adjacency, port.Node, 0);
            graph.ActiveNodes.insert(port.Node);
        }
    }
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (IsNonElectricalMarker(entry.Part->GetType())) {
            continue;
        }
        AddDcEdges(graph.Adjacency, entry);
        for (const int node : entry.Nodes) {
            if (node > 0 && node < node_count) {
                graph.ActiveNodes.insert(node);
                AddUniqueName(graph.PartsByNode[node], entry.Part->GetName());
            }
        }
    }
    return graph;
}

std::vector<bool> FindReachableFromGround(const std::vector<std::vector<int>> &adjacency) {
    std::vector<bool> reachable(adjacency.size(), false);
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
    return reachable;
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
    const DcGraph graph = BuildDcGraph(circuit, node_count);
    const std::vector<bool> reachable = FindReachableFromGround(graph.Adjacency);
    std::vector<StructuralDiagnostic> diagnostics;
    for (const int node : graph.ActiveNodes) {
        if (reachable[static_cast<std::size_t>(node)]) {
            continue;
        }
        const auto parts_it = graph.PartsByNode.find(node);
        const std::vector<std::string> parts =
            parts_it == graph.PartsByNode.end() ? std::vector<std::string>{} : parts_it->second;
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
