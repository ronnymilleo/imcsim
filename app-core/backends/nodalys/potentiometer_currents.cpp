/**
 * @file    potentiometer_currents.cpp
 * @brief   Synthesizes dual-gang potentiometer terminal currents from their lowered track resistor branches.
 */

#include "backends/nodalys/potentiometer_currents.h"

#include "circuit/components/potentiometer.h"
#include <algorithm>
#include <array>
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

struct GangLabels {
    std::string_view FirstEnd;
    std::string_view SecondEnd;
    std::string_view Wiper;
    std::string_view FirstSuffix;
    std::string_view SecondSuffix;
};

constexpr auto DUAL_POTENTIOMETER_GANGS = std::to_array<GangLabels>({
    {.FirstEnd = "A1", .SecondEnd = "A2", .Wiper = "W1", .FirstSuffix = "1a", .SecondSuffix = "1b"},
    {.FirstEnd = "B1", .SecondEnd = "B2", .Wiper = "W2", .FirstSuffix = "2a", .SecondSuffix = "2b"},
});

std::complex<double> ToPhasor(const double magnitude_db, const double phase_degrees) {
    const double magnitude = std::pow(10.0, magnitude_db / 20.0);
    const double angle_radians = phase_degrees * std::numbers::pi / 180.0;
    return std::polar(magnitude, angle_radians);
}

void AppendGangOpCurrents(std::vector<ComponentCurrent> &currents,
                          const std::string_view part_name,
                          const GangLabels &gang) {
    const std::string name_a = std::format("R-{}{}", part_name, gang.FirstSuffix);
    const std::string name_b = std::format("R-{}{}", part_name, gang.SecondSuffix);
    const auto branch_a = std::ranges::find(currents, name_a, &ComponentCurrent::Name);
    const auto branch_b = std::ranges::find(currents, name_b, &ComponentCurrent::Name);
    if (branch_a == currents.end() || branch_b == currents.end()) {
        return;
    }
    const double current_a = branch_a->Current;
    const double current_b = branch_b->Current;
    currents.push_back({std::format("{}.{}", part_name, gang.FirstEnd), current_a});
    currents.push_back({std::format("{}.{}", part_name, gang.SecondEnd), -current_b});
    currents.push_back({std::format("{}.{}", part_name, gang.Wiper), current_b - current_a});
}

void AppendGangTraceCurrents(std::vector<ComponentTrace> &currents,
                             const std::string_view part_name,
                             const GangLabels &gang) {
    const std::string name_a = std::format("R-{}{}", part_name, gang.FirstSuffix);
    const std::string name_b = std::format("R-{}{}", part_name, gang.SecondSuffix);
    const auto branch_a = std::ranges::find(currents, name_a, &ComponentTrace::Name);
    const auto branch_b = std::ranges::find(currents, name_b, &ComponentTrace::Name);
    if (branch_a == currents.end() || branch_b == currents.end()
        || branch_a->Values.size() != branch_b->Values.size()) {
        return;
    }
    const std::size_t count = branch_a->Values.size();
    std::vector<double> first_end(count, 0.0);
    std::vector<double> second_end(count, 0.0);
    std::vector<double> wiper(count, 0.0);
    for (std::size_t index = 0; index < count; ++index) {
        const double current_a = branch_a->Values[index];
        const double current_b = branch_b->Values[index];
        first_end[index] = current_a;
        second_end[index] = -current_b;
        wiper[index] = current_b - current_a;
    }
    currents.push_back({std::format("{}.{}", part_name, gang.FirstEnd), std::move(first_end)});
    currents.push_back({std::format("{}.{}", part_name, gang.SecondEnd), std::move(second_end)});
    currents.push_back({std::format("{}.{}", part_name, gang.Wiper), std::move(wiper)});
}

void StorePhasor(std::vector<double> &magnitudes_db,
                 std::vector<double> &phases_deg,
                 const std::size_t index,
                 const std::complex<double> phasor) {
    magnitudes_db[index] = 20.0 * std::log10(std::max(std::abs(phasor), MIN_AC_MAGNITUDE));
    phases_deg[index] = std::arg(phasor) * 180.0 / std::numbers::pi;
}

