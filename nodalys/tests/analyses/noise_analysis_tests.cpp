/**
 * @file    noise_analysis_tests.cpp
 * @brief   Tests differential noise densities, input referral, and contributions.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <nodalys/nodalys.h>
#include <string_view>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double BOLTZMANN_CONSTANT = 1.380649e-23;
constexpr double TEMPERATURE_KELVIN = 300.0;
constexpr double TEMPERATURE_CELSIUS = 26.85;
constexpr double START_FREQUENCY = 10.0;
constexpr double STOP_FREQUENCY = 110.0;
constexpr double RELATIVE_TOLERANCE = 1e-7;

Nodalys::Circuit MakeDivider() {
    Nodalys::CircuitBuilder builder;
    builder.SetTemperature(TEMPERATURE_CELSIUS);
    builder.AddVdc("V1", 1, 0, 0.0);
    builder.AddResistor("R1", 1, 2, 1000.0);
    builder.AddResistor("R2", 2, 3, 2000.0);
    builder.AddResistor("R3", 3, 0, 1000.0);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

Nodalys::NoiseConfig MakeConfig(const int positive, const int negative) {
    return {.OutputPositiveNode = positive,
            .OutputNegativeNode = negative,
            .InputSource = "V1",
            .StartFrequency = START_FREQUENCY,
            .StopFrequency = STOP_FREQUENCY,
            .PointsPerDecade = 3,
            .SweepType = Nodalys::FrequencySweepType::LINEAR};
}

double ThermalDensity(const double resistance) {
    return std::sqrt(4.0 * BOLTZMANN_CONSTANT * TEMPERATURE_KELVIN * resistance);
}

void CheckWhiteNoise(const Nodalys::NoiseResult &noise, const double output_density, const double gain) {
    REQUIRE(noise.Frequencies.size() == 3);
    REQUIRE(noise.OutputDensities.size() == noise.Frequencies.size());
    REQUIRE(noise.InputDensities.size() == noise.Frequencies.size());
    for (std::size_t point = 0; point < noise.Frequencies.size(); ++point) {
        CHECK_THAT(noise.OutputDensities[point], WithinRel(output_density, RELATIVE_TOLERANCE));
        CHECK_THAT(noise.InputDensities[point], WithinRel(output_density / gain, RELATIVE_TOLERANCE));
    }
    const double rms = output_density * std::sqrt(STOP_FREQUENCY - START_FREQUENCY);
    CHECK_THAT(noise.OutputTotal, WithinRel(rms, RELATIVE_TOLERANCE));
    CHECK_THAT(noise.InputTotal, WithinRel(rms / gain, RELATIVE_TOLERANCE));
}

} // namespace

TEST_CASE("Differential divider noise matches thermal noise at its driving-point resistance", "[nodalys][noise]") {
    const Nodalys::Circuit circuit = MakeDivider();

    struct Port {
        int Positive;
        int Negative;
        double Gain;
        double Resistance;
    };

    for (const Port port :
         {Port{2, 3, 0.5, 1000.0}, Port{3, 2, -0.5, 1000.0}, Port{2, 0, 0.75, 750.0}, Port{0, 2, -0.75, 750.0}}) {
        CAPTURE(port.Positive, port.Negative);
        const auto transfer = Nodalys::ComputeTransferFunction(
            circuit,
            {.InputSource = "V1", .OutputPositiveNode = port.Positive, .OutputNegativeNode = port.Negative});
        REQUIRE(transfer.has_value());
        CHECK_THAT(transfer->Gain, WithinRel(port.Gain, RELATIVE_TOLERANCE));

        const auto noise = Nodalys::ComputeNoise(circuit, MakeConfig(port.Positive, port.Negative));
        REQUIRE(noise.has_value());
        CHECK(noise->OutputNode == port.Positive);
        CHECK(noise->OutputNegativeNode == port.Negative);
        CHECK(noise->InputUnit == "V");
        CheckWhiteNoise(*noise, ThermalDensity(port.Resistance), std::abs(port.Gain));
    }
}

TEST_CASE("Differential noise accounts for each divider resistor before summing variances", "[nodalys][noise]") {
    const auto noise = Nodalys::ComputeNoise(MakeDivider(), MakeConfig(2, 3));
    REQUIRE(noise.has_value());
    REQUIRE(noise->Contributions.size() == 3);
    CHECK(noise->Contributions.front().Name == "R2");
    double total_variance = 0.0;
    for (const Nodalys::NoiseContribution &contribution : noise->Contributions) {
        CAPTURE(contribution.Name);
        // Each branch's current noise sees half the driving-point voltage of its own resistor
        const double resistance = contribution.Name == "R2" ? 2000.0 : 1000.0;
        const double expected_density = 0.5 * ThermalDensity(resistance);
        REQUIRE(contribution.OutputDensities.size() == noise->Frequencies.size());
        for (const double density : contribution.OutputDensities) {
            CHECK_THAT(density, WithinRel(expected_density, RELATIVE_TOLERANCE));
        }
        const double expected_total = expected_density * std::sqrt(STOP_FREQUENCY - START_FREQUENCY);
        CHECK_THAT(contribution.OutputTotal, WithinRel(expected_total, RELATIVE_TOLERANCE));
        total_variance += contribution.OutputTotal * contribution.OutputTotal;
    }
    CHECK_THAT(noise->OutputTotal, WithinRel(std::sqrt(total_variance), RELATIVE_TOLERANCE));
}

TEST_CASE("A shared resistor's common-mode noise cancels with a nonzero differential signal", "[nodalys][noise]") {
    Nodalys::CircuitBuilder builder;
    builder.SetTemperature(TEMPERATURE_CELSIUS);
    builder.AddVdc("V1", 1, 0, 0.0);
    builder.AddResistor("R1", 1, 2, 1000.0);
    builder.AddVcvs("Ecopy", 3, 0, 2, 0, 1.0);
    builder.AddVcvs("Edrive", 4, 3, 1, 0, 2.0);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto single = Nodalys::ComputeNoise(*circuit, MakeConfig(4, 0));
    REQUIRE(single.has_value());
    CheckWhiteNoise(*single, ThermalDensity(1000.0), 3.0);
    const auto differential = Nodalys::ComputeNoise(*circuit, MakeConfig(4, 2));
    REQUIRE(differential.has_value());
    REQUIRE(differential->OutputDensities.size() == 3);
    CHECK_THAT(differential->OutputDensities.front(), WithinAbs(0.0, 1e-20));
    CHECK_THAT(differential->InputDensities.front(), WithinAbs(0.0, 1e-20));
    CHECK_THAT(differential->OutputTotal, WithinAbs(0.0, 1e-19));
    CHECK_THAT(differential->InputTotal, WithinAbs(0.0, 1e-19));
}

TEST_CASE("A current input refers differential noise through the transresistance", "[nodalys][noise]") {
    Nodalys::CircuitBuilder builder;
    builder.SetTemperature(TEMPERATURE_CELSIUS);
    builder.AddIdc("I1", 0, 1, 0.0);
    builder.AddResistor("R1", 1, 2, 1000.0);
    builder.AddResistor("R2", 2, 0, 1000.0);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    auto config = MakeConfig(1, 2);
    config.InputSource = "I1";
    const auto noise = Nodalys::ComputeNoise(*circuit, config);
    REQUIRE(noise.has_value());
    CHECK(noise->InputUnit == "A");
    CheckWhiteNoise(*noise, ThermalDensity(1000.0), 1000.0);
}

TEST_CASE("A zero differential gain keeps input referral finite", "[nodalys][noise]") {
    Nodalys::CircuitBuilder builder;
    builder.SetTemperature(TEMPERATURE_CELSIUS);
    builder.AddVdc("V1", 1, 0, 0.0);
    builder.AddResistor("R1", 1, 2, 1000.0);
    builder.AddResistor("R2", 1, 3, 1000.0);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    const auto noise = Nodalys::ComputeNoise(*circuit, MakeConfig(2, 3));
    REQUIRE(noise.has_value());
    constexpr double GAIN_FLOOR = 1e-19;
    CheckWhiteNoise(*noise, ThermalDensity(2000.0), GAIN_FLOOR);
}

TEST_CASE("Noise validates both output terminals", "[nodalys][noise]") {
    const Nodalys::Circuit circuit = MakeDivider();
    const auto check_invalid = [&](const int positive, const int negative, const std::string_view message) {
        CAPTURE(positive, negative);
        const auto noise = Nodalys::ComputeNoise(circuit, MakeConfig(positive, negative));
        REQUIRE_FALSE(noise.has_value());
        CHECK(noise.error() == message);
    };
    check_invalid(0, 0, "The circuit has no output node 0");
    check_invalid(2, 2, "Choose two distinct output nodes");
    check_invalid(-1, 3, "The circuit has no output node -1");
    check_invalid(4, 3, "The circuit has no output node 4");
    check_invalid(2, -1, "The circuit has no negative output node -1");
    check_invalid(2, 4, "The circuit has no negative output node 4");
}
