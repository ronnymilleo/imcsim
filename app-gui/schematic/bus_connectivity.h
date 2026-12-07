/**
 * @file    bus_connectivity.h
 * @brief   Resolves physical bus trunks, vector net labels, and bus taps into individual circuit net connections.
 */

#ifndef IMCSIM_BUS_CONNECTIVITY_H
#define IMCSIM_BUS_CONNECTIVITY_H

#include "base/helpers.h"
#include "ui_elements/ui_element.h"
#include "ui_elements/ui_wire.h"
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace GUI {

/**
 * @struct  BusDiagnostic
 * @brief   Problem discovered while resolving a physical bus or bus tap.
 */
struct BusDiagnostic {
    GridPoint Point;
    std::string Message;

    /**
     * @brief   Compares two BusDiagnostic values for equality.
     * @return  True when point and message match.
     */
    bool operator==(const BusDiagnostic &) const = default;
};

/**
 * @struct  ResolvedBusTap
 * @brief   A scalar net connection produced by attaching one bus tap terminal to a physical bus member.
 */
struct ResolvedBusTap {
    GridPoint TapTerminal;
    std::string DisplayNet;
    std::string NormalizedNet;

    /**
     * @brief   Compares two ResolvedBusTap values for equality.
     * @return  True when terminal, display net, and normalized net match.
     */
    bool operator==(const ResolvedBusTap &) const = default;
};

/**
 * @struct  BusTrunkInfo
 * @brief   One electrically connected group of physical bus wire segments and the nets carried on it.
 */
struct BusTrunkInfo {
    std::vector<std::size_t> WireIndices;
    std::string DisplayName;
    std::vector<std::string> Members;

    /**
     * @brief   Compares two BusTrunkInfo values for equality.
     * @return  True when wire indices, display name, and members match.
     */
    bool operator==(const BusTrunkInfo &) const = default;
};

/**
 * @struct  BusResolution
 * @brief   Complete physical bus topology extracted from schematic elements and wires.
 */
struct BusResolution {
    std::vector<GridPoint> BusJunctions;
    std::vector<ResolvedBusTap> ScalarTaps;
    std::vector<BusTrunkInfo> Trunks;
    std::vector<BusDiagnostic> Diagnostics;
};

BusResolution ResolvePhysicalBuses(const std::vector<std::unique_ptr<UIElement>> &elements,
                                   const std::vector<UIWire> &wires);

} // namespace GUI

#endif // IMCSIM_BUS_CONNECTIVITY_H
