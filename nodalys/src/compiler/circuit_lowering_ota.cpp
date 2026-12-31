/**
 * @file    circuit_lowering_ota.cpp
 * @brief   Lowers operational transconductance amplifier specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/audio/ota_device.h"
#include "devices/semiconductors/bjt_device.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <optional>
#include <string>

namespace Nodalys {

namespace {

bool IsFinitePositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsFiniteNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

std::optional<std::string> CheckOtaBuffer(const OtaBufferSpec &spec) {
    const OtaBufferParameters &p = spec.Params;
    const std::array positive_fields = {
        p.SaturationCurrent,
        p.ForwardBeta,
        p.OutputAreaScale,
    };
    if (!std::ranges::all_of(positive_fields, IsFinitePositive)) {
        return std::format("{}: OTA buffer saturation current, forward beta, and area scale must be finite and "
                           "positive",
                           spec.Name);
    }
    const std::array non_negative_fields = {
        p.EarlyVoltage,
        p.ForwardKneeCurrent,
        p.BaseResistance,
        p.CollectorResistance,
        p.EmitterResistance,
        p.EmitterCapacitance,
        p.CollectorCapacitance,
        p.TransitTime,
    };
    if (!std::ranges::all_of(non_negative_fields, IsFiniteNonNegative)) {
        return std::format(
            "{}: OTA buffer Early voltage, knee current, resistances, capacitances, and transit time must be finite "
            "and non-negative",
            spec.Name);
    }
    return std::nullopt;
}

BjtParameters BuildDarlingtonBjtParams(const OtaBufferParameters &p, const double area) {
    return {
        .SaturationCurrent = p.SaturationCurrent * area,
        .ForwardBeta = p.ForwardBeta,
        .ReverseBeta = 1.0,
        .EarlyVoltage = p.EarlyVoltage,
        .ForwardKneeCurrent = p.ForwardKneeCurrent * area,
        .BaseResistance = p.BaseResistance / area,
        .CollectorResistance = p.CollectorResistance / area,
        .EmitterResistance = p.EmitterResistance / area,
        .EmitterCapacitance = p.EmitterCapacitance * area,
        .CollectorCapacitance = p.CollectorCapacitance * area,
        .TransitTime = p.TransitTime,
    };
}

Device *AddDarlingtonBjt(CircuitCompiler &compiler,
                         const int collector,
                         const int base,
                         const int emitter,
                         const BjtParameters &params) {
    const int int_c = (params.CollectorResistance > 0.0) ? compiler.AllocateInternalNode() : -1;
    const int int_b = (params.BaseResistance > 0.0) ? compiler.AllocateInternalNode() : -1;
    const int int_e = (params.EmitterResistance > 0.0) ? compiler.AllocateInternalNode() : -1;
    if (params.TransitTime > 0.0 || params.EmitterCapacitance > 0.0 || params.CollectorCapacitance > 0.0) {
        compiler.MarkDynamic(int_c >= 0 ? int_c : collector);
        compiler.MarkDynamic(int_b >= 0 ? int_b : base);
        compiler.MarkDynamic(int_e >= 0 ? int_e : emitter);
    }
    return compiler.AddDevice(
        std::make_unique<BjtDevice>(collector, base, emitter, int_c, int_b, int_e, params, false));
}

std::optional<std::string> CheckOta(const OtaSpec &spec) {
    const OtaParameters &p = spec.Params;
    const std::array positive_fields = {
        p.TransconductancePerAmp,
        p.BiasPinResistance,
        p.MaxBiasCurrent,
        p.InputResistance,
        p.OutputResistance,
    };
    if (!std::ranges::all_of(positive_fields, IsFinitePositive)) {
        return std::format(
            "{}: OTA transconductance factor, max bias current, and resistances must be finite and positive",
            spec.Name);
    }
    const std::array non_negative_fields = {
        p.BiasPinDrop,
        p.Headroom,
        p.SupplyCurrent,
    };
    if (!std::ranges::all_of(non_negative_fields, IsFiniteNonNegative)) {
        return std::format("{}: OTA bias pin drop, headroom, and supply current must be finite and non-negative",
                           spec.Name);
    }
    if (!std::isfinite(p.BiasPinDropTempco)) {
        return std::format("{}: OTA bias pin drop temperature coefficient must be finite", spec.Name);
    }
    return std::nullopt;
}

} // namespace

void CircuitCompiler::Lower(const OtaBufferSpec &spec) {
    if (const std::optional<std::string> problem = CheckOtaBuffer(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const int in = MapNode(spec.In);
    const int vdd = MapNode(spec.Vdd);
    const int out = MapNode(spec.Out);
    const int mid = AllocateInternalNode();

    const BjtParameters q1_params = BuildDarlingtonBjtParams(spec.Params, 1.0);
    const BjtParameters q2_params = BuildDarlingtonBjtParams(spec.Params, spec.Params.OutputAreaScale);
    Device *q1 = AddDarlingtonBjt(*this, vdd, in, mid, q1_params);
    Device *q2 = AddDarlingtonBjt(*this, vdd, mid, out, q2_params);

    RegisterElementAlias(spec.Name, q2);
    AddCurrentReadout(spec.Name + ".IN", {{.Element = q1, .Terminal = 1}});
    AddCurrentReadout(spec.Name + ".VDD", {{.Element = q1, .Terminal = 0}, {.Element = q2, .Terminal = 0}});
    AddCurrentReadout(spec.Name + ".OUT", {{.Element = q2, .Terminal = 2}});
    AddNoiseGroup(spec.Name, {q1, q2});
}

void CircuitCompiler::Lower(const OtaSpec &spec) {
    if (const std::optional<std::string> problem = CheckOta(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const int in_pos = MapNode(spec.InPos);
    const int in_neg = MapNode(spec.InNeg);
    const int i_abc = MapNode(spec.Iabc);
    const int vdd = MapNode(spec.Vdd);
    const int vee = MapNode(spec.Vee);
    const int out = MapNode(spec.Out);

    MarkDynamic(out);

    Device *ota = AddDevice(std::make_unique<OtaDevice>(in_pos, in_neg, i_abc, vdd, vee, out, spec.Params));
    RegisterElementAlias(spec.Name, ota);
    AddCurrentReadout(spec.Name + ".INP", {{.Element = ota, .Terminal = 0}});
    AddCurrentReadout(spec.Name + ".INN", {{.Element = ota, .Terminal = 1}});
    AddCurrentReadout(spec.Name + ".IABC", {{.Element = ota, .Terminal = 2}});
    AddCurrentReadout(spec.Name + ".VDD", {{.Element = ota, .Terminal = 3}});
    AddCurrentReadout(spec.Name + ".VEE", {{.Element = ota, .Terminal = 4}});
    AddCurrentReadout(spec.Name + ".OUT", {{.Element = ota, .Terminal = 5}});
}

} // namespace Nodalys
