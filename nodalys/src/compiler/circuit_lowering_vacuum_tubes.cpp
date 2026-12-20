/**
 * @file    circuit_lowering_vacuum_tubes.cpp
 * @brief   Lowers vacuum tube CircuitElementSpec variants into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/passive/passive_devices.h"
#include "devices/vacuum_tubes/triode_device.h"
#include <cmath>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

bool IsPositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

std::optional<std::string> CheckTriode(const TriodeSpec &spec) {
    const TriodeParameters &p = spec.Params;
    if (!IsPositive(p.Mu) || !IsPositive(p.Kg1) || !IsPositive(p.Kp) || !std::isfinite(p.Exponent)
        || p.Exponent <= 1.0) {
        return std::format("{}: triode requires Mu, Kg1, Kp > 0 and Ex > 1", spec.Name);
    }
    if (!IsNonNegative(p.Kvb) || !IsPositive(p.GridResistance)) {
        return std::format("{}: triode requires Kvb >= 0 and Rgi > 0", spec.Name);
    }
    if (!IsNonNegative(p.GridPlateCapacitance) || !IsNonNegative(p.GridCathodeCapacitance)
        || !IsNonNegative(p.PlateCathodeCapacitance)) {
        return std::format("{}: triode inter-electrode capacitances cannot be negative", spec.Name);
    }
    return std::nullopt;
}

Device *AddTubeCapacitance(CircuitCompiler &compiler, const int node_a, const int node_b, const double capacitance) {
    if (capacitance <= 0.0) {
        return nullptr;
    }
    compiler.MarkDynamic(node_a);
    compiler.MarkDynamic(node_b);
    return compiler.AddDevice(std::make_unique<CapacitorDevice>(node_a, node_b, capacitance, 0.0, false));
}

void AddContribution(std::vector<CurrentContribution> &readout, Device *device, const int terminal) {
    if (device != nullptr) {
        readout.push_back({.Element = device, .Terminal = terminal});
    }
}

} // namespace

void CircuitCompiler::Lower(const TriodeSpec &spec) {
    if (const std::optional<std::string> problem = CheckTriode(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const TriodeParameters &p = spec.Params;
    const int plate = MapNode(spec.Plate);
    const int grid = MapNode(spec.Grid);
    const int cathode = MapNode(spec.Cathode);

    Device *triode = AddDevice(std::make_unique<TriodeDevice>(plate, grid, cathode, p));
    Device *cgp = AddTubeCapacitance(*this, grid, plate, p.GridPlateCapacitance);
    Device *cgk = AddTubeCapacitance(*this, grid, cathode, p.GridCathodeCapacitance);
    Device *cpk = AddTubeCapacitance(*this, plate, cathode, p.PlateCathodeCapacitance);

    RegisterElementAlias(spec.Name, triode);

    std::vector<CurrentContribution> into_plate{{.Element = triode, .Terminal = 0}};
    AddContribution(into_plate, cgp, 1);
    AddContribution(into_plate, cpk, 0);

    std::vector<CurrentContribution> into_grid{{.Element = triode, .Terminal = 1}};
    AddContribution(into_grid, cgp, 0);
    AddContribution(into_grid, cgk, 0);

    std::vector<CurrentContribution> into_cathode{{.Element = triode, .Terminal = 2}};
    AddContribution(into_cathode, cgk, 1);
    AddContribution(into_cathode, cpk, 1);

    AddCurrentReadout(spec.Name + ".P", std::move(into_plate));
    AddCurrentReadout(spec.Name + ".G", std::move(into_grid));
    AddCurrentReadout(spec.Name + ".K", std::move(into_cathode));
    AddNoiseGroup(spec.Name, {triode});
}

} // namespace Nodalys
