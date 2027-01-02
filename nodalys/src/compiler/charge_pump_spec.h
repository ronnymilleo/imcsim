/**
 * @file    charge_pump_spec.h
 * @brief   Typed element specification for a DC-DC charge pump collected by CircuitBuilder.
 */

#ifndef NODALYS_COMPILER_CHARGE_PUMP_SPEC_H
#define NODALYS_COMPILER_CHARGE_PUMP_SPEC_H

#include "nodalys/types.h"
#include <string>

namespace Nodalys {

/// Specification for a five-terminal DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044) device.
struct ChargePumpSpec {
    std::string Name;
    NodeId Vdd = 0;
    NodeId Gnd = 0;
    NodeId CapP = 0;
    NodeId CapN = 0;
    NodeId Vout = 0;
    ChargePumpParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const ChargePumpSpec &) const = default;
};

/// Specification for a six-terminal single-converter dual-rail DC-DC charge pump device.
struct DualRailChargePumpSpec {
    std::string Name;
    NodeId Vdd = 0;
    NodeId Gnd = 0;
    NodeId CapP = 0;
    NodeId CapN = 0;
    NodeId VoutNeg = 0;
    NodeId VoutPos = 0;
    DualRailChargePumpParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const DualRailChargePumpSpec &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_COMPILER_CHARGE_PUMP_SPEC_H
