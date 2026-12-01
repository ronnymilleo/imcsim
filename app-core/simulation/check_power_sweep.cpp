/**
 * @file    check_power_sweep.cpp
 * @brief   Checks the range of powers and the ports of a harmonic balance power sweep before it runs.
 */

#include "simulation/check_power_sweep.h"

#include "simulation/check_harmonic_balance.h"
#include "simulation/check_s_parameters.h"
#include <cmath>
#include <format>
#include <vector>

namespace Core {

namespace {

/// Share of a step the stop power may miss the grid by and still be the last point, against rounding.
constexpr double STEP_ROUNDING_SHARE = 1e-9;

} // namespace

/**
 * @brief   Checks that a range of powers rises from its start to its stop in positive steps, within the points allowed.
 * @param[in] range  Start, stop and step in dBm; whether the sweep is on does not matter.
 * @return  The first reason the range is refused, or no value when it is fine.
 * @note    The wording is the one the Nodalys engine uses for the same causes.
 */
std::optional<std::string> CheckPowerSweepRange(const PowerSweepRange &range) {
    if (!std::isfinite(range.StartPowerDbm) || !std::isfinite(range.StopPowerDbm)
        || !std::isfinite(range.StepPowerDbm)) {
        return "The power sweep needs finite start, stop and step powers";
    }
    if (range.StepPowerDbm <= 0.0) {
        return "The power step must be positive";
    }
    if (range.StopPowerDbm < range.StartPowerDbm) {
        return "The stop power must not be below the start power";
    }
    const double points =
        std::floor((range.StopPowerDbm - range.StartPowerDbm) / range.StepPowerDbm + STEP_ROUNDING_SHARE) + 1.0;
    if (points > static_cast<double>(MAX_POWER_SWEEP_POINTS)) {
        return std::format("The power sweep would take {:.0f} points, more than the {} it allows; use a larger step",
                           points,
                           MAX_POWER_SWEEP_POINTS);
    }
    return std::nullopt;
}

/**
 * @brief   Checks a harmonic balance power sweep: the balance itself, the range of powers and the two ports.
 * @param[in] circuit   Circuit to sweep; its ports are the pin markers set as ports, port 1 the input and port 2 the
 *                      output.
 * @param[in] settings  Fundamental, harmonics, samples and the range of powers.
 * @return  The first reason the sweep cannot run, such as a circuit with fewer than two ports, or no value when it can.
 */
std::optional<std::string> CheckPowerSweepSettings(const Circuit &circuit, const HarmonicBalanceSettings &settings) {
    if (std::optional<std::string> error = CheckHarmonicBalanceSettings(circuit, settings)) {
        return error;
    }
    if (std::optional<std::string> error = CheckPowerSweepRange(settings.PowerSweep)) {
        return error;
    }
    const std::vector<CircuitPort> &ports = circuit.GetPorts();
    if (ports.size() < 2) {
        return std::string("The power sweep needs two S-parameter ports, port 1 at the input and port 2 at the output; "
                           "turn on S-parameter port in the properties of two Block pin markers");
    }
    return CheckSParameterPorts(ports);
}

} // namespace Core
