/**
 * @file    bus_connectivity.cpp
 * @brief   Resolves physical bus trunks, vector net labels, and bus taps into individual circuit net connections.
 */

#include "schematic/bus_connectivity.h"

#include "circuit/bus_net.h"
#include "circuit/components/bus_tap.h"
#include "circuit/components/net_label.h"
#include <algorithm>
#include <format>
#include <map>
#include <numeric>
#include <set>
#include <utility>

namespace GUI {

namespace {

constexpr int MIN_JUNCTION_CONNECTIONS = 3;

/**
 * @class   DisjointSet
 * @brief   Union-find over point indices for grouping connected physical bus wire segments.
 */
class DisjointSet {
public:
    explicit DisjointSet(const std::size_t size) : m_Parents(size) {
        std::iota(m_Parents.begin(), m_Parents.end(), std::size_t{0});
    }

    std::size_t Find(std::size_t index) {
        while (m_Parents[index] != index) {
            m_Parents[index] = m_Parents[m_Parents[index]];
            index = m_Parents[index];
        }
        return index;
    }

    void Unite(const std::size_t first, const std::size_t second) { m_Parents[Find(first)] = Find(second); }

private:
    std::vector<std::size_t> m_Parents;
};

struct TrunkState {
    BusTrunkInfo Info;
    std::set<std::string> NormalizedMembers;
    std::optional<std::string> CommonBase;
    bool HasBaseConflict = false;
};

struct TrunkGraph {
    std::vector<TrunkState> Trunks;
    std::map<GridPoint, std::size_t> TrunkOfPoint;
    std::vector<GridPoint> BusJunctions;
};

void CollectBusPoints(const std::vector<std::unique_ptr<UIElement>> &elements,
                      const std::vector<UIWire> &wires,
                      std::map<GridPoint, int> &bus_wire_counts,
                      std::set<GridPoint> &attachment_points) {
    for (const UIWire &wire : wires) {
        if (!wire.IsBus()) {
            continue;
        }
        ++bus_wire_counts[wire.GetStart()];
        ++bus_wire_counts[wire.GetEnd()];
        attachment_points.insert(wire.GetStart());
        attachment_points.insert(wire.GetEnd());
    }
    for (const auto &element : elements) {
        const Core::Component &component = element->GetComponent();
        if (component.GetType() == Core::ComponentType::NET_LABEL) {
            const std::string &net = static_cast<const Core::NetLabel &>(component).GetNet();
            if (Core::IsBusSpec(net)) {
                attachment_points.insert(element->GetTerminals().front());
            }
        } else if (component.GetType() == Core::ComponentType::BUS_TAP) {
            for (const GridPoint terminal : element->GetTerminals()) {
                attachment_points.insert(terminal);
            }
        }
    }
}

TrunkGraph BuildTrunkGraph(const std::vector<std::unique_ptr<UIElement>> &elements, const std::vector<UIWire> &wires) {
    std::map<GridPoint, int> bus_wire_counts;
    std::set<GridPoint> attachment_points;
    CollectBusPoints(elements, wires, bus_wire_counts, attachment_points);

    std::map<GridPoint, std::size_t> index_of_point;
    for (const GridPoint point : attachment_points) {
        index_of_point.emplace(point, index_of_point.size());
    }

    DisjointSet uf(index_of_point.size());
    std::vector<std::size_t> bus_wire_indices;
    for (std::size_t index = 0; index < wires.size(); ++index) {
        if (!wires[index].IsBus()) {
            continue;
        }
        bus_wire_indices.push_back(index);
        uf.Unite(index_of_point.at(wires[index].GetStart()), index_of_point.at(wires[index].GetEnd()));
    }

    TrunkGraph graph;
    for (const GridPoint point : attachment_points) {
        const std::size_t point_idx = index_of_point.at(point);
        int count = bus_wire_counts.contains(point) ? bus_wire_counts.at(point) : 0;
        bool touches_bus = bus_wire_counts.contains(point);
        for (const std::size_t wire_index : bus_wire_indices) {
            if (wires[wire_index].PassesThrough(point)) {
                uf.Unite(point_idx, index_of_point.at(wires[wire_index].GetStart()));
                touches_bus = true;
                if (bus_wire_counts.contains(point)) {
                    count += 2;
                }
            }
        }
        if (touches_bus && count >= MIN_JUNCTION_CONNECTIONS) {
            graph.BusJunctions.push_back(point);
        }
    }

    std::map<std::size_t, std::size_t> trunk_of_root;
    for (const std::size_t wire_index : bus_wire_indices) {
        const std::size_t root = uf.Find(index_of_point.at(wires[wire_index].GetStart()));
        const auto [it, inserted] = trunk_of_root.emplace(root, graph.Trunks.size());
        if (inserted) {
            graph.Trunks.emplace_back();
        }
        graph.Trunks[it->second].Info.WireIndices.push_back(wire_index);
    }

    for (const GridPoint point : attachment_points) {
        if (const auto trunk_it = trunk_of_root.find(uf.Find(index_of_point.at(point)));
            trunk_it != trunk_of_root.end()) {
            graph.TrunkOfPoint.emplace(point, trunk_it->second);
        }
    }
    return graph;
}

bool AddMemberToTrunk(TrunkState &trunk, const std::string &net) {
    const std::string normalized = Core::NetLabel::NormalizeNet(net);
    if (!trunk.NormalizedMembers.insert(normalized).second) {
        return false;
    }
    trunk.Info.Members.push_back(net);
    return true;
}

void RecordTrunkBase(TrunkState &trunk, const std::optional<std::string> &base) {
    if (!base) {
        trunk.HasBaseConflict = true;
        return;
    }
    if (!trunk.CommonBase) {
        trunk.CommonBase = *base;
    } else if (Core::NetLabel::NormalizeNet(*trunk.CommonBase) != Core::NetLabel::NormalizeNet(*base)) {
        trunk.HasBaseConflict = true;
    }
}

void AttachBusLabels(const std::vector<std::unique_ptr<UIElement>> &elements, TrunkGraph &graph) {
    for (const auto &element : elements) {
        const Core::Component &component = element->GetComponent();
        if (component.GetType() != Core::ComponentType::NET_LABEL) {
            continue;
        }
        const std::string &net = static_cast<const Core::NetLabel &>(component).GetNet();
        const std::optional<Core::BusSpec> spec = Core::ParseBusSpec(net);
        if (!spec || !Core::IsBusSpec(net)) {
            continue;
        }
        const auto trunk_it = graph.TrunkOfPoint.find(element->GetTerminals().front());
        if (trunk_it == graph.TrunkOfPoint.end()) {
            continue;
        }
        TrunkState &trunk = graph.Trunks[trunk_it->second];
        if (trunk.Info.DisplayName.empty()) {
            trunk.Info.DisplayName = net;
        }
        for (const std::string &member : Core::ExpandBusSpec(*spec)) {
            AddMemberToTrunk(trunk, member);
        }
        RecordTrunkBase(trunk, Core::GetSingleBusBase(*spec));
    }
}

std::string TrunkBaseName(const TrunkState &trunk, const std::size_t trunk_index) {
    if (!trunk.HasBaseConflict && trunk.CommonBase) {
        return *trunk.CommonBase;
    }
    return std::format("BUS{}", trunk_index + 1);
}

std::optional<std::string> ResolveBitIndex(const TrunkState &trunk, const std::size_t trunk_index, const int index) {
    if (trunk.Info.Members.empty()) {
        return Core::FormatIndexedNet(TrunkBaseName(trunk, trunk_index), index);
    }
    if (trunk.HasBaseConflict || !trunk.CommonBase) {
        return std::nullopt;
    }
    const std::string candidate = Core::FormatIndexedNet(*trunk.CommonBase, index);
    if (!trunk.NormalizedMembers.contains(Core::NetLabel::NormalizeNet(candidate))) {
        return std::nullopt;
    }
    return candidate;
}

std::vector<std::string> ExpandIndexSlice(const std::string_view base, const int start, const int end) {
    std::vector<std::string> members;
    const int step = start <= end ? 1 : -1;
    for (int index = start; index != end + step; index += step) {
        members.push_back(Core::FormatIndexedNet(base, index));
    }
    return members;
}

struct SliceExpansion {
    std::vector<std::string> Members;
    std::optional<std::string> Base;
};

bool AllMembersPresent(const TrunkState &trunk, const std::vector<std::string> &members) {
    if (trunk.Info.Members.empty()) {
        return true;
    }
    return std::ranges::all_of(members, [&trunk](const std::string &member) {
        return trunk.NormalizedMembers.contains(Core::NetLabel::NormalizeNet(member));
    });
}

std::optional<SliceExpansion>
CollectSliceMembers(const Core::BusTapTarget &target, const TrunkState &src, const std::size_t src_index) {
    if (target.Type == Core::BusTapTarget::Kind::SLICE_INDEX) {
        if (!src.Info.Members.empty() && (src.HasBaseConflict || !src.CommonBase)) {
            return std::nullopt;
        }
        const std::string effective_base = TrunkBaseName(src, src_index);
        std::vector<std::string> members = ExpandIndexSlice(effective_base, target.Start, target.End);
        if (!AllMembersPresent(src, members)) {
            return std::nullopt;
        }
        return SliceExpansion{.Members = std::move(members), .Base = effective_base};
    }
    if (target.Type == Core::BusTapTarget::Kind::FULL_SPEC) {
        std::vector<std::string> members = Core::ExpandBusSpec(target.Spec);
        if (!AllMembersPresent(src, members)) {
            return std::nullopt;
        }
        return SliceExpansion{.Members = std::move(members), .Base = Core::GetSingleBusBase(target.Spec)};
    }
    return std::nullopt;
}

bool PropagateSliceTap(const Core::BusTap &tap,
                       const GridPoint bus_terminal,
                       const GridPoint tap_terminal,
                       TrunkGraph &graph) {
    const auto src_it = graph.TrunkOfPoint.find(bus_terminal);
    const auto dst_it = graph.TrunkOfPoint.find(tap_terminal);
    if (src_it == graph.TrunkOfPoint.end() || dst_it == graph.TrunkOfPoint.end()) {
        return false;
    }
    const std::optional<Core::BusTapTarget> target = Core::ParseBusTapTarget(tap.GetMember());
    if (!target) {
        return false;
    }
    const std::optional<SliceExpansion> expansion =
        CollectSliceMembers(*target, graph.Trunks[src_it->second], src_it->second);
    if (!expansion) {
        return false;
    }

    TrunkState &dst = graph.Trunks[dst_it->second];
    bool changed = false;
    if (dst.Info.DisplayName.empty()) {
        dst.Info.DisplayName = tap.GetMember();
    }
    for (const std::string &member : expansion->Members) {
        changed |= AddMemberToTrunk(dst, member);
    }
    if (expansion->Base) {
        RecordTrunkBase(dst, expansion->Base);
    }
    return changed;
}

std::optional<std::string> ResolveScalarTapNet(const Core::BusTapTarget &target,
                                               const TrunkState &trunk,
                                               const std::size_t trunk_index,
                                               const GridPoint tap_terminal,
                                               BusResolution &result) {
    if (target.Type == Core::BusTapTarget::Kind::BIT_INDEX) {
        const std::optional<std::string> resolved = ResolveBitIndex(trunk, trunk_index, target.Start);
        if (!resolved) {
            result.Diagnostics.push_back(
                {.Point = tap_terminal,
                 .Message = std::format("Bit {} does not exist on the attached bus", target.Start)});
        }
        return resolved;
    }
    const std::string explicit_net = Core::ExpandBusSpec(target.Spec).front();
    if (!trunk.Info.Members.empty() && !trunk.NormalizedMembers.contains(Core::NetLabel::NormalizeNet(explicit_net))) {
        result.Diagnostics.push_back(
            {.Point = tap_terminal,
             .Message = std::format("Net \"{}\" is not part of the attached bus", explicit_net)});
        return std::nullopt;
    }
    return explicit_net;
}

void FinalizeBusTap(const Core::BusTap &tap,
                    const GridPoint bus_terminal,
                    const GridPoint tap_terminal,
                    const TrunkGraph &graph,
                    BusResolution &result) {
    const auto src_it = graph.TrunkOfPoint.find(bus_terminal);
    if (src_it == graph.TrunkOfPoint.end()) {
        result.Diagnostics.push_back({.Point = bus_terminal, .Message = "Bus tap is not connected to a bus wire"});
        return;
    }
    if (tap.GetMember().empty()) {
        result.Diagnostics.push_back({.Point = tap_terminal, .Message = "Bus tap has no member selector"});
        return;
    }
    const std::optional<Core::BusTapTarget> target = Core::ParseBusTapTarget(tap.GetMember());
    if (!target) {
        result.Diagnostics.push_back(
            {.Point = tap_terminal, .Message = std::format("Invalid bus tap selector \"{}\"", tap.GetMember())});
        return;
    }

    if (target->Type == Core::BusTapTarget::Kind::SLICE_INDEX || target->Type == Core::BusTapTarget::Kind::FULL_SPEC) {
        if (!graph.TrunkOfPoint.contains(tap_terminal)) {
            result.Diagnostics.push_back(
                {.Point = tap_terminal, .Message = "Slice bus tap output is not connected to a bus wire"});
        }
        return;
    }

    const std::optional<std::string> resolved =
        ResolveScalarTapNet(*target, graph.Trunks[src_it->second], src_it->second, tap_terminal, result);
    if (resolved) {
        result.ScalarTaps.push_back({.TapTerminal = tap_terminal,
                                     .DisplayNet = *resolved,
                                     .NormalizedNet = Core::NetLabel::NormalizeNet(*resolved)});
    }
}

} // namespace

/**
 * @brief   Extracts physical bus trunks and resolves all vector bus labels and bus taps.
 * @param[in] elements  Components placed on the schematic grid.
 * @param[in] wires     All signal and physical bus wire segments.
 * @return  Bus junctions, resolved scalar tap endpoints, trunk summaries, and validation diagnostics.
 */
BusResolution ResolvePhysicalBuses(const std::vector<std::unique_ptr<UIElement>> &elements,
                                   const std::vector<UIWire> &wires) {
    TrunkGraph graph = BuildTrunkGraph(elements, wires);
    AttachBusLabels(elements, graph);

    std::vector<const UIElement *> taps;
    for (const auto &element : elements) {
        if (element->GetComponent().GetType() == Core::ComponentType::BUS_TAP) {
            taps.push_back(element.get());
        }
    }

    // Iterate to fixed point so chained sub-bus slice taps propagate members cleanly
    for (std::size_t pass = 0; pass <= taps.size(); ++pass) {
        bool changed = false;
        for (const UIElement *tap_element : taps) {
            const std::vector<GridPoint> terminals = tap_element->GetTerminals();
            changed |= PropagateSliceTap(static_cast<const Core::BusTap &>(tap_element->GetComponent()),
                                         terminals[0],
                                         terminals[1],
                                         graph);
        }
        if (!changed) {
            break;
        }
    }

    BusResolution result;
    result.BusJunctions = std::move(graph.BusJunctions);
    for (const UIElement *tap_element : taps) {
        const std::vector<GridPoint> terminals = tap_element->GetTerminals();
        FinalizeBusTap(static_cast<const Core::BusTap &>(tap_element->GetComponent()),
                       terminals[0],
                       terminals[1],
                       graph,
                       result);
    }
    for (TrunkState &trunk : graph.Trunks) {
        result.Trunks.push_back(std::move(trunk.Info));
    }
    return result;
}

} // namespace GUI
