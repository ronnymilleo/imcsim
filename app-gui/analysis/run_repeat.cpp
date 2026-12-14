/**
 * @file    run_repeat.cpp
 * @brief   How a run of an analysis repeats: once, once per value of a stepped parameter, or once per Monte Carlo draw.
 */

#include "analysis/run_repeat.h"

#include "analysis/analysis_inputs.h"
#include <format>
#include <optional>
#include <utility>

namespace GUI {

namespace {

/**
 * @brief   Works out one dimension of a step: its unit and the values it takes, one run each.
 */
std::expected<StepPlan, std::string> PlanStep(const ParameterStepSettings &step, const Core::Circuit &circuit) {
    std::string unit = GetParameterUnit(circuit, step.Part);
    auto values = ListStepValues(step, unit);
    if (!values) {
        return std::unexpected(std::move(values.error()));
    }
    return StepPlan{.Settings = step, .Unit = std::move(unit), .Values = std::move(*values)};
}

} // namespace

/**
 * @brief   Tells how the selected analysis repeats, from the step and Monte Carlo settings.
 * @param[in] settings  Settings of the schematic; Monte Carlo wins when both it and the step are on.
 * @param[in] circuit   Circuit the analysis runs on, which gives the unit of the stepped part and its tolerances.
 * @return  A single run for an analysis that never repeats, such as the noise, or when neither is on; the values of the
 *          step, the pair of plans of a two-dimensional step or the Monte Carlo settings otherwise; the reason when a
 *          step has no valid values, both dimensions step the same parameter, or no part of the circuit has a
 *          tolerance to draw from.
 */
std::expected<RunRepeat, std::string> PlanRunRepeat(const SimulationSettings &settings, const Core::Circuit &circuit) {
    if (!IsRepeatable(settings.Selected)) {
        return std::monostate{};
    }
    if (settings.MonteCarlo.Enabled) {
        if (std::optional<std::string> problem = Core::CheckMonteCarlo(circuit, settings.MonteCarlo)) {
            return std::unexpected(std::move(*problem));
        }
        return settings.MonteCarlo;
    }
    if (!settings.ParameterStep.Enabled) {
        return std::monostate{};
    }
    auto outer = PlanStep(settings.ParameterStep, circuit);
    if (!outer) {
        return std::unexpected(std::move(outer.error()));
    }
    if (!settings.ParameterStep2.Enabled) {
        return *outer;
    }
    auto inner = PlanStep(settings.ParameterStep2, circuit);
    if (!inner) {
        return std::unexpected(std::move(inner.error()));
    }
    if (GetParameterLabel(outer->Settings) == GetParameterLabel(inner->Settings)) {
        return std::unexpected(
            std::format("The two stepped parameters must differ; both step {}", GetParameterLabel(outer->Settings)));
    }
    return StepGridPlan{.Outer = std::move(*outer), .Inner = std::move(*inner)};
}

/**
 * @brief   Tells whether an analysis runs once.
 * @param[in] repeat  How the analysis repeats.
 * @return  True when it is neither stepped nor a Monte Carlo analysis.
 */
bool IsSingleRun(const RunRepeat &repeat) {
    return std::holds_alternative<std::monostate>(repeat);
}

} // namespace GUI
