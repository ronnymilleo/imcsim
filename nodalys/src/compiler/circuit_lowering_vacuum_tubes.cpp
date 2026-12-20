/**
 * @file    circuit_lowering_vacuum_tubes.cpp
 * @brief   Lowers vacuum tube CircuitElementSpec variants into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/passive/passive_devices.h"
#include "devices/vacuum_tubes/pentode_device.h"
#include "devices/vacuum_tubes/triode_device.h"
#include <algorithm>
#include <array>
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

std::optional<std::string> CheckPentode(const PentodeSpec &spec) {
    const PentodeParameters &p = spec.Params;
    const std::array positive = {p.Mu, p.Kg1, p.Kg2, p.Kp};
    if (!std::ranges::all_of(positive, IsPositive) || !std::isfinite(p.Exponent) || p.Exponent <= 1.0) {
        return std::format("{}: pentode requires Mu, Kg1, Kg2, Kp > 0 and Ex > 1", spec.Name);
    }
    if (!IsNonNegative(p.Kvb) || !IsPositive(p.GridResistance)) {
        return std::format("{}: pentode requires Kvb >= 0 and Rgi > 0", spec.Name);
    }
    const std::array caps = {p.ControlGridPlateCapacitance,
                             p.ControlGridCathodeCapacitance,
                             p.PlateCathodeCapacitance,
                             p.ScreenGridCathodeCapacitance};
    if (!std::ranges::all_of(caps, IsNonNegative)) {
        return std::format("{}: pentode inter-electrode capacitances cannot be negative", spec.Name);
    }
    return std::nullopt;
}

std::optional<std::string> CheckTriode(const TriodeSpec &spec) {
    const TriodeParameters &p = spec.Params;
    const std::array positive = {p.Mu, p.Kg1, p.Kp};
    if (!std::ranges::all_of(positive, IsPositive) || !std::isfinite(p.Exponent) || p.Exponent <= 1.0) {
        return std::format("{}: triode requires Mu, Kg1, Kp > 0 and Ex > 1", spec.Name);
    }
    if (!IsNonNegative(p.Kvb) || !IsPositive(p.GridResistance)) {
        return std::format("{}: triode requires Kvb >= 0 and Rgi > 0", spec.Name);
    }
    const std::array caps = {p.GridPlateCapacitance, p.GridCathodeCapacitance, p.PlateCathodeCapacitance};
    if (!std::ranges::all_of(caps, IsNonNegative)) {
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

void RegisterPentodeReadouts(CircuitCompiler &compiler,
                             const std::string &name,
                             Device *pentode,
                             Device *cg1p,
                             Device *cg1k,
                             Device *cpk,
                             Device *cg2k) {
    std::vector<CurrentContribution> into_plate{{.Element = pentode, .Terminal = 0}};
    AddContribution(into_plate, cg1p, 1);
    AddContribution(into_plate, cpk, 0);

    std::vector<CurrentContribution> into_control_grid{{.Element = pentode, .Terminal = 1}};
    AddContribution(into_control_grid, cg1p, 0);
    AddContribution(into_control_grid, cg1k, 0);

    std::vector<CurrentContribution> into_screen_grid{{.Element = pentode, .Terminal = 2}};
    AddContribution(into_screen_grid, cg2k, 0);

    std::vector<CurrentContribution> into_cathode{{.Element = pentode, .Terminal = 3}};
    AddContribution(into_cathode, cg1k, 1);
    AddContribution(into_cathode, cpk, 1);
    AddContribution(into_cathode, cg2k, 1);

    compiler.AddCurrentReadout(name + ".P", std::move(into_plate));
    compiler.AddCurrentReadout(name + ".G1", std::move(into_control_grid));
    compiler.AddCurrentReadout(name + ".G2", std::move(into_screen_grid));
    compiler.AddCurrentReadout(name + ".K", std::move(into_cathode));
}

} // namespace

void CircuitCompiler::Lower(const PentodeSpec &spec) {
    if (const std::optional<std::string> problem = CheckPentode(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const PentodeParameters &p = spec.Params;
    const int plate = MapNode(spec.Plate);
    const int control_grid = MapNode(spec.ControlGrid);
    const int screen_grid = MapNode(spec.ScreenGrid);
    const int cathode = MapNode(spec.Cathode);

    Device *pentode = AddDevice(std::make_unique<PentodeDevice>(plate, control_grid, screen_grid, cathode, p));
    Device *cg1p = AddTubeCapacitance(*this, control_grid, plate, p.ControlGridPlateCapacitance);
    Device *cg1k = AddTubeCapacitance(*this, control_grid, cathode, p.ControlGridCathodeCapacitance);
    Device *cpk = AddTubeCapacitance(*this, plate, cathode, p.PlateCathodeCapacitance);
    Device *cg2k = AddTubeCapacitance(*this, screen_grid, cathode, p.ScreenGridCathodeCapacitance);

    RegisterElementAlias(spec.Name, pentode);
    RegisterPentodeReadouts(*this, spec.Name, pentode, cg1p, cg1k, cpk, cg2k);
    AddNoiseGroup(spec.Name, {pentode});
}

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
