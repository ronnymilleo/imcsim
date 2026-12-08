/**
 * @file    transfer_function_parser_tests.cpp
 * @brief   Tests for parsing Laplace H(s) expressions and E/G LAPLACE and ZDOMAIN statements in netlists and
 *          subcircuits.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <nodalys/nodalys.h>

#include <cmath>
#include <complex>
#include <numbers>
#include <string>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

double AcNodeMagnitude(const Nodalys::AcSweepResult &ac, const int node, const std::size_t freq_idx) {
    return std::pow(10.0, ac.NodeMagnitudesDecibels[static_cast<std::size_t>(node)][freq_idx] / 20.0);
}

} // namespace

TEST_CASE("Netlist parser reads E and G LAPLACE sources in both control forms", "[nodalys][parser][laplace]") {
    const std::string netlist = R"(* Laplace E/G test
V1 1 0 DC 2 AC 1
R1 1 0 1k
E1 2 0 LAPLACE {V(1)} = {1 / (1 + s/1k)}
R2 2 0 1k
E2 3 0 1 0 LAPLACE {(s + 100) / (s**2 + 2*s + 100)}
R3 3 0 1k
G1 0 4 1 0 LAPLACE {1m / (1 + s/10k)}
R4 4 0 1k
)";
    auto parsed = Nodalys::ParseNetlist(netlist);
    REQUIRE(parsed.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(parsed->CircuitInstance);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[2], WithinAbs(2.0, 1e-9));
    CHECK_THAT(op->NodeVoltages[3], WithinRel(2.0, 1e-6));
    CHECK_THAT(op->NodeVoltages[4], WithinRel(2.0, 1e-6));

    const double f_hz = 1000.0 / (2.0 * std::numbers::pi);
    const auto ac = Nodalys::ComputeACSweep(parsed->CircuitInstance,
                                            {.StartFrequency = f_hz,
                                             .StopFrequency = f_hz,
                                             .PointsPerDecade = 1,
                                             .SweepType = Nodalys::FrequencySweepType::LINEAR});
    REQUIRE(ac.has_value());
    CHECK_THAT(AcNodeMagnitude(*ac, 2, 0), WithinRel(1.0 / std::sqrt(2.0), 1e-9));
}

TEST_CASE("Netlist parser reads differential LAPLACE control expression V(in+, in-)", "[nodalys][parser][laplace]") {
    const std::string netlist = R"(* Differential Laplace test
Vp 1 0 DC 5 AC 1
Vn 2 0 DC 2 AC 0
E1 3 4 LAPLACE {V(1, 2)} = {2 / (1 + s/1meg)}
Rref 4 0 1
Rload 3 4 1k
)";
    auto parsed = Nodalys::ParseNetlist(netlist);
    REQUIRE(parsed.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(parsed->CircuitInstance);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[3] - op->NodeVoltages[4], WithinAbs(6.0, 1e-9));
}

TEST_CASE("Netlist parser rejects improper LAPLACE transfer function cleanly", "[nodalys][parser][laplace]") {
    const std::string netlist = R"(* Improper Laplace
V1 in 0 1
E1 out 0 in 0 LAPLACE {(s^2 + 1) / (s + 1)}
R1 out 0 1k
)";
    const auto parsed = Nodalys::ParseNetlist(netlist);
    REQUIRE_FALSE(parsed.has_value());
    CHECK_THAT(parsed.error(), ContainsSubstring("improper"));
}

TEST_CASE("Subcircuit text parser simulates E and G LAPLACE sources with .param expressions",
          "[nodalys][parser][subcircuit_text][laplace]") {
    Nodalys::CircuitBuilder builder(3);
    builder.AddVdc("V1", 1, 0, 2.0, 1.0);
    const Nodalys::SubcircuitText subckt_def{
        .Name = "LP",
        .Ports = {"IN", "OUT"},
        .Body = R"(* Parameterized Laplace subcircuit
.param GAIN=3 WC=1k
E1 OUT 0 LAPLACE {V(IN)} = {GAIN / (1 + s/WC)}
R1 OUT 0 1k
)",
    };
    const auto expanded = Nodalys::AddSubcircuitText(builder, subckt_def, {.Prefix = "X1", .PortNodes = {1, 2}});
    REQUIRE(expanded.has_value());
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[2], WithinAbs(6.0, 1e-9));

    const double fc = 1000.0 / (2.0 * std::numbers::pi);
    const auto ac = Nodalys::ComputeACSweep(*circuit,
                                            {.StartFrequency = fc,
                                             .StopFrequency = fc,
                                             .PointsPerDecade = 1,
                                             .SweepType = Nodalys::FrequencySweepType::LINEAR});
    REQUIRE(ac.has_value());
    CHECK_THAT(AcNodeMagnitude(*ac, 2, 0), WithinRel(3.0 / std::sqrt(2.0), 1e-9));
}

TEST_CASE("Netlist parser reads E and G ZDOMAIN sources", "[nodalys][parser][z_domain]") {
    const std::string netlist = R"(* Z-domain E/G test
V1 1 0 DC 2 AC 1
R1 1 0 1k
E1 2 0 1 0 ZDOMAIN FS=10k NUM=(0.5, 0.5) DEN=(1)
R2 2 0 1k
G1 0 3 1 0 ZDOMAIN FS=10k NUM=(0.2m) DEN=(1, -0.8)
R3 3 0 1k
)";
    auto parsed = Nodalys::ParseNetlist(netlist);
    REQUIRE(parsed.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(parsed->CircuitInstance);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[2], WithinAbs(2.0, 1e-9));
    CHECK_THAT(op->NodeVoltages[3], WithinRel(2.0, 1e-6));

    // At Nyquist (5 kHz), FIR 0.5 + 0.5*z^-1 has exact zero
    const auto ac = Nodalys::ComputeACSweep(parsed->CircuitInstance,
                                            {.StartFrequency = 5e3,
                                             .StopFrequency = 5e3,
                                             .PointsPerDecade = 1,
                                             .SweepType = Nodalys::FrequencySweepType::LINEAR});
    REQUIRE(ac.has_value());
    CHECK_THAT(AcNodeMagnitude(*ac, 2, 0), WithinAbs(0.0, 1e-9));
}
