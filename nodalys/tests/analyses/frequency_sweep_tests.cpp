/**
 * @file    frequency_sweep_tests.cpp
 * @brief   Tests of the frequency grids of the AC, noise, AC sensitivity and S-parameter sweeps: each sweep type in
 *          the `.ac` and `.noise` directives, what they refuse, and that the decade grids of the four analyses are
 *          the ones they were before one function made them.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "analyses/common/frequency_sweep.h"

#include <nodalys/nodalys.h>

#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

using Catch::Matchers::WithinRel;
using Nodalys::FrequencySweepType;

constexpr double START_HZ = 100.0;
constexpr double STOP_HZ = 1000.0;
constexpr int POINTS = 2;
constexpr double INFINITY_HZ = std::numeric_limits<double>::infinity();
constexpr double NAN_HZ = std::numeric_limits<double>::quiet_NaN();

/**
 * @struct  SweepRange
 * @brief   Frequency bounds and point count supplied to a sweep under test.
 */
struct SweepRange {
    double StartHz;
    double StopHz;
    int Points;
};

constexpr auto INVALID_RANGES = std::to_array<SweepRange>({
    {NAN_HZ, STOP_HZ, POINTS},
    {INFINITY_HZ, STOP_HZ, POINTS},
    {-INFINITY_HZ, STOP_HZ, POINTS},
    {0.0, STOP_HZ, POINTS},
    {-1.0, STOP_HZ, POINTS},
    {START_HZ, NAN_HZ, POINTS},
    {START_HZ, INFINITY_HZ, POINTS},
    {START_HZ, -INFINITY_HZ, POINTS},
    {START_HZ, 0.0, POINTS},
    {START_HZ, -1.0, POINTS},
    {STOP_HZ, START_HZ, POINTS},
    {START_HZ, STOP_HZ, 0},
    {START_HZ, STOP_HZ, -1},
});

constexpr auto SWEEP_TYPES =
    std::to_array({FrequencySweepType::LINEAR, FrequencySweepType::DECADE, FrequencySweepType::OCTAVE});

/// A low-pass whose only source drives the AC, noise and AC sensitivity analyses.
const std::string RC_PARTS = "V1 in 0 DC 0 AC 1\n"
                             "R1 in out 1k\n"
                             "C1 out 0 159.15494309189535n\n";

/// A one-port load for the S-parameters.
const std::string PORT_PARTS = "Vsport1 1 0 dc 0 portnum 1 z0 50\n"
                               "R1 1 0 50\n";

Nodalys::ParsedNetlist Parse(const std::string &parts, const std::string &directive) {
    auto parsed = Nodalys::ParseNetlist("sweep\n" + parts + directive + "\n.end\n");
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->Analyses.size() == 1);
    return std::move(*parsed);
}

std::vector<double> AcGrid(const std::string &directive) {
    const Nodalys::ParsedNetlist parsed = Parse(RC_PARTS, directive);
    const auto result =
        Nodalys::ComputeACSweep(parsed.CircuitInstance, std::get<Nodalys::AcSweepConfig>(parsed.Analyses[0].Config));
    REQUIRE(result.has_value());
    return result->Frequencies;
}

std::vector<double> NoiseGrid(const std::string &directive) {
    const Nodalys::ParsedNetlist parsed = Parse(RC_PARTS, directive);
    const auto result =
        Nodalys::ComputeNoise(parsed.CircuitInstance, std::get<Nodalys::NoiseConfig>(parsed.Analyses[0].Config));
    REQUIRE(result.has_value());
    return result->Frequencies;
}

std::vector<double> AcSensitivityGrid(const std::string &directive) {
    const Nodalys::ParsedNetlist parsed = Parse(RC_PARTS, directive);
    const auto result =
        Nodalys::ComputeAcSensitivity(parsed.CircuitInstance,
                                      std::get<Nodalys::AcSensitivityConfig>(parsed.Analyses[0].Config));
    REQUIRE(result.has_value());
    return result->Frequencies;
}

