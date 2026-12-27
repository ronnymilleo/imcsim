/**
 * @file    parameter_conversion_compander.cpp
 * @brief   Turns compander component parameters into the parameter struct Nodalys's native CompanderDevice takes.
 */

#include "backends/nodalys/parameter_conversion.h"

namespace Core {

namespace {

Nodalys::CompanderMode ToNodalysCompanderMode(const CompanderMode mode) {
    switch (mode) {
    case CompanderMode::EXPANDER:
        return Nodalys::CompanderMode::EXPANDER;
    case CompanderMode::COMPRESSOR:
    default:
        return Nodalys::CompanderMode::COMPRESSOR;
    }
}

} // namespace

/**
 * @brief   Turns a compander component's parameters into those Nodalys's native CompanderDevice takes.
 * @param[in] parameters  Compander mode, reference voltage, gain floor, impedances, bias ratio, headroom, and supply
 *                        current.
 * @return  Equivalent Nodalys compander parameters.
 */
Nodalys::CompanderParameters ToNodalysCompanderParameters(const CompanderParameters &parameters) {
    return {
        .Mode = ToNodalysCompanderMode(parameters.Mode),
        .ReferenceVoltage = parameters.ReferenceVoltage,
        .MaxGain = parameters.MaxGain,
        .RectifierResistance = parameters.RectifierResistance,
        .InputResistance = parameters.InputResistance,
        .OutputResistance = parameters.OutputResistance,
        .BiasRatio = parameters.BiasRatio,
        .Headroom = parameters.Headroom,
        .SupplyCurrent = parameters.SupplyCurrent,
    };
}

} // namespace Core
