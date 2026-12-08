/**
 * @file    check_harmonic_balance.cpp
 * @brief   Checks the settings and the frequency grid of a harmonic balance before it runs.
 */

#include "simulation/check_harmonic_balance.h"

#include "circuit/circuit.h"
#include "circuit/components/clock.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/source.h"
#include "circuit/components/subcircuit.h"
#include "simulation/analysis_settings.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace Core {

namespace {

bool IsPowerOfTwo(const int value) {
    return value > 0 && (value & (value - 1)) == 0;
}

std::optional<std::string> CheckTwoToneSourceRatio(const std::string_view name,
                                                   const double source_frequency,
                                                   const HarmonicBalanceSettings &settings) {
    const int max1 = settings.Harmonics;
    const int max2 =
        settings.SecondTone.Truncation == MixingTruncation::BOX ? settings.SecondTone.Harmonics : settings.Harmonics;
    const std::optional<int> harmonic1 = FindHarmonicNumber(source_frequency, settings.FundamentalFrequency);
    if (harmonic1 && *harmonic1 <= max1) {
        return std::nullopt;
    }
    const std::optional<int> harmonic2 = FindHarmonicNumber(source_frequency, settings.SecondTone.Frequency);
    if (harmonic2 && *harmonic2 <= max2) {
        return std::nullopt;
    }
    if (harmonic1) {
        return std::format("{} runs at {} Hz (harmonic {} of the first tone), which exceeds the {} configured "
                           "harmonics",
                           name,
                           source_frequency,
                           *harmonic1,
                           max1);
    }
    if (harmonic2) {
        return std::format("{} runs at {} Hz (harmonic {} of the second tone), which exceeds the {} configured "
                           "second-tone harmonics",
                           name,
                           source_frequency,
                           *harmonic2,
                           max2);
    }
    return std::format("{} runs at {} Hz, which is not an integer multiple of either tone ({} Hz or {} Hz)",
                       name,
                       source_frequency,
                       settings.FundamentalFrequency,
                       settings.SecondTone.Frequency);
}

std::optional<std::string> CheckSourceHarmonicRatio(const std::string_view name,
                                                    const double source_frequency,
                                                    const HarmonicBalanceSettings &settings) {
    if (!std::isfinite(source_frequency) || source_frequency <= 0.0) {
        return std::format("The frequency of {} must be positive for harmonic balance", name);
    }
    if (settings.SecondTone.IsEnabled) {
        return CheckTwoToneSourceRatio(name, source_frequency, settings);
    }
    const std::optional<int> harmonic = FindHarmonicNumber(source_frequency, settings.FundamentalFrequency);
    if (!harmonic) {
        return std::format("{} runs at {} Hz, which is not an integer multiple of the fundamental {} Hz",
                           name,
                           source_frequency,
                           settings.FundamentalFrequency);
    }
    if (*harmonic > settings.Harmonics) {
        return std::format("{} runs at {} Hz (harmonic {}), which exceeds the {} configured harmonics",
                           name,
                           source_frequency,
                           *harmonic,
                           settings.Harmonics);
    }
    return std::nullopt;
}

/**
 * @brief   Explains why a source whose waveform harmonic balance cannot represent stops the analysis.
 * @param[in] part  A source with an unsupported waveform.
 */
std::string DescribeUnsupportedWaveform(const Component &part) {
    const auto &source = static_cast<const Source &>(part);
    return std::format("{} uses a {} waveform, which harmonic balance does not support",
                       part.GetName(),
                       GetSourceTypeName(source.GetSourceType()));
}

HarmonicDrive GetSourceDrive(const Source &source) {
    switch (source.GetSourceType()) {
    case Source::SourceType::DC:
        return {};
    case Source::SourceType::AC: {
        const ACParameters &ac = source.GetAC();
        if (ac.Amplitude == 0.0) {
            return {};
        }
        return {.Kind = HarmonicDriveKind::PERIODIC, .Frequency = ac.Frequency};
    }
    case Source::SourceType::PULSE: {
        const PulseParameters &pulse = source.GetPulse();
        if (pulse.High == pulse.Low) {
            return {};
        }
        return {.Kind = HarmonicDriveKind::PERIODIC, .Frequency = pulse.Period > 0.0 ? 1.0 / pulse.Period : 0.0};
    }
    case Source::SourceType::EXP:
    case Source::SourceType::SFFM:
    case Source::SourceType::AM:
    case Source::SourceType::PWL:
    case Source::SourceType::NOISE:
    case Source::SourceType::RANDOM:
    default:
        return {.Kind = HarmonicDriveKind::UNSUPPORTED};
    }
}

} // namespace

/**
 * @brief   Checks the fundamental frequency, harmonic count, sample grid, and periodic sources for harmonic balance.
 * @param[in] circuit   Circuit to simulate, including any sources inside blocks.
 * @param[in] settings  Fundamental frequency, number of harmonics, and optional power-of-two sample count.
 * @return  The reason harmonic balance cannot run on those settings, or no value when every check passes.
 */
std::optional<std::string> CheckHarmonicBalanceSettings(const Circuit &circuit,
                                                        const HarmonicBalanceSettings &settings) {
    if (std::optional<std::string> error = CheckHarmonicBalanceGrid(settings)) {
        return error;
    }
    for (const Component *part : CollectParts(circuit)) {
        const HarmonicDrive drive = GetHarmonicDrive(*part);
        if (drive.Kind == HarmonicDriveKind::UNSUPPORTED) {
            return DescribeUnsupportedWaveform(*part);
        }
        if (drive.Kind == HarmonicDriveKind::PERIODIC) {
            if (std::optional<std::string> error =
                    CheckSourceHarmonicRatio(part->GetName(), drive.Frequency, settings)) {
                return error;
            }
        }
    }
    return std::nullopt;
}