std::vector<double> SParameterGrid(const std::string &directive) {
    const Nodalys::ParsedNetlist parsed = Parse(PORT_PARTS, directive);
    const auto result = Nodalys::ComputeSParameters(parsed.CircuitInstance,
                                                    std::get<Nodalys::SParameterConfig>(parsed.Analyses[0].Config));
    REQUIRE(result.has_value());
    return result->Frequencies;
}

void CheckGrid(const std::vector<double> &actual, const std::vector<double> &expected) {
    REQUIRE(actual.size() == expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index) {
        CHECK_THAT(actual[index], WithinRel(expected[index], 1e-12));
    }
}

std::string FindRefusal(const std::string &directive) {
    const auto parsed = Nodalys::ParseNetlist("sweep\n" + RC_PARTS + directive + "\n.end\n");
    REQUIRE_FALSE(parsed.has_value());
    return parsed.error();
}

template <typename Config, typename Run>
void CheckAnalysisRefusals(const Nodalys::ParsedNetlist &parsed, const Run &run, int Config::*const point_count) {
    Config config = std::get<Config>(parsed.Analyses.front().Config);
    for (const FrequencySweepType type : SWEEP_TYPES) {
        for (const SweepRange &range : INVALID_RANGES) {
            CAPTURE(type, range.StartHz, range.StopHz, range.Points);
            config.SweepType = type;
            config.StartFrequency = range.StartHz;
            config.StopFrequency = range.StopHz;
            config.*point_count = range.Points;
            std::vector<Nodalys::NewtonIteration> trace;
            const auto result =
                run(parsed.CircuitInstance, config, Nodalys::ConvergenceOptions{.Trace = &trace}, nullptr);
            REQUIRE_FALSE(result.has_value());
            CHECK((result.error().contains("frequency") || result.error().contains("points")));
            CHECK(trace.empty());
        }
    }
}

/// Four points per decade from 100 Hz to 5 kHz, which stops short of 5 kHz: the last point is not above the stop.
const std::vector<double> DECADE_GRID_UNEVEN_END =
    {100.0, 177.82794100389228, 316.22776601683796, 562.34132519034910, 1000.0, 1778.2794100389228, 3162.2776601683795};

/// Three points per decade from 100 Hz to 10 kHz, both ends on the grid.
const std::vector<double> DECADE_GRID_BOTH_ENDS =
    {100.0, 215.44346900318837, 464.15888336127790, 1000.0, 2154.4346900318837, 4641.5888336127790, 10000.0};

} // namespace

TEST_CASE("The decade grid of each analysis is the one it had before they shared a function",
          "[nodalys][frequency_sweep]") {
    // Values computed by the code each analysis had of its own, before the change
    CheckGrid(AcGrid(".ac dec 4 100 5k"), DECADE_GRID_UNEVEN_END);
    CheckGrid(AcGrid(".ac dec 3 100 10k"), DECADE_GRID_BOTH_ENDS);
    CheckGrid(NoiseGrid(".noise v(out) V1 dec 4 100 5k"), DECADE_GRID_UNEVEN_END);
    CheckGrid(NoiseGrid(".noise v(out) V1 dec 3 100 10k"), DECADE_GRID_BOTH_ENDS);
    CheckGrid(AcSensitivityGrid(".sens v(out) ac dec 4 100 5k"), DECADE_GRID_UNEVEN_END);
    CheckGrid(AcSensitivityGrid(".sens v(out) ac dec 3 100 10k"), DECADE_GRID_BOTH_ENDS);
    CheckGrid(SParameterGrid(".sp dec 4 100 5k"), DECADE_GRID_UNEVEN_END);
    CheckGrid(SParameterGrid(".sp dec 3 100 10k"), DECADE_GRID_BOTH_ENDS);
}

