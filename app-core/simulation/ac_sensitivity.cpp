/**
 * @file    ac_sensitivity.cpp
 * @brief   Turns the figures a solver reports for each element into the AC sensitivity of each part.
 */

#include "simulation/ac_sensitivity.h"

#include "circuit/components/potentiometer.h"
#include "simulation/monte_carlo.h"
#include "simulation/sensitivity.h"
#include "spice/spice_text.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <string_view>

namespace Core {

namespace {

/**
 * @brief   Largest magnitude sensitivity of an element anywhere in the sweep, in decibels per percent.
 */
double GetPeakEffect(const ACElementFigures &figures) {
    double peak = 0.0;
    for (const std::optional<double> &decibels : figures.MagnitudeDecibelsPerPercent) {
        peak = std::max(peak, std::abs(decibels.value_or(0.0)));
    }
    return peak;
}

ACPartSensitivity MakePart(const Component &part, const ACElementFigures &figures) {
    return {.Name = part.GetName(),
            .Type = part.GetType(),
            .Element = {},
            .Unit = part.GetUnit(),
            .Value = figures.Value,
            .MagnitudeDecibelsPerPercent = figures.MagnitudeDecibelsPerPercent,
            .PhaseDegreesPerPercent = figures.PhaseDegreesPerPercent,
            .TolerancePercent = IsVaried(part) ? part.GetTolerance() : std::nullopt};
}

std::optional<double> AddOptionalAt(const std::optional<double> &sum,
                                    const std::vector<std::optional<double>> &values,
                                    const std::size_t index) {
    if (!sum.has_value() || index >= values.size()) {
        return std::nullopt;
    }
    const std::optional<double> &value = values[index];
    if (!value.has_value()) {
        return std::nullopt;
    }
    return *sum + *value;
}

/**
 * @brief   All track halves scale together with the total resistance, so their changes per 1 % add up, at the
 *          frequencies where every branch has a figure.
 */
std::optional<ACPartSensitivity> MakePotentiometerPart(const Component &part, const ACElementFiguresByName &elements) {
    const std::string name = ToLower(part.GetName());
    std::vector<const ACElementFigures *> branches;
    for (const PotentiometerBranch &branch : GetPotentiometerBranches(part.GetType())) {
        const auto found = elements.find(std::format("r-{}{}", name, branch.Suffix));
        if (found == elements.end()) {
            return std::nullopt;
        }
        branches.push_back(&found->second);
    }
    const std::size_t count = branches.front()->MagnitudeDecibelsPerPercent.size();
    std::vector<std::optional<double>> mag_sum(count, 0.0);
    std::vector<std::optional<double>> phase_sum(count, 0.0);
    for (std::size_t index = 0; index < count; ++index) {
        for (const ACElementFigures *const figures : branches) {
            mag_sum[index] = AddOptionalAt(mag_sum[index], figures->MagnitudeDecibelsPerPercent, index);
            phase_sum[index] = AddOptionalAt(phase_sum[index], figures->PhaseDegreesPerPercent, index);
        }
    }
    return MakePart(part,
                    {.Value = part.GetValue(),
                     .MagnitudeDecibelsPerPercent = std::move(mag_sum),
                     .PhaseDegreesPerPercent = std::move(phase_sum)});
}

const char *InnerUnit(const char type_letter) {
    switch (type_letter) {
    case 'r':
        return "Ohm";
    case 'c':
        return "F";
    case 'l':
        return "H";
    default:
        return "";
    }
}

/**
 * @brief   Whether an element name is a resistor, capacitor or inductor the user placed in the block, rather than an
 *          element imcsim wrote for a part inside it, such as the macromodel of an op-amp ("x-u1") or the halves of a
 *          potentiometer ("r-rv1a"), whose names carry a dash.
 */
bool IsPlacedInside(const std::string &element_name, const std::string &instance) {
    const std::string prefix = instance + ".";
    if (!element_name.starts_with(prefix) || element_name.contains('-')) {
        return false;
    }
    const std::string_view path = std::string_view(element_name).substr(prefix.size());
    const std::size_t last_dot = path.rfind('.');
    const std::string_view leaf = last_dot == std::string_view::npos ? path : path.substr(last_dot + 1);
    return !leaf.empty() && std::string_view("rcl").find(leaf.front()) != std::string_view::npos;
}

/**
 * @brief   The element inside the block that moves the response most, or none when the block holds no resistor,
 *          capacitor or inductor.
 */
std::optional<ACPartSensitivity> MakeBlockPart(const Component &part, const ACElementFiguresByName &elements) {
    const std::string instance = ToLower(part.GetName());
    const ACElementFiguresByName::value_type *largest = nullptr;
    for (const auto &entry : elements) {
        if (!IsPlacedInside(entry.first, instance)) {
            continue;
        }
        if (largest == nullptr || GetPeakEffect(entry.second) > GetPeakEffect(largest->second)) {
            largest = &entry;
        }
    }
    if (largest == nullptr) {
        return std::nullopt;
    }
    ACPartSensitivity result = MakePart(part, largest->second);
    result.Element = ToUpper(largest->first.substr(instance.size() + 1));
    const std::size_t last_dot = result.Element.rfind('.');
    const char type_letter = static_cast<char>(
        std::tolower(static_cast<unsigned char>(result.Element[last_dot == std::string::npos ? 0 : last_dot + 1])));
    result.Unit = InnerUnit(type_letter);
    return result;
}

std::optional<ACPartSensitivity> MakePartSensitivity(const Component &part, const ACElementFiguresByName &elements) {
    const ComponentType type = part.GetType();
    if (type == ComponentType::SUBCIRCUIT) {
        return MakeBlockPart(part, elements);
    }
    if (IsPotentiometer(type)) {
        return MakePotentiometerPart(part, elements);
    }
    if (!HasSensitivity(type)) {
        return std::nullopt;
    }
    const auto found = elements.find(ToLower(part.GetName()));
    if (found == elements.end()) {
        return std::nullopt;
    }
    return MakePart(part, found->second);
}

} // namespace

/**
 * @brief   Works out the AC sensitivity of each part from the figures of the elements.
 * @param[in] circuit   Circuit that was simulated.
 * @param[in] header    The result without its parts: output node, input source, frequencies, output and warnings.
 * @param[in] elements  The figures of every element by lower case name.
 * @return  The header with the parts that have a value, in circuit order: a potentiometer as the sum of its halves and
 *          a block by its element with the largest peak effect. A part the elements do not mention is left out.
 */
ACSensitivity BuildACSensitivity(const Circuit &circuit, ACSensitivity header, const ACElementFiguresByName &elements) {
    header.Parts.clear();
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (std::optional<ACPartSensitivity> part = MakePartSensitivity(*entry.Part, elements)) {
            header.Parts.push_back(std::move(*part));
        }
    }
    return header;
}

} // namespace Core
