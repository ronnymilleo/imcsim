/**
 * @file    loop_probe.h
 * @brief   Two-terminal 0 V probe placed in series with a feedback loop for loop stability (.stb) analysis.
 */

#ifndef IMCSIM_LOOP_PROBE_H
#define IMCSIM_LOOP_PROBE_H

#include "circuit/components/component.h"
#include <memory>

namespace Core {

/**
 * @class   LoopProbe
 * @brief   Ideal 0 V series probe that keeps DC bias and loading intact while marking a feedback loop for `.stb`.
 * @details Simulates as a 0 V DC voltage source in every other analysis (operating point, transient, AC sweep, DC
 *          sweep, noise) on both Nodalys and ngspice, so leaving the probe in the schematic never disturbs the circuit.
 */
class LoopProbe : public Component {
public:
    LoopProbe();
    ~LoopProbe() override = default;

    std::unique_ptr<Component> Clone() const override;
};

} // namespace Core

#endif // IMCSIM_LOOP_PROBE_H