TEST_CASE("A sweep with no type is a decade sweep, and so is one made in code", "[nodalys][frequency_sweep]") {
    CheckGrid(AcGrid(".ac 3 100 10k"), DECADE_GRID_BOTH_ENDS);
    CheckGrid(NoiseGrid(".noise v(out) V1 3 100 10k"), DECADE_GRID_BOTH_ENDS);

    const Nodalys::ParsedNetlist parsed = Parse(RC_PARTS, ".ac 3 100 10k");
    CHECK(std::get<Nodalys::AcSweepConfig>(parsed.Analyses[0].Config).SweepType == Nodalys::FrequencySweepType::DECADE);
    CHECK(Nodalys::AcSweepConfig{}.SweepType == Nodalys::FrequencySweepType::DECADE);
    CHECK(Nodalys::NoiseConfig{}.SweepType == Nodalys::FrequencySweepType::DECADE);
}

TEST_CASE("The .ac directive sweeps by decade, octave or in line as it says", "[nodalys][frequency_sweep]") {
    SECTION("dec gives the points per decade, with both ends") {
        CheckGrid(AcGrid(".ac dec 1 100 1k"), {100.0, 1000.0});
        CheckGrid(AcGrid(".AC DEC 2 100 1k"), {100.0, 316.22776601683796, 1000.0});
    }
    SECTION("oct gives the points per octave") {
        // 100 * 2^(k/2) stays at or under 1 kHz up to 800 Hz
        CheckGrid(AcGrid(".ac oct 2 100 1k"),
                  {100.0, 141.42135623730951, 200.0, 282.84271247461902, 400.0, 565.68542494923802, 800.0});
        CheckGrid(AcGrid(".ac oct 1 100 800"), {100.0, 200.0, 400.0, 800.0});
    }
    SECTION("lin gives the points in all, from the start to the stop") {
        CheckGrid(AcGrid(".ac lin 5 100 1k"), {100.0, 325.0, 550.0, 775.0, 1000.0});
        CheckGrid(AcGrid(".ac lin 1 100 1k"), {100.0});
        CheckGrid(AcGrid(".ac lin 3 500 500"), {500.0});
    }
}

TEST_CASE("The .noise directive sweeps by decade, octave or in line as it says", "[nodalys][frequency_sweep]") {
    CheckGrid(NoiseGrid(".noise v(out) V1 dec 2 100 1k"), {100.0, 316.22776601683796, 1000.0});
    CheckGrid(NoiseGrid(".noise v(out) V1 oct 1 100 800"), {100.0, 200.0, 400.0, 800.0});
    CheckGrid(NoiseGrid(".noise v(out) V1 lin 5 100 1k"), {100.0, 325.0, 550.0, 775.0, 1000.0});
}

TEST_CASE("The .ac and .noise directives refuse a bad sweep and quote the line", "[nodalys][frequency_sweep]") {
    for (const std::string prefix : {".ac", ".noise v(out) V1"}) {
        const std::string directive = prefix.starts_with(".ac") ? ".ac" : ".noise";
        const auto refuse = [&prefix](const std::string &sweep) {
            return FindRefusal(std::format("{} {}", prefix, sweep));
        };

        const std::string zero_points = refuse("dec 0 100 1k");
        CHECK(zero_points.contains("number of points"));
        CHECK(zero_points.contains(directive));
        CHECK(zero_points.contains(std::format("'{} dec 0 100 1k'", prefix)));
        CHECK(refuse("dec 2.5 100 1k").contains("number of points"));
        CHECK(refuse("lin -3 100 1k").contains("number of points"));
        CHECK(refuse("dec abc 100 1k").contains("number of points"));
        CHECK(refuse("dec 10 0 1k").contains("frequency range"));
        CHECK(refuse("lin 5 0 1k").contains("frequency range"));
        CHECK(refuse("dec 10 1k 100").contains("frequency range"));
        CHECK(refuse("dec 10 abc 1k").contains("frequency range"));
        CHECK(refuse("dec 10 100 abc").contains("frequency range"));
        CHECK(refuse("dec 10 100").contains("Malformed"));
    }
}

