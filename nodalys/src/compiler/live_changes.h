/**
 * @file    live_changes.h
 * @brief   Compares circuit inputs to find changes an existing session can apply.
 */

#ifndef NODALYS_COMPILER_LIVE_CHANGES_H
#define NODALYS_COMPILER_LIVE_CHANGES_H

#include "nodalys/types.h"
#include <optional>
#include <vector>

namespace Nodalys {

struct CircuitDescription;

[[nodiscard]] std::optional<std::vector<LiveChange>> FindLiveChanges(const CircuitDescription &previous,
                                                                     const CircuitDescription &requested);

} // namespace Nodalys

#endif // NODALYS_COMPILER_LIVE_CHANGES_H
