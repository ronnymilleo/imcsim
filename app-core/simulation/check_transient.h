/**
 * @file    check_transient.h
 * @brief   Checks the settings and memory budget of a transient before it runs.
 */

#ifndef IMCSIM_CHECK_TRANSIENT_H
#define IMCSIM_CHECK_TRANSIENT_H

#include "circuit/circuit.h"
#include "simulation/analysis_settings.h"
#include <cstddef>
#include <optional>
#include <string>

namespace Core {

/// Bytes in one gibibyte (GiB), used to express transient memory budgets.
constexpr std::size_t TRANSIENT_GIBIBYTE = 1024ULL * 1024ULL * 1024ULL;
/// Minimum configurable transient memory budget, in GiB.
constexpr int MIN_TRANSIENT_MEMORY_BUDGET_GB = 1;
/// Default transient memory budget, in GiB.
constexpr int DEFAULT_TRANSIENT_MEMORY_BUDGET_GB = 4;
/// Maximum configurable transient memory budget, in GiB.
constexpr int MAX_TRANSIENT_MEMORY_BUDGET_GB = 16;

constexpr std::size_t MIN_TRANSIENT_MEMORY_BUDGET_BYTES =
    static_cast<std::size_t>(MIN_TRANSIENT_MEMORY_BUDGET_GB) * TRANSIENT_GIBIBYTE;
constexpr std::size_t DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES =
    static_cast<std::size_t>(DEFAULT_TRANSIENT_MEMORY_BUDGET_GB) * TRANSIENT_GIBIBYTE;
constexpr std::size_t MAX_TRANSIENT_MEMORY_BUDGET_BYTES =
    static_cast<std::size_t>(MAX_TRANSIENT_MEMORY_BUDGET_GB) * TRANSIENT_GIBIBYTE;

/// Factor accounting for temporary solver buffers alongside the stored transient result.
constexpr std::size_t PEAK_MEMORY_HEADROOM_FACTOR = 2;
/// Floor on assumed trace count when estimating memory without a circuit or for tiny circuits.
constexpr std::size_t MIN_TRANSIENT_TRACES = 8;

// Memory budget
std::size_t GetTransientMemoryBudgetBytes();
void SetTransientMemoryBudgetBytes(std::size_t bytes);
std::size_t EstimateTransientBytesPerPoint(const Circuit &circuit);
std::size_t MaxTransientPointsForBudget(const Circuit &circuit,
                                        std::size_t memory_budget_bytes = GetTransientMemoryBudgetBytes());

// Checks
std::optional<std::string> CheckTransientSettings(const TransientSettings &settings);
std::optional<std::string> CheckTransientSettings(const Circuit &circuit,
                                                  const TransientSettings &settings,
                                                  std::size_t memory_budget_bytes = GetTransientMemoryBudgetBytes());
std::optional<double> FindFinestSignalStep(const Circuit &circuit);
std::optional<std::string> CheckSourceSteps(const Circuit &circuit,
                                            const TransientSettings &settings,
                                            std::size_t memory_budget_bytes = GetTransientMemoryBudgetBytes());
[[nodiscard]] std::optional<std::string> FindBbdClockResolutionWarning(const Circuit &circuit,
                                                                       const TransientSettings &settings);

} // namespace Core

#endif // IMCSIM_CHECK_TRANSIENT_H
