/**
 * @file    circuit_lowering_ota.cpp
 * @brief   Lowers operational transconductance amplifier specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/audio/ota_device.h"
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
    return std::nullopt;
}

} // namespace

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
