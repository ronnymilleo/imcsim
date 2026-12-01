/**
 * @file    nodalys_configs.cpp
 * @brief   Conversions from imcsim circuit ports and analysis settings to the configurations of Nodalys analyses.
 */

#include "backends/nodalys/nodalys_configs.h"

#include "backends/nodalys/nodalys_results.h"

namespace Core {

/**
 * @brief   The ports of a circuit as Nodalys reads them.
 * @param[in] circuit  Circuit whose ports are the pin markers set as ports.
 * @return  One port per marker, each against ground, with its number and reference impedance.
 */
std::vector<Nodalys::CircuitPort> ToNodalysPorts(const Circuit &circuit) {
    std::vector<Nodalys::CircuitPort> ports;
    for (const CircuitPort &port : circuit.GetPorts()) {
        ports.push_back({.Number = port.Number, .Node = port.Node, .ReferenceOhms = port.ReferenceOhms});
    }
    return ports;
}

/**
 * @brief   The configuration of a Nodalys power sweep from the harmonic balance settings and the monitor of the run.
 * @param[in] circuit   Circuit whose ports 1 and 2 are the input and the output.
 * @param[in] settings  Fundamental, harmonics, samples and the range of powers.
 * @param[in] monitor   Where the sweep looks for a stop request and who receives each point.
 * @return  The configuration; its callbacks refer to the monitor, which must outlive the sweep.
 */
Nodalys::PowerSweepConfig
ToPowerSweepConfig(const Circuit &circuit, const HarmonicBalanceSettings &settings, const PowerSweepMonitor &monitor) {
    Nodalys::PowerSweepConfig config{.Balance = {.FundamentalFrequency = settings.FundamentalFrequency,
                                                 .Harmonics = settings.Harmonics,
                                                 .Samples = settings.Samples},
                                     .StartPowerDbm = settings.PowerSweep.StartPowerDbm,
                                     .StopPowerDbm = settings.PowerSweep.StopPowerDbm,
                                     .StepPowerDbm = settings.PowerSweep.StepPowerDbm,
                                     .Ports = ToNodalysPorts(circuit)};
    if (monitor.Control != nullptr) {
        config.Balance.ShouldStop = [control = monitor.Control]() { return control->IsCancelled(); };
    }
    if (monitor.OnPoint) {
        config.OnPoint = [&monitor](const Nodalys::PowerSweepPoint &point) {
            monitor.OnPoint(ToPowerSweepPoint(point));
        };
    }
    return config;
}

} // namespace Core
