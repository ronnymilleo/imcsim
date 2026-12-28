/**
 * @file    changeover_currents.cpp
 * @brief   Synthesizes SPDT, DPDT and 3PDT COM currents from their lowered throw resistor branches.
 */

#include "backends/nodalys/changeover_currents.h"

#include "circuit/components/changeover_switch.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <format>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>

namespace Core {

namespace {

/// Floor matching Nodalys and ngspice AC dB conversion so zero currents stay finite (-300 dB).
constexpr double MIN_AC_MAGNITUDE = 1e-15;

std::complex<double> ToPhasor(const double magnitude_db, const double phase_degrees) {
    const double magnitude = std::pow(10.0, magnitude_db / 20.0);
    const double angle_radians = phase_degrees * std::numbers::pi / 180.0;
    return std::polar(magnitude, angle_radians);
}

void AppendChangeoverOpCurrent(std::vector<ComponentCurrent> &currents,
                               const std::string_view part_name,
                               const std::string_view label,
                               const std::string_view suffix_a,
                               const std::string_view suffix_b) {
    const std::string name_a = std::format("R-{}{}", part_name, suffix_a);
    const std::string name_b = std::format("R-{}{}", part_name, suffix_b);
    const auto branch_a = std::ranges::find(currents, name_a, &ComponentCurrent::Name);
    const auto branch_b = std::ranges::find(currents, name_b, &ComponentCurrent::Name);
    if (branch_a == currents.end() || branch_b == currents.end()) {
        return;
    }
    currents.push_back({std::format("{}.{}", part_name, label), branch_a->Current + branch_b->Current});
}

void AppendChangeoverTraceCurrent(std::vector<ComponentTrace> &currents,
                                  const std::string_view part_name,
                                  const std::string_view label,
                                  const std::string_view suffix_a,
                                  const std::string_view suffix_b) {
    const std::string name_a = std::format("R-{}{}", part_name, suffix_a);
    const std::string name_b = std::format("R-{}{}", part_name, suffix_b);
    const auto branch_a = std::ranges::find(currents, name_a, &ComponentTrace::Name);
    const auto branch_b = std::ranges::find(currents, name_b, &ComponentTrace::Name);
    if (branch_a == currents.end() || branch_b == currents.end()
        || branch_a->Values.size() != branch_b->Values.size()) {
        return;
    }
    std::vector<double> summed(branch_a->Values.size(), 0.0);
    for (std::size_t index = 0; index < summed.size(); ++index) {
        summed[index] = branch_a->Values[index] + branch_b->Values[index];
    }
    currents.push_back({std::format("{}.{}", part_name, label), std::move(summed)});
}

void AppendChangeoverAcCurrent(std::vector<ComponentTrace> &magnitudes_db,
                               std::vector<ComponentTrace> &phases_deg,
                               const std::string_view part_name,
                               const std::string_view label,
                               const std::string_view suffix_a,
                               const std::string_view suffix_b) {
    const std::string name_a = std::format("R-{}{}", part_name, suffix_a);
    const std::string name_b = std::format("R-{}{}", part_name, suffix_b);
    const auto mag_a = std::ranges::find(magnitudes_db, name_a, &ComponentTrace::Name);
    const auto mag_b = std::ranges::find(magnitudes_db, name_b, &ComponentTrace::Name);
    const auto phase_a = std::ranges::find(phases_deg, name_a, &ComponentTrace::Name);
    const auto phase_b = std::ranges::find(phases_deg, name_b, &ComponentTrace::Name);
    if (mag_a == magnitudes_db.end() || mag_b == magnitudes_db.end() || phase_a == phases_deg.end()
        || phase_b == phases_deg.end()) {
        return;
    }
    const std::size_t count = mag_a->Values.size();
    if (mag_b->Values.size() != count || phase_a->Values.size() != count || phase_b->Values.size() != count) {
        return;
    }
    std::vector<double> summed_mag(count, 0.0);
    std::vector<double> summed_phase(count, 0.0);
    for (std::size_t index = 0; index < count; ++index) {
        const std::complex<double> total = ToPhasor(mag_a->Values[index], phase_a->Values[index])
                                         + ToPhasor(mag_b->Values[index], phase_b->Values[index]);
        summed_mag[index] = 20.0 * std::log10(std::max(std::abs(total), MIN_AC_MAGNITUDE));
        summed_phase[index] = std::arg(total) * 180.0 / std::numbers::pi;
    }
    const std::string com_name = std::format("{}.{}", part_name, label);
    magnitudes_db.push_back({com_name, std::move(summed_mag)});
    phases_deg.push_back({com_name, std::move(summed_phase)});
}

template <typename AppendFn>
void ForEachChangeoverPole(const Circuit &circuit, const AppendFn &append) {
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const ComponentType type = entry.Part->GetType();
        if (!IsChangeoverSwitch(type)) {
            continue;
        }
        const std::string &name = entry.Part->GetName();
        if (type == ComponentType::SPDT) {
            append(name, "COM", "a", "b");
        } else {
            append(name, "COM1", "1a", "1b");
            append(name, "COM2", "2a", "2b");
            if (type == ComponentType::TPDT) {
                append(name, "COM3", "3a", "3b");
            }
        }
    }
}

} // namespace

/**
 * @brief   Appends SPDT/DPDT/3PDT `COM` currents matching ngspice probe names to operating-point currents.
 * @param[in]     circuit   Simulated circuit containing any changeover switches.
 * @param[in,out] currents  Operating-point component currents to append synthesized `COM` entries to.
 */
void AddChangeoverCurrents(const Circuit &circuit, std::vector<ComponentCurrent> &currents) {
    ForEachChangeoverPole(circuit,
                          [&currents](const std::string_view name,
                                      const std::string_view label,
                                      const std::string_view suffix_a,
                                      const std::string_view suffix_b) {
                              AppendChangeoverOpCurrent(currents, name, label, suffix_a, suffix_b);
                          });
}

/**
 * @brief   Appends SPDT/DPDT/3PDT `COM` current traces matching ngspice probe names to transient or DC sweep traces.
 * @param[in]     circuit   Simulated circuit containing any changeover switches.
 * @param[in,out] currents  Component current traces to append synthesized `COM` traces to.
 */
void AddChangeoverCurrents(const Circuit &circuit, std::vector<ComponentTrace> &currents) {
    ForEachChangeoverPole(circuit,
                          [&currents](const std::string_view name,
                                      const std::string_view label,
                                      const std::string_view suffix_a,
                                      const std::string_view suffix_b) {
                              AppendChangeoverTraceCurrent(currents, name, label, suffix_a, suffix_b);
                          });
}

/**
 * @brief   Appends SPDT/DPDT/3PDT `COM` AC current magnitude and phase traces by summing complex throw phasors.
 * @param[in]     circuit        Simulated circuit containing any changeover switches.
 * @param[in,out] magnitudes_db  AC current magnitude traces in decibels relative to 1 A.
 * @param[in,out] phases_deg     AC current phase traces in degrees.
 */
void AddChangeoverAcCurrents(const Circuit &circuit,
                             std::vector<ComponentTrace> &magnitudes_db,
                             std::vector<ComponentTrace> &phases_deg) {
    ForEachChangeoverPole(circuit,
                          [&magnitudes_db, &phases_deg](const std::string_view name,
                                                        const std::string_view label,
                                                        const std::string_view suffix_a,
                                                        const std::string_view suffix_b) {
                              AppendChangeoverAcCurrent(magnitudes_db, phases_deg, name, label, suffix_a, suffix_b);
                          });
}

} // namespace Core
