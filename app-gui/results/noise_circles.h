/**
 * @file    noise_circles.h
 * @brief   The circles of constant noise figure of a two-port on the plane of the source reflection coefficient.
 * @details Pure geometry, shared by the Smith chart of the Output window and the SVG export. Every source on a circle
 *          gives the two-port the same noise figure, and the circles close in on the optimum source as the figure
 *          falls to Fmin. The formulas are those of Gonzalez, "Microwave Transistor Amplifiers", section 4.3. With
 *          \f$N = \frac{F - F_{\min}}{4 R_n / Z_0} |1 + \Gamma_{\text{opt}}|^2\f$, the center is
 *          \f$\Gamma_{\text{opt}} / (1 + N)\f$ and the radius is
 *          \f$\sqrt{N (N + 1 - |\Gamma_{\text{opt}}|^2)} / (1 + N)\f$.
 */

#ifndef IMCSIM_NOISE_CIRCLES_H
#define IMCSIM_NOISE_CIRCLES_H

#include "simulation/simulation_results.h"
#include <array>
#include <complex>
#include <optional>
#include <vector>

namespace GUI {

/// How far above Fmin the Smith chart draws a noise circle, in decibels.
constexpr std::array<double, 3> NOISE_CIRCLE_STEPS_DECIBELS = {0.5, 1.0, 2.0};

/// Points of a noise circle, which always lies wholly inside the chart.
constexpr int NOISE_CIRCLE_POINTS = 180;

/// A noise resistance below this share of the reference impedance makes the noise figure the same for every source,
/// so there is no circle to draw.
constexpr double FLAT_NOISE_RESISTANCE_SHARE = 1e-9;

/**
 * @struct  NoiseCircle
 * @brief   The sources that give a two-port one noise figure, as a circle on the plane of the source reflection.
 */
struct NoiseCircle {
    double NoiseFigureDecibels = 0.0;
    std::complex<double> Center;
    double Radius = 0.0;
};

// Circles
std::optional<NoiseCircle>
ComputeNoiseCircle(const Core::TwoPortNoise &noise, double noise_figure_decibels, double reference_ohms);
std::vector<NoiseCircle> ComputeNoiseCircles(const Core::TwoPortNoise &noise, double reference_ohms);
bool IsNoiseFigureFlat(const Core::TwoPortNoise &noise, double reference_ohms);

// Drawing
std::vector<std::complex<double>> SampleNoiseCircle(const NoiseCircle &circle);

} // namespace GUI

#endif // IMCSIM_NOISE_CIRCLES_H
