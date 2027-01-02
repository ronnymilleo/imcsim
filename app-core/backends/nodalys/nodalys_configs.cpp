/**
 * @file    nodalys_configs.cpp
 * @brief   Conversions from imcsim circuit ports and analysis settings to the configurations of Nodalys analyses.
 */

#include "backends/nodalys/nodalys_configs.h"

#include "backends/nodalys/nodalys_results.h"
#include "circuit/solver_options.h"
#include <nodalys/circuit.h>
#include <nodalys/circuit_builder.h>

namespace Core {

namespace {

/// The temperature a run simulates at when none is given, the SPICE default.
constexpr double SIMULATION_TEMPERATURE_CELSIUS = 27.0;

template <typename Model>
void SetRunTemperature(Model &model, const Circuit &circuit, const std::optional<double> &temperature_celsius) {
    const double nominal_celsius = circuit.GetSolverOptions().NominalTemperatureCelsius;
    if (temperature_celsius || nominal_celsius != DEFAULT_NOMINAL_TEMPERATURE_CELSIUS) {
        model.SetTemperature(temperature_celsius.value_or(SIMULATION_TEMPERATURE_CELSIUS), nominal_celsius);
    }
}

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
 * @brief   Sets the temperature of a compiled circuit for a run, when the run or the circuit asks for one.
 * @param[in,out] compiled             Compiled circuit to set the temperature of.
 * @param[in]     circuit              Circuit whose solver options carry the nominal temperature.
 * @param[in]     temperature_celsius  Simulation temperature in degrees Celsius, or none for the nominal one.
 */
void ApplyRunTemperature(Nodalys::Circuit &compiled,
                         const Circuit &circuit,
                         const std::optional<double> &temperature_celsius) {
    SetRunTemperature(compiled, circuit, temperature_celsius);
}

/**
 * @brief   Sets temperatures in the inputs before the live session compiles or compares them.
 * @param[in,out] inputs               Builder receiving the temperatures.
 * @param[in]     circuit              Circuit whose solver options carry the nominal temperature.
 * @param[in]     temperature_celsius  Simulation temperature in degrees Celsius, or none for the default.
 */
void ApplyRunTemperature(Nodalys::CircuitBuilder &inputs,
                         const Circuit &circuit,
                         const std::optional<double> &temperature_celsius) {
    SetRunTemperature(inputs, circuit, temperature_celsius);
}

/**
 * @brief   The tolerances of the circuit as Nodalys reads them.
 * @param[in] circuit  Circuit whose solver options carry the tolerances.
 * @return  The convergence options for a Nodalys solve.
 */
Nodalys::ConvergenceOptions ToConvergenceOptions(const Circuit &circuit) {
    const SolverOptions &solver = circuit.GetSolverOptions();
    Nodalys::ConvergenceOptions options;
    options.RelTol = solver.RelativeTolerance;
    options.CurrentAbsTol = solver.CurrentToleranceAmperes;
    options.VoltageAbsTol = solver.VoltageToleranceVolts;
    return options;
}

/**
 * @brief   The configuration of a Nodalys DC sweep from the swept and optional stepped source settings.
 * @param[in] settings  Swept source and range, and the stepped source and range when there is one.
 * @return  Configured Nodalys::DcSweepConfig.
 */
Nodalys::DcSweepConfig ToDcSweepConfig(const DCSweepSettings &settings) {
    Nodalys::DcSweepConfig config{.SweptSource = settings.Swept.Source,
                                  .SweptStart = settings.Swept.Start,
                                  .SweptStop = settings.Swept.Stop,
                                  .SweptStep = settings.Swept.Step};
    if (settings.Stepped) {
        config.SteppedSource = settings.Stepped->Source;
        config.SteppedStart = settings.Stepped->Start;
        config.SteppedStop = settings.Stepped->Stop;
        config.SteppedStep = settings.Stepped->Step;
    }
    return config;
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
