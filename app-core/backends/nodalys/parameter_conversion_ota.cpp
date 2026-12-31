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
        .BiasPinDropTempco = parameters.BiasPinDropTempco,
        .InputCapacitance = parameters.InputCapacitance,
        .OutputCapacitance = parameters.OutputCapacitance,
        .DiodeBiasCurrent = parameters.DiodeBiasCurrent,
        .InputOffsetVoltage = parameters.InputOffsetVoltage,
        .InputBiasCurrent = parameters.InputBiasCurrent,
        .InputOffsetCurrent = parameters.InputOffsetCurrent,
        .NoiseDensityVPerSqrtHz = parameters.NoiseDensityVPerSqrtHz,
        .LinearizingDiodes = parameters.LinearizingDiodes,
    };
}

/**
 * @brief   Turns an OTA Darlington buffer's parameters into those Nodalys's AddOtaBuffer() takes, dropping ratings.
 * @param[in] parameters  Buffer NPN Gummel-Poon, area scale, and output current rating parameters.
 * @return  Equivalent Nodalys OTA buffer parameters.
 */
Nodalys::OtaBufferParameters ToNodalysOtaBufferParameters(const OtaBufferParameters &parameters) {
    return {
        .SaturationCurrent = parameters.SaturationCurrent,
        .ForwardBeta = parameters.ForwardBeta,
        .EarlyVoltage = parameters.EarlyVoltage,
        .ForwardKneeCurrent = parameters.ForwardKneeCurrent,
        .BaseResistance = parameters.BaseResistance,
        .CollectorResistance = parameters.CollectorResistance,
        .EmitterResistance = parameters.EmitterResistance,
        .EmitterCapacitance = parameters.EmitterCapacitance,
        .CollectorCapacitance = parameters.CollectorCapacitance,
        .TransitTime = parameters.TransitTime,
        .OutputAreaScale = parameters.OutputAreaScale,
    };
}

} // namespace Core
