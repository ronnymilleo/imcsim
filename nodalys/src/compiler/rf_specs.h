/**
 * @file    rf_specs.h
 * @brief   Typed element specifications for RF IC and S-parameter network blocks collected by CircuitBuilder.
 */

#ifndef NODALYS_COMPILER_RF_SPECS_H
#define NODALYS_COMPILER_RF_SPECS_H

#include "nodalys/types.h"
#include <string>
#include <vector>

namespace Nodalys {

/// Specification for a behavioral unilateral two-port RF IC block.
struct RfBlockSpec {
    std::string Name;
    NodeId InNode = 0;
    NodeId OutNode = 0;
    NodeId RefNode = 0;
    RfBlockParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const RfBlockSpec &) const = default;
};

/// Specification for a linear N-port given by a table of scattering matrices, every port referred to one node.
struct SParameterBlockSpec {
    std::string Name;
    std::vector<NodeId> PortNodes; ///< Positive terminal of each port, in port order.
    NodeId Reference = 0;          ///< Negative terminal shared by every port.
    SParameterBlockParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const SParameterBlockSpec &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_COMPILER_RF_SPECS_H
