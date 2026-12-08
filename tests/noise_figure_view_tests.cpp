/**
 * @file    noise_figure_view_tests.cpp
 * @brief   Tests of what the Output window shows of the noise of a two-port: the curves of NF and Fmin, the readings,
 *          the noise panel and columns of the Stability view, and the noise circles of the Smith chart in its SVG and
 *          CSV.
 */

#include "plots/noise_figure_view.h"

#include "plots/stability_view.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <complex>
#include <optional>
#include <string>
#include <vector>

namespace {

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Complex = std::complex<double>;

/**
 * @brief   Three frequencies of an amplifier: noise parameters at the first two, none at the last, as where nothing
 *          reaches port 2.
 */
Core::SParameters MakeResult() {
    Core::SParameters result;
    result.Frequencies = {1e8, 2e8, 4e8};
    result.ReferenceOhms = {50.0, 50.0};
    for (int index = 0; index < 3; ++index) {
        result.Values.insert(result.Values.end(),
                             {Complex(0.3, -0.2), Complex(0.05, 0.0), Complex(2.0, 1.0), Complex(0.4, 0.1)});
    }
    result.NoiseParameters = {Core::TwoPortNoise{.NoiseFigureDecibels = 1.5,
                                                 .MinimumNoiseFigureDecibels = 1.1,
                                                 .NoiseResistanceOhms = 20.0,
                                                 .OptimumReflection = Complex(0.0, 0.4)},
                              Core::TwoPortNoise{.NoiseFigureDecibels = 1.7,
                                                 .MinimumNoiseFigureDecibels = 1.2,
                                                 .NoiseResistanceOhms = 18.0,
                                                 .OptimumReflection = Complex(0.2, 0.3)},
                              std::nullopt};
    return result;
}

Core::SParameters WithoutNoise() {
    Core::SParameters result = MakeResult();
    result.NoiseParameters.clear();
    return result;
}

} // namespace

TEST_CASE("The noise curves hold NF and Fmin, with a gap where there are no noise parameters", "[noise_figure_view]") {
    const GUI::NoiseCurves curves = GUI::BuildNoiseCurves(GUI::ComputeTwoPortSweep(MakeResult()));
    REQUIRE(curves.NoiseFigureDecibels.size() == 3);
    CHECK_THAT(curves.NoiseFigureDecibels[0], WithinAbs(1.5, 1e-12));
    CHECK_THAT(curves.MinimumNoiseFigureDecibels[1], WithinAbs(1.2, 1e-12));
    CHECK(std::isnan(curves.NoiseFigureDecibels[2]));
    CHECK(GUI::BuildNoiseCurves(GUI::ComputeTwoPortSweep(WithoutNoise())).Frequencies.empty());
}

TEST_CASE("The figures of the Stability view add the noise only when the engine gives it", "[noise_figure_view]") {
    const GUI::TwoPortSweep sweep = GUI::ComputeTwoPortSweep(MakeResult());
    const GUI::ExportFigure figure = GUI::BuildStabilityFigure(sweep, std::nullopt);
    REQUIRE(figure.Panels.size() == 3);
    CHECK(figure.Panels[2].Title == "Noise");
    const std::string csv = GUI::RenderCsv(GUI::BuildStabilityTableFigure(sweep));
    CHECK_THAT(csv, ContainsSubstring("MSG (dB),NF (dB),Fmin (dB),Rn (Ohm),|Gamma opt|,Gamma opt angle (deg)\n"));
    // Gamma opt of 0.4 at 90 degrees at the first frequency, and nothing in the cells of the last
    CHECK_THAT(csv, ContainsSubstring(",1.5,1.1,20,0.4,90\n"));
    CHECK_THAT(csv, ContainsSubstring(",,,,,\n"));

    const GUI::TwoPortSweep plain = GUI::ComputeTwoPortSweep(WithoutNoise());
    CHECK(GUI::BuildStabilityFigure(plain, std::nullopt).Panels.size() == 2);
    CHECK_THAT(GUI::RenderCsv(GUI::BuildStabilityTableFigure(plain)), !ContainsSubstring("NF"));
}

