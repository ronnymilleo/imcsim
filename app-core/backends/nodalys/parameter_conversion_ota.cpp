/**
 * @file    parameter_conversion_ota.cpp
 * @brief   Turns OTA component parameters into the parameter struct Nodalys's native OtaDevice takes.
 */

#include "backends/nodalys/parameter_conversion.h"

namespace Core {

/**
 * @brief   Turns an OTA component's parameters into those Nodalys's native OtaDevice takes.
 * @param[in] parameters  OTA transconductance, bias pin, impedance, headroom, supply current, and linearizing-diode
 *                        parameters.
 * @return  Equivalent Nodalys OTA parameters.
 */
Nodalys::OtaParameters ToNodalysOtaParameters(const OtaParameters &parameters) {
    return {
        .TransconductancePerAmp = parameters.TransconductancePerAmp,
        .BiasPinDrop = parameters.BiasPinDrop,
        .BiasPinResistance = parameters.BiasPinResistance,
        .MaxBiasCurrent = parameters.MaxBiasCurrent,
        .InputResistance = parameters.InputResistance,
        .OutputResistance = parameters.OutputResistance,
        .Headroom = parameters.Headroom,
        .SupplyCurrent = parameters.SupplyCurrent,
        .LinearizingDiodes = parameters.LinearizingDiodes,
    };
}

} // namespace Core
