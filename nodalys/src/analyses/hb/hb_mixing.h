/**
 * @file    hb_mixing.h
 * @brief   The frequencies a harmonic balance solves for: the harmonics of one tone, or the mixing products of two
 *          tones mapped onto the harmonics of one artificial fundamental.
 * @details A two-tone balance keeps the products \f$m_1 f_1 + m_2 f_2\f$ of a box or a diamond truncation, one of each
 *          \f$\pm\f$ pair. The artificial frequency mapping gives each product the integer \f$k = \lambda_1 m_1 +
 *          \lambda_2 m_2\f$, which is a bijection from the kept products onto \f$0 \dots K\f$, and is linear, so a sum
 *          or a difference of products maps to the sum or the difference of their integers. A memoryless nonlinearity
 *          then mixes the products in the artificial time \f$\tau\f$, where tone \f$i\f$ runs at \f$\lambda_i\f$ cycles
 *          a period, as it mixes them in real time, and the one-tone transform and conversion matrices serve unchanged;
 *          only the derivative and the linear part read each product at its own real frequency.
 */

#ifndef NODALYS_HB_MIXING_H
#define NODALYS_HB_MIXING_H

#include "nodalys/analyses.h"
#include "nodalys/results.h"
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace Nodalys {

/**
 * @struct  MixingPlan
 * @brief   What each harmonic of the balance stands for: a harmonic of the one tone, or a mixing product of two.
 * @details Both vectors are indexed by the harmonic k of the (artificial) fundamental, from 0 to K.
 */
struct MixingPlan {
    int Tone1Step = 1; ///< \f$\lambda_1\f$: artificial harmonic step of the first tone.
    int Tone2Step = 0; ///< \f$\lambda_2\f$: artificial harmonic step of the second tone, zero for one tone.
    std::vector<MixingProduct> Products;
    /// Real angular frequency of each product in rad/s, signed: a product whose \f$m_1 f_1 + m_2 f_2\f$ is negative
    /// keeps its sign, so the derivative and the linear part act on the coefficients as they are stored.
    std::vector<double> AngularFrequencies;
};

/**
 * @struct  SourceTone
 * @brief   The tone an independent source follows and the harmonic of that tone it runs at.
 */
struct SourceTone {
    int Tone = 0;     ///< Zero-based: 0 for the first tone (the fundamental), 1 for the second.
    int Harmonic = 0; ///< Harmonic of the tone, zero for a DC source.

    /**
     * @brief   Compares two source tone assignments for equality.
     * @return  True when both the tone index and harmonic number match.
     */
    bool operator==(const SourceTone &) const = default;
};

// Harmonics of one frequency
[[nodiscard]] std::optional<int> FindHarmonicNumber(double frequency, double fundamental);
[[nodiscard]] double ToneFrequency(const HarmonicBalanceConfig &config, int tone);
[[nodiscard]] int ToneMaxHarmonic(const HarmonicBalanceConfig &config, int tone);

// Mixing plan
[[nodiscard]] std::size_t CountArtificialHarmonics(const HarmonicBalanceConfig &config);
MixingPlan ListHarmonics(int harmonics, double omega0);
MixingPlan ListMixingProducts(const HarmonicBalanceConfig &config);
[[nodiscard]] std::expected<void, std::string> ValidateSecondTone(const HarmonicBalanceConfig &config);

// Sources
[[nodiscard]] std::expected<SourceTone, std::string> AssignSourceTone(const HarmonicBalanceConfig &config,
                                                                      double source_frequency);

} // namespace Nodalys

#endif // NODALYS_HB_MIXING_H
