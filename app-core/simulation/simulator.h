/**
 * @file    simulator.h
 * @brief   Checks a request and runs it on the simulation backend, then returns the results.
 */

#ifndef IMCSIM_SIMULATOR_H
#define IMCSIM_SIMULATOR_H

#include "circuit/circuit.h"
#include "simulation/analysis_settings.h"
#include "simulation/run_control.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulation_results.h"
#include "simulation/stepped_circuit.h"
#include <optional>

namespace Core {

OperatingPointRun RunOperatingPoint(const Circuit &circuit,
                                    const std::optional<ParameterValue> &parameter = std::nullopt,
                                    bool allow_warm_restart = false,
                                    const std::optional<ParameterValue> &second_parameter = std::nullopt);
TransientRun RunTransient(const Circuit &circuit,
                          const TransientSettings &settings,
                          const std::optional<ParameterValue> &parameter = std::nullopt,
                          const RunMonitor &monitor = {},
                          bool allow_warm_restart = false,
                          const std::optional<ParameterValue> &second_parameter = std::nullopt);
ACSweepRun RunACSweep(const Circuit &circuit,
                      const ACSweepSettings &settings,
                      const std::optional<ParameterValue> &parameter = std::nullopt,
                      const RunMonitor &monitor = {},
                      bool allow_warm_restart = false,
                      const std::optional<ParameterValue> &second_parameter = std::nullopt);
DCSweepRun RunDCSweep(const Circuit &circuit,
                      const DCSweepSettings &settings,
                      const std::optional<ParameterValue> &parameter = std::nullopt,
                      const RunMonitor &monitor = {},
                      bool allow_warm_restart = false,
                      const std::optional<ParameterValue> &second_parameter = std::nullopt);
NoiseRun RunNoise(const Circuit &circuit, const NoiseSettings &settings);
TransferFunctionRun RunTransferFunction(const Circuit &circuit, const TransferFunctionSettings &settings);
SensitivityRun RunSensitivity(const Circuit &circuit, const SensitivitySettings &settings);
ACSensitivityRun RunACSensitivity(const Circuit &circuit, const ACSensitivitySettings &settings);
PoleZeroRun RunPoleZero(const Circuit &circuit, const PoleZeroSettings &settings);
SParametersRun RunSParameters(const Circuit &circuit, const SParameterSettings &settings);
TruthTableRun RunTruthTable(const Circuit &circuit, const TruthTableSettings &settings, RunControl *control = nullptr);
HarmonicBalanceRun
RunHarmonicBalance(const Circuit &circuit, const HarmonicBalanceSettings &settings, RunControl *control = nullptr);
PowerSweepRun RunHarmonicBalancePowerSweep(const Circuit &circuit,
                                           const HarmonicBalanceSettings &settings,
                                           const PowerSweepMonitor &monitor = {});
LoadPullRun RunHarmonicBalanceLoadPull(const Circuit &circuit,
                                       const HarmonicBalanceSettings &settings,
                                       const LoadPullMonitor &monitor = {});
LoopStabilityRun RunLoopStability(const Circuit &circuit, const LoopStabilitySettings &settings);

} // namespace Core

#endif // IMCSIM_SIMULATOR_H
