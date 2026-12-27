/**
 * @file    parameter_conversion_power.cpp
 * @brief   Turns power-management component parameters into the parameter structs Nodalys devices take.
 */

#include "backends/nodalys/parameter_conversion.h"

namespace Core {

/**
 * @brief   Turns a linear regulator component's parameters into those Nodalys's LinearRegulatorDevice takes.
 * @param[in] parameters  Regulated voltage, dropout, output resistance, current limit, Iq, PSRR and ADJ flag.
 * @return  Equivalent Nodalys linear regulator parameters.
 */
Nodalys::LinearRegulatorParameters ToNodalysLinearRegulatorParameters(const LinearRegulatorParameters &parameters) {
    return {
        .RegulatedVoltage = parameters.RegulatedVoltage,
        .DropoutVoltage = parameters.DropoutVoltage,
        .OutputResistance = parameters.OutputResistance,
        .CurrentLimit = parameters.CurrentLimit,
        .QuiescentCurrent = parameters.QuiescentCurrent,
        .PsrrDecibels = parameters.PsrrDecibels,
        .IsAdjustable = parameters.IsAdjustable,
    };
}

} // namespace Core
