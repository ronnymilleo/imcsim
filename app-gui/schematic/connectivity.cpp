/**
 * @file    connectivity.cpp
 * @brief   Finds which terminals and wires of the schematic are electrically connected.
 */

#include "schematic/connectivity.h"

#include "circuit/bus_net.h"
#include "circuit/components/component.h"
#include "circuit/components/net_label.h"
#include "circuit/components/subcircuit_pin.h"
#include <algorithm>
#include <array>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace GUI {

namespace {

/// A dot is drawn where three or more connections meet, like in most schematic editors.
constexpr int MIN_JUNCTION_CONNECTIONS = 3;
/// The nets a label can name to mean ground, in the form nets are compared in.
constexpr std::array<std::string_view, 2> GROUND_NETS = {"0", "gnd"};
/// The net that joins every VCC supply, in the form nets are compared in.
constexpr std::string_view SUPPLY_NET = "vcc";

/**
 * @brief   Adds the pin marker to the circuit as an S-parameter port when it is set as one; a marker on no node reads
 *          as ground, which the checks of the analysis refuse.
 */
void AddPort(Core::Circuit &circuit, const Core::Component &marker, const std::optional<int> node) {
    const Core::PortSettings &port = static_cast<const Core::SubcircuitPinMarker &>(marker).GetPort();
    if (port.IsPort) {
        circuit.AddPort({.Number = port.Number, .Node = node.value_or(0), .ReferenceOhms = port.ReferenceOhms});
    }
}

/**
 * @class   DisjointSet
 * @brief   Union-find over indices 0..size-1, used to merge connection points into nodes.
 */
class DisjointSet {
public:
    explicit DisjointSet(const std::size_t size) : m_Parents(size) {
        std::iota(m_Parents.begin(), m_Parents.end(), std::size_t{0});
    }

    std::size_t Find(std::size_t index) {
        while (m_Parents[index] != index) {
            // Path halving keeps the trees shallow
            m_Parents[index] = m_Parents[m_Parents[index]];
            index = m_Parents[index];
        }
        return index;
    }

