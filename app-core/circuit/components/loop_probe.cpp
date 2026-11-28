/**
 * @file    loop_probe.cpp
 * @brief   Two-terminal 0 V probe placed in series with a feedback loop for loop stability (.stb) analysis.
 */

#include "circuit/components/loop_probe.h"

namespace Core {

/**
 * @brief   Creates an unnamed loop probe with zero DC voltage.
 */
LoopProbe::LoopProbe() : Component(ComponentType::LOOP_PROBE, 0.0) {
}

std::unique_ptr<Component> LoopProbe::Clone() const {
    return std::make_unique<LoopProbe>(*this);
}

} // namespace Core
