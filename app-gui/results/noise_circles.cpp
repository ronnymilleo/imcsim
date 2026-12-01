/**
 * @file    noise_circles.cpp
 * @brief   The circles of constant noise figure of a two-port on the plane of the source reflection coefficient.
 */

#include "results/noise_circles.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace GUI {

namespace {

double ToFactor(const double decibels) {
    return std::pow(10.0, decibels / 10.0);
}

} // namespace

/**
 * @brief   Works out the circle of one noise figure.
 * @param[in] noise                  Noise parameters of the two-port at one frequency.
 * @param[in] noise_figure_decibels  Noise figure of the circle.
 * @param[in] reference_ohms         Reference impedance of port 1, which the reflections are normalized to.
 * @return  The circle; none below Fmin, where no source reaches the figure, and when the noise figure is the same for
 *          every source.
 */
std::optional<NoiseCircle>
ComputeNoiseCircle(const Core::TwoPortNoise &noise, const double noise_figure_decibels, const double reference_ohms) {
    if (IsNoiseFigureFlat(noise, reference_ohms) || noise_figure_decibels < noise.MinimumNoiseFigureDecibels) {
        return std::nullopt;
    }
    const std::complex<double> optimum = noise.OptimumReflection;
    const double excess = ToFactor(noise_figure_decibels) - ToFactor(noise.MinimumNoiseFigureDecibels);
    const double n = excess / (4.0 * noise.NoiseResistanceOhms / reference_ohms) * std::norm(1.0 + optimum);
    // N (N + 1 - |Gamma opt|^2) is never negative with |Gamma opt| at most 1; rounding can take it a hair below 0
    const double radius_squared = std::max(0.0, n * (n + 1.0 - std::norm(optimum)));
    return NoiseCircle{.NoiseFigureDecibels = noise_figure_decibels,
                       .Center = optimum / (1.0 + n),
                       .Radius = std::sqrt(radius_squared) / (1.0 + n)};
}

/**
 * @brief   Works out the circles the Smith chart draws, one for each step of NOISE_CIRCLE_STEPS_DECIBELS above Fmin.
 * @param[in] noise           Noise parameters of the two-port at one frequency.
 * @param[in] reference_ohms  Reference impedance of port 1.
 * @return  The circles from the smallest to the largest; none when the noise figure is the same for every source.
 */
std::vector<NoiseCircle> ComputeNoiseCircles(const Core::TwoPortNoise &noise, const double reference_ohms) {
    std::vector<NoiseCircle> circles;
    for (const double step : NOISE_CIRCLE_STEPS_DECIBELS) {
        if (const std::optional<NoiseCircle> circle =
                ComputeNoiseCircle(noise, noise.MinimumNoiseFigureDecibels + step, reference_ohms)) {
            circles.push_back(*circle);
        }
    }
    return circles;
}

/**
 * @brief   Tells whether the noise figure is the same for every source, which leaves no circle to draw.
 * @param[in] noise           Noise parameters of the two-port at one frequency.
 * @param[in] reference_ohms  Reference impedance of port 1.
 * @return  True when the noise resistance is next to 0, as for a two-port with no noise source.
 */
bool IsNoiseFigureFlat(const Core::TwoPortNoise &noise, const double reference_ohms) {
    return noise.NoiseResistanceOhms <= FLAT_NOISE_RESISTANCE_SHARE * reference_ohms;
}

/**
 * @brief   Samples a noise circle for drawing.
 * @param[in] circle  The circle.
 * @return  NOISE_CIRCLE_POINTS + 1 points around it, the last one on the first so the line closes.
 */
std::vector<std::complex<double>> SampleNoiseCircle(const NoiseCircle &circle) {
    std::vector<std::complex<double>> samples;
    samples.reserve(static_cast<std::size_t>(NOISE_CIRCLE_POINTS) + 1);
    for (int index = 0; index <= NOISE_CIRCLE_POINTS; ++index) {
        const double angle = 2.0 * std::numbers::pi * index / NOISE_CIRCLE_POINTS;
        samples.push_back(circle.Center + std::polar(circle.Radius, angle));
    }
    return samples;
}

} // namespace GUI
