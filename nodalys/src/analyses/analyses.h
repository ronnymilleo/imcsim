/**
 * @file    analyses.h
 * @brief   Internal solver interfaces and implementations for circuit analyses.
 */

#ifndef NODALYS_INTERNAL_ANALYSES_H
#define NODALYS_INTERNAL_ANALYSES_H

#include "compiler/compiled_circuit.h"
#include "newton/newton.h"
#include "nodalys/analyses.h"
#include "nodalys/results.h"
#include <cstddef>
#include <expected>
#include <string>
#include <vector>

namespace Nodalys {

[[nodiscard]] std::expected<OperatingPointResult, std::string>
ComputeOperatingPoint(CompiledCircuit &compiled,
                      const ConvergenceOptions &options,
                      std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<DcSweepResult, std::string> ComputeDCSweep(CompiledCircuit &compiled,
                                                                       const DcSweepConfig &settings,
                                                                       const ConvergenceOptions &options,
                                                                       std::vector<DiagnosticMessage> *messages,
                                                                       const RunMonitor &monitor = {});

[[nodiscard]] std::expected<TransientResult, std::string> ComputeTransient(CompiledCircuit &compiled,
                                                                           const TransientConfig &settings,
                                                                           bool has_initial_conditions,
                                                                           const RunMonitor &monitor,
                                                                           const ConvergenceOptions &options,
                                                                           std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<AcSweepResult, std::string> ComputeACSweep(CompiledCircuit &compiled,
                                                                       const AcSweepConfig &settings,
                                                                       const ConvergenceOptions &options,
                                                                       std::vector<DiagnosticMessage> *messages,
                                                                       std::size_t max_threads = 0,
                                                                       const RunMonitor &monitor = {});

[[nodiscard]] std::expected<TransferFunctionResult, std::string>
ComputeTransferFunction(CompiledCircuit &compiled,
                        const TransferFunctionConfig &settings,
                        const ConvergenceOptions &options,
                        std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<NoiseResult, std::string> ComputeNoise(CompiledCircuit &compiled,
                                                                   const NoiseConfig &settings,
                                                                   const ConvergenceOptions &options,
                                                                   std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<SParameterResult, std::string> ComputeSParameters(CompiledCircuit &compiled,
                                                                              const SParameterConfig &settings,
                                                                              const ConvergenceOptions &options,
                                                                              std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<PoleZeroResult, std::string> ComputePoleZero(CompiledCircuit &compiled,
                                                                         const PoleZeroConfig &settings,
                                                                         const ConvergenceOptions &options,
                                                                         std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<SensitivityResult, std::string>
ComputeSensitivity(CompiledCircuit &compiled,
                   const SensitivityConfig &settings,
                   const ConvergenceOptions &options,
                   std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<AcSensitivityResult, std::string>
ComputeAcSensitivity(CompiledCircuit &compiled,
                     const AcSensitivityConfig &settings,
                     const ConvergenceOptions &options,
                     std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<HarmonicBalanceResult, std::string>
ComputeHarmonicBalance(CompiledCircuit &compiled,
                       const HarmonicBalanceConfig &settings,
                       const ConvergenceOptions &options,
                       std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<PowerSweepResult, std::string>
ComputeHarmonicBalancePowerSweep(CompiledCircuit &compiled,
                                 const PowerSweepConfig &config,
                                 const ConvergenceOptions &options,
                                 std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<LoadPullResult, std::string>
ComputeHarmonicBalanceLoadPull(CompiledCircuit &compiled,
                               const LoadPullConfig &config,
                               const ConvergenceOptions &options,
                               std::vector<DiagnosticMessage> *messages);

[[nodiscard]] std::expected<LoopStabilityResult, std::string>
ComputeLoopStability(CompiledCircuit &compiled,
                     const LoopStabilityConfig &settings,
                     const ConvergenceOptions &options,
                     std::vector<DiagnosticMessage> *messages);

} // namespace Nodalys

#endif // NODALYS_INTERNAL_ANALYSES_H
