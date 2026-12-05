/**
 * @file    check_power_sweep.cpp
 * @brief   Checks the range of powers and the ports of a harmonic balance power sweep before it runs.
 */

#include "simulation/check_power_sweep.h"

#include "simulation/check_harmonic_balance.h"
#include "simulation/check_s_parameters.h"
#include <cmath>
#include <format>

namespace Core {

namespace {

/// Share of a step the stop power may miss the grid by and still be the last point, against rounding.
constexpr double STEP_ROUNDING_SHARE = 1e-9;

bool HasThirdOrderIntermodProducts(const HarmonicBalanceSettings &settings) {
    if (!settings.SecondTone.IsEnabled) {
        return true;
    }
    switch (settings.SecondTone.Truncation) {
    case MixingTruncation::DIAMOND:
        return settings.Harmonics >= 3;
    case MixingTruncation::BOX:
        return settings.Harmonics >= 2 && settings.SecondTone.Harmonics >= 2;
    default:
        return false;
    }
}

bool IsCloseRatio(const double lhs, const double rhs) {
    return std::abs(lhs - rhs) <= HARMONIC_RATIO_TOLERANCE * std::max(lhs, rhs);
}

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
    if (settings.SecondTone.IsEnabled) {
        if (!HasThirdOrderIntermodProducts(settings)) {
            return "Two-tone harmonic balance power sweep requires diamond order >= 3 or box orders >= 2 on both "
                   "tones for third-order intermodulation";
        }
        if (IsCloseRatio(2.0 * settings.FundamentalFrequency, settings.SecondTone.Frequency)
            || IsCloseRatio(2.0 * settings.SecondTone.Frequency, settings.FundamentalFrequency)) {
            return "Two-tone harmonic balance power sweep requires IM3 frequencies off DC (2*f1 != f2 and 2*f2 != f1)";
        }
    }
    if (std::optional<std::string> error = CheckPowerSweepRange(settings.PowerSweep)) {
        return error;
    }
    return CheckTwoPortPorts(circuit.GetPorts(), "power sweep");
}

} // namespace Core
