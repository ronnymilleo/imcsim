/**
 * @file    hb_mixing_tests.cpp
 * @brief   Tests for the artificial frequency mapping and per-tone source assignment of two-tone harmonic balance.
 */

#include "analyses/hb/hb_mixing.h"

#include "analyses/hb/hb_test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <set>
#include <utility>

namespace {

using Catch::Matchers::WithinRel;

/**
 * @brief   Checks that every slot `0..K` holds a unique kept product and covers all `+/-` pairs without gaps.
 */
void VerifyBijection(const Nodalys::HarmonicBalanceConfig &config,
                     const int expected_lambda1,
                     const int expected_lambda2,
                     const std::size_t expected_k) {
    REQUIRE(Nodalys::ValidateSecondTone(config).has_value());
    CHECK(Nodalys::CountArtificialHarmonics(config) == expected_k);

    const Nodalys::MixingPlan plan = Nodalys::ListMixingProducts(config);
    CHECK(plan.Tone1Step == expected_lambda1);
    CHECK(plan.Tone2Step == expected_lambda2);
    REQUIRE(plan.Products.size() == expected_k + 1U);
    REQUIRE(plan.AngularFrequencies.size() == expected_k + 1U);
    CHECK(plan.Products[0] == Nodalys::MixingProduct{0, 0});
    CHECK(plan.AngularFrequencies[0] == 0.0);

    std::set<std::pair<int, int>> covered;
    covered.emplace(0, 0);
    for (std::size_t k = 1; k <= expected_k; ++k) {
        const Nodalys::MixingProduct p = plan.Products[k];
        CHECK(static_cast<std::size_t>(expected_lambda1 * p.Tone1Order + expected_lambda2 * p.Tone2Order) == k);

        const double expected_omega = 2.0 * std::numbers::pi
                                    * (static_cast<double>(p.Tone1Order) * config.FundamentalFrequency
                                       + static_cast<double>(p.Tone2Order) * config.SecondTone->Frequency);
        CHECK_THAT(plan.AngularFrequencies[k], WithinRel(expected_omega, 1e-14));

        CHECK(covered.emplace(p.Tone1Order, p.Tone2Order).second);
        CHECK(covered.emplace(-p.Tone1Order, -p.Tone2Order).second);
    }
    CHECK(covered.size() == 2U * expected_k + 1U);
}

TEST_CASE("Diamond and box truncations map every kept mixing product onto 0..K without gaps", "[nodalys][hb][mixing]") {
    // Diamond order 3: 13 products, lambda = (3, 4), K = 12
    VerifyBijection({.FundamentalFrequency = 1e9,
                     .Harmonics = 3,
                     .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.1e9,
                                                                .Truncation = Nodalys::MixingTruncation::DIAMOND}},
                    3,
                    4,
                    12);

    // Diamond order 7: 57 products, lambda = (7, 8), K = 56
    VerifyBijection({.FundamentalFrequency = 1e9,
                     .Harmonics = 7,
                     .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.1e9,
                                                                .Truncation = Nodalys::MixingTruncation::DIAMOND}},
                    7,
                    8,
                    56);

    // Box N1 = 7, N2 = 3 (mixer: strong LO, weak RF): 53 products, lambda = (1, 15), K = 52
    VerifyBijection({.FundamentalFrequency = 1e9,
                     .Harmonics = 7,
                     .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.01e9,
                                                                .Harmonics = 3,
                                                                .Truncation = Nodalys::MixingTruncation::BOX}},
                    1,
                    15,
                    52);
}

TEST_CASE("Second-tone validation refuses non-positive, non-finite, equal or zero-order tones",
          "[nodalys][hb][mixing]") {
    CHECK_FALSE(
        Nodalys::ValidateSecondTone(
            {.FundamentalFrequency = 1e3, .Harmonics = 3, .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 0.0}})
            .has_value());
    CHECK_FALSE(Nodalys::ValidateSecondTone({.FundamentalFrequency = 1e3,
                                             .Harmonics = 3,
                                             .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = -50.0}})
                    .has_value());
    CHECK_FALSE(Nodalys::ValidateSecondTone(
                    {.FundamentalFrequency = 1e3,
                     .Harmonics = 3,
                     .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = std::numeric_limits<double>::quiet_NaN()}})
                    .has_value());
    CHECK_FALSE(
        Nodalys::ValidateSecondTone(
            {.FundamentalFrequency = 1e3, .Harmonics = 3, .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1e3}})
            .has_value());
    CHECK_FALSE(Nodalys::ValidateSecondTone({.FundamentalFrequency = 1e3,
                                             .Harmonics = 0,
                                             .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.2e3}})
                    .has_value());
    CHECK_FALSE(Nodalys::ValidateSecondTone(
                    {.FundamentalFrequency = 1e3,
                     .Harmonics = 3,
                     .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.2e3,
                                                                .Harmonics = 0,
                                                                .Truncation = Nodalys::MixingTruncation::BOX}})
                    .has_value());
}

TEST_CASE("Each source follows the tone its frequency is a harmonic of, preferring f1 when commensurate",
          "[nodalys][hb][mixing]") {
    const Nodalys::HarmonicBalanceConfig incommensurate{
        .FundamentalFrequency = 1e3,
        .Harmonics = 5,
        .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1e3 * std::numbers::sqrt2,
                                                   .Harmonics = 3,
                                                   .Truncation = Nodalys::MixingTruncation::BOX}};

    CHECK(Nodalys::AssignSourceTone(incommensurate, 0.0) == Nodalys::SourceTone{.Tone = 0, .Harmonic = 0});
    CHECK(Nodalys::AssignSourceTone(incommensurate, 3e3) == Nodalys::SourceTone{.Tone = 0, .Harmonic = 3});
    CHECK(Nodalys::AssignSourceTone(incommensurate, 2e3 * std::numbers::sqrt2)
          == Nodalys::SourceTone{.Tone = 1, .Harmonic = 2});

    // Exceeds N2 = 3 on the second tone
    const auto over_n2 = Nodalys::AssignSourceTone(incommensurate, 4e3 * std::numbers::sqrt2);
    REQUIRE_FALSE(over_n2.has_value());
    CHECK(over_n2.error().contains("exceeds"));

    // Neither a harmonic of f1 nor of f2
    const auto unrelated = Nodalys::AssignSourceTone(incommensurate, 1.75e3);
    REQUIRE_FALSE(unrelated.has_value());
    CHECK(unrelated.error().contains("not an integer multiple"));

    // Commensurate tones: 2 kHz is both 2 * f1 and 1 * f2, so it stays with f1 when f1 keeps harmonic 2
    const Nodalys::HarmonicBalanceConfig commensurate{
        .FundamentalFrequency = 1e3,
        .Harmonics = 3,
        .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 2e3, .Truncation = Nodalys::MixingTruncation::DIAMOND}};
    CHECK(Nodalys::AssignSourceTone(commensurate, 2e3) == Nodalys::SourceTone{.Tone = 0, .Harmonic = 2});
}

} // namespace
