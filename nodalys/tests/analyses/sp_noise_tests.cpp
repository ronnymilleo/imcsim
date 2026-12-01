/**
 * @file    sp_noise_tests.cpp
 * @brief   Tests of the noise parameters of a two-port in the S-parameter analysis: a matched attenuator, a series
 *          resistor and a lossless filter against their closed forms, and a transistor stage against the noise
 *          analysis of the same circuit driven from a source of the port's impedance.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <nodalys/nodalys.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <complex>
#include <format>
#include <optional>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

/// The standard noise temperature of the noise figure, which `.temp 16.85` gives the circuit too.
constexpr double REFERENCE_KELVIN = 290.0;
constexpr double DEFAULT_KELVIN = 300.15;
constexpr const char *AT_REFERENCE_TEMPERATURE = ".temp 16.85\n";

/// The ports of a two-port between nodes 1 and 2, both of 50 ohm.
constexpr const char *PORTS = "Vsport1 1 0 dc 0 portnum 1 z0 50\n"
                              "Vsport2 2 0 dc 0 portnum 2 z0 50\n";

/**
 * @brief   Parses a netlist with its own analysis card and gives the configuration of that analysis.
 */
template <typename Config>
std::pair<Nodalys::Circuit, Config> Parse(const std::string &body, const std::string &card) {
    auto parsed = Nodalys::ParseNetlist(std::format("* test\n{}{}\n.end\n", body, card));
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->Analyses.size() == 1);
    return {std::move(parsed->CircuitInstance), std::get<Config>(parsed->Analyses[0].Config)};
}

Nodalys::SParameterResult RunSParameters(const std::string &body, const std::string &card) {
    const auto [circuit, config] = Parse<Nodalys::SParameterConfig>(body, card);
    auto result = Nodalys::ComputeSParameters(circuit, config);
    REQUIRE(result.has_value());
    REQUIRE(result->NoiseParameters.size() == result->Frequencies.size());
    return std::move(*result);
}

double ToFactor(const double decibels) {
    return std::pow(10.0, decibels / 10.0);
}

std::string ToLower(std::string text) {
    std::ranges::transform(text, text.begin(), [](const unsigned char letter) { return std::tolower(letter); });
    return text;
}

/**
 * @brief   The output noise density of one element, in V/sqrt(Hz), at a point of the sweep.
 */
double FindContribution(const Nodalys::NoiseResult &noise, const std::string &name, const std::size_t point) {
    for (const Nodalys::NoiseContribution &contribution : noise.Contributions) {
        if (ToLower(contribution.Name) == name) {
            return contribution.OutputDensities[point];
        }
    }
    FAIL("No noise contribution of " << name);
    return 0.0;
}

} // namespace

TEST_CASE("A matched attenuator has a noise figure of its loss at the reference temperature", "[nodalys][sp][noise]") {
    // A 6 dB T pad of 50 ohm: series arms Z0 (K - 1) / (K + 1) and a shunt arm 2 Z0 K / (K^2 - 1)
    const double gain = std::pow(10.0, 6.0 / 20.0);
    const double series = 50.0 * (gain - 1.0) / (gain + 1.0);
    const double shunt = 2.0 * 50.0 * gain / (gain * gain - 1.0);
    const std::string pad =
        std::format("{}R1 1 3 {:.12g}\nR2 3 2 {:.12g}\nR3 3 0 {:.12g}\n", PORTS, series, series, shunt);
    const double loss_decibels = 6.0;

    const Nodalys::SParameterResult cold = RunSParameters(AT_REFERENCE_TEMPERATURE + pad, ".sp lin 2 1Meg 2Meg");
    for (const std::optional<Nodalys::TwoPortNoise> &noise : cold.NoiseParameters) {
        REQUIRE(noise.has_value());
        CHECK_THAT(noise->NoiseFigureDecibels, WithinAbs(loss_decibels, 1e-9));
        // The matched source is the optimum one, so the minimum is the loss too
        CHECK_THAT(noise->MinimumNoiseFigureDecibels, WithinAbs(loss_decibels, 1e-9));
        CHECK(std::abs(noise->OptimumReflection) < 1e-6);
    }

    // At 27 C the pad adds its noise at 300.15 K, so F = 1 + (L - 1) T / T0
    const Nodalys::SParameterResult warm = RunSParameters(pad, ".sp lin 2 1Meg 2Meg");
    const double warm_factor = 1.0 + (ToFactor(loss_decibels) - 1.0) * DEFAULT_KELVIN / REFERENCE_KELVIN;
    REQUIRE(warm.NoiseParameters[0].has_value());
    CHECK_THAT(ToFactor(warm.NoiseParameters[0]->NoiseFigureDecibels), WithinRel(warm_factor, 1e-9));
}

