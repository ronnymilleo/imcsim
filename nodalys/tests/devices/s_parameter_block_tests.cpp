/**
 * @file    s_parameter_block_tests.cpp
 * @brief   Tests for the S-parameter block: a table of measured scattering matrices in DC, AC, S-parameters, noise and
 *          harmonic balance, its interpolation and edge rule, and the refusals of transient and pole-zero.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <nodalys/nodalys.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

using Complex = std::complex<double>;

constexpr double REFERENCE_OHMS = 50.0;
constexpr double DEGREES_TO_RADIANS = std::numbers::pi / 180.0;

void RequireClose(const Complex actual, const Complex expected, const double tolerance) {
    CHECK_THAT(actual.real(), WithinAbs(expected.real(), tolerance));
    CHECK_THAT(actual.imag(), WithinAbs(expected.imag(), tolerance));
}

Complex Polar(const double magnitude, const double degrees) {
    return std::polar(magnitude, degrees * DEGREES_TO_RADIANS);
}

/**
 * @brief   A one-port table with one reflection per frequency.
 */
Nodalys::SParameterBlockParameters OnePort(const std::vector<std::pair<double, Complex>> &reflections) {
    Nodalys::SParameterBlockParameters params{.ReferenceOhms = REFERENCE_OHMS, .Points = {}};
    for (const auto &[frequency, reflection] : reflections) {
        params.Points.push_back({.FrequencyHz = frequency, .Matrix = {reflection}});
    }
    return params;
}

/**
 * @brief   Measures the S-parameters of a two-port network between ports on nodes 1 and 2, at the frequencies given.
 */
Nodalys::SParameterResult MeasureTwoPort(Nodalys::CircuitBuilder builder, const double start_hz, const double stop_hz) {
    builder.AddPort(1, 1, REFERENCE_OHMS);
    builder.AddPort(2, 2, REFERENCE_OHMS);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    const auto sp = Nodalys::ComputeSParameters(*circuit,
                                                {.SweepType = Nodalys::FrequencySweepType::DECADE,
                                                 .StartFrequency = start_hz,
                                                 .StopFrequency = stop_hz,
                                                 .Points = 10});
    REQUIRE(sp.has_value());
    return *sp;
}

/**
 * @brief   Turns a two-port S-parameter sweep into the table of a block, as reading its Touchstone file would.
 */
Nodalys::SParameterBlockParameters ToTable(const Nodalys::SParameterResult &sp) {
    Nodalys::SParameterBlockParameters params{.ReferenceOhms = REFERENCE_OHMS, .Points = {}};
    for (std::size_t index = 0; index < sp.Frequencies.size(); ++index) {
        params.Points.push_back(
            {.FrequencyHz = sp.Frequencies[index],
             .Matrix = {sp.Get(index, 1, 1), sp.Get(index, 1, 2), sp.Get(index, 2, 1), sp.Get(index, 2, 2)}});
    }
    return params;
}

/**
 * @brief   The LC low-pass of the S-parameter example: two 8 uH inductors and a 3.18 nF capacitor between them.
 */
Nodalys::CircuitBuilder LowPassFilter() {
    Nodalys::CircuitBuilder builder(4);
    builder.AddInductor("L1", 1, 3, 8e-6);
    builder.AddCapacitor("C1", 3, 0, 3.18e-9);
    builder.AddInductor("L2", 3, 2, 8e-6);
    return builder;
}

/**
 * @brief   A resistive T attenuator, whose thermal noise is the reference the block must reproduce.
 */
Nodalys::CircuitBuilder TeeAttenuator(const int input, const int output, const int middle, const int node_count) {
    Nodalys::CircuitBuilder builder(node_count);
    builder.AddResistor("RA", input, middle, 25.0);
    builder.AddResistor("RB", middle, 0, 35.0);
    builder.AddResistor("RC", middle, output, 25.0);
    return builder;
}

} // namespace

