/**
 * @file    linear_regulator_spec.h
 * @brief   Compiler intermediate representation specification for a linear voltage regulator.
 */

#ifndef NODALYS_COMPILER_LINEAR_REGULATOR_SPEC_H
#define NODALYS_COMPILER_LINEAR_REGULATOR_SPEC_H

#include "nodalys/types.h"
#include <string>

namespace Nodalys {

/// Specification for a three-terminal fixed or adjustable linear voltage regulator (`IN`, `REF`, `OUT`).
struct LinearRegulatorSpec {
    std::string Name;
    NodeId In = 0;
    NodeId Ref = 0;
    NodeId Out = 0;
    LinearRegulatorParameters Params;
};

} // namespace Nodalys

#endif // NODALYS_COMPILER_LINEAR_REGULATOR_SPEC_H