    void Unite(const std::size_t first, const std::size_t second) { m_Parents[Find(first)] = Find(second); }

private:
    std::vector<std::size_t> m_Parents;
};

/// What the terminals and wires of a schematic put on each grid point.
struct PointClasses {
    /// How many connections reach each point; a wire passing through a point counts twice.
    std::map<GridPoint, int> ConnectionCount;
    std::vector<GridPoint> GroundPoints;
    std::vector<GridPoint> SupplyPoints;
    /// Points of the named labels, by the name they are compared with.
    std::map<std::string, std::vector<GridPoint>> LabeledPoints;
    std::map<GridPoint, std::string> LabelText; ///< The name of a label as typed, on each of its points.
};

void ClassifyElement(const UIElement &element, PointClasses &classes) {
    const Core::Component &component = element.GetComponent();
    if (component.GetType() == Core::ComponentType::BUS_TAP) {
        return;
    }
    const bool is_label = component.GetType() == Core::ComponentType::NET_LABEL;
    const std::string net = is_label ? static_cast<const Core::NetLabel &>(component).GetNet() : std::string();
    if (is_label && Core::IsBusSpec(net)) {
        return;
    }
    const std::string compared = Core::NetLabel::NormalizeNet(net);
    // A label named 0, as in SPICE, or GND is ground
    const bool is_ground = component.GetType() == Core::ComponentType::GROUND
                        || (is_label && std::ranges::contains(GROUND_NETS, compared));
    const bool is_supply = component.GetType() == Core::ComponentType::VCC;
    for (const GridPoint terminal : element.GetTerminals()) {
        ++classes.ConnectionCount[terminal];
        if (is_supply) {
            classes.SupplyPoints.push_back(terminal);
        }
        if (is_ground) {
            classes.GroundPoints.push_back(terminal);
        } else if (is_label && Core::NetLabel::IsValidNet(net)) {
            classes.LabeledPoints[compared].push_back(terminal);
            classes.LabelText.emplace(terminal, net);
        }
    }
}

PointClasses ClassifyPoints(const std::vector<std::unique_ptr<UIElement>> &elements,
                            const std::vector<UIWire> &wires,
                            const BusResolution &buses) {
    PointClasses classes;
    for (const auto &element : elements) {
        ClassifyElement(*element, classes);
    }
    for (const ResolvedBusTap &tap : buses.ScalarTaps) {
        ++classes.ConnectionCount[tap.TapTerminal];
        if (std::ranges::contains(GROUND_NETS, tap.NormalizedNet)) {
            classes.GroundPoints.push_back(tap.TapTerminal);
        } else {
            classes.LabeledPoints[tap.NormalizedNet].push_back(tap.TapTerminal);
            classes.LabelText.emplace(tap.TapTerminal, tap.DisplayNet);
        }
    }
    // A label named VCC joins every VCC supply, as one named GND joins every ground
    if (const auto supply = classes.LabeledPoints.find(std::string(SUPPLY_NET));
        supply != classes.LabeledPoints.end()) {
        supply->second.insert(supply->second.end(), classes.SupplyPoints.begin(), classes.SupplyPoints.end());
    }
    for (const UIWire &wire : wires) {
        if (wire.IsBus()) {
            continue;
        }
        ++classes.ConnectionCount[wire.GetStart()];
        ++classes.ConnectionCount[wire.GetEnd()];
    }
    return classes;
}

/**
 * @brief   Joins the two ends of every wire, and the points a wire passes through; a point reached that way counts for
 *          the junction dot, which returns the points where three or more connections meet.
 */
std::vector<GridPoint> UniteWires(DisjointSet &nodes,
                                  const std::map<GridPoint, std::size_t> &index_of_point,
                                  std::map<GridPoint, int> &connection_count,
                                  const std::vector<UIWire> &wires) {
    std::vector<GridPoint> junctions;
    for (const UIWire &wire : wires) {
        if (wire.IsBus()) {
            continue;
        }
        nodes.Unite(index_of_point.at(wire.GetStart()), index_of_point.at(wire.GetEnd()));
    }
    for (auto &[point, count] : connection_count) {
        for (const UIWire &wire : wires) {
            if (!wire.IsBus() && wire.PassesThrough(point)) {
                nodes.Unite(index_of_point.at(point), index_of_point.at(wire.GetStart()));
                count += 2;
            }
        }
        if (count >= MIN_JUNCTION_CONNECTIONS) {
            junctions.push_back(point);
        }
    }
    return junctions;
}

/**
 * @brief   Labels with one name are one node, with or without a wire between them.
 */
void UniteLabels(DisjointSet &nodes,
                 const std::map<GridPoint, std::size_t> &index_of_point,
                 const std::map<std::string, std::vector<GridPoint>> &labeled_points) {
    for (const auto &[name, points] : labeled_points) {
        for (const GridPoint point : points) {
            nodes.Unite(index_of_point.at(point), index_of_point.at(points.front()));
        }
    }
}

/**
 * @brief   Ground first as node 0, the rest in grid order from 1.
 */
std::map<GridPoint, int> NumberNodes(DisjointSet &nodes,
                                     const std::map<GridPoint, std::size_t> &index_of_point,
                                     const std::vector<GridPoint> &ground_points) {
    std::map<std::size_t, int> node_of_root;
    for (const GridPoint point : ground_points) {
        node_of_root.emplace(nodes.Find(index_of_point.at(point)), 0);
    }
    std::map<GridPoint, int> node_of_point;
    int next_node = 1;
    for (const auto &[point, index] : index_of_point) {
        const auto [entry, inserted] = node_of_root.emplace(nodes.Find(index), next_node);
        if (inserted) {
            ++next_node;
        }
        node_of_point.emplace(point, entry->second);
    }
    return node_of_point;
}

} // namespace

/**
 * @brief   Computes the nodes and junctions of a schematic.
 * @param[in] elements  Components placed on the grid.
 * @param[in] wires     Wire segments.
 * @note    Cost grows with points times wires, which is fine for hand-drawn schematics.
 */