TEST_CASE("An S-parameter block made from the sweep of a network reproduces it at the points of its table",
          "[nodalys][s_parameter_block][sp]") {
    const Nodalys::SParameterResult reference = MeasureTwoPort(LowPassFilter(), 100e3, 10e6);

    Nodalys::CircuitBuilder builder(3);
    builder.AddSParameterBlock("SP1", {1, 2}, 0, ToTable(reference));
    const Nodalys::SParameterResult measured = MeasureTwoPort(std::move(builder), 100e3, 10e6);

    REQUIRE(measured.Frequencies.size() == reference.Frequencies.size());
    for (std::size_t index = 0; index < reference.Frequencies.size(); ++index) {
        for (const int row : {1, 2}) {
            for (const int column : {1, 2}) {
                RequireClose(measured.Get(index, row, column), reference.Get(index, row, column), 1e-9);
            }
        }
    }
}

TEST_CASE("Between its points a block interpolates magnitude and unwrapped phase, and outside them the edges hold",
          "[nodalys][s_parameter_block][interpolation]") {
    // The phase wraps from 170 to -170 degrees: the short way is through 180, never back through 0
    Nodalys::CircuitBuilder builder(2);
    builder.AddPort(1, 1, REFERENCE_OHMS);
    builder.AddSParameterBlock("SP1", {1}, 0, OnePort({{1e9, Polar(0.5, 170.0)}, {2e9, Polar(0.7, -170.0)}}));
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto sp = Nodalys::ComputeSParameters(
        *circuit,
        {.SweepType = Nodalys::FrequencySweepType::LINEAR, .StartFrequency = 0.5e9, .StopFrequency = 3e9, .Points = 6});
    REQUIRE(sp.has_value());
    RequireClose(sp->Get(0, 1, 1), Polar(0.5, 170.0), 1e-9); // 0.5 GHz, below the table
    RequireClose(sp->Get(1, 1, 1), Polar(0.5, 170.0), 1e-9); // 1 GHz, the first point
    RequireClose(sp->Get(2, 1, 1), Polar(0.6, 180.0), 1e-9); // 1.5 GHz, halfway
    RequireClose(sp->Get(3, 1, 1), Polar(0.7, -170.0), 1e-9);
    RequireClose(sp->Get(5, 1, 1), Polar(0.7, -170.0), 1e-9); // 3 GHz, above the table
}

TEST_CASE("A two-port block passes a signal as its S21 says in an AC sweep", "[nodalys][s_parameter_block][ac]") {
    const Complex transmission = Polar(0.5, -45.0);
    const Nodalys::SParameterBlockParameters params{
        .ReferenceOhms = REFERENCE_OHMS,
        .Points = {{.FrequencyHz = 1e6, .Matrix = {0.0, transmission, transmission, 0.0}}},
    };
    Nodalys::CircuitBuilder builder(4);
    builder.AddVdc("VIN", 1, 0, 0.0, 2.0, 0.0);
    builder.AddResistor("RS", 1, 2, REFERENCE_OHMS);
    builder.AddSParameterBlock("SP1", {2, 3}, 0, params);
    builder.AddResistor("RL", 3, 0, REFERENCE_OHMS);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto ac = Nodalys::ComputeACSweep(*circuit,
                                            {.StartFrequency = 1e6,
                                             .StopFrequency = 2e6,
                                             .PointsPerDecade = 2,
                                             .SweepType = Nodalys::FrequencySweepType::LINEAR});
    REQUIRE(ac.has_value());
    // A matched source of 2 V sends a wave of 1 V into port 1, and the matched load takes S21 of it
    CHECK_THAT(ac->NodeMagnitudesDecibels[3][0], WithinAbs(20.0 * std::log10(0.5), 1e-9));
    CHECK_THAT(ac->NodePhasesDegrees[3][0], WithinAbs(-45.0, 1e-9));
}

TEST_CASE("The DC operating point of a block takes the real part of its lowest point",
          "[nodalys][s_parameter_block][dc]") {
    // S11 = 0.6 is a 200 ohm resistor against 50 ohm; the imaginary part at 1 MHz does not reach DC
    Nodalys::CircuitBuilder builder(3);
    builder.AddVdc("V1", 1, 0, 1.0);
    builder.AddResistor("RS", 1, 2, REFERENCE_OHMS);
    builder.AddSParameterBlock("SP1", {2}, 0, OnePort({{1e6, Complex(0.6, 0.3)}, {2e6, Complex(0.1, 0.0)}}));
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[2], WithinAbs(0.8, 1e-9));
}

