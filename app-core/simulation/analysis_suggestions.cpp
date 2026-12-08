/**
 * @file    analysis_suggestions.cpp
 * @brief   Analysis settings suggested from the parts of a circuit: transient times and the AC sweep range.
 */

#include "simulation/analysis_suggestions.h"

#include "circuit/components/clock.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/source.h"
#include "circuit/components/transmission_line.h"
#include "simulation/check_harmonic_balance.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <ranges>
#include <span>
#include <vector>

namespace Core {

namespace {

/// Periods of the slowest source a suggested transient shows.
constexpr double SUGGESTED_PERIODS = 5.0;
/// Points a suggested transient takes in a period of the fastest source.
constexpr double POINTS_PER_PERIOD = 200.0;
/// A waveform that happens once, such as an exponential or piecewise linear one, shows its whole span with this much
/// room after it.
constexpr double ONE_SHOT_MARGIN = 1.2;
/// Decades a suggested AC sweep reaches past the lowest and the highest frequency the parts set.
constexpr double AC_MARGIN_DECADES = 2.0;
constexpr double MIN_AC_FREQUENCY = 1e-3;
constexpr double MAX_AC_FREQUENCY = 1e10;
/// Harmonics a suggested harmonic balance keeps at least, enough to show the shape of a distorted sine.
constexpr int DEFAULT_HARMONICS = 8;
/// Diamond order a suggested two-tone harmonic balance keeps at least, enough to cover third- and fifth-order spurs.
constexpr int DEFAULT_TWO_TONE_ORDER = 5;
constexpr int DEFAULT_BOX_SECOND_HARMONICS = 3;

/**
 * @brief   Rounds to the closest 1, 2 or 5 times a power of ten, below or above the value, so suggestions read well.
 */
double RoundToNiceStep(const double value, const bool up) {
    const double decade = std::pow(10.0, std::floor(std::log10(value)));
    constexpr auto STEPS = std::to_array({1.0, 2.0, 5.0, 10.0});
    if (up) {
        for (const double step : STEPS) {
            if (step * decade >= value * (1.0 - 1e-9)) {
                return step * decade;
            }
        }
        return 10.0 * decade;
    }
    for (const double step : STEPS | std::views::reverse) {
        if (step * decade <= value * (1.0 + 1e-9)) {
            return step * decade;
        }
    }
    return decade;
}

std::vector<double> ListPartValues(const Circuit &circuit, const ComponentType type) {
    std::vector<double> values;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (entry.Part->GetType() == type) {
            values.push_back(entry.Part->GetValue());
        }
    }
    return values;
}

/**
 * @brief   Corners of every resistor with every capacitor or inductor, resonances of every inductor with every
 *          capacitor, and the gain-bandwidth product of every op-amp.
 */
std::vector<double> ListCharacteristicFrequencies(const Circuit &circuit) {
    const std::vector<double> resistances = ListPartValues(circuit, ComponentType::RESISTOR);
    const std::vector<double> capacitances = ListPartValues(circuit, ComponentType::CAPACITOR);
    const std::vector<double> inductances = ListPartValues(circuit, ComponentType::INDUCTOR);
    constexpr double TWO_PI = 2.0 * std::numbers::pi;
    std::vector<double> frequencies;
    for (const double capacitance : capacitances) {
        for (const double resistance : resistances) {
            frequencies.push_back(1.0 / (TWO_PI * resistance * capacitance));
        }
        for (const double inductance : inductances) {
            frequencies.push_back(1.0 / (TWO_PI * std::sqrt(inductance * capacitance)));
        }
    }
    for (const double inductance : inductances) {
        for (const double resistance : resistances) {
            frequencies.push_back(resistance / (TWO_PI * inductance));
        }
    }
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (entry.Part->GetType() == ComponentType::OP_AMP) {
            const auto &op_amp = static_cast<const OpAmp &>(*entry.Part);
            frequencies.push_back(op_amp.IsIdeal() ? op_amp.GetIdealBandwidth() : op_amp.GetParameters().GainBandwidth);
        } else if (entry.Part->GetType() == ComponentType::TRANSMISSION_LINE) {
            const auto &line = static_cast<const TransmissionLine &>(*entry.Part);
            frequencies.push_back(line.GetQuarterWaveFrequency());
        }
    }
    return frequencies;
}

