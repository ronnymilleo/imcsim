/**
 * @file    circuit_lowering_ota.cpp
 * @brief   Lowers operational transconductance amplifier specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/audio/ota_device.h"
#include "devices/audio/ota_math.h"
#include "devices/passive/passive_devices.h"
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

struct OtaPinNodes {
    int InPos = -1;
    int InNeg = -1;
    int Iabc = -1;
    int Vdd = -1;
    int Vee = -1;
    int Out = -1;
};

struct OtaPinTerms {
    std::vector<CurrentContribution> InPos;
    std::vector<CurrentContribution> InNeg;
    std::vector<CurrentContribution> Iabc;
    std::vector<CurrentContribution> Vdd;
    std::vector<CurrentContribution> Vee;
    std::vector<CurrentContribution> Out;
};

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

std::optional<std::string> CheckOtaInputErrors(const OtaSpec &spec) {
    const OtaParameters &p = spec.Params;
    if (!std::isfinite(p.BiasPinDropTempco)) {
        return std::format("{}: OTA bias pin drop temperature coefficient must be finite", spec.Name);
    }
    const std::array finite_inputs = {p.InputOffsetVoltage, p.InputBiasCurrent, p.InputOffsetCurrent};
    if (!std::ranges::all_of(finite_inputs, [](const double value) { return std::isfinite(value); })) {
        return std::format("{}: OTA input offset voltage and input bias/offset currents must be finite", spec.Name);
    }
    if (!IsFiniteNonNegative(p.DiodeBiasCurrent) || p.DiodeBiasCurrent > OTA_MAX_DIODE_BIAS_CURRENT_AMPS) {
        return std::format("{}: OTA diode bias current must be finite and between 0 and 1 mA per diode", spec.Name);
    }
    if (p.DiodeBiasCurrent > 0.0 && p.LinearizingDiodes) {
        return std::format("{}: cannot combine legacy LinearizingDiodes approximation with explicit DiodeBiasCurrent",
                           spec.Name);
    }
    if (!IsFiniteNonNegative(p.NoiseDensityVPerSqrtHz)) {
        return std::format("{}: OTA input-referred noise density must be finite and non-negative", spec.Name);
    }
    return std::nullopt;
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
        p.InputCapacitance,
        p.OutputCapacitance,
    };
    if (!std::ranges::all_of(non_negative_fields, IsFiniteNonNegative)) {
        return std::format(
            "{}: OTA bias pin drop, headroom, supply current, and capacitances must be finite and non-negative",
            spec.Name);
    }
    return CheckOtaInputErrors(spec);
}

void AddOtaParasiticCapacitors(CircuitCompiler &compiler,
                               const OtaPinNodes &nodes,
                               const OtaParameters &params,
                               OtaPinTerms &terms) {
    if (params.InputCapacitance > 0.0) {
        compiler.MarkDynamic(nodes.InPos);
        compiler.MarkDynamic(nodes.InNeg);
        Device *c_in = compiler.AddDevice(
            std::make_unique<CapacitorDevice>(nodes.InPos, nodes.InNeg, params.InputCapacitance, 0.0, false));
        terms.InPos.push_back({.Element = c_in, .Terminal = 0});
        terms.InNeg.push_back({.Element = c_in, .Terminal = 1});
    }
    if (params.OutputCapacitance > 0.0) {
        compiler.MarkDynamic(nodes.Out);
        compiler.MarkDynamic(nodes.Vdd);
        compiler.MarkDynamic(nodes.Vee);
        const double half_c_out = 0.5 * params.OutputCapacitance;
        Device *c_out_pos =
            compiler.AddDevice(std::make_unique<CapacitorDevice>(nodes.Out, nodes.Vdd, half_c_out, 0.0, false));
        Device *c_out_neg =
            compiler.AddDevice(std::make_unique<CapacitorDevice>(nodes.Out, nodes.Vee, half_c_out, 0.0, false));
        terms.Out.push_back({.Element = c_out_pos, .Terminal = 0});
        terms.Out.push_back({.Element = c_out_neg, .Terminal = 0});
        terms.Vdd.push_back({.Element = c_out_pos, .Terminal = 1});
        terms.Vee.push_back({.Element = c_out_neg, .Terminal = 1});
    }
}

OtaPinTerms MakeOtaPinTerms(Device *ota) {
    return {
        .InPos = {{.Element = ota, .Terminal = 0}},
        .InNeg = {{.Element = ota, .Terminal = 1}},
        .Iabc = {{.Element = ota, .Terminal = 2}},
        .Vdd = {{.Element = ota, .Terminal = 3}},
        .Vee = {{.Element = ota, .Terminal = 4}},
        .Out = {{.Element = ota, .Terminal = 5}},
    };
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
    const OtaPinNodes nodes{
        .InPos = MapNode(spec.InPos),
        .InNeg = MapNode(spec.InNeg),
        .Iabc = MapNode(spec.Iabc),
        .Vdd = MapNode(spec.Vdd),
        .Vee = MapNode(spec.Vee),
        .Out = MapNode(spec.Out),
    };
    MarkDynamic(nodes.Out);

    Device *ota = AddDevice(std::make_unique<OtaDevice>(nodes.InPos,
                                                        nodes.InNeg,
                                                        nodes.Iabc,
                                                        nodes.Vdd,
                                                        nodes.Vee,
                                                        nodes.Out,
                                                        spec.Params));
    OtaPinTerms terms = MakeOtaPinTerms(ota);
    AddOtaParasiticCapacitors(*this, nodes, spec.Params, terms);

    RegisterElementAlias(spec.Name, ota);
    AddCurrentReadout(spec.Name + ".INP", std::move(terms.InPos));
    AddCurrentReadout(spec.Name + ".INN", std::move(terms.InNeg));
    AddCurrentReadout(spec.Name + ".IABC", std::move(terms.Iabc));
    AddCurrentReadout(spec.Name + ".VDD", std::move(terms.Vdd));
    AddCurrentReadout(spec.Name + ".VEE", std::move(terms.Vee));
    AddCurrentReadout(spec.Name + ".OUT", std::move(terms.Out));
    AddNoiseGroup(spec.Name, {ota});
}

} // namespace Nodalys
