/**
 * @file    circuit_lowering_bbd.cpp
 * @brief   Lowers bucket-brigade delay line (BBD) specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/bbd/bbd_device.h"
#include "devices/passive/passive_devices.h"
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

bool IsFinitePositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsFiniteNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

bool IsFiniteDouble(const double value) {
    return std::isfinite(value);
}

std::optional<std::string> CheckBbdClockParameters(const std::string &name, const BbdParameters &p) {
    if (p.StageCount <= 0) {
        return std::format("{}: BBD stage count must be positive", name);
    }
    const std::array clock_values = {p.MinClockHz, p.MaxClockHz};
    if (!std::ranges::all_of(clock_values, IsFinitePositive) || p.MaxClockHz < p.MinClockHz) {
        return std::format("{}: BBD clock range requires 0 < MinClockHz <= MaxClockHz", name);
    }
    const std::array control_values = {p.ControlMinVoltage, p.ControlMaxVoltage};
    if (!std::ranges::all_of(control_values, IsFiniteDouble) || p.ControlMaxVoltage <= p.ControlMinVoltage) {
        return std::format("{}: BBD control range requires ControlMaxVoltage > ControlMinVoltage", name);
    }
    if (!IsFiniteDouble(p.ClockThresholdVoltage) || !IsFiniteNonNegative(p.ClockHysteresisVoltage)) {
        return std::format("{}: BBD clock threshold must be finite and hysteresis must be non-negative", name);
    }
    return std::nullopt;
}

std::optional<std::string> CheckBbdElectricalParameters(const std::string &name, const BbdParameters &p) {
    if (!IsFiniteNonNegative(p.ChargeTransferLoss) || p.ChargeTransferLoss >= 1.0) {
        return std::format("{}: BBD charge transfer loss must lie in [0, 1)", name);
    }
    const std::array finite_values = {p.DcGain, p.BiasRatio};
    if (!std::ranges::all_of(finite_values, IsFiniteDouble) || !IsFinitePositive(p.HeadroomRatio)) {
        return std::format("{}: BBD gain and bias ratio must be finite and headroom ratio must be positive", name);
    }
    const std::array resistances = {p.InputResistance, p.OutputResistance};
    if (!std::ranges::all_of(resistances, IsFinitePositive)) {
        return std::format("{}: BBD input and output resistances must be positive", name);
    }
    const std::array non_negative = {
        p.InputCapacitance,
        p.SupplyCurrent,
        p.ClockFeedthroughVolts,
        p.NoiseDensityVPerSqrtHz,
    };
    if (!std::ranges::all_of(non_negative, IsFiniteNonNegative)) {
        return std::format("{}: BBD capacitance, supply current, feedthrough, and noise density must be non-negative",
                           name);
    }
    return std::nullopt;
}

std::optional<std::string> CheckBbd(const BbdSpec &spec) {
    if (const std::optional<std::string> clock_error = CheckBbdClockParameters(spec.Name, spec.Params)) {
        return clock_error;
    }
    return CheckBbdElectricalParameters(spec.Name, spec.Params);
}

} // namespace

void CircuitCompiler::Lower(const BbdSpec &spec) {
    if (const std::optional<std::string> problem = CheckBbd(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const BbdParameters &p = spec.Params;
    const int in_node = MapNode(spec.In);
    const int ctrl_node = MapNode(spec.Ctrl);
    const int vdd_node = MapNode(spec.Vdd);
    const int gnd_node = MapNode(spec.Gnd);
    const int out1_node = MapNode(spec.Out1);
    const int out2_node = MapNode(spec.Out2);

    MarkDynamic(in_node);
    MarkDynamic(out1_node);
    MarkDynamic(out2_node);

    Device *bbd =
        AddDevice(std::make_unique<BbdDevice>(in_node, ctrl_node, vdd_node, gnd_node, out1_node, out2_node, p));
    Device *c_in = nullptr;
    if (p.InputCapacitance > 0.0) {
        c_in = AddDevice(std::make_unique<CapacitorDevice>(in_node, gnd_node, p.InputCapacitance, 0.0, false));
    }

    RegisterElementAlias(spec.Name, bbd);

    std::vector<CurrentContribution> into_in{{.Element = bbd, .Terminal = 0}};
    std::vector<CurrentContribution> into_gnd{{.Element = bbd, .Terminal = 3}};
    if (c_in != nullptr) {
        into_in.push_back({.Element = c_in, .Terminal = 0});
        into_gnd.push_back({.Element = c_in, .Terminal = 1});
    }
    AddCurrentReadout(spec.Name + ".IN", std::move(into_in));
    AddCurrentReadout(spec.Name + ".CTRL", {{.Element = bbd, .Terminal = 1}});
    AddCurrentReadout(spec.Name + ".VDD", {{.Element = bbd, .Terminal = 2}});
    AddCurrentReadout(spec.Name + ".GND", std::move(into_gnd));
    AddCurrentReadout(spec.Name + ".OUT1", {{.Element = bbd, .Terminal = 4}});
    AddCurrentReadout(spec.Name + ".OUT2", {{.Element = bbd, .Terminal = 5}});
    AddNoiseGroup(spec.Name, {bbd});
}

} // namespace Nodalys