/// What the sources of a circuit say about time: the periods of the repeating waveforms, the spans of those that
/// happen once, and the longest delay before a waveform starts.
struct Waveforms {
    std::vector<double> Periods;
    std::vector<double> Spans;
    double LongestDelay = 0.0;
};

void AddSourceWaveform(const Source &source, Waveforms &waveforms) {
    switch (source.GetSourceType()) {
    case Source::SourceType::DC:
        break;
    case Source::SourceType::AC:
        waveforms.Periods.push_back(1.0 / source.GetAC().Frequency);
        break;
    case Source::SourceType::PULSE:
        waveforms.Periods.push_back(source.GetPulse().Period);
        waveforms.LongestDelay = std::max(waveforms.LongestDelay, source.GetPulse().Delay);
        break;
    case Source::SourceType::EXP: {
        const EXPParameters &exp = source.GetEXP();
        waveforms.Spans.push_back(exp.FallDelay + 5.0 * exp.FallTimeConstant);
        break;
    }
    case Source::SourceType::SFFM:
        waveforms.Periods.push_back(1.0 / source.GetSFFM().CarrierFrequency);
        waveforms.Periods.push_back(1.0 / source.GetSFFM().SignalFrequency);
        break;
    case Source::SourceType::AM:
        waveforms.Periods.push_back(1.0 / source.GetAM().CarrierFrequency);
        waveforms.Periods.push_back(1.0 / source.GetAM().ModulatingFrequency);
        waveforms.LongestDelay = std::max(waveforms.LongestDelay, source.GetAM().Delay);
        break;
    case Source::SourceType::PWL: {
        const PWLParameters &pwl = source.GetPWL();
        if (pwl.Points.size() >= 2) {
            waveforms.Spans.push_back(pwl.Points.back().Time);
        }
        break;
    }
    case Source::SourceType::NOISE:
    case Source::SourceType::RANDOM:
    default:
        // Noise has no period or span to show; the other sources of the circuit set the stop time
        break;
    }
}

/**
 * @brief   A clock is a periodic source like a pulse one, with its period and its start delay.
 */
void AddWaveform(const Component &part, Waveforms &waveforms) {
    if (part.GetType() == ComponentType::CLOCK) {
        const ClockParameters &clock = static_cast<const Clock &>(part).GetParameters();
        waveforms.Periods.push_back(1.0 / clock.Frequency);
        waveforms.LongestDelay = std::max(waveforms.LongestDelay, clock.StartDelay);
        return;
    }
    if (const auto *source = dynamic_cast<const Source *>(&part)) {
        AddSourceWaveform(*source, waveforms);
    }
}

/**
 * @brief   Finds the highest harmonic of a candidate fundamental among a set of frequencies.
 * @return  The highest harmonic number, or none when a frequency is no harmonic of the candidate up to
 *          MAX_HARMONIC_BALANCE_HARMONICS.
 */
std::optional<int> FindHighestHarmonic(const std::span<const double> frequencies, const double fundamental) {
    int highest = 1;
    for (const double frequency : frequencies) {
        const std::optional<int> harmonic = FindHarmonicNumber(frequency, fundamental);
        if (!harmonic || *harmonic > MAX_HARMONIC_BALANCE_HARMONICS) {
            return std::nullopt;
        }
        highest = std::max(highest, *harmonic);
    }
    return highest;
}

/**
 * @brief   Builds two-tone harmonic balance settings that cover two tone harmonic bounds inside the product cap.
 */
