/**
 * @file    connectivity.h
 * @brief   Finds which terminals and wires of the schematic are electrically connected.
 */

#ifndef IMCSIM_CONNECTIVITY_H
#define IMCSIM_CONNECTIVITY_H

#include "base/helpers.h"
#include "circuit/circuit.h"
#include "schematic/bus_connectivity.h"
#include "ui_elements/ui_element.h"
#include "ui_elements/ui_wire.h"
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @class   Connectivity
 * @brief   Groups the connection points of a schematic into circuit nodes.
 * @details Connection points are terminals and wire ends. Two points share a node when a wire joins them, when
 *          one lies on the middle of a wire (T-junction) or when they are the same grid point. Wires that only
 *          cross do not connect. Net labels with the same name, compared without regard to case, are joined too, wire
 *          or not, and a label named 0 or GND joins ground and one named VCC
 *          joins every VCC supply. The node that contains a ground terminal is node 0; the
 * others are numbered from 1. Build it again whenever the schematic changes.
 */
class Connectivity {
public:
    Connectivity(const std::vector<std::unique_ptr<UIElement>> &elements, const std::vector<UIWire> &wires);

    std::optional<int> GetNode(GridPoint point) const;
    std::optional<GridPoint> FindPointOfNode(int node) const;
    std::optional<std::string> GetNetName(int node) const;
    std::optional<int> FindNodeOfNet(std::string_view net) const;
    const std::map<std::string, int, std::less<>> &GetNets() const;
    std::vector<GridPoint> GetPointsOfNode(int node) const;
    const std::vector<GridPoint> &GetJunctions() const;
    const std::vector<GridPoint> &GetBusJunctions() const;
    const std::vector<BusDiagnostic> &GetBusDiagnostics() const;
    const std::vector<BusTrunkInfo> &GetBusTrunks() const;
    std::optional<std::size_t> FindBusTrunk(std::size_t wire_index) const;

private:
    std::map<GridPoint, int> m_NodeOfPoint;
    std::map<int, std::string> m_NetOfNode; ///< Name of the first label, in grid order, on each labeled node.
    std::map<std::string, int, std::less<>> m_NodeOfNet; ///< Node of every label name, compared without regard to case.
    std::vector<GridPoint> m_Junctions;
    std::vector<GridPoint> m_BusJunctions;
    std::vector<BusTrunkInfo> m_BusTrunks;
    std::vector<BusDiagnostic> m_BusDiagnostics;
    std::map<std::size_t, std::size_t> m_TrunkOfWire;
};

Core::Circuit BuildCircuit(const std::vector<std::unique_ptr<UIElement>> &elements, const Connectivity &connectivity);

} // namespace GUI

#endif // IMCSIM_CONNECTIVITY_H