TEST_CASE("A through, a short and an open stamp without a singular matrix, where Y or Z would not exist",
          "[nodalys][s_parameter_block][dc]") {
    const Nodalys::SParameterBlockParameters through{
        .ReferenceOhms = REFERENCE_OHMS,
        .Points = {{.FrequencyHz = 0.0, .Matrix = {0.0, 1.0, 1.0, 0.0}}},
    };
    Nodalys::CircuitBuilder builder(5);
    builder.AddVdc("V1", 1, 0, 1.0);
    builder.AddResistor("RS", 1, 2, REFERENCE_OHMS);
    builder.AddSParameterBlock("THRU", {2, 3}, 0, through);
    builder.AddResistor("RL", 3, 0, REFERENCE_OHMS);
    builder.AddResistor("RSHORT", 1, 4, REFERENCE_OHMS);
    builder.AddSParameterBlock("SHORT", {4}, 0, OnePort({{0.0, -1.0}}));
    builder.AddResistor("ROPEN", 4, 0, REFERENCE_OHMS);
    builder.AddSParameterBlock("OPEN", {4}, 0, OnePort({{0.0, 1.0}}));
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[2], WithinAbs(0.5, 1e-9));
    CHECK_THAT(op->NodeVoltages[3], WithinAbs(0.5, 1e-9));
    CHECK_THAT(op->NodeVoltages[4], WithinAbs(0.0, 1e-9));
}

TEST_CASE("A block of a resistive attenuator adds the same thermal noise as its resistors",
          "[nodalys][s_parameter_block][noise]") {
    const Nodalys::SParameterResult sp = MeasureTwoPort(TeeAttenuator(1, 2, 3, 4), 1e6, 10e6);

    const Nodalys::NoiseConfig config{.OutputPositiveNode = 3,
                                      .OutputNegativeNode = 0,
                                      .InputSource = "VIN",
                                      .StartFrequency = 1e6,
                                      .StopFrequency = 10e6,
                                      .PointsPerDecade = 3,
                                      .SweepType = Nodalys::FrequencySweepType::DECADE};
    // Source and load are noiseless here, so the output density is the noise of the attenuator alone
    Nodalys::CircuitBuilder resistors = TeeAttenuator(2, 3, 4, 5);
    resistors.AddVdc("VIN", 1, 0, 0.0, 1.0, 0.0);
    resistors.AddVcvs("EBUF", 2, 0, 1, 0, 1.0);
    const auto resistor_circuit = resistors.Build();
    REQUIRE(resistor_circuit.has_value());

    Nodalys::CircuitBuilder block(4);
    block.AddVdc("VIN", 1, 0, 0.0, 1.0, 0.0);
    block.AddVcvs("EBUF", 2, 0, 1, 0, 1.0);
    block.AddSParameterBlock("SP1", {2, 3}, 0, ToTable(sp));
    const auto block_circuit = block.Build();
    REQUIRE(block_circuit.has_value());

    const auto expected = Nodalys::ComputeNoise(*resistor_circuit, config);
    const auto actual = Nodalys::ComputeNoise(*block_circuit, config);
    REQUIRE(expected.has_value());
    REQUIRE(actual.has_value());
    REQUIRE(actual->Frequencies.size() == expected->Frequencies.size());
    for (std::size_t index = 0; index < expected->Frequencies.size(); ++index) {
        CHECK(expected->OutputDensities[index] > 0.0);
        CHECK_THAT(actual->OutputDensities[index], WithinRel(expected->OutputDensities[index], 1e-9));
    }
}

