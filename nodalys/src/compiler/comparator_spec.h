/**
 * @file    comparator_spec.h
 * @brief   Compiler intermediate representation specification for an analog voltage comparator.
 */

#ifndef NODALYS_COMPILER_COMPARATOR_SPEC_H
#define NODALYS_COMPILER_COMPARATOR_SPEC_H

#include "nodalys/types.h"
#include <string>

namespace Nodalys {

/// Specification for a five-terminal analog voltage comparator (`IN+`, `IN-`, `VDD`, `VEE`, `OUT`).
struct ComparatorSpec {
    std::string Name;
    NodeId InPos = 0;
    NodeId InNeg = 0;
    NodeId Vdd = 0;
    NodeId Vee = 0;
    NodeId Out = 0;
    ComparatorParameters Params;
};

} // namespace Nodalys

#endif // NODALYS_COMPILER_COMPARATOR_SPEC_H
