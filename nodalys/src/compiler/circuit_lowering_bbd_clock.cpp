/**
 * @file    circuit_lowering_bbd_clock.cpp
 * @brief   Lowers two-phase BBD clock driver specifications into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/bbd/bbd_clock_driver_device.h"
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

bool IsFiniteDouble(const double value) {
    return std::isfinite(value);
}

std::optional<std::string> CheckClockDriverRanges(const std::string &name, const BbdClockDriverParameters &p) {
    const bool has_valid_mode =
        p.OutputMode == BbdClockOutputMode::FAST_CV || p.OutputMode == BbdClockOutputMode::TWO_PHASE_CLOCK;
    if (!has_valid_mode) {
        return std::format("{}: BBD clock driver output mode is not recognized", name);
    }
    const std::array clock_values = {p.MinClockHz, p.MaxClockHz};
    if (!std::ranges::all_of(clock_values, IsFinitePositive) || p.MaxClockHz < p.MinClockHz) {
        return std::format("{}: BBD clock driver requires 0 < MinClockHz <= MaxClockHz", name);
    }
    const std::array mod_values = {p.ModMinVoltage, p.ModMaxVoltage};
    if (!std::ranges::all_of(mod_values, IsFiniteDouble) || p.ModMaxVoltage <= p.ModMinVoltage) {
        return std::format("{}: BBD clock driver requires ModMaxVoltage > ModMinVoltage", name);
    }
    const std::array cv_values = {p.CvOutMinVoltage, p.CvOutMaxVoltage};
    if (!std::ranges::all_of(cv_values, IsFiniteDouble) || p.CvOutMaxVoltage < p.CvOutMinVoltage) {
        return std::format("{}: BBD clock driver requires CvOutMaxVoltage >= CvOutMinVoltage", name);
    }
    return std::nullopt;
}

std::optional<std::string> CheckClockDriverElectrical(const std::string &name, const BbdClockDriverParameters &p) {
    if (!IsFinitePositive(p.VggRatio) || p.VggRatio > 1.0) {
        return std::format("{}: BBD clock driver VggRatio must lie in (0, 1]", name);
    }
    const bool has_valid_thresholds = IsFiniteDouble(p.OscLowThresholdRatio) && IsFiniteDouble(p.OscHighThresholdRatio)
                                   && p.OscLowThresholdRatio > 0.0 && p.OscLowThresholdRatio < p.OscHighThresholdRatio
                                   && p.OscHighThresholdRatio < 1.0;
    if (!has_valid_thresholds) {
        return std::format("{}: BBD clock driver requires 0 < OscLowThresholdRatio < OscHighThresholdRatio < 1", name);
    }
    const std::array resistances = {p.OscDriveResistance, p.OutputResistance};
    if (!std::ranges::all_of(resistances, IsFinitePositive)) {
        return std::format("{}: BBD clock driver drive and output resistances must be positive", name);
    }
    if (!IsFiniteNonNegative(p.SupplyCurrent)) {
        return std::format("{}: BBD clock driver supply current must be non-negative", name);
    }
    return std::nullopt;
}

std::optional<std::string> CheckBbdClockDriver(const BbdClockDriverSpec &spec) {
    if (const std::optional<std::string> range_error = CheckClockDriverRanges(spec.Name, spec.Params)) {
        return range_error;
    }
    return CheckClockDriverElectrical(spec.Name, spec.Params);
}

} // namespace

void CircuitCompiler::Lower(const BbdClockDriverSpec &spec) {
    if (const std::optional<std::string> problem = CheckBbdClockDriver(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    const int osc_node = MapNode(spec.Osc);
    const int mod_node = MapNode(spec.Mod);
    const int vdd_node = MapNode(spec.Vdd);
    const int gnd_node = MapNode(spec.Gnd);
    const int cp1_node = MapNode(spec.Cp1);
    const int cp2_node = MapNode(spec.Cp2);
    const int vgg_node = MapNode(spec.Vgg);

    if (spec.Params.OutputMode == BbdClockOutputMode::TWO_PHASE_CLOCK) {
        MarkDynamic(osc_node);
    }
    MarkDynamic(cp1_node);
    MarkDynamic(cp2_node);

    Device *driver = AddDevice(std::make_unique<BbdClockDriverDevice>(osc_node,
                                                                      mod_node,
                                                                      vdd_node,
                                                                      gnd_node,
                                                                      cp1_node,
                                                                      cp2_node,
                                                                      vgg_node,
                                                                      spec.Params));
    RegisterElementAlias(spec.Name, driver);
    AddCurrentReadout(spec.Name + ".OSC", {{.Element = driver, .Terminal = 0}});
    AddCurrentReadout(spec.Name + ".MOD", {{.Element = driver, .Terminal = 1}});
    AddCurrentReadout(spec.Name + ".VDD", {{.Element = driver, .Terminal = 2}});
    AddCurrentReadout(spec.Name + ".GND", {{.Element = driver, .Terminal = 3}});
    AddCurrentReadout(spec.Name + ".CP1", {{.Element = driver, .Terminal = 4}});
    AddCurrentReadout(spec.Name + ".CP2", {{.Element = driver, .Terminal = 5}});
    AddCurrentReadout(spec.Name + ".VGG", {{.Element = driver, .Terminal = 6}});
}

} // namespace Nodalys