Connectivity::Connectivity(const std::vector<std::unique_ptr<UIElement>> &elements, const std::vector<UIWire> &wires) {
    BusResolution buses = ResolvePhysicalBuses(elements, wires);
    m_BusJunctions = std::move(buses.BusJunctions);
    m_BusTrunks = std::move(buses.Trunks);
    m_BusDiagnostics = std::move(buses.Diagnostics);
    for (std::size_t trunk = 0; trunk < m_BusTrunks.size(); ++trunk) {
        for (const std::size_t wire_index : m_BusTrunks[trunk].WireIndices) {
            m_TrunkOfWire.emplace(wire_index, trunk);
        }
    }

    PointClasses classes = ClassifyPoints(elements, wires, buses);

    std::map<GridPoint, std::size_t> index_of_point;
    for (const auto &[point, count] : classes.ConnectionCount) {
        index_of_point.emplace(point, index_of_point.size());
    }

    DisjointSet nodes(index_of_point.size());
    m_Junctions = UniteWires(nodes, index_of_point, classes.ConnectionCount, wires);
    UniteLabels(nodes, index_of_point, classes.LabeledPoints);
    m_NodeOfPoint = NumberNodes(nodes, index_of_point, classes.GroundPoints);
    for (const auto &[point, text] : classes.LabelText) {
        m_NetOfNode.emplace(m_NodeOfPoint.at(point), text);
        m_NodeOfNet.emplace(Core::NetLabel::NormalizeNet(text), m_NodeOfPoint.at(point));
    }
}

/**
 * @brief   Returns the node a connection point belongs to.
 * @param[in] point  Terminal or wire end on the grid.
 * @return  The node number, or no value when nothing connects at that point.
 */
std::optional<int> Connectivity::GetNode(const GridPoint point) const {
    const auto entry = m_NodeOfPoint.find(point);
    if (entry == m_NodeOfPoint.end()) {
        return std::nullopt;
    }
    return entry->second;
}

/**
 * @brief   Lists every connection point of a node, such as to find the node again after the numbering changes.
 * @param[in] node  Node number.
 * @return  The points in order, or an empty list when no point has that number.
 */
std::vector<GridPoint> Connectivity::GetPointsOfNode(const int node) const {
    std::vector<GridPoint> points;
    for (const auto &[point, point_node] : m_NodeOfPoint) {
        if (point_node == node) {
            points.push_back(point);
        }
    }
    return points;
}

/**
 * @brief   Finds a connection point of a node, such as to save which node is measured independently of numbering.
 * @param[in] node  Node number.
 * @return  The top-left point of the node, so the same schematic always gives the same point, or no value when
 *          no point has that number.
 */
std::optional<GridPoint> Connectivity::FindPointOfNode(const int node) const {
    const auto entry = std::ranges::find(m_NodeOfPoint, node, &std::pair<const GridPoint, int>::second);
    if (entry == m_NodeOfPoint.end()) {
        return std::nullopt;
    }
    return entry->first;
}

/**
 * @brief   Returns the name a node was given by a net label.
 * @param[in] node  Node number.
 * @return  The name as typed on the first label of the node in grid order, or no value for ground, for a node
 *          without a label and for a number that is not a node.
 */
std::optional<std::string> Connectivity::GetNetName(const int node) const {
    const auto entry = m_NetOfNode.find(node);
    if (node == 0 || entry == m_NetOfNode.end()) {
        return std::nullopt;
    }
    return entry->second;
}

/**
 * @brief   Finds the node a net label names, such as to read V(OUT) after the nodes are numbered again.
 * @param[in] net  Name of the net, in any case.
 * @return  The node of the labels with that name, 0 for the names of ground (0 and GND), or no value when no label
 *          has that name.
 */
std::optional<int> Connectivity::FindNodeOfNet(const std::string_view net) const {
    const std::string compared = Core::NetLabel::NormalizeNet(net);
    if (std::ranges::contains(GROUND_NETS, compared)) {
        return 0;
    }
    const auto entry = m_NodeOfNet.find(compared);
    if (entry == m_NodeOfNet.end()) {
        return std::nullopt;
    }
    return entry->second;
}

/**
 * @brief   Returns the nets the labels name.
 * @return  The node of each net, by its name in the form nets are compared in.
 */