std::optional<HarmonicBalanceSettings>
MakeTwoToneSuggestion(const double f1, const int max_h1, const double f2, const int max_h2) {
    if (std::abs(f2 - f1) <= HARMONIC_RATIO_TOLERANCE * std::max(f1, f2)) {
        return std::nullopt;
    }
    const int diamond_order = std::max({DEFAULT_TWO_TONE_ORDER, max_h1, max_h2});
    HarmonicBalanceSettings diamond{
        .FundamentalFrequency = f1,
        .Harmonics = diamond_order,
        .SecondTone = {.IsEnabled = true,
                       .Frequency = f2,
                       .Harmonics = std::max(DEFAULT_BOX_SECOND_HARMONICS, max_h2),
                       .Truncation = MixingTruncation::DIAMOND},
    };
    if (CountArtificialHarmonics(diamond) <= MAX_HARMONIC_BALANCE_PRODUCTS) {
        return diamond;
    }
    HarmonicBalanceSettings box{
        .FundamentalFrequency = f1,
        .Harmonics = std::max(DEFAULT_TWO_TONE_ORDER, max_h1),
        .SecondTone = {.IsEnabled = true,
                       .Frequency = f2,
                       .Harmonics = std::max(DEFAULT_BOX_SECOND_HARMONICS, max_h2),
                       .Truncation = MixingTruncation::BOX},
    };
    if (CountArtificialHarmonics(box) <= MAX_HARMONIC_BALANCE_PRODUCTS) {
        return box;
    }
    return std::nullopt;
}

/**
 * @brief   Finds two fundamentals whose kept harmonics cover all periodic source frequencies.
 */
std::optional<HarmonicBalanceSettings> FindTwoToneFundamentals(const std::span<const double> frequencies) {
    const double lowest1 = *std::ranges::min_element(frequencies);
    std::vector<double> remaining;
    for (int div1 = 1; div1 <= MAX_HARMONIC_BALANCE_HARMONICS; ++div1) {
        const double f1 = lowest1 / static_cast<double>(div1);
        int max_h1 = 1;
        remaining.clear();
        for (const double frequency : frequencies) {
            const std::optional<int> h1 = FindHarmonicNumber(frequency, f1);
            if (h1 && *h1 <= MAX_HARMONIC_BALANCE_HARMONICS) {
                max_h1 = std::max(max_h1, *h1);
            } else {
                remaining.push_back(frequency);
            }
        }
        if (remaining.empty()) {
            continue;
        }
        const double lowest2 = *std::ranges::min_element(remaining);
        for (int div2 = 1; div2 <= MAX_HARMONIC_BALANCE_HARMONICS; ++div2) {
            const double f2 = lowest2 / static_cast<double>(div2);
            if (const std::optional<int> max_h2 = FindHighestHarmonic(remaining, f2)) {
                if (std::optional<HarmonicBalanceSettings> suggestion =
                        MakeTwoToneSuggestion(f1, max_h1, f2, *max_h2)) {
                    return suggestion;
                }
            }
        }
    }
    return std::nullopt;
}

/**
 * @brief   Finds a single fundamental when all periodic sources share one up to 64 harmonics, else a two-tone pair.
 * @param[in] frequencies  Frequencies of the periodic parts, in hertz, above 0; at least one.
 * @return  Suggested one-tone or two-tone harmonic balance settings.
 */
HarmonicBalanceSettings SuggestFromPeriodicFrequencies(const std::span<const double> frequencies) {
    const double lowest = *std::ranges::min_element(frequencies);
    for (int divisor = 1; divisor <= MAX_HARMONIC_BALANCE_HARMONICS; ++divisor) {
        const double candidate = lowest / static_cast<double>(divisor);
        if (const std::optional<int> highest = FindHighestHarmonic(frequencies, candidate)) {
            return {.FundamentalFrequency = candidate, .Harmonics = std::max(DEFAULT_HARMONICS, *highest)};
        }
    }
    if (std::optional<HarmonicBalanceSettings> two_tone = FindTwoToneFundamentals(frequencies)) {
        return *two_tone;
    }
    return {.FundamentalFrequency = lowest, .Harmonics = DEFAULT_HARMONICS};
}

} // namespace