TEST_CASE("The Smith chart adds the noise circles and the optimum source in a table of their own",
          "[noise_figure_view]") {
    const Core::SParameters result = MakeResult();
    GUI::ExportFigure figure = GUI::BuildSmithFigure(result, {{1, 1}});
    GUI::AddNoiseCircles(figure, result, 0);
    REQUIRE(figure.Smith->Circles.size() == 4);
    CHECK(figure.Smith->Circles[0].Name == "NF 1.60 dB");
    CHECK(figure.Smith->Circles[3].Name == "Optimum source");
    CHECK(figure.Smith->Circles[3].Boundary.empty());
    CHECK_THAT(figure.Smith->Title, ContainsSubstring("noise circles at 100MHz"));
    const std::string csv = GUI::RenderCsv(figure);
    CHECK_THAT(csv,
               ContainsSubstring("\nNoise circle,Frequency (Hz),Noise figure (dB),Center real,Center imaginary,"
                                 "Radius\n"));
    CHECK_THAT(csv, ContainsSubstring("Optimum source,1e+08,1.1,0,0.4,0\n"));
    CHECK_THAT(csv, !ContainsSubstring("Stability circle"));
    const auto svg = GUI::RenderSvg(figure, {});
    REQUIRE(svg.has_value());
    CHECK_THAT(*svg, ContainsSubstring("NF 2.10 dB"));
    CHECK_THAT(*svg, !ContainsSubstring("Optimum source"));
}

TEST_CASE("A frequency without noise parameters, or a result without them, adds no noise circles",
          "[noise_figure_view]") {
    GUI::ExportFigure figure = GUI::BuildSmithFigure(MakeResult(), {{1, 1}});
    GUI::AddNoiseCircles(figure, MakeResult(), 2);
    CHECK(figure.Smith->Circles.empty());
    GUI::AddNoiseCircles(figure, WithoutNoise(), 0);
    CHECK(figure.Smith->Circles.empty());
    // With the stability circles already there, the noise circles follow them in the title
    GUI::ExportFigure both = GUI::BuildSmithFigureWithCircles(MakeResult(), {{1, 1}}, 0);
    GUI::AddNoiseCircles(both, MakeResult(), 0);
    CHECK(both.Smith->Circles.size() == 6);
    CHECK_THAT(both.Smith->Title, ContainsSubstring("; noise circles at Fmin + 0.5, 1 and 2 dB"));
    CHECK_THAT(GUI::RenderCsv(both), ContainsSubstring("\nStability circle,"));
}

TEST_CASE("The readings of the noise name the figures, the optimum source and why there is nothing",
          "[noise_figure_view]") {
    const Core::SParameters result = MakeResult();
    const std::vector<std::string> lines = GUI::DescribeNoise(result.NoiseParameters[0], 50.0);
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] == "NF 1.50 dB with a 50 ohm source");
    CHECK(lines[1] == "Fmin 1.10 dB, Rn = 20 ohm");
    CHECK_THAT(lines[2], ContainsSubstring("Gamma opt 0.4 at 90 deg"));
    CHECK(GUI::DescribeNoise(std::nullopt, 50.0) == std::vector<std::string>{"No noise parameters here"});
    CHECK(GUI::DescribeNoiseCircleLabel(result.NoiseParameters[1]) == "NF 1.70 dB, Fmin 1.20 dB");

    CHECK_THAT(GUI::DescribeNoiseCircles(std::nullopt, 50.0, 4e8), ContainsSubstring("No noise circles at 400MHz"));
    const Core::TwoPortNoise lossless{};
    CHECK(GUI::DescribeNoiseCircles(lossless, 50.0, 1e8)
          == "No noise circles at 100MHz: the noise figure is 0.00 dB whatever the source");
    CHECK_THAT(GUI::DescribeUnavailableNoise(), ContainsSubstring("the Nodalys engine does"));
}