TEST_CASE("A series resistor has its resistance as Rn and an open as the optimum source", "[nodalys][sp][noise]") {
    const Nodalys::SParameterResult result =
        RunSParameters(std::format("{}{}R1 1 2 100\n", AT_REFERENCE_TEMPERATURE, PORTS), ".sp lin 2 1Meg 2Meg");
    for (const std::optional<Nodalys::TwoPortNoise> &noise : result.NoiseParameters) {
        REQUIRE(noise.has_value());
        CHECK_THAT(noise->NoiseResistanceOhms, WithinRel(100.0, 1e-9));
        // A source of infinite impedance hears none of the noise voltage, so Gamma opt is +1 and Fmin is 0 dB
        CHECK_THAT(noise->OptimumReflection.real(), WithinAbs(1.0, 1e-6));
        CHECK_THAT(noise->OptimumReflection.imag(), WithinAbs(0.0, 1e-6));
        CHECK_THAT(noise->MinimumNoiseFigureDecibels, WithinAbs(0.0, 1e-6));
        // With a 50 ohm source, F = 1 + R / Rs
        CHECK_THAT(ToFactor(noise->NoiseFigureDecibels), WithinRel(3.0, 1e-9));
    }
}

TEST_CASE("A lossless filter adds no noise", "[nodalys][sp][noise]") {
    const Nodalys::SParameterResult result =
        RunSParameters(std::format("{}L1 1 3 8u\nC1 3 0 3.18n\nL2 3 2 8u\n", PORTS), ".sp dec 2 100k 10Meg");
    for (const std::optional<Nodalys::TwoPortNoise> &noise : result.NoiseParameters) {
        REQUIRE(noise.has_value());
        CHECK(noise->NoiseFigureDecibels == 0.0);
        CHECK(noise->MinimumNoiseFigureDecibels == 0.0);
        CHECK(noise->NoiseResistanceOhms == 0.0);
    }
}

TEST_CASE("A one-port has no noise parameters", "[nodalys][sp][noise]") {
    const auto [circuit, config] =
        Parse<Nodalys::SParameterConfig>("Vsport1 1 0 dc 0 portnum 1 z0 50\nR1 1 0 75\n", ".sp lin 2 1Meg 2Meg");
    const auto result = Nodalys::ComputeSParameters(circuit, config);
    REQUIRE(result.has_value());
    CHECK(result->NoiseParameters.empty());
}

TEST_CASE("The noise figure of a transistor stage matches the noise analysis with a source of the port's impedance",
          "[nodalys][sp][noise]") {
    // A common-emitter stage with its base resistance, junction capacitances and transit time, so the noise voltage and
    // current at its input are correlated and change with frequency
    const std::string stage = "Vcc vcc 0 dc 5\n"
                              "C1 1 b 100n\n"
                              "R1 vcc b 100k\n"
                              "R2 b 0 22k\n"
                              "Q1 c b e qn\n"
                              "RE e 0 100\n"
                              "CE e 0 1u\n"
                              "RC vcc c 1k\n"
                              "C2 c 2 100n\n"
                              ".model qn npn(is=1e-15 bf=100 rb=20 cje=1p cjc=0.5p tf=0.3n)\n";
    const Nodalys::SParameterResult sp =
        RunSParameters(std::format("{}{}{}", AT_REFERENCE_TEMPERATURE, PORTS, stage), ".sp lin 3 1Meg 201Meg");

    // The same stage driven from a 50 ohm source and loaded by 50 ohm, the terminations of the ports
    const auto [circuit, config] = Parse<Nodalys::NoiseConfig>(
        std::format("{}Vin src 0 dc 0 ac 1\nRS src 1 50\nRL 2 0 50\n{}", AT_REFERENCE_TEMPERATURE, stage),
        ".noise v(2) Vin lin 3 1Meg 201Meg");
    const auto noise = Nodalys::ComputeNoise(circuit, config);
    REQUIRE(noise.has_value());
    REQUIRE(noise->Frequencies == sp.Frequencies);

    for (std::size_t point = 0; point < sp.Frequencies.size(); ++point) {
        // F is the noise at the output that is not the load's over the part of it that the source makes
        const double total = std::pow(noise->OutputDensities[point], 2.0);
        const double load = std::pow(FindContribution(*noise, "rl", point), 2.0);
        const double source = std::pow(FindContribution(*noise, "rs", point), 2.0);
        const double expected_factor = (total - load) / source;
        REQUIRE(sp.NoiseParameters[point].has_value());
        const Nodalys::TwoPortNoise &parameters = *sp.NoiseParameters[point];
        CHECK_THAT(ToFactor(parameters.NoiseFigureDecibels), WithinRel(expected_factor, 1e-6));
        // The port's source is one source among all, so it is never better than the optimum one
        CHECK(parameters.MinimumNoiseFigureDecibels <= parameters.NoiseFigureDecibels + 1e-12);
        CHECK(parameters.NoiseResistanceOhms > 0.0);
        CHECK(std::abs(parameters.OptimumReflection) < 1.0);
        // The four parameters give the same F at the port's source, Gamma s = 0
        const std::complex<double> optimum = parameters.OptimumReflection;
        const double from_parameters =
            ToFactor(parameters.MinimumNoiseFigureDecibels)
            + 4.0 * parameters.NoiseResistanceOhms / 50.0 * std::norm(optimum) / std::norm(1.0 + optimum);
        CHECK_THAT(from_parameters, WithinRel(expected_factor, 1e-6));
    }
}