TEST_CASE("Harmonic balance runs a block at each harmonic as the AC sweep does", "[nodalys][s_parameter_block][hb]") {
    // S21 falls with frequency, so the fundamental and the third harmonic of the clipped output each read their own
    const Nodalys::SParameterBlockParameters params{
        .ReferenceOhms = REFERENCE_OHMS,
        .Points = {{.FrequencyHz = 100e6, .Matrix = {0.0, Polar(0.9, -30.0), Polar(0.9, -30.0), 0.0}},
                   {.FrequencyHz = 300e6, .Matrix = {0.0, Polar(0.5, -90.0), Polar(0.5, -90.0), 0.0}}},
    };
    Nodalys::CircuitBuilder linear(4);
    linear.AddVsine("VIN", 1, 0, {.Amplitude = 2.0, .Frequency = 100e6});
    linear.AddResistor("RS", 1, 2, REFERENCE_OHMS);
    linear.AddSParameterBlock("SP1", {2, 3}, 0, params);
    linear.AddResistor("RL", 3, 0, REFERENCE_OHMS);
    const auto linear_circuit = linear.Build();
    REQUIRE(linear_circuit.has_value());

    const auto hb = Nodalys::ComputeHarmonicBalance(*linear_circuit, {.FundamentalFrequency = 100e6, .Harmonics = 4});
    REQUIRE(hb.has_value());
    // The sine is a phasor of -j times its amplitude, and the matched ends pass half of it times S21
    RequireClose(hb->NodePhasors[3][1], Complex(0.0, -1.0) * Polar(0.9, -30.0), 1e-8);
    RequireClose(hb->NodePhasors[3][2], 0.0, 1e-8);

    Nodalys::CircuitBuilder clipped(4);
    clipped.AddVsine("VIN", 1, 0, {.Amplitude = 2.0, .Frequency = 100e6});
    clipped.AddResistor("RS", 1, 2, REFERENCE_OHMS);
    clipped.AddDiode("D1", 2, 0, {});
    clipped.AddSParameterBlock("SP1", {2, 3}, 0, params);
    clipped.AddResistor("RL", 3, 0, REFERENCE_OHMS);
    const auto clipped_circuit = clipped.Build();
    REQUIRE(clipped_circuit.has_value());

    const auto clipped_hb =
        Nodalys::ComputeHarmonicBalance(*clipped_circuit, {.FundamentalFrequency = 100e6, .Harmonics = 8});
    REQUIRE(clipped_hb.has_value());
    // The output of a matched two-port is S21 times the wave at its input, harmonic by harmonic
    const auto port_current =
        std::ranges::find(clipped_hb->CurrentPhasors, std::string("SP1.P1"), &Nodalys::ComponentPhasors::Name);
    REQUIRE(port_current != clipped_hb->CurrentPhasors.end());
    const auto incident = [&](const std::size_t harmonic) {
        return clipped_hb->NodePhasors[2][harmonic] + REFERENCE_OHMS * port_current->Phasors[harmonic];
    };
    const auto relative = [](const Complex value, const Complex reference) { return std::abs(value - reference); };
    CHECK(relative(clipped_hb->NodePhasors[3][1], Polar(0.9, -30.0) * incident(1) / 2.0) < 1e-6);
    CHECK(relative(clipped_hb->NodePhasors[3][3], Polar(0.5, -90.0) * incident(3) / 2.0) < 1e-6);
    CHECK(std::abs(clipped_hb->NodePhasors[3][3]) > 1e-3);
}

TEST_CASE("Transient and pole-zero refuse an S-parameter block, and a table that does not fit its ports is refused",
          "[nodalys][s_parameter_block][refusal]") {
    Nodalys::CircuitBuilder builder(3);
    builder.AddVdc("VIN", 1, 0, 1.0, 1.0, 0.0);
    builder.AddResistor("RS", 1, 2, REFERENCE_OHMS);
    builder.AddSParameterBlock("SP1", {2}, 0, OnePort({{1e6, 0.2}}));
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto transient = Nodalys::ComputeTransient(*circuit, {.StopTime = 1e-6, .TimeStep = 1e-8});
    REQUIRE_FALSE(transient.has_value());
    CHECK_THAT(transient.error(), ContainsSubstring("S-parameter blocks"));

    const auto pole_zero = Nodalys::ComputePoleZero(*circuit, {.OutputNode = 2, .InputSource = "VIN"});
    REQUIRE_FALSE(pole_zero.has_value());
    CHECK_THAT(pole_zero.error(), ContainsSubstring("S-parameter blocks"));

    Nodalys::CircuitBuilder wrong_size(3);
    wrong_size.AddSParameterBlock("SP1", {1, 2}, 0, OnePort({{1e6, 0.2}}));
    const auto refused = wrong_size.Build();
    REQUIRE_FALSE(refused.has_value());
    CHECK_THAT(refused.error(), ContainsSubstring("4 entries for 2 ports"));

    Nodalys::CircuitBuilder decreasing(2);
    decreasing.AddSParameterBlock("SP1", {1}, 0, OnePort({{2e6, 0.2}, {1e6, 0.3}}));
    const auto unordered = decreasing.Build();
    REQUIRE_FALSE(unordered.has_value());
    CHECK_THAT(unordered.error(), ContainsSubstring("increasing"));
}
