/**
 * @file    tf_analysis_tests.cpp
 * @brief   Verifies signed DC gain and driving-point impedances at differential output ports.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <nodalys/nodalys.h>

using Catch::Matchers::WithinRel;

namespace {

/// Allow for the small shunt conductance from each node to ground.
constexpr double RELATIVE_TOLERANCE = 1e-7;

} // namespace

TEST_CASE("Reversing a transfer function output flips only the voltage gain", "[nodalys][tf]") {
    Nodalys::CircuitBuilder builder;
    builder.AddVdc("V1", 1, 0, 1.0);
    builder.AddResistor("R1", 1, 2, 1000.0);
    builder.AddResistor("R2", 2, 3, 2000.0);
    builder.AddResistor("R3", 3, 0, 1000.0);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto check_port = [&](const int positive, const int negative, const double gain, const double impedance) {
        CAPTURE(positive, negative);
        const auto result = Nodalys::ComputeTransferFunction(
            *circuit,
            {.InputSource = "V1", .OutputPositiveNode = positive, .OutputNegativeNode = negative});
        REQUIRE(result.has_value());
        CHECK(result->OutputPositiveNode == positive);
        CHECK(result->OutputNegativeNode == negative);
        CHECK(result->GainUnit == "V/V");
        CHECK_THAT(result->Gain, WithinRel(gain, RELATIVE_TOLERANCE));
        CHECK_THAT(result->InputImpedance, WithinRel(4000.0, RELATIVE_TOLERANCE));
        CHECK_THAT(result->OutputImpedance, WithinRel(impedance, RELATIVE_TOLERANCE));
    };

    // Shorting V1 puts R2 in parallel with R1 + R3 across the differential port
    check_port(2, 3, 0.5, 1000.0);
    check_port(3, 2, -0.5, 1000.0);
    check_port(2, 0, 0.75, 750.0);
    check_port(0, 2, -0.75, 750.0);
}

TEST_CASE("A current input gives signed transresistance across a floating output", "[nodalys][tf]") {
    Nodalys::CircuitBuilder builder;
    builder.AddIdc("I1", 0, 1, 1e-3);
    builder.AddResistor("R1", 1, 2, 2000.0);
    builder.AddResistor("R2", 2, 0, 1000.0);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto result =
        Nodalys::ComputeTransferFunction(*circuit,
                                         {.InputSource = "I1", .OutputPositiveNode = 2, .OutputNegativeNode = 1});
    REQUIRE(result.has_value());
    CHECK(result->GainUnit == "V/A");
    CHECK_THAT(result->Gain, WithinRel(-2000.0, RELATIVE_TOLERANCE));
    CHECK_THAT(result->InputImpedance, WithinRel(3000.0, RELATIVE_TOLERANCE));
    CHECK_THAT(result->OutputImpedance, WithinRel(2000.0, RELATIVE_TOLERANCE));
}

TEST_CASE("A transfer function requires two distinct existing output terminals", "[nodalys][tf]") {
    Nodalys::CircuitBuilder builder;
    builder.AddVdc("V1", 1, 0, 1.0);
    builder.AddResistor("R1", 1, 0, 1000.0);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto check_invalid = [&](const int positive, const int negative) {
        CAPTURE(positive, negative);
        const auto result = Nodalys::ComputeTransferFunction(
            *circuit,
            {.InputSource = "V1", .OutputPositiveNode = positive, .OutputNegativeNode = negative});
        CHECK_FALSE(result.has_value());
    };
    check_invalid(0, 0);
    check_invalid(1, 1);
    check_invalid(-1, 1);
    check_invalid(1, -1);
    check_invalid(2, 1);
    check_invalid(1, 2);
}
