/**
 * @file    file_touchstone_fields.cpp
 * @brief   Writes and reads the S-parameters of a Touchstone block in the schematic file.
 */

#include "schematic/file_touchstone_fields.h"

#include "circuit/components/touchstone_block.h"
#include "nlohmann/json.hpp"
#include "schematic/file_json.h"
#include <algorithm>
#include <complex>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace GUI {

namespace {

constexpr const char *TOUCHSTONE_KEY = "touchstone";
constexpr const char *POINTS_MESSAGE =
    "has Touchstone points that are not lists of a frequency and the real and imaginary parts of each S-parameter";

/**
 * @brief   One frequency as a list: the frequency in hertz, then the real and imaginary parts of each entry of the
 *          matrix, row by row.
 */
nlohmann::json WritePoint(const Core::SParameterPoint &point) {
    nlohmann::json numbers = nlohmann::json::array();
    numbers.push_back(point.FrequencyHz);
    for (const std::complex<double> value : point.Matrix) {
        numbers.push_back(value.real());
        numbers.push_back(value.imag());
    }
    return numbers;
}

/**
 * @brief   Reads one frequency written by WritePoint(); nothing when it is not a list of numbers of the right length.
 */
std::optional<Core::SParameterPoint> ReadPoint(const nlohmann::json &numbers, const std::size_t entries) {
    if (!numbers.is_array() || numbers.size() != 1 + 2 * entries
        || !std::ranges::all_of(numbers, [](const nlohmann::json &number) { return number.is_number(); })) {
        return std::nullopt;
    }
    Core::SParameterPoint point{.FrequencyHz = numbers[0].get<double>(), .Matrix = {}};
    for (std::size_t entry = 0; entry < entries; ++entry) {
        point.Matrix.emplace_back(numbers[1 + 2 * entry].get<double>(), numbers[2 + 2 * entry].get<double>());
    }
    return point;
}

} // namespace

/**
 * @brief   Writes the file name, the reference impedance and the points of a Touchstone block that has a file.
 * @param[in]     component  Part to write; nothing is written unless it is a Touchstone block with data.
 * @param[in,out] object     Element object that receives the "touchstone" key.
 */
void WriteTouchstoneFields(const Core::Component &component, nlohmann::json &object) {
    if (!Core::IsTouchstoneBlock(component.GetType())) {
        return;
    }
    const auto &block = static_cast<const Core::TouchstoneBlock &>(component);
    if (!block.HasData()) {
        return;
    }
    nlohmann::json points = nlohmann::json::array();
    for (const Core::SParameterPoint &point : block.GetData().Points) {
        points.push_back(WritePoint(point));
    }
    object[TOUCHSTONE_KEY] = {{"file", block.GetFileName()},
                              {"z0", block.GetData().ReferenceOhms},
                              {"points", std::move(points)}};
}

/**
 * @brief   Reads the S-parameters of a Touchstone block; a block saved without a file has no key and stays empty.
 * @param[in]     object     Element object to read.
 * @param[in,out] component  Part that receives the data; nothing is read unless it is a Touchstone block.
 * @return  Nothing on success, or what is wrong with the data, to follow "Element 3 ...".
 */
std::expected<void, std::string> ReadTouchstoneFields(const nlohmann::json &object, Core::Component &component) {
    if (!Core::IsTouchstoneBlock(component.GetType())) {
        return {};
    }
    const auto entry = object.find(TOUCHSTONE_KEY);
    if (entry == object.end()) {
        return {};
    }
    if (!entry->is_object()) {
        return std::unexpected("has Touchstone data that is not an object");
    }
    auto &block = static_cast<Core::TouchstoneBlock &>(component);
    std::string file_name;
    Core::TouchstoneData data;
    if (const auto read =
            FirstError({ReadOptionalString(*entry, "file", file_name, "has a Touchstone file name that is not text"),
                        ReadOptionalNumber(*entry, "z0", data.ReferenceOhms, "has no valid z0")});
        !read) {
        return read;
    }
    const auto points = entry->find("points");
    if (points == entry->end() || !points->is_array()) {
        return std::unexpected(POINTS_MESSAGE);
    }
    const auto entries = static_cast<std::size_t>(block.GetPortCount() * block.GetPortCount());
    for (const nlohmann::json &numbers : *points) {
        std::optional<Core::SParameterPoint> point = ReadPoint(numbers, entries);
        if (!point) {
            return std::unexpected(POINTS_MESSAGE);
        }
        data.Points.push_back(std::move(*point));
    }
    if (!block.IsValidData(data)) {
        return std::unexpected("has Touchstone data with a reference impedance that is not positive, no points, or "
                               "frequencies that do not increase");
    }
    block.SetNetwork(std::move(file_name), std::move(data));
    return {};
}

} // namespace GUI
