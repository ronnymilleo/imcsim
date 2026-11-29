/**
 * @file    voltage_probes.cpp
 * @brief   Measured nodes that follow their net when the schematic is edited.
 */

#include "schematic/voltage_probes.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace GUI {

namespace {

/**
 * @brief   Finds the node most of the points belong to now.
 * @return  Its number, or none when no point is on a node a plot can show, as when the net is ground.
 */
std::optional<int> FindNodeOfPoints(const std::vector<GridPoint> &points, const Connectivity &connectivity) {
    std::map<int, int> votes;
    for (const GridPoint point : points) {
        if (const std::optional<int> node = connectivity.GetNode(point); node && *node != 0) {
            ++votes[*node];
        }
    }
    const auto best = std::ranges::max_element(votes, {}, &std::pair<const int, int>::second);
    return best != votes.end() ? std::optional<int>(best->first) : std::nullopt;
}

} // namespace

/**
 * @brief   Puts a probe on a node.
 * @param[in] node          Node number, as numbered by connectivity.
 * @param[in] connectivity  The nodes of the schematic, which give the points the probe keeps.
 * @return  The probe, with every point of the node.
 */
VoltageProbe MakeVoltageProbe(const int node, const Connectivity &connectivity) {
    return {.Points = connectivity.GetPointsOfNode(node), .Node = node};
}

/**
 * @brief   Puts one probe on the node most of its points belong to now, and gives it the points of that node.
 * @details With no such node, because its net is ground or its wires are gone, the probe waits with the points it had
 *          and comes back when they belong to a node again; a probe without points stays on no node.
 * @param[in] probe         The probe as it was.
 * @param[in] connectivity  The nodes of the schematic as it is now.
 * @return  The probe on its node, or on none.
 */
VoltageProbe FollowVoltageProbe(VoltageProbe probe, const Connectivity &connectivity) {
    probe.Node = FindNodeOfPoints(probe.Points, connectivity);
    if (probe.Node) {
        probe.Points = connectivity.GetPointsOfNode(*probe.Node);
    }
    return probe;
}

/**
 * @brief   Puts each probe on the node most of its points belong to now, and gives it the points of that node.
 * @details As FollowVoltageProbe() does for one; two probes that end up on one node are one.
 * @param[in] probes        The probes as they were, in the order they were added.
 * @param[in] connectivity  The nodes of the schematic as it is now.
 * @return  The probes that remain, in the same order.
 */
std::vector<VoltageProbe> FollowVoltageProbes(std::vector<VoltageProbe> probes, const Connectivity &connectivity) {
    std::set<int> taken;
    std::vector<VoltageProbe> followed;
    for (VoltageProbe &probe : probes) {
        VoltageProbe moved = FollowVoltageProbe(std::move(probe), connectivity);
        if (moved.Node && !taken.insert(*moved.Node).second) {
            continue;
        }
        followed.push_back(std::move(moved));
    }
    return followed;
}

} // namespace GUI