/**
 * @brief   Checks the frequency grid of a harmonic balance alone, without a circuit, as a file is read.
 * @param[in] settings  Tone frequencies, harmonic orders, and optional power-of-two sample count.
 * @return  The reason the grid cannot be solved, or no value when it can.
 */
std::optional<std::string> CheckHarmonicBalanceGrid(const HarmonicBalanceSettings &settings) {
    if (!std::isfinite(settings.FundamentalFrequency) || settings.FundamentalFrequency <= 0.0) {
        return "The fundamental frequency must be positive";
    }
    if (settings.Harmonics < 1 || settings.Harmonics > MAX_HARMONIC_BALANCE_HARMONICS) {
        return std::format("The number of harmonics must be between 1 and {}", MAX_HARMONIC_BALANCE_HARMONICS);
    }
    if (settings.SecondTone.IsEnabled) {
        if (std::optional<std::string> error = CheckSecondTone(settings.SecondTone)) {
            return error;
        }
        const double scale = std::max(settings.FundamentalFrequency, settings.SecondTone.Frequency);
        if (std::abs(settings.SecondTone.Frequency - settings.FundamentalFrequency)
            <= HARMONIC_RATIO_TOLERANCE * scale) {
            return "The second tone frequency must differ from the fundamental frequency";
        }
    }
    const int harmonics = CountArtificialHarmonics(settings);
    if (harmonics > MAX_HARMONIC_BALANCE_PRODUCTS) {
        return std::format("The two-tone harmonic balance keeps {} mixing products, more than the {} allowed; use "
                           "fewer harmonics",
                           harmonics,
                           MAX_HARMONIC_BALANCE_PRODUCTS);
    }
    if (settings.Samples != 0
        && (!IsPowerOfTwo(settings.Samples) || settings.Samples <= 2 * harmonics
            || settings.Samples > MAX_HARMONIC_BALANCE_SAMPLES)) {
        return std::format("The sample count must be 0 (automatic) or a power of two greater than {} (up to {})",
                           2 * harmonics,
                           MAX_HARMONIC_BALANCE_SAMPLES);
    }
    return std::nullopt;
}

/**
 * @brief   Checks the stored parameters of a second tone, whether or not the tone is currently switched on.
 * @param[in] tone  Second tone frequency, truncation shape, and box harmonic order.
 * @return  The first reason the second tone parameters are out of range, or no value when they are valid.
 */
std::optional<std::string> CheckSecondTone(const HarmonicBalanceTone &tone) {
    if (!std::isfinite(tone.Frequency) || tone.Frequency <= 0.0) {
        return "The second tone frequency must be positive";
    }
    if (tone.Harmonics < 1 || tone.Harmonics > MAX_HARMONIC_BALANCE_HARMONICS) {
        return std::format("The second tone harmonics must be between 1 and {}", MAX_HARMONIC_BALANCE_HARMONICS);
    }
    switch (tone.Truncation) {
    case MixingTruncation::DIAMOND:
    case MixingTruncation::BOX:
        return std::nullopt;
    default:
        return "The second tone truncation must be diamond or box";
    }
}

/**
 * @brief   Counts the positive artificial harmonics or mixing products above DC that a balance solves for.
 * @param[in] settings  One-tone or two-tone harmonic balance settings.
 * @return  \f$H\f$ for one tone, \f$N(N+1)\f$ for a diamond of order \f$N\f$, or \f$2 N_1 N_2 + N_1 + N_2\f$ for a box.
 */
int CountArtificialHarmonics(const HarmonicBalanceSettings &settings) {
    const int n1 = std::max(0, settings.Harmonics);
    if (!settings.SecondTone.IsEnabled) {
        return n1;
    }
    switch (settings.SecondTone.Truncation) {
    case MixingTruncation::DIAMOND:
        return n1 * (n1 + 1);
    case MixingTruncation::BOX: {
        const int n2 = std::max(0, settings.SecondTone.Harmonics);
        return 2 * n1 * n2 + n1 + n2;
    }
    default:
        return 0;
    }
}

/**
 * @brief   Finds which harmonic of a fundamental a frequency is.
 * @param[in] frequency    Frequency of a periodic source, in hertz.
 * @param[in] fundamental  Fundamental frequency, in hertz, above 0.
 * @return  The harmonic number, from 1, or none when the frequency is no integer multiple of the fundamental within
 *          HARMONIC_RATIO_TOLERANCE.
 */
std::optional<int> FindHarmonicNumber(const double frequency, const double fundamental) {
    const double ratio = frequency / fundamental;
    const double nearest = std::round(ratio);
    if (!std::isfinite(ratio) || nearest < 1.0 || std::abs(ratio - nearest) > HARMONIC_RATIO_TOLERANCE * nearest) {
        return std::nullopt;
    }
    return static_cast<int>(nearest);
}

/**
 * @brief   Tells whether a part drives a harmonic balance, and at which frequency.
 * @param[in] part  Any part of the circuit.
 * @return  PERIODIC with the frequency for a clock, an AC source of non-zero amplitude or a pulse train whose levels
 *          differ; UNSUPPORTED for a source whose waveform does not repeat; NONE for everything else.
 */
HarmonicDrive GetHarmonicDrive(const Component &part) {
    if (part.GetType() == ComponentType::CLOCK) {
        return {.Kind = HarmonicDriveKind::PERIODIC,
                .Frequency = static_cast<const Clock &>(part).GetParameters().Frequency};
    }
    if (!IsSource(part.GetType())) {
        return {};
    }
    return GetSourceDrive(static_cast<const Source &>(part));
}

} // namespace Core