/**
 * @brief   Suggests transient times from the waveforms of the sources of a circuit.
 * @param[in] circuit  Circuit to simulate.
 * @return  A stop time of five periods of the slowest source, after the longest pulse delay, and a step of a 200th
 *          of the period of the fastest, both rounded to 1, 2 or 5 times a power of ten; no value without a source
 *          with a waveform.
 * @note    A sine, pulse, clock, SFFM or AM source sets a period. The exponential and piecewise linear waveforms
 *          happen once, so the stop time covers their span with a little room, and the step a 200th of it.
 */
std::optional<TransientSettings> SuggestTransientSettings(const Circuit &circuit) {
    Waveforms waveforms;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        AddWaveform(*entry.Part, waveforms);
    }
    if (waveforms.Periods.empty() && waveforms.Spans.empty()) {
        return std::nullopt;
    }
    double stop_time = 0.0;
    double shortest = std::numeric_limits<double>::max();
    if (!waveforms.Periods.empty()) {
        const auto [shortest_period, longest_period] = std::ranges::minmax(waveforms.Periods);
        stop_time = waveforms.LongestDelay + SUGGESTED_PERIODS * longest_period;
        shortest = shortest_period;
    }
    if (!waveforms.Spans.empty()) {
        const auto [shortest_span, longest_span] = std::ranges::minmax(waveforms.Spans);
        stop_time = std::max(stop_time, ONE_SHOT_MARGIN * longest_span);
        shortest = std::min(shortest, shortest_span);
    }
    return TransientSettings{.StopTime = RoundToNiceStep(stop_time, true),
                             .TimeStep = RoundToNiceStep(shortest / POINTS_PER_PERIOD, false)};
}

/**
 * @brief   Suggests an AC sweep range around the frequencies the parts of a circuit set.
 * @param[in] circuit  Circuit to simulate.
 * @return  A range from two decades below the lowest RC, RL or LC corner, or op-amp gain-bandwidth product, to
 *          two decades above the highest, on whole decades and within 1 mHz to 10 GHz; no value when no part sets
 *          a frequency. The points per decade keep their default.
 */
std::optional<ACSweepSettings> SuggestACSweepSettings(const Circuit &circuit) {
    const std::vector<double> frequencies = ListCharacteristicFrequencies(circuit);
    if (frequencies.empty()) {
        return std::nullopt;
    }
    const auto [lowest, highest] = std::ranges::minmax(frequencies);
    const double start = std::pow(10.0, std::floor(std::log10(lowest) - AC_MARGIN_DECADES));
    const double stop = std::pow(10.0, std::ceil(std::log10(highest) + AC_MARGIN_DECADES));
    return ACSweepSettings{.StartFrequency = std::clamp(start, MIN_AC_FREQUENCY, MAX_AC_FREQUENCY),
                           .StopFrequency = std::clamp(stop, MIN_AC_FREQUENCY, MAX_AC_FREQUENCY)};
}

/**
 * @brief   Suggests one-tone or two-tone harmonic balance settings from the periodic sources and clocks in the circuit.
 * @param[in] circuit  Circuit to inspect, including sources inside blocks.
 * @return  One-tone settings when a common fundamental divides all periodic sources up to 64 harmonics, two-tone
 *          settings when two tones cover them, or none when the circuit has no periodic sources.
 */
std::optional<HarmonicBalanceSettings> SuggestHarmonicBalanceSettings(const Circuit &circuit) {
    std::vector<double> frequencies;
    for (const Component *part : CollectParts(circuit)) {
        const HarmonicDrive drive = GetHarmonicDrive(*part);
        if (drive.Kind == HarmonicDriveKind::PERIODIC && drive.Frequency > 0.0) {
            frequencies.push_back(drive.Frequency);
        }
    }
    if (frequencies.empty()) {
        return std::nullopt;
    }
    return SuggestFromPeriodicFrequencies(frequencies);
}

} // namespace Core