const std::map<std::string, int, std::less<>> &Connectivity::GetNets() const {
    return m_NodeOfNet;
}

/**
 * @brief   Returns the points where three or more connections meet.
 * @return  Grid points that get a junction dot.
 */
const std::vector<GridPoint> &Connectivity::GetJunctions() const {
    return m_Junctions;
}

/**
 * @brief   Returns the grid points where three or more physical bus wire segments meet.
 * @return  Grid points drawn with a bus-colored junction dot.
 */
const std::vector<GridPoint> &Connectivity::GetBusJunctions() const {
    return m_BusJunctions;
}

/**
 * @brief   Returns validation diagnostics produced while resolving physical buses and bus taps.
 * @return  Diagnostics with grid location and explanation.
 */
const std::vector<BusDiagnostic> &Connectivity::GetBusDiagnostics() const {
    return m_BusDiagnostics;
}

/**
 * @brief   Returns every connected physical bus trunk resolved in the schematic.
 * @return  Trunk summaries including wire indices and member net names.
 */
const std::vector<BusTrunkInfo> &Connectivity::GetBusTrunks() const {
    return m_BusTrunks;
}

/**
 * @brief   Looks up which physical bus trunk contains a given wire segment.
 * @param[in] wire_index  Index into the schematic wire list.
 * @return  Trunk index in GetBusTrunks(), or no value for a signal wire.
 */
std::optional<std::size_t> Connectivity::FindBusTrunk(const std::size_t wire_index) const {
    const auto found = m_TrunkOfWire.find(wire_index);
    return found == m_TrunkOfWire.end() ? std::nullopt : std::optional(found->second);
}

/**
 * @brief   Builds the circuit topology the simulator works on.
 * @param[in] elements      Components placed on the grid; they must outlive the returned circuit.
 * @param[in] connectivity  Nodes computed from the same elements and the wires.
 * @return  Each component with the node of every terminal.
 */
Core::Circuit BuildCircuit(const std::vector<std::unique_ptr<UIElement>> &elements, const Connectivity &connectivity) {
    Core::Circuit circuit;
    for (const auto &element : elements) {
        // Labels join points, subcircuit pins mark ports, initial voltages and nodesets set the start of their node and
        // logic displays only read their nodes; the simulator sees none of them in its netlist, and takes the pins set
        // as S-parameter ports and the initial voltages apart
        const Core::ComponentType type = element->GetComponent().GetType();
        if (Core::IsSubcircuitPin(type)) {
            const std::optional<int> node = connectivity.GetNode(element->GetTerminals().front());
            AddPort(circuit, element->GetComponent(), node);
            if (node) {
                circuit.MarkObservedNode(*node);
            }
            continue;
        }
        if (type == Core::ComponentType::INITIAL_VOLTAGE || type == Core::ComponentType::NODESET) {
            const Core::CircuitNodeVoltage marker{.Node =
                                                      connectivity.GetNode(element->GetTerminals().front()).value_or(0),
                                                  .Volts = element->GetComponent().GetValue()};
            if (type == Core::ComponentType::INITIAL_VOLTAGE) {
                circuit.AddInitialVoltage(marker);
            } else {
                circuit.AddNodeset(marker);
            }
            continue;
        }
        if (Core::IsLogicDisplay(type)) {
            for (const GridPoint terminal : element->GetTerminals()) {
                if (const std::optional<int> node = connectivity.GetNode(terminal)) {
                    circuit.MarkObservedNode(*node);
                }
            }
            continue;
        }
        if (type == Core::ComponentType::NET_LABEL || type == Core::ComponentType::BUS_TAP) {
            continue;
        }
        std::vector<int> nodes;
        for (const GridPoint terminal : element->GetTerminals()) {
            // Terminals are always connection points, so they always have a node
            nodes.push_back(connectivity.GetNode(terminal).value_or(0));
        }
        circuit.Add(element->GetComponent(), std::move(nodes));
    }
    // A behavioral source names its nets, which the circuit resolves when it writes the netlist
    for (const auto &[net, node] : connectivity.GetNets()) {
        circuit.NameNet(net, node);
    }
    return circuit;
}

} // namespace GUI
