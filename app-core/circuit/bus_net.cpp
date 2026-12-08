/**
 * @file    bus_net.cpp
 * @brief   Parses and expands physical bus net specifications and bus tap member selectors.
 */

#include "circuit/bus_net.h"

#include "spice/spice_text.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <utility>

namespace Core {

namespace {

constexpr std::size_t MAX_BASE_LENGTH = 32;

bool IsBaseStart(const char character) {
    const auto byte = static_cast<unsigned char>(character);
    return std::isalpha(byte) != 0 || character == '_';
}

bool IsBaseBody(const char character) {
    const auto byte = static_cast<unsigned char>(character);
    return std::isalnum(byte) != 0 || character == '_';
}

bool IsScalarCharacter(const char character) {
    const auto byte = static_cast<unsigned char>(character);
    return std::isalnum(byte) != 0 || character == '_' || character == '-' || character == '.';
}

bool IsValidBusBase(const std::string_view base) {
    return !base.empty() && base.size() <= MAX_BASE_LENGTH && IsBaseStart(base.front())
        && std::ranges::all_of(base.substr(1), IsBaseBody);
}

bool IsPlainScalarNet(const std::string_view text) {
    return !text.empty() && text.size() <= MAX_BASE_LENGTH && std::ranges::all_of(text, IsScalarCharacter);
}

std::optional<int> ParseBusIndex(const std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    if (!std::ranges::all_of(text, [](const char ch) { return std::isdigit(static_cast<unsigned char>(ch)) != 0; })) {
        return std::nullopt;
    }
    int index = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), index);
    if (ec != std::errc() || ptr != text.data() + text.size() || index < 0 || index > MAX_BUS_INDEX) {
        return std::nullopt;
    }
    return index;
}

std::optional<std::pair<int, int>> ParseRangeIndices(const std::string_view inner) {
    std::string_view sep = "..";
    std::size_t pos = inner.find(sep);
    if (pos == std::string_view::npos) {
        sep = ":";
        pos = inner.find(sep);
    }
    if (pos == std::string_view::npos) {
        return std::nullopt;
    }
    const std::optional<int> start = ParseBusIndex(inner.substr(0, pos));
    const std::optional<int> end = ParseBusIndex(inner.substr(pos + sep.size()));
    if (!start || !end) {
        return std::nullopt;
    }
    return std::pair{*start, *end};
}

std::optional<BusRange> ParseBusRange(const std::string_view token) {
    const std::size_t open = token.find('[');
    if (open == std::string_view::npos || token.back() != ']' || token.find('[', open + 1) != std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view base = token.substr(0, open);
    const std::string_view inner = token.substr(open + 1, token.size() - open - 2);
    if (!IsValidBusBase(base)) {
        return std::nullopt;
    }
    const std::optional<std::pair<int, int>> bounds = ParseRangeIndices(inner);
    if (!bounds) {
        return std::nullopt;
    }
    return BusRange{.Base = std::string(base), .Start = bounds->first, .End = bounds->second};
}

std::optional<BusMember> ParseBusMember(const std::string_view token) {
    if (token.empty()) {
        return std::nullopt;
    }
    if (token.contains('[') || token.contains(']')) {
        if (const std::optional<BusRange> range = ParseBusRange(token)) {
            return *range;
        }
        if (const std::optional<BusBit> bit = ParseIndexedNet(token)) {
            return *bit;
        }
        return std::nullopt;
    }
    if (IsPlainScalarNet(token)) {
        return std::string(token);
    }
    return std::nullopt;
}

bool LooksLikeNumericOrRangeSelector(const std::string_view text) {
    return std::ranges::all_of(text, [](const char character) {
        const auto byte = static_cast<unsigned char>(character);
        return std::isdigit(byte) != 0 || character == '.' || character == ':';
    });
}

std::size_t MemberBitCount(const BusMember &member) {
    if (const auto *range = std::get_if<BusRange>(&member)) {
        return static_cast<std::size_t>(
            (range->Start <= range->End ? range->End - range->Start : range->Start - range->End) + 1);
    }
    return 1;
}

} // namespace

/**
 * @brief   Parses a single indexed bus net such as `Q[0]` or `COL[7]`.
 * @param[in] text  Candidate net name.
 * @return  Base name and index in `0..MAX_BUS_INDEX`, or no value when `text` is not an indexed net.
 */
std::optional<BusBit> ParseIndexedNet(const std::string_view text) {
    if (text.empty() || text.back() != ']') {
        return std::nullopt;
    }
    const std::size_t open = text.find('[');
    if (open == std::string_view::npos || text.find('[', open + 1) != std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view base = text.substr(0, open);
    const std::string_view inner = text.substr(open + 1, text.size() - open - 2);
    if (!IsValidBusBase(base)) {
        return std::nullopt;
    }
    const std::optional<int> index = ParseBusIndex(inner);
    if (!index) {
        return std::nullopt;
    }
    return BusBit{.Base = std::string(base), .Index = *index};
}

/**
 * @brief   Parses a bus net specification into vector slices, indexed bits, and scalar net names.
 * @param[in] text  Specification text such as `Q[0..7]`, `COL[7..0]`, or `SER,SRCLK,RCLK`.
 * @return  Parsed specification when syntax, index bounds, length, and total expanded width are valid; no value
 *          otherwise.
 */
std::optional<BusSpec> ParseBusSpec(const std::string_view text) {
    if (text.empty() || text.size() > MAX_BUS_SPEC_LENGTH) {
        return std::nullopt;
    }
    BusSpec spec;
    std::size_t total_bits = 0;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        const std::size_t end = comma == std::string_view::npos ? text.size() : comma;
        const std::optional<BusMember> member = ParseBusMember(text.substr(start, end - start));
        if (!member) {
            return std::nullopt;
        }
        total_bits += MemberBitCount(*member);
        if (total_bits > MAX_BUS_WIDTH) {
            return std::nullopt;
        }
        spec.Members.push_back(*member);
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1;
    }
    return spec;
}

