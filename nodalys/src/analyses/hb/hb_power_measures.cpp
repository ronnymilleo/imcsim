/**
 * @file    hb_power_measures.cpp
 * @brief   The figures of a power sweep worked out from its power waves: powers, gain, S21, PAE and 1 dB compression.
 */

#include "analyses/hb/hb_power_measures.h"

#include <cmath>
#include <cstddef>
#include <format>
#include <numbers>

namespace Nodalys {

namespace {

constexpr double WATTS_PER_MILLIWATT = 1e-3;
/// Decibels per decade of a power ratio.
constexpr double POWER_DECIBELS_PER_DECADE = 10.0;
/// Decibels per decade of an amplitude ratio, such as |S21|.
constexpr double AMPLITUDE_DECIBELS_PER_DECADE = 20.0;
/// What a power of zero reads in dBm, so a dead output still plots and exports as a number.
constexpr double POWER_FLOOR_DBM = -300.0;
/// Most powers one sweep may take: each is a whole harmonic balance.
constexpr int MAX_POWER_SWEEP_POINTS = 1001;
/// Share of a step the stop power may miss the grid by and still be its last point, against rounding.
constexpr double STEP_ROUNDING_SHARE = 1e-9;
constexpr double PERCENT = 100.0;
/// Least DC power, in watts, that the efficiency is divided by; below it the sources deliver nothing to speak of.
constexpr double MIN_SUPPLY_POWER_WATTS = 1e-15;
constexpr double FULL_TURN_DEGREES = 360.0;
constexpr double DEGREES_PER_RADIAN = 180.0 / std::numbers::pi;
/// Gain drop from the small-signal gain that defines the compression point.
constexpr double COMPRESSION_DECIBELS = 1.0;
/// Largest change of gain between the first two powers for the first one to count as small signal.
constexpr double SMALL_SIGNAL_TOLERANCE_DECIBELS = 0.05;

} // namespace

/**
 * @brief   Converts a power in dBm to watts.
 * @param[in] power_dbm  Power in decibels above one milliwatt.
 * @return  The power in watts.
 */
double DbmToWatts(const double power_dbm) {
    return WATTS_PER_MILLIWATT * std::pow(10.0, power_dbm / POWER_DECIBELS_PER_DECADE);
}

/**
 * @brief   Converts a power in watts to dBm.
 * @param[in] power_watts  Power in watts.
 * @return  The power in decibels above one milliwatt, or -300 dBm for a power that is not positive.
 */
double WattsToDbm(const double power_watts) {
    if (power_watts <= 0.0) {
        return POWER_FLOOR_DBM;
    }
    return POWER_DECIBELS_PER_DECADE * std::log10(power_watts / WATTS_PER_MILLIWATT);
}

/**
 * @brief   The peak incident power wave that carries an available power, \f$|a| = \sqrt{2 P}\f$.
 * @param[in] available_power_watts  Power the source makes available, in watts.
 * @return  The peak amplitude of the wave, in square-root watts.
 */
double FindIncidentWave(const double available_power_watts) {
    return std::sqrt(2.0 * available_power_watts);
}

/**
 * @brief   Lists the input powers of a sweep, from the start up to the stop in steps.
 * @param[in] start_power_dbm  First power.
 * @param[in] stop_power_dbm   Last power, which the list ends at when it falls on the grid, or before it otherwise.
 * @param[in] step_power_dbm   Distance between two powers, positive.
 * @return  The powers in dBm, rising, or why the range is refused: a step that is not positive, a stop below the start
 *          or more than 1001 points.
 */
std::expected<std::vector<double>, std::string>
ListSweepPowers(const double start_power_dbm, const double stop_power_dbm, const double step_power_dbm) {
    if (!std::isfinite(start_power_dbm) || !std::isfinite(stop_power_dbm) || !std::isfinite(step_power_dbm)) {
        return std::unexpected("The power sweep needs finite start, stop and step powers");
    }
    if (step_power_dbm <= 0.0) {
        return std::unexpected("The power step must be positive");
    }
    if (stop_power_dbm < start_power_dbm) {
        return std::unexpected("The stop power must not be below the start power");
    }
    const double intervals = std::floor((stop_power_dbm - start_power_dbm) / step_power_dbm + STEP_ROUNDING_SHARE);
    if (intervals + 1.0 > static_cast<double>(MAX_POWER_SWEEP_POINTS)) {
        return std::unexpected(
            std::format("The power sweep would take {:.0f} points, more than the {} it allows; use a "
                        "larger step",
                        intervals + 1.0,
                        MAX_POWER_SWEEP_POINTS));
    }
    std::vector<double> powers;
    powers.reserve(static_cast<std::size_t>(intervals) + 1);
    for (int index = 0; index <= static_cast<int>(intervals); ++index) {
        powers.push_back(start_power_dbm + static_cast<double>(index) * step_power_dbm);
    }
    return powers;
}

/**
 * @brief   Computes the power-added efficiency \f$(P_{\text{out}} - P_{\text{in}}) / P_{\text{dc}}\f$.
 * @param[in] input_watts   Input power at the fundamental.
 * @param[in] output_watts  Output power at the fundamental.
 * @param[in] supply_watts  DC power the supplies deliver.
 * @return  The efficiency in percent, negative when the output is below the input, or none when the supplies deliver
 *          no power.
 */
std::optional<double>
ComputePowerAddedEfficiencyPercent(const double input_watts, const double output_watts, const double supply_watts) {
    if (supply_watts <= MIN_SUPPLY_POWER_WATTS) {
        return std::nullopt;
    }
    return PERCENT * (output_watts - input_watts) / supply_watts;
}

/**
 * @brief   Moves a phase by whole turns to the one nearest the phase before it, so a curve of phases has no jumps.
 * @param[in] phase_degrees     Phase in degrees, as std::arg gives it.
 * @param[in] previous_degrees  Unwrapped phase of the point before.
 * @return  The phase plus the whole turns that bring it within half a turn of the one before.
 */
double UnwrapPhaseDegrees(const double phase_degrees, const double previous_degrees) {
    const double turns = std::round((previous_degrees - phase_degrees) / FULL_TURN_DEGREES);
    return phase_degrees + turns * FULL_TURN_DEGREES;
}

/**
 * @brief   Works out the figures of one point of a power sweep from its power waves.
 * @param[in] waves  The incident and the transmitted wave, the DC power of the supplies and the phase before.
 * @return  The input and output powers, the transducer gain, S21 with its unwrapped phase, the DC power and the PAE;
 *          the iterations are left at zero for the caller.
 */
PowerSweepPoint MeasurePowerSweepPoint(const PortWaves &waves) {
    const double input_watts = waves.Incident * waves.Incident / 2.0;
    const double output_watts = std::norm(waves.Transmitted) / 2.0;
    const std::complex<double> s21 =
        waves.Incident > 0.0 ? waves.Transmitted / waves.Incident : std::complex<double>(0.0, 0.0);
    const double magnitude = std::abs(s21);
    const double phase = std::arg(s21) * DEGREES_PER_RADIAN;
    return {.InputPowerDbm = WattsToDbm(input_watts),
            .OutputPowerDbm = WattsToDbm(output_watts),
            .GainDecibels = magnitude > 0.0 ? AMPLITUDE_DECIBELS_PER_DECADE * std::log10(magnitude) : POWER_FLOOR_DBM,
            .TransmissionS21 = s21,
            .PhaseDegrees = waves.PreviousPhaseDegrees ? UnwrapPhaseDegrees(phase, *waves.PreviousPhaseDegrees) : phase,
            .SupplyPowerWatts = waves.SupplyPowerWatts,
            .PowerAddedEfficiencyPercent =
                ComputePowerAddedEfficiencyPercent(input_watts, output_watts, waves.SupplyPowerWatts),
            .Iterations = 0};
}

/**
 * @brief   Finds the input power where the gain has fallen by 1 dB from the gain at the first point.
 * @details The compression is interpolated linearly in dB between the last point below 1 dB and the first one at or
 *          past it, which is exact where the gain falls in a straight line on the dB scale and close where the points
 *          are dense; the output power is the input power plus the small-signal gain less 1 dB.
 * @param[in] points  The points of the sweep, by rising input power; the first one is taken as small signal.
 * @return  The input and output power of the compression point, or none when the gain never falls by 1 dB.
 */
std::optional<CompressionPoint> FindOneDecibelCompression(const std::span<const PowerSweepPoint> points) {
    if (points.size() < 2) {
        return std::nullopt;
    }
    const double small_signal_gain = points.front().GainDecibels;
    for (std::size_t index = 1; index < points.size(); ++index) {
        const double compression = small_signal_gain - points[index].GainDecibels;
        if (compression < COMPRESSION_DECIBELS) {
            continue;
        }
        const PowerSweepPoint &before = points[index - 1];
        const double compression_before = small_signal_gain - before.GainDecibels;
        const double share = (COMPRESSION_DECIBELS - compression_before) / (compression - compression_before);
        const double input_dbm = before.InputPowerDbm + share * (points[index].InputPowerDbm - before.InputPowerDbm);
        return CompressionPoint{.InputPowerDbm = input_dbm,
                                .OutputPowerDbm = input_dbm + small_signal_gain - COMPRESSION_DECIBELS};
    }
    return std::nullopt;
}

/**
 * @brief   Lists what makes the compression point of a sweep doubtful or missing.
 * @param[in] points           The points of the sweep, by rising input power.
 * @param[in] has_compression  Whether a 1 dB compression point was found.
 * @param[in] is_complete      Whether the sweep reached its stop power; one that ended early may simply not have got
 *                             to the compression.
 * @return  A warning when the first point is not small signal, since the compression is measured from it, and one when
 *          a complete sweep never fell by 1 dB; empty when neither holds or the sweep has fewer than two points.
 */
std::vector<std::string> ListCompressionWarnings(const std::span<const PowerSweepPoint> points,
                                                 const bool has_compression,
                                                 const bool is_complete) {
    std::vector<std::string> warnings;
    if (points.size() < 2) {
        return warnings;
    }
    const double first_change = points[1].GainDecibels - points[0].GainDecibels;
    if (std::abs(first_change) > SMALL_SIGNAL_TOLERANCE_DECIBELS) {
        warnings.push_back(std::format("The gain changes by {:.2f} dB between the first two powers, so the first point "
                                       "is not small signal; start the sweep at a lower power",
                                       first_change));
    }
    if (!has_compression && is_complete) {
        warnings.emplace_back("The gain did not fall by 1 dB over the sweep, so it has no 1 dB compression point; "
                              "raise the stop power");
    }
    return warnings;
}

} // namespace Nodalys
