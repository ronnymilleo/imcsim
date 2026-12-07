/**
 * @file    bus_net.h
 * @brief   Parses and expands physical bus net specifications and bus tap member selectors.
 */

#ifndef IMCSIM_BUS_NET_H
#define IMCSIM_BUS_NET_H

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace Core {

/// Highest valid bit index inside a bus net or tap selector.
inline constexpr int MAX_BUS_INDEX = 63;
/// Largest number of expanded scalar nets a single bus specification can name.
inline constexpr std::size_t MAX_BUS_WIDTH = 64;
/// Longest allowed text for a bus label or bus tap member string.
inline constexpr std::size_t MAX_BUS_SPEC_LENGTH = 64;

/**
 * @struct  BusRange
 * @brief   A contiguous vector slice such as `Q[0..7]`, `COL[7..0]`, or `D[0:3]`.
 */
struct BusRange {
    std::string Base;
    int Start = 0;
    int End = 0;

    /**
     * @brief   Compares two BusRange values for equality.
     * @return  True when Base, Start, and End match.
     */
    bool operator==(const BusRange &) const = default;
};

/**
 * @struct  BusBit
 * @brief   A single indexed bit of a bus vector, such as `Q[3]`.
 */
struct BusBit {
    std::string Base;
    int Index = 0;

    /**
     * @brief   Compares two BusBit values for equality.
     * @return  True when Base and Index match.
     */
    bool operator==(const BusBit &) const = default;
};

/// One member inside a comma-separated bus specification.
using BusMember = std::variant<BusRange, BusBit, std::string>;

/**
 * @struct  BusSpec
 * @brief   Ordered list of vector slices, indexed bits, and scalar net names on a physical bus.
 */
struct BusSpec {
    std::vector<BusMember> Members;

    /**
     * @brief   Compares two BusSpec values for equality.
     * @return  True when all members match in order.
     */
    bool operator==(const BusSpec &) const = default;
};

/**
 * @struct  BusTapTarget
 * @brief   Parsed member or slice targeted by a schematic bus tap.
 */
struct BusTapTarget {
    /**
     * @enum    Kind
     * @brief   How the tap selects one bit or a sub-bus slice from its attached bus trunk.
     */
    enum class Kind {
        BIT_INDEX,   ///< Shorthand bit index such as `3`, resolved against the attached bus base.
        SLICE_INDEX, ///< Shorthand slice such as `0..3` or `7:4`, feeding a sub-bus trunk.
        FULL_BIT,    ///< Explicit scalar or indexed bit name such as `COL[3]` or `SRCLK`.
        FULL_SPEC    ///< Explicit multi-bit slice or list such as `COL[0..3]` or `SER,SRCLK`.
    };

    Kind Type = Kind::BIT_INDEX;
    int Start = 0;
    int End = 0;
    BusSpec Spec;

    /**
     * @brief   Compares two BusTapTarget values for equality.
     * @return  True when kind, bounds, and spec match.
     */
    bool operator==(const BusTapTarget &) const = default;
};

// Parsing and formatting
std::optional<BusBit> ParseIndexedNet(std::string_view text);
std::optional<BusSpec> ParseBusSpec(std::string_view text);
bool IsBusSpec(std::string_view text);
std::vector<std::string> ExpandBusSpec(const BusSpec &spec);
std::optional<std::string> GetSingleBusBase(const BusSpec &spec);
std::optional<BusTapTarget> ParseBusTapTarget(std::string_view text);
bool IsValidBusTapMember(std::string_view text);
std::string FormatIndexedNet(std::string_view base, int index);

} // namespace Core

#endif // IMCSIM_BUS_NET_H
