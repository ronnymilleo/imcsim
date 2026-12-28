/**
 * @file    parameter_conversion_comparator.cpp
 * @brief   Turns comparator component parameters into the parameter struct Nodalys's native ComparatorDevice takes.
 */

#include "backends/nodalys/parameter_conversion.h"

namespace Core {

/**
 * @brief   Turns a comparator component's parameters into those Nodalys's native ComparatorDevice takes.
 * @param[in] parameters  Comparator output stage, gain, impedances, headrooms, hysteresis, delay, and supply current.
 * @return  Equivalent Nodalys comparator parameters.
 */
Nodalys::ComparatorParameters ToNodalysComparatorParameters(const ComparatorParameters &parameters) {
    const Nodalys::ComparatorOutputStage stage = parameters.OutputStage == ComparatorOutputStage::PUSH_PULL
                                                   ? Nodalys::ComparatorOutputStage::PUSH_PULL
                                                   : Nodalys::ComparatorOutputStage::OPEN_COLLECTOR;
    return {
        .OutputStage = stage,
        .OpenLoopGain = parameters.OpenLoopGain,
        .InputResistance = parameters.InputResistance,
        .SinkResistance = parameters.SinkResistance,
        .MaxSinkCurrent = parameters.MaxSinkCurrent,
        .PullUpLeakageResistance = parameters.PullUpLeakageResistance,
        .NegativeHeadroom = parameters.NegativeHeadroom,
        .PositiveHeadroom = parameters.PositiveHeadroom,
        .HysteresisVoltage = parameters.HysteresisVoltage,
        .PropagationDelaySeconds = parameters.PropagationDelaySeconds,
        .SupplyCurrent = parameters.SupplyCurrent,
    };
}

} // namespace Core
