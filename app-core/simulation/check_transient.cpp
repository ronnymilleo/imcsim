/**
 * @file    check_transient.cpp
 * @brief   Checks the settings and memory budget of a transient before it runs.
 */

#include "simulation/check_transient.h"

#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/components/bbd.h"
#include "circuit/components/source.h"
#include "simulation/analysis_settings.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <format>
#include <optional>
#include <string>

namespace Core {

namespace {

constexpr double HALF_PERIOD_IN_CYCLES = 0.5;
constexpr double RECOMMENDED_STEP_IN_CYCLES = 0.25;

std::atomic<std::size_t> g_transient_memory_budget_bytes{DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES};

const Bbd *FindFastestBbdWithInternalClockBleed(const Circuit &circuit) {
    const Bbd *fastest = nullptr;
    for (const Component *part : CollectParts(circuit)) {
        if (!IsBbd(part->GetType())) {
            continue;
        }
        const auto &bbd = static_cast<const Bbd &>(*part);
        const BbdParameters &parameters = bbd.GetParameters();
        if (parameters.ClockMode != BbdClockMode::INTERNAL_VCO || parameters.ClockFeedthroughVolts <= 0.0) {
            continue;
        }
        if (fastest == nullptr || parameters.MaxClockHz > fastest->GetParameters().MaxClockHz) {
            fastest = &bbd;
        }
    }
    return fastest;
}

std::size_t ClampBudgetBytes(const std::size_t bytes) {
    return std::clamp(bytes, MIN_TRANSIENT_MEMORY_BUDGET_BYTES, MAX_TRANSIENT_MEMORY_BUDGET_BYTES);
}

std::size_t MaxPointsForBytesPerPoint(const std::size_t bytes_per_point, const std::size_t memory_budget_bytes) {
    const std::size_t clamped_budget = ClampBudgetBytes(memory_budget_bytes);
    const std::size_t bytes_with_headroom = PEAK_MEMORY_HEADROOM_FACTOR * std::max<std::size_t>(1, bytes_per_point);
    return std::max<std::size_t>(1, clamped_budget / bytes_with_headroom);
}

double FormatBudgetGb(const std::size_t memory_budget_bytes) {
    return static_cast<double>(ClampBudgetBytes(memory_budget_bytes)) / static_cast<double>(TRANSIENT_GIBIBYTE);
}

std::optional<std::string> CheckSpanAndStep(const TransientSettings &settings) {
    if (settings.StopTime <= 0.0) {
        return "The stop time must be positive";
    }
    if (settings.TimeStep <= 0.0) {
        return "The time step must be positive";
    }
    if (settings.TimeStep > settings.StopTime) {
        return "The time step must not be longer than the stop time";
    }
    return std::nullopt;
}

} // namespace

/**
 * @brief   Returns the active memory budget for transient runs, in bytes.
 * @return  Configured budget clamped to `[MIN_TRANSIENT_MEMORY_BUDGET_BYTES, MAX_TRANSIENT_MEMORY_BUDGET_BYTES]`.
 */
std::size_t GetTransientMemoryBudgetBytes() {
    return g_transient_memory_budget_bytes.load(std::memory_order_relaxed);
}

/**
 * @brief   Sets the active memory budget for transient runs, in bytes.
 * @param[in] bytes  Requested budget; clamped to `[MIN_TRANSIENT_MEMORY_BUDGET_BYTES,
 * MAX_TRANSIENT_MEMORY_BUDGET_BYTES]`.
 */
void SetTransientMemoryBudgetBytes(const std::size_t bytes) {
    g_transient_memory_budget_bytes.store(ClampBudgetBytes(bytes), std::memory_order_relaxed);
}

/**
 * @brief   Estimates the stored result size of one transient time point for the given circuit.
 * @param[in] circuit  Circuit whose nodes and monitored part currents determine the trace count.
 * @return  Estimated bytes per time point, floored at `MIN_TRANSIENT_TRACES * sizeof(double)`.
 */
std::size_t EstimateTransientBytesPerPoint(const Circuit &circuit) {
    // 1 time vector + node voltages (including ground slot 0) + monitored component current traces
    std::size_t trace_count = 1 + static_cast<std::size_t>(std::max(0, circuit.GetNodeCount()) + 1);
    for (const Component *part : CollectParts(circuit)) {
        trace_count += GetCurrentNames(*part).size();
    }
    return std::max(MIN_TRANSIENT_TRACES, trace_count) * sizeof(double);
}

/**
 * @brief   Computes the maximum transient points allowed for a circuit under the given RAM budget.
 * @param[in] circuit              Circuit whose trace count determines bytes per point.
 * @param[in] memory_budget_bytes  RAM budget in bytes, clamped to the supported range.
 * @return  Maximum allowed time points, keeping `PEAK_MEMORY_HEADROOM_FACTOR` for temporary buffers.
 */
std::size_t MaxTransientPointsForBudget(const Circuit &circuit, const std::size_t memory_budget_bytes) {
    return MaxPointsForBytesPerPoint(EstimateTransientBytesPerPoint(circuit), memory_budget_bytes);
}

/**
 * @brief   Checks the time span and step of a transient against the floor-trace budget.
 * @param[in] settings  Stop time and time step.
 * @return  The reason they cannot run, such as a step longer than the stop time or too many points; no value when they
 *          can.
 */
std::optional<std::string> CheckTransientSettings(const TransientSettings &settings) {
    if (const std::optional<std::string> error = CheckSpanAndStep(settings)) {
        return error;
    }
    const std::size_t budget_bytes = GetTransientMemoryBudgetBytes();
    const std::size_t max_points = MaxPointsForBytesPerPoint(MIN_TRANSIENT_TRACES * sizeof(double), budget_bytes);
    if (settings.StopTime / settings.TimeStep > static_cast<double>(max_points)) {
        return std::format("The time step is too small for the stop time: it would produce more than {} points "
                           "(memory budget: {:.0f} GB)",
                           max_points,
                           FormatBudgetGb(budget_bytes));
    }
    return std::nullopt;
}

/**
 * @brief   Checks the time span and step of a transient against the circuit's estimated memory budget.
 * @param[in] circuit              Circuit to simulate.
 * @param[in] settings             Stop time and time step.
 * @param[in] memory_budget_bytes  RAM budget in bytes, clamped to the supported range.
 * @return  The reason they cannot run, such as a step longer than the stop time or exceeding the memory budget; no
 *          value when they can.
 */
std::optional<std::string> CheckTransientSettings(const Circuit &circuit,
                                                  const TransientSettings &settings,
                                                  const std::size_t memory_budget_bytes) {
    if (const std::optional<std::string> error = CheckSpanAndStep(settings)) {
        return error;
    }
    const std::size_t max_points = MaxTransientPointsForBudget(circuit, memory_budget_bytes);
    if (settings.StopTime / settings.TimeStep > static_cast<double>(max_points)) {
        return std::format("The time step is too small for the stop time: it would produce more than {} points "
                           "(memory budget: {:.0f} GB)",
                           max_points,
                           FormatBudgetGb(memory_budget_bytes));
    }
    return std::nullopt;
}

/**
 * @brief   Finds the shortest interval at which a noise or random source of the circuit changes.
 * @param[in] circuit  Circuit to look through, blocks included.
 * @return  The shortest time step of its noise and random sources; no value when none has one.
 */
std::optional<double> FindFinestSignalStep(const Circuit &circuit) {
    std::optional<double> finest;
    for (const Component *part : CollectParts(circuit)) {
        if (!IsSource(part->GetType())) {
            continue;
        }
        const std::optional<double> step = static_cast<const Source &>(*part).GetSignalStep();
        if (step && (!finest || *step < *finest)) {
            finest = step;
        }
    }
    return finest;
}

/**
 * @brief   Checks that the noise and random sources of a circuit keep a transient within its memory budget.
 * @param[in] circuit              Circuit to simulate.
 * @param[in] settings             Stop time and time step.
 * @param[in] memory_budget_bytes  RAM budget in bytes, clamped to the supported range.
 * @return  The reason it would exceed the memory budget, since simulators stop at every sample of a noise or random
 *          source and not only at the time step; no value when it does not.
 */
std::optional<std::string>
CheckSourceSteps(const Circuit &circuit, const TransientSettings &settings, const std::size_t memory_budget_bytes) {
    const std::optional<double> finest = FindFinestSignalStep(circuit);
    const std::size_t max_points = MaxTransientPointsForBudget(circuit, memory_budget_bytes);
    if (finest && *finest > 0.0 && settings.StopTime / *finest > static_cast<double>(max_points)) {
        return std::format("The time step of a noise or random source is too small for the stop time: it would "
                           "produce more than {} points (memory budget: {:.0f} GB)",
                           max_points,
                           FormatBudgetGb(memory_budget_bytes));
    }
    return std::nullopt;
}

/**
 * @brief   Advises on a maximum time step that may miss internal BBD clock feedthrough transitions.
 * @param[in] circuit   Circuit to inspect, including instantiated subcircuits.
 * @param[in] settings  Requested transient settings.
 * @return  One advisory based on the fastest internal VCO with enabled feedthrough, or no value when none is at risk.
 * @note    This uses the configured frequency range. Actual clock rates, accepted solver steps and residual bleed
 *          at a particular output depend on the run.
 */
std::optional<std::string> FindBbdClockResolutionWarning(const Circuit &circuit, const TransientSettings &settings) {
    const Bbd *bbd = FindFastestBbdWithInternalClockBleed(circuit);
    if (bbd == nullptr) {
        return std::nullopt;
    }
    const BbdParameters &parameters = bbd->GetParameters();
    if (settings.TimeStep < HALF_PERIOD_IN_CYCLES / parameters.MaxClockHz) {
        return std::nullopt;
    }
    return std::format(
        "The maximum time step of {}s may miss BBD clock feedthrough transitions ({}: {}Hz to {}Hz, {}V per tap). "
        "To inspect the bleed, rerun with a maximum time step of {}s or less. Audio modulation can still be captured "
        "at coarser steps, and a balanced tap mix can cancel the bleed. Export filtering cannot recover transitions "
        "missed by the solver.",
        FormatValue(settings.TimeStep),
        bbd->GetName(),
        FormatValue(parameters.MinClockHz),
        FormatValue(parameters.MaxClockHz),
        FormatValue(parameters.ClockFeedthroughVolts),
        FormatValue(RECOMMENDED_STEP_IN_CYCLES / parameters.MaxClockHz));
}

} // namespace Core