/**
 * @brief   Tells whether a net label text describes a multi-bit physical bus rather than a single net.
 * @param[in] text  Candidate net label text.
 * @return  True when `text` parses as a `BusSpec` containing a vector range or two or more members.
 */
bool IsBusSpec(const std::string_view text) {
    const std::optional<BusSpec> spec = ParseBusSpec(text);
    if (!spec) {
        return false;
    }
    if (spec->Members.size() > 1) {
        return true;
    }
    return std::holds_alternative<BusRange>(spec->Members.front());
}

/**
 * @brief   Expands every member of a parsed bus specification into ordered scalar net names.
 * @param[in] spec  Parsed bus specification.
 * @return  Expanded net names in specification order, descending when `Start > End`.
 */
std::vector<std::string> ExpandBusSpec(const BusSpec &spec) {
    std::vector<std::string> nets;
    for (const BusMember &member : spec.Members) {
        if (const auto *range = std::get_if<BusRange>(&member)) {
            const int step = range->Start <= range->End ? 1 : -1;
            for (int index = range->Start; index != range->End + step; index += step) {
                nets.push_back(FormatIndexedNet(range->Base, index));
            }
        } else if (const auto *bit = std::get_if<BusBit>(&member)) {
            nets.push_back(FormatIndexedNet(bit->Base, bit->Index));
        } else {
            nets.push_back(std::get<std::string>(member));
        }
    }
    return nets;
}

/**
 * @brief   Returns the common vector base name when every member of a bus shares the same indexed base.
 * @param[in] spec  Parsed bus specification.
 * @return  The first member's base name when all members are `BusRange` or `BusBit` matching it case-insensitively,
 *          or no value when the bus mixes bases or contains unindexed scalar names.
 */
std::optional<std::string> GetSingleBusBase(const BusSpec &spec) {
    if (spec.Members.empty()) {
        return std::nullopt;
    }
    auto member_base = [](const BusMember &member) -> std::optional<std::string_view> {
        if (const auto *range = std::get_if<BusRange>(&member)) {
            return range->Base;
        }
        if (const auto *bit = std::get_if<BusBit>(&member)) {
            return bit->Base;
        }
        return std::nullopt;
    };
    const std::optional<std::string_view> first = member_base(spec.Members.front());
    if (!first) {
        return std::nullopt;
    }
    const std::string normalized_first = ToLower(*first);
    for (const BusMember &member : spec.Members) {
        const std::optional<std::string_view> base = member_base(member);
        if (!base || ToLower(*base) != normalized_first) {
            return std::nullopt;
        }
    }
    return std::string(*first);
}

/**
 * @brief   Parses the member selector of a schematic bus tap.
 * @param[in] text  Selector such as `3`, `0..3`, `COL[3]`, `COL[0..3]`, `SRCLK`, or `A[0..1],B[0]`.
 * @return  Parsed tap target, or no value when `text` is invalid or too long.
 */
std::optional<BusTapTarget> ParseBusTapTarget(const std::string_view text) {
    if (text.empty() || text.size() > MAX_BUS_SPEC_LENGTH) {
        return std::nullopt;
    }
    if (const std::optional<int> bit = ParseBusIndex(text)) {
        return BusTapTarget{.Type = BusTapTarget::Kind::BIT_INDEX, .Start = *bit, .End = *bit, .Spec = {}};
    }
    if (const std::optional<std::pair<int, int>> slice = ParseRangeIndices(text)) {
        return BusTapTarget{.Type = BusTapTarget::Kind::SLICE_INDEX,
                            .Start = slice->first,
                            .End = slice->second,
                            .Spec = {}};
    }
    if (LooksLikeNumericOrRangeSelector(text)) {
        return std::nullopt;
    }
    std::optional<BusSpec> spec = ParseBusSpec(text);
    if (!spec) {
        return std::nullopt;
    }
    const BusTapTarget::Kind kind = (spec->Members.size() == 1 && !std::holds_alternative<BusRange>(spec->Members[0]))
                                      ? BusTapTarget::Kind::FULL_BIT
                                      : BusTapTarget::Kind::FULL_SPEC;
    return BusTapTarget{.Type = kind, .Start = 0, .End = 0, .Spec = std::move(*spec)};
}

/**
 * @brief   Checks whether a string can select a bit or sub-bus slice on a bus tap.
 * @param[in] text  Candidate tap selector.
 * @return  True when ParseBusTapTarget() accepts `text`.
 */
bool IsValidBusTapMember(const std::string_view text) {
    return ParseBusTapTarget(text).has_value();
}

/**
 * @brief   Formats an indexed bus bit name from its vector base and bit index.
 * @param[in] base   Vector net base name.
 * @param[in] index  Bit index.
 * @return  Text such as `"COL[3]"`.
 */
std::string FormatIndexedNet(const std::string_view base, const int index) {
    return std::format("{}[{}]", base, index);
}

} // namespace Core