TEST_CASE("A sweep refuses invalid endpoints and nonpositive point counts before building a grid",
          "[nodalys][frequency_sweep]") {
    CHECK(Nodalys::IsValidSweepRange(START_HZ, STOP_HZ, POINTS));
    CHECK(Nodalys::IsValidSweepRange(START_HZ, START_HZ, 1));
    for (const SweepRange &range : INVALID_RANGES) {
        CAPTURE(range.StartHz, range.StopHz, range.Points);
        REQUIRE_FALSE(Nodalys::IsValidSweepRange(range.StartHz, range.StopHz, range.Points));
        for (const FrequencySweepType type : SWEEP_TYPES) {
            CHECK(Nodalys::MakeFrequencySweep(type, range.StartHz, range.StopHz, range.Points).empty());
        }
    }
}

TEST_CASE("Frequency analyses refuse invalid ranges before solving or publishing points",
          "[nodalys][frequency_sweep]") {
    const auto ac = [](const Nodalys::Circuit &circuit,
                       const Nodalys::AcSweepConfig &config,
                       const Nodalys::ConvergenceOptions &options,
                       std::vector<Nodalys::DiagnosticMessage> *messages) {
        Nodalys::RunMonitor monitor;
        monitor.PostAcChunk = [](const Nodalys::AcSweepResult &) {
            FAIL("An invalid sweep published partial results");
        };
        return Nodalys::ComputeACSweep(circuit, config, options, messages, monitor);
    };
    CheckAnalysisRefusals(Parse(RC_PARTS, ".ac dec 2 100 1k"), ac, &Nodalys::AcSweepConfig::PointsPerDecade);
    CheckAnalysisRefusals(Parse(RC_PARTS, ".noise v(out) V1 dec 2 100 1k"),
                          Nodalys::ComputeNoise,
                          &Nodalys::NoiseConfig::PointsPerDecade);
    CheckAnalysisRefusals(Parse(RC_PARTS, ".sens v(out) ac dec 2 100 1k"),
                          Nodalys::ComputeAcSensitivity,
                          &Nodalys::AcSensitivityConfig::PointsPerDecade);
    CheckAnalysisRefusals(Parse("Vprobe 1 2 0\nR1 1 0 1k\nR2 2 0 1k\n", ".stb Vprobe dec 2 100 1k"),
                          Nodalys::ComputeLoopStability,
                          &Nodalys::LoopStabilityConfig::PointsPerDecade);
    CheckAnalysisRefusals(Parse(PORT_PARTS, ".sp dec 2 100 1k"),
                          Nodalys::ComputeSParameters,
                          &Nodalys::SParameterConfig::Points);
}

TEST_CASE("SPICE frequency sweep directives refuse non-finite endpoints", "[nodalys][frequency_sweep]") {
    for (const std::string_view prefix : {".ac", ".noise v(out) V1", ".sens v(out) ac", ".stb V1", ".sp"}) {
        for (const std::string_view invalid : {"nan", "inf", "-inf", "1e308k"}) {
            CAPTURE(prefix, invalid);
            CHECK(FindRefusal(std::format("{} dec 2 {} 1k", prefix, invalid)).contains("finite frequencies"));
            CHECK(FindRefusal(std::format("{} dec 2 100 {}", prefix, invalid)).contains("finite frequencies"));
        }
    }
}

TEST_CASE("Sweep grids preserve single frequencies and round logarithmic stop points", "[nodalys][frequency_sweep]") {
    for (const FrequencySweepType type : SWEEP_TYPES) {
        CHECK(Nodalys::MakeFrequencySweep(type, START_HZ, START_HZ, POINTS) == std::vector<double>{START_HZ});
    }
    CHECK(Nodalys::MakeFrequencySweep(FrequencySweepType::LINEAR, START_HZ, STOP_HZ, 1)
          == std::vector<double>{START_HZ});

    const double decade_stop = std::nextafter(STOP_HZ, START_HZ);
    CHECK(Nodalys::MakeFrequencySweep(FrequencySweepType::DECADE, START_HZ, decade_stop, 1)
          == std::vector<double>{START_HZ, decade_stop});
    constexpr double OCTAVE_HZ = 200.0;
    const double octave_stop = std::nextafter(OCTAVE_HZ, START_HZ);
    CHECK(Nodalys::MakeFrequencySweep(FrequencySweepType::OCTAVE, START_HZ, octave_stop, 1)
          == std::vector<double>{START_HZ, octave_stop});
}