void PushAcTerminal(std::vector<ComponentTrace> &magnitudes_db,
                    std::vector<ComponentTrace> &phases_deg,
                    const std::string_view part_name,
                    const std::string_view label,
                    std::vector<double> magnitudes,
                    std::vector<double> phases) {
    const std::string name = std::format("{}.{}", part_name, label);
    magnitudes_db.push_back({name, std::move(magnitudes)});
    phases_deg.push_back({name, std::move(phases)});
}

void AppendGangAcCurrents(std::vector<ComponentTrace> &magnitudes_db,
                          std::vector<ComponentTrace> &phases_deg,
                          const std::string_view part_name,
                          const GangLabels &gang) {
    const std::string name_a = std::format("R-{}{}", part_name, gang.FirstSuffix);
    const std::string name_b = std::format("R-{}{}", part_name, gang.SecondSuffix);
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
    std::vector<double> first_mag(count, 0.0), first_phase(count, 0.0);
    std::vector<double> second_mag(count, 0.0), second_phase(count, 0.0);
    std::vector<double> wiper_mag(count, 0.0), wiper_phase(count, 0.0);
    for (std::size_t index = 0; index < count; ++index) {
        const std::complex<double> phasor_a = ToPhasor(mag_a->Values[index], phase_a->Values[index]);
        const std::complex<double> phasor_b = ToPhasor(mag_b->Values[index], phase_b->Values[index]);
        StorePhasor(first_mag, first_phase, index, phasor_a);
        StorePhasor(second_mag, second_phase, index, -phasor_b);
        StorePhasor(wiper_mag, wiper_phase, index, phasor_b - phasor_a);
    }
    PushAcTerminal(magnitudes_db, phases_deg, part_name, gang.FirstEnd, std::move(first_mag), std::move(first_phase));
    PushAcTerminal(magnitudes_db,
                   phases_deg,
                   part_name,
                   gang.SecondEnd,
                   std::move(second_mag),
                   std::move(second_phase));
    PushAcTerminal(magnitudes_db, phases_deg, part_name, gang.Wiper, std::move(wiper_mag), std::move(wiper_phase));
}

template <typename AppendFn>
void ForEachDualPotentiometerGang(const Circuit &circuit, const AppendFn &append) {
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (!IsDualPotentiometer(entry.Part->GetType())) {
            continue;
        }
        const std::string &name = entry.Part->GetName();
        for (const GangLabels &gang : DUAL_POTENTIOMETER_GANGS) {
            append(name, gang);
        }
    }
}

} // namespace

/**
 * @brief   Appends dual-gang potentiometer terminal currents matching ngspice probe names to operating-point results.
 * @param[in]     circuit   Simulated circuit containing any dual-gang potentiometers.
 * @param[in,out] currents  Operating-point component currents to append synthesized entries to.
 */
void AddDualPotentiometerCurrents(const Circuit &circuit, std::vector<ComponentCurrent> &currents) {
    ForEachDualPotentiometerGang(circuit, [&currents](const std::string_view name, const GangLabels &gang) {
        AppendGangOpCurrents(currents, name, gang);
    });
}

/**
 * @brief   Appends dual-gang potentiometer terminal current traces to transient or DC sweep results.
 * @param[in]     circuit   Simulated circuit containing any dual-gang potentiometers.
 * @param[in,out] currents  Component current traces to append synthesized traces to.
 */
void AddDualPotentiometerCurrents(const Circuit &circuit, std::vector<ComponentTrace> &currents) {
    ForEachDualPotentiometerGang(circuit, [&currents](const std::string_view name, const GangLabels &gang) {
        AppendGangTraceCurrents(currents, name, gang);
    });
}

/**
 * @brief   Appends dual-gang potentiometer AC terminal current magnitude and phase traces.
 * @param[in]     circuit        Simulated circuit containing any dual-gang potentiometers.
 * @param[in,out] magnitudes_db  AC current magnitude traces in decibels relative to 1 A.
 * @param[in,out] phases_deg     AC current phase traces in degrees.
 */
void AddDualPotentiometerAcCurrents(const Circuit &circuit,
                                    std::vector<ComponentTrace> &magnitudes_db,
                                    std::vector<ComponentTrace> &phases_deg) {
    ForEachDualPotentiometerGang(circuit,
                                 [&magnitudes_db, &phases_deg](const std::string_view name, const GangLabels &gang) {
                                     AppendGangAcCurrents(magnitudes_db, phases_deg, name, gang);
                                 });
}

} // namespace Core
