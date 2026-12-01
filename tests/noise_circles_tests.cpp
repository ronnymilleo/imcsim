/**
 * @file    noise_circles_tests.cpp
 * @brief   Tests of the circles of constant noise figure of a two-port: every source on a circle gives its figure, the
 *          circles shrink to the optimum source at Fmin, and a flat noise figure has none.
 */

#include "results/noise_circles.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <complex>
#include <numbers>
#include <optional>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Complex = std::complex<double>;

constexpr double REFERENCE_OHMS = 50.0;

/// A low-noise transistor at a few gigahertz, as datasheets list one.
const Core::TwoPortNoise TRANSISTOR{.NoiseFigureDecibels = 1.4,
                                    .MinimumNoiseFigureDecibels = 0.8,
                                    .NoiseResistanceOhms = 12.0,
                                    .OptimumReflection = std::polar(0.45, 60.0 * std::numbers::pi / 180.0)};

/**
 * @brief   The noise figure with a source reflection, from the four noise parameters as Gonzalez gives it.
 */
double NoiseFigureAt(const Core::TwoPortNoise &noise, const Complex source) {
    const double minimum = std::pow(10.0, noise.MinimumNoiseFigureDecibels / 10.0);
    const double factor = minimum
                        + 4.0 * noise.NoiseResistanceOhms / REFERENCE_OHMS * std::norm(source - noise.OptimumReflection)
                              / ((1.0 - std::norm(source)) * std::norm(1.0 + noise.OptimumReflection));
    return 10.0 * std::log10(factor);
}

} // namespace

TEST_CASE("Every source on a noise circle gives its noise figure", "[noise_circles]") {
    const std::optional<GUI::NoiseCircle> circle = GUI::ComputeNoiseCircle(TRANSISTOR, 1.8, REFERENCE_OHMS);
    REQUIRE(circle.has_value());
    // The circle lies inside the chart, where every passive source is
    CHECK(std::abs(circle->Center) + circle->Radius < 1.0);
    for (const Complex source : GUI::SampleNoiseCircle(*circle)) {
        CHECK_THAT(NoiseFigureAt(TRANSISTOR, source), WithinAbs(1.8, 1e-9));
    }
}

TEST_CASE("The noise circles grow from the optimum source with the noise figure", "[noise_circles]") {
    // At Fmin the circle is the optimum source alone
    const std::optional<GUI::NoiseCircle> point = GUI::ComputeNoiseCircle(TRANSISTOR, 0.8, REFERENCE_OHMS);
    REQUIRE(point.has_value());
    CHECK_THAT(point->Radius, WithinAbs(0.0, 1e-12));
    CHECK_THAT(std::abs(point->Center - TRANSISTOR.OptimumReflection), WithinAbs(0.0, 1e-12));
    // Below Fmin no source reaches the figure
    CHECK_FALSE(GUI::ComputeNoiseCircle(TRANSISTOR, 0.7, REFERENCE_OHMS).has_value());

    const std::vector<GUI::NoiseCircle> circles = GUI::ComputeNoiseCircles(TRANSISTOR, REFERENCE_OHMS);
    REQUIRE(circles.size() == GUI::NOISE_CIRCLE_STEPS_DECIBELS.size());
    for (std::size_t index = 0; index < circles.size(); ++index) {
        CHECK_THAT(circles[index].NoiseFigureDecibels, WithinAbs(0.8 + GUI::NOISE_CIRCLE_STEPS_DECIBELS[index], 1e-12));
        if (index > 0) {
            CHECK(circles[index].Radius > circles[index - 1].Radius);
        }
    }
}

TEST_CASE("A noise figure that is the same for every source has no circles", "[noise_circles]") {
    // A lossless network: 0 dB whatever the source, with no noise resistance
    const Core::TwoPortNoise lossless{};
    CHECK(GUI::IsNoiseFigureFlat(lossless, REFERENCE_OHMS));
    CHECK(GUI::ComputeNoiseCircles(lossless, REFERENCE_OHMS).empty());
    CHECK_FALSE(GUI::IsNoiseFigureFlat(TRANSISTOR, REFERENCE_OHMS));
}
