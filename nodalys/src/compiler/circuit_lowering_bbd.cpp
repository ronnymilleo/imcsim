/**
 * @file    circuit_lowering_bbd.cpp
 * @brief   Lowers bucket-brigade delay line (BBD) specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/bbd/bbd_device.h"
#include "devices/passive/passive_devices.h"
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

std::optional<std::string> CheckBbd(const BbdSpec &spec) {
    const BbdParameters &p = spec.Params;
    if (p.StageCount <= 0) {
        return std::format("{}: BBD stage count must be positive", spec.Name);
    }
    if (!IsFinitePositive(p.MinClockHz) || !std::isfinite(p.MaxClockHz) || p.MaxClockHz < p.MinClockHz) {
        return std::format("{}: BBD clock range requires 0 < MinClockHz <= MaxClockHz", spec.Name);
    }
    if (!std::isfinite(p.ControlMinVoltage) || !std::isfinite(p.ControlMaxVoltage)
        || p.ControlMaxVoltage <= p.ControlMinVoltage) {
        return std::format("{}: BBD control range requires ControlMaxVoltage > ControlMinVoltage", spec.Name);
    }
    if (!std::isfinite(p.ClockThresholdVoltage) || !IsFiniteNonNegative(p.ClockHysteresisVoltage)) {
        return std::format("{}: BBD clock threshold must be finite and hysteresis must be non-negative", spec.Name);
    }
    if (!IsFiniteNonNegative(p.ChargeTransferLoss) || p.ChargeTransferLoss >= 1.0) {
        return std::format("{}: BBD charge transfer loss must lie in [0, 1)", spec.Name);
    }
    if (!std::isfinite(p.DcGain) || !std::isfinite(p.BiasRatio) || !IsFinitePositive(p.HeadroomRatio)) {
        return std::format("{}: BBD gain and bias ratio must be finite and headroom ratio must be positive", spec.Name);
    }
    if (!IsFinitePositive(p.InputResistance) || !IsFinitePositive(p.OutputResistance)) {
        return std::format("{}: BBD input and output resistances must be positive", spec.Name);
    }
    if (!IsFiniteNonNegative(p.InputCapacitance) || !IsFiniteNonNegative(p.SupplyCurrent)
        || !IsFiniteNonNegative(p.ClockFeedthroughVolts) || !IsFiniteNonNegative(p.NoiseDensityVPerSqrtHz)) {
        return std::format("{}: BBD capacitance, supply current, feedthrough, and noise density must be non-negative",
                           spec.Name);
    }
    return std::nullopt;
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
