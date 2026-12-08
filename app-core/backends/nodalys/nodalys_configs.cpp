/**
 * @file    nodalys_configs.cpp
 * @brief   Conversions from imcsim circuit ports and analysis settings to the configurations of Nodalys analyses.
 */

#include "backends/nodalys/nodalys_configs.h"

#include "backends/nodalys/nodalys_results.h"

namespace Core {

namespace {

Nodalys::MixingTruncation ToNodalysTruncation(const MixingTruncation truncation) {
    switch (truncation) {
    case MixingTruncation::BOX:
        return Nodalys::MixingTruncation::BOX;
    case MixingTruncation::DIAMOND:
    default:
        return Nodalys::MixingTruncation::DIAMOND;
    }
}

} // namespace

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
 * @brief   The configuration of a Nodalys harmonic balance from the settings and optional cancellation handle.
 * @param[in]     settings  One-tone or two-tone harmonic balance settings.
 * @param[in,out] control   Where the run looks for a stop request between its Newton iterations, or null.
 * @return  Configured Nodalys::HarmonicBalanceConfig.
 */
Nodalys::HarmonicBalanceConfig ToHarmonicBalanceConfig(const HarmonicBalanceSettings &settings, RunControl *control) {
    Nodalys::HarmonicBalanceConfig balance{.FundamentalFrequency = settings.FundamentalFrequency,
                                           .Harmonics = settings.Harmonics,
                                           .Samples = settings.Samples};
    if (settings.SecondTone.IsEnabled) {
        balance.SecondTone =
            Nodalys::HarmonicBalanceTone{.Frequency = settings.SecondTone.Frequency,
                                         .Harmonics = settings.SecondTone.Harmonics,
                                         .Truncation = ToNodalysTruncation(settings.SecondTone.Truncation)};
    }
    if (control != nullptr) {
        balance.ShouldStop = [control]() { return control->IsCancelled(); };
    }
    return balance;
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
    Nodalys::PowerSweepConfig config{.Balance = ToHarmonicBalanceConfig(settings, monitor.Control),
                                     .StartPowerDbm = settings.PowerSweep.StartPowerDbm,
                                     .StopPowerDbm = settings.PowerSweep.StopPowerDbm,
                                     .StepPowerDbm = settings.PowerSweep.StepPowerDbm,
                                     .Ports = ToNodalysPorts(circuit)};
    if (monitor.OnPoint) {
        config.OnPoint = [&monitor](const Nodalys::PowerSweepPoint &point) {
            monitor.OnPoint(ToPowerSweepPoint(point));
        };
    }
    return config;
}

/**
 * @brief   The configuration of a Nodalys load-pull from the harmonic balance settings and the monitor of the run.
 * @param[in] circuit   Circuit whose ports 1 and 2 are the input and the output.
 * @param[in] settings  Fundamental, harmonics, samples, the input power and the grid of loads.
 * @param[in] monitor   Where the load-pull looks for a stop request and who receives each point.
 * @return  The configuration; its callbacks refer to the monitor, which must outlive the load-pull.
 */
Nodalys::LoadPullConfig
ToLoadPullConfig(const Circuit &circuit, const HarmonicBalanceSettings &settings, const LoadPullMonitor &monitor) {
    const LoadPullGrid &grid = settings.LoadPull;
    Nodalys::LoadPullConfig config{.Balance = ToHarmonicBalanceConfig(settings, monitor.Control),
                                   .InputPowerDbm = grid.InputPowerDbm,
                                   .GridCenter = {grid.CenterReal, grid.CenterImaginary},
                                   .GridRadius = grid.GridRadius,
                                   .PointsPerSide = grid.PointsPerSide,
                                   .Ports = ToNodalysPorts(circuit)};
    if (monitor.OnPoint) {
        config.OnPoint = [&monitor](const Nodalys::LoadPullPoint &point) { monitor.OnPoint(ToLoadPullPoint(point)); };
    }
    return config;
}

} // namespace Core
