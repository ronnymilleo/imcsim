/**
 * @file    vacuum_tube_specs.h
 * @brief   Compiler intermediate representation specifications for Norman Koren vacuum tube devices.
 */

#ifndef NODALYS_COMPILER_VACUUM_TUBE_SPECS_H
#define NODALYS_COMPILER_VACUUM_TUBE_SPECS_H

#include "nodalys/types.h"
#include <string>

namespace Nodalys {

/// Specification for a four-terminal Norman Koren vacuum tube pentode / beam tetrode.
struct PentodeSpec {
    std::string Name;
    NodeId Plate = 0;
    NodeId ControlGrid = 0;
    NodeId ScreenGrid = 0;
    NodeId Cathode = 0;
    PentodeParameters Params;
};

/// Specification for a three-terminal Norman Koren vacuum tube triode.
struct TriodeSpec {
    std::string Name;
    NodeId Plate = 0;
    NodeId Grid = 0;
    NodeId Cathode = 0;
    TriodeParameters Params;
};

} // namespace Nodalys

#endif // NODALYS_COMPILER_VACUUM_TUBE_SPECS_H
