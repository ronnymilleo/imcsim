/**
 * @file    hb_mixing.cpp
 * @brief   The frequencies a harmonic balance solves for: the harmonics of one tone, or the mixing products of two
 *          tones mapped onto the harmonics of one artificial fundamental.
 */

#include "analyses/hb/hb_mixing.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>
#include <numbers>

namespace Nodalys {

namespace {

/// Relative tolerance within which a frequency ratio counts as a whole harmonic multiple or two tones count as equal.
constexpr double FREQ_RATIO_RELTOL = 1e-9;

std::expected<SourceTone, std::string> AssignSingleToneSource(const HarmonicBalanceConfig &config,
                                                              const double source_frequency) {
    const std::optional<int> h1 = FindHarmonicNumber(source_frequency, config.FundamentalFrequency);
    if (!h1) {
        return std::unexpected(std::format("Source frequency {} Hz is not an integer multiple of fundamental {} Hz "
                                           "for single-tone Harmonic Balance",
                                           source_frequency,
                                           config.FundamentalFrequency));
    }
    if (*h1 > config.Harmonics) {
        return std::unexpected(std::format("Source frequency {} Hz (harmonic {}) exceeds configured Harmonics = {}",
                                           source_frequency,
                                           *h1,
                                           config.Harmonics));
    }
    return SourceTone{.Tone = 0, .Harmonic = *h1};
}

std::expected<SourceTone, std::string> AssignTwoToneSource(const HarmonicBalanceConfig &config,
                                                           const HarmonicBalanceTone &second,
                                                           const double source_frequency) {
    const std::optional<int> h1 = FindHarmonicNumber(source_frequency, config.FundamentalFrequency);
    const int max1 = ToneMaxHarmonic(config, 0);
    if (h1 && *h1 <= max1) {
        return SourceTone{.Tone = 0, .Harmonic = *h1};
    }
    const std::optional<int> h2 = FindHarmonicNumber(source_frequency, second.Frequency);
    const int max2 = ToneMaxHarmonic(config, 1);
    if (h2 && *h2 <= max2) {
        return SourceTone{.Tone = 1, .Harmonic = *h2};
    }
    if (h1) {
        return std::unexpected(
            std::format("Source frequency {} Hz (harmonic {} of f1 = {} Hz) exceeds configured Harmonics = {}",
                        source_frequency,
                        *h1,
                        config.FundamentalFrequency,
                        max1));
    }
    if (h2) {
        return std::unexpected(std::format(
            "Source frequency {} Hz (harmonic {} of f2 = {} Hz) exceeds configured second-tone harmonics = {}",
            source_frequency,
            *h2,
            second.Frequency,
            max2));
    }
    return std::unexpected(std::format("Source frequency {} Hz is not an integer multiple of either tone ({} Hz or "
                                       "{} Hz)",
                                       source_frequency,
                                       config.FundamentalFrequency,
                                       second.Frequency));
}

} // namespace

/**
 * @brief   Finds which positive integer harmonic of a fundamental a frequency sits on.
 * @param[in] frequency    Candidate source frequency in hertz.
 * @param[in] fundamental  Fundamental tone frequency in hertz.
 * @return  Positive harmonic index \f$h \ge 1\f$, or empty when the ratio is not an integer within tolerance.
 */
std::optional<int> FindHarmonicNumber(const double frequency, const double fundamental) {
    if (!std::isfinite(frequency) || !std::isfinite(fundamental) || frequency <= 0.0 || fundamental <= 0.0) {
        return std::nullopt;
    }
    const double ratio = frequency / fundamental;
    const double nearest = std::round(ratio);
    if (nearest < 1.0 || nearest > static_cast<double>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    if (std::abs(ratio - nearest) > FREQ_RATIO_RELTOL * nearest) {
        return std::nullopt;
    }
    return static_cast<int>(nearest);
}

/**
 * @brief   Returns the fundamental frequency in hertz of one of the tones of the balance.
 * @param[in] config  Harmonic balance configuration.
 * @param[in] tone    Zero for the first tone, one for the second.
 * @return  Tone frequency in hertz.
 */
double ToneFrequency(const HarmonicBalanceConfig &config, const int tone) {
    if (tone == 1 && config.SecondTone.has_value()) {
        return config.SecondTone->Frequency;
    }
    return config.FundamentalFrequency;
}

/**
 * @brief   Returns the highest harmonic order kept for one of the tones of the balance.
 * @param[in] config  Harmonic balance configuration.
 * @param[in] tone    Zero for the first tone, one for the second.
 * @return  Highest kept harmonic \f$N_i\f$ of that tone.
 */
int ToneMaxHarmonic(const HarmonicBalanceConfig &config, const int tone) {
    if (tone == 1 && config.SecondTone.has_value() && config.SecondTone->Truncation == MixingTruncation::BOX) {
        return config.SecondTone->Harmonics;
    }
    return config.Harmonics;
}

/**
 * @brief   Counts the positive artificial harmonics \f$K\f$ that the balance solves above DC.
 * @param[in] config  Harmonic balance configuration.
 * @return  \f$H\f$ for one tone, \f$N(N+1)\f$ for a diamond of order \f$N\f$, or \f$2 N_1 N_2 + N_1 + N_2\f$ for a box.
 */
std::size_t CountArtificialHarmonics(const HarmonicBalanceConfig &config) {
    const auto n1 = static_cast<std::size_t>(std::max(0, config.Harmonics));
    if (!config.SecondTone.has_value()) {
        return n1;
    }
    switch (config.SecondTone->Truncation) {
    case MixingTruncation::DIAMOND:
        return n1 * (n1 + 1U);
    case MixingTruncation::BOX: {
        const auto n2 = static_cast<std::size_t>(std::max(0, config.SecondTone->Harmonics));
        return 2U * n1 * n2 + n1 + n2;
    }
    default:
        return 0U;
    }
}

/**
 * @brief   Builds the mixing plan of a one-tone balance up to a harmonic count.
 * @param[in] harmonics  Highest harmonic order \f$H \ge 0\f$.
 * @param[in] omega0     Angular fundamental frequency in rad/s.
 * @return  Plan with \f$(k, 0)\f$ and \f$k \omega_0\f$ for \f$k = 0 \dots H\f$.
 */
MixingPlan ListHarmonics(const int harmonics, const double omega0) {
    const auto count = static_cast<std::size_t>(std::max(0, harmonics)) + 1U;
    MixingPlan plan;
    plan.Tone1Step = 1;
    plan.Tone2Step = 0;
    plan.Products.resize(count);
    plan.AngularFrequencies.resize(count);
    for (std::size_t k = 0; k < count; ++k) {
        plan.Products[k] = {.Tone1Order = static_cast<int>(k), .Tone2Order = 0};
        plan.AngularFrequencies[k] = static_cast<double>(k) * omega0;
    }
    return plan;
}

/**
 * @brief   Builds the mixing plan of a one-tone or two-tone harmonic balance.
 * @param[in] config  Validated harmonic balance configuration.
 * @return  Bijection from artificial harmonic \f$0 \dots K\f$ onto the kept mixing products and signed \f$\omega_k\f$.
 */
MixingPlan ListMixingProducts(const HarmonicBalanceConfig &config) {
    if (!config.SecondTone.has_value()) {
        return ListHarmonics(config.Harmonics, 2.0 * std::numbers::pi * config.FundamentalFrequency);
    }

    const HarmonicBalanceTone &second = *config.SecondTone;
    const int n1 = config.Harmonics;
    const bool is_diamond = second.Truncation == MixingTruncation::DIAMOND;
    const int n2 = is_diamond ? n1 : second.Harmonics;
    const int lambda1 = is_diamond ? n1 : 1;
    const int lambda2 = is_diamond ? (n1 + 1) : (2 * n1 + 1);

    const std::size_t count = CountArtificialHarmonics(config) + 1U;
    MixingPlan plan;
    plan.Tone1Step = lambda1;
    plan.Tone2Step = lambda2;
    plan.Products.resize(count);
    plan.AngularFrequencies.resize(count);

    for (int m1 = -n1; m1 <= n1; ++m1) {
        for (int m2 = -n2; m2 <= n2; ++m2) {
            if (is_diamond && std::abs(m1) + std::abs(m2) > n1) {
                continue;
            }
            const int k = lambda1 * m1 + lambda2 * m2;
            if (k < 0) {
                continue;
            }
            const auto slot = static_cast<std::size_t>(k);
            plan.Products[slot] = {.Tone1Order = m1, .Tone2Order = m2};
            plan.AngularFrequencies[slot] =
                2.0 * std::numbers::pi
                * (static_cast<double>(m1) * config.FundamentalFrequency + static_cast<double>(m2) * second.Frequency);
        }
    }
    return plan;
}

/**
 * @brief   Checks the frequency and truncation orders of an optional second tone.
 * @param[in] config  Harmonic balance configuration, whose first tone and harmonic count have been checked.
 * @return  Nothing, or why the second tone is refused.
 */
std::expected<void, std::string> ValidateSecondTone(const HarmonicBalanceConfig &config) {
    if (!config.SecondTone.has_value()) {
        return {};
    }
    const HarmonicBalanceTone &second = *config.SecondTone;
    if (!std::isfinite(second.Frequency) || second.Frequency <= 0.0) {
        return std::unexpected("Two-tone Harmonic Balance requires a positive finite second tone frequency");
    }
    if (config.Harmonics < 1) {
        return std::unexpected("Two-tone Harmonic Balance requires at least 1 harmonic order");
    }
    switch (second.Truncation) {
    case MixingTruncation::DIAMOND:
        break;
    case MixingTruncation::BOX:
        if (second.Harmonics < 1) {
            return std::unexpected("Two-tone box truncation requires at least 1 harmonic for the second tone");
        }
        break;
    default:
        return std::unexpected("Unsupported two-tone mixing truncation");
    }
    if (std::abs(second.Frequency - config.FundamentalFrequency)
        <= FREQ_RATIO_RELTOL * std::max(second.Frequency, config.FundamentalFrequency)) {
        return std::unexpected("Two-tone Harmonic Balance requires two distinct tone frequencies");
    }
    return {};
}

/**
 * @brief   Picks which tone an independent source follows and checks that its harmonic is kept by the truncation.
 * @details When the two tones are commensurate and both keep the source frequency, the source stays with the first
 *          tone.
 * @param[in] config            Harmonic balance configuration.
 * @param[in] source_frequency  Fundamental frequency of the source in hertz, or non-positive for DC.
 * @return  The tone and harmonic index of the source, or why the source cannot run in this balance.
 */
std::expected<SourceTone, std::string> AssignSourceTone(const HarmonicBalanceConfig &config,
                                                        const double source_frequency) {
    if (source_frequency <= 0.0) {
        return SourceTone{.Tone = 0, .Harmonic = 0};
    }
    if (!config.SecondTone.has_value()) {
        return AssignSingleToneSource(config, source_frequency);
    }
    return AssignTwoToneSource(config, *config.SecondTone, source_frequency);
}

} // namespace Nodalys
