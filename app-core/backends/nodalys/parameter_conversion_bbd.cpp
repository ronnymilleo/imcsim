/**
 * @file    parameter_conversion_bbd.cpp
 * @brief   Turns BBD component parameters into the parameter struct Nodalys's native BbdDevice takes.
 */

#include "backends/nodalys/parameter_conversion.h"

namespace Core {

namespace {

Nodalys::BbdClockMode ToNodalysClockMode(const BbdClockMode mode) {
    switch (mode) {
    case BbdClockMode::EXTERNAL_CLOCK:
        return Nodalys::BbdClockMode::EXTERNAL_CLOCK;
    case BbdClockMode::INTERNAL_VCO:
    default:
        return Nodalys::BbdClockMode::INTERNAL_VCO;
    }
}

} // namespace

/**
 * @brief   Turns a BBD component's parameters into those Nodalys's native BbdDevice takes.
 * @param[in] parameters  BBD timing, transfer, impedance and noise parameters.
 * @return  Equivalent Nodalys BBD parameters.
 */
Nodalys::BbdParameters ToNodalysBbdParameters(const BbdParameters &parameters) {
    return {
        .StageCount = parameters.StageCount,
        .ClockMode = ToNodalysClockMode(parameters.ClockMode),
        .MinClockHz = parameters.MinClockHz,
        .MaxClockHz = parameters.MaxClockHz,
        .ControlMinVoltage = parameters.ControlMinVoltage,
        .ControlMaxVoltage = parameters.ControlMaxVoltage,
        .ClockThresholdVoltage = parameters.ClockThresholdVoltage,
        .ClockHysteresisVoltage = parameters.ClockHysteresisVoltage,
        .ChargeTransferLoss = parameters.ChargeTransferLoss,
        .DcGain = parameters.DcGain,
        .BiasRatio = parameters.BiasRatio,
        .HeadroomRatio = parameters.HeadroomRatio,
        .InputResistance = parameters.InputResistance,
        .InputCapacitance = parameters.InputCapacitance,
        .OutputResistance = parameters.OutputResistance,
        .SupplyCurrent = parameters.SupplyCurrent,
        .ClockFeedthroughVolts = parameters.ClockFeedthroughVolts,
        .NoiseDensityVPerSqrtHz = parameters.NoiseDensityVPerSqrtHz,
    };
}

} // namespace Core
