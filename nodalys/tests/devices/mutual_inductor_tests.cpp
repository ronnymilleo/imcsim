/**
 * @file    mutual_inductor_tests.cpp
 * @brief   Tests for N-winding mutual inductance (`K` element) across DC, AC, transient (Trapezoidal, Gear-2, and
 *          `uic`), pole-zero, harmonic balance, physical realizability validation, netlists, and subcircuits.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <nodalys/nodalys.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

using Complex = std::complex<double>;

constexpr double TWO_PI = 2.0 * std::numbers::pi;
constexpr double DEGREES_TO_RADIANS = std::numbers::pi / 180.0;

Complex AcNodePhasor(const Nodalys::AcSweepResult &result, const std::size_t node, const std::size_t index) {
    const double magnitude = std::pow(10.0, result.NodeMagnitudesDecibels[node][index] / 20.0);
    const double phase_rad = result.NodePhasesDegrees[node][index] * DEGREES_TO_RADIANS;
    return std::polar(magnitude, phase_rad);
}

double OperatingPointCurrent(const Nodalys::OperatingPointResult &result, const std::string_view name) {
    for (const Nodalys::ComponentCurrent &entry : result.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    FAIL("Missing operating-point current readout: " << name);
    return 0.0;
}

const std::vector<double> &TransientCurrent(const Nodalys::TransientResult &result, const std::string_view name) {
    for (const Nodalys::ComponentTrace &trace : result.Currents) {
        if (trace.Name == name) {
            return trace.Values;
        }
    }
    FAIL("Missing transient current trace: " << name);
    static const std::vector<double> empty;
    return empty;
}

double SampleAtOrAfter(const std::vector<double> &times, const std::vector<double> &values, const double time) {
    std::size_t index = 0;
    while (index + 1 < times.size() && times[index] < time) {
        ++index;
    }
    return values[index];
}

void RequireClosePhasor(const Complex actual, const Complex expected, const double tolerance) {
    CHECK_THAT(actual.real(), WithinAbs(expected.real(), tolerance));
    CHECK_THAT(actual.imag(), WithinAbs(expected.imag(), tolerance));
}

} // namespace

TEST_CASE("Two-winding mutual inductance matches AddTransformer across AC and transient", "[nodalys][mutual]") {
    constexpr double L1 = 10e-3;
    constexpr double L2 = 40e-3;
    constexpr double COUPLING = 0.98;
    constexpr double R_WINDING = 0.5;
    constexpr double R_LOAD = 100.0;

    Nodalys::CircuitBuilder xfmr_builder(3);
    xfmr_builder.AddVsine("V1", 1, 0, {.Amplitude = 5.0, .Frequency = 10e3, .Offset = 0.0}, 1.0, 0.0);
    xfmr_builder.AddTransformer("T1", 1, 0, 2, 0, L1, L2, COUPLING, R_WINDING);
    xfmr_builder.AddResistor("RL", 2, 0, R_LOAD);
    auto xfmr_circuit = xfmr_builder.Build();
    REQUIRE(xfmr_circuit.has_value());

    Nodalys::CircuitBuilder mutual_builder(5);
    mutual_builder.AddVsine("V1", 1, 0, {.Amplitude = 5.0, .Frequency = 10e3, .Offset = 0.0}, 1.0, 0.0);
    mutual_builder.AddResistor("RW1", 1, 3, R_WINDING);
    mutual_builder.AddInductor("L1", 3, 0, L1);
    mutual_builder.AddResistor("RW2", 2, 4, R_WINDING);
    mutual_builder.AddInductor("L2", 4, 0, L2);
    mutual_builder.AddMutualInductance("K1", "L1", "L2", COUPLING);
    mutual_builder.AddResistor("RL", 2, 0, R_LOAD);
    auto mutual_circuit = mutual_builder.Build();
    REQUIRE(mutual_circuit.has_value());

    const Nodalys::AcSweepConfig ac_cfg{.StartFrequency = 1e3,
                                        .StopFrequency = 50e3,
                                        .PointsPerDecade = 5,
                                        .SweepType = Nodalys::FrequencySweepType::LINEAR};
    const auto xfmr_ac = Nodalys::ComputeACSweep(*xfmr_circuit, ac_cfg);
    const auto mutual_ac = Nodalys::ComputeACSweep(*mutual_circuit, ac_cfg);
    REQUIRE(xfmr_ac.has_value());
    REQUIRE(mutual_ac.has_value());
    for (std::size_t idx = 0; idx < xfmr_ac->Frequencies.size(); ++idx) {
        CHECK_THAT(mutual_ac->NodeMagnitudesDecibels[2][idx], WithinAbs(xfmr_ac->NodeMagnitudesDecibels[2][idx], 1e-9));
        CHECK_THAT(mutual_ac->NodePhasesDegrees[2][idx], WithinAbs(xfmr_ac->NodePhasesDegrees[2][idx], 1e-9));
    }

    const Nodalys::TransientConfig tran_cfg{.StopTime = 300e-6, .TimeStep = 1e-6};
    const auto xfmr_tran = Nodalys::ComputeTransient(*xfmr_circuit, tran_cfg);
    const auto mutual_tran = Nodalys::ComputeTransient(*mutual_circuit, tran_cfg);
    REQUIRE(xfmr_tran.has_value());
    REQUIRE(mutual_tran.has_value());
    REQUIRE(mutual_tran->Times.size() == xfmr_tran->Times.size());
    for (std::size_t idx = 0; idx < xfmr_tran->Times.size(); ++idx) {
        CHECK_THAT(mutual_tran->NodeVoltages[2][idx], WithinAbs(xfmr_tran->NodeVoltages[2][idx], 1e-9));
    }
}

TEST_CASE("Coupled winding currents follow both decay modes with either polarity", "[nodalys][mutual]") {
    constexpr double RESISTANCE = 10.0;
    constexpr double INDUCTANCE = 10e-3;
    constexpr double STOP_TIME = 2e-3;
    constexpr double MAX_STEP = 0.5e-3;
    const double coupling = GENERATE(-0.5, 0.5);
    const Nodalys::IntegrationMethod method =
        GENERATE(Nodalys::IntegrationMethod::TRAPEZOIDAL, Nodalys::IntegrationMethod::GEAR2);
    Nodalys::CircuitBuilder builder;
    builder.AddResistor("R1", 1, 0, RESISTANCE);
    builder.AddResistor("R2", 2, 0, RESISTANCE);
    builder.AddInductor("L1", 1, 0, INDUCTANCE, 1.0);
    builder.AddInductor("L2", 2, 0, INDUCTANCE, 0.0);
    builder.AddMutualInductance("K1", "L1", "L2", coupling);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto result = Nodalys::ComputeTransient(*circuit,
                                                  {.StopTime = STOP_TIME,
                                                   .TimeStep = MAX_STEP,
                                                   .MaxStep = MAX_STEP,
                                                   .UseInitialConditions = true,
                                                   .Method = method},
                                                  true,
                                                  {},
                                                  {.RelTol = 1e-8});
    REQUIRE(result.has_value());
    // The sum and difference currents see L + M and L - M with the same resistance
    const double sum_current = std::exp(-STOP_TIME * RESISTANCE / (INDUCTANCE * (1.0 + coupling)));
    const double difference_current = std::exp(-STOP_TIME * RESISTANCE / (INDUCTANCE * (1.0 - coupling)));
    CHECK_THAT(TransientCurrent(*result, "L1").back(), WithinAbs((sum_current + difference_current) / 2.0, 5e-6));
    CHECK_THAT(TransientCurrent(*result, "L2").back(), WithinAbs((sum_current - difference_current) / 2.0, 5e-6));
}

TEST_CASE("Negative coupling inverts secondary polarity and phase by 180 degrees", "[nodalys][mutual]") {
    constexpr double L1 = 10e-3;
    constexpr double L2 = 10e-3;
    constexpr double FREQ = 10e3;

    const auto solve_ac = [&](const double coupling_k) {
        Nodalys::CircuitBuilder builder(4);
        builder.AddVdc("V1", 1, 0, 0.0, 1.0, 0.0);
        builder.AddResistor("RS", 1, 3, 1e-3);
        builder.AddInductor("L1", 3, 0, L1);
        builder.AddInductor("L2", 2, 0, L2);
        builder.AddMutualInductance("K1", "L1", "L2", coupling_k);
        builder.AddResistor("RL", 2, 0, 1e6);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = FREQ,
                                                 .StopFrequency = FREQ,
                                                 .PointsPerDecade = 1,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        return AcNodePhasor(*ac, 2, 0);
    };

    const Complex positive_v2 = solve_ac(0.95);
    const Complex negative_v2 = solve_ac(-0.95);
    RequireClosePhasor(negative_v2, -positive_v2, 1e-9);
    CHECK_THAT(std::abs(positive_v2), WithinRel(0.95, 1e-3));
}

TEST_CASE("Three-winding center-tapped transformer works across DC, AC, Transient, Gear-2, PZ, and HB",
          "[nodalys][mutual]") {
    SECTION("DC operating point shorts all windings and AC delivers symmetric split secondaries") {
        // Primary L1 = 10 mH; two secondaries L2 = L3 = 10 mH (1:1:1) wired center-tapped with node 3 = CT (ground)
        // Secondary A: node 2 -> node 3 (L2, dot at 2); Secondary B: node 3 -> node 4 (L3, dot at 3)
        // So V(2) = +V1 and V(4) = -V1
        Nodalys::CircuitBuilder builder(5);
        builder.AddVdc("V1", 1, 0, 0.0, 1.0, 0.0);
        builder.AddResistor("RS", 1, 5, 1.0);
        builder.AddInductor("L1", 5, 0, 10e-3);
        builder.AddInductor("L2", 2, 0, 10e-3);
        builder.AddInductor("L3", 0, 4, 10e-3);
        builder.AddMutualInductance("K1", {"L1", "L2", "L3"}, 0.999);
        builder.AddResistor("RLA", 2, 0, 1e3);
        builder.AddResistor("RLB", 4, 0, 1e3);

        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE(op.has_value());
        // Ideal short on L1 at DC pulls node 5 to 0 V, so I(L1) = 0 A
        CHECK_THAT(op->NodeVoltages[5], WithinAbs(0.0, 1e-12));
        CHECK_THAT(op->NodeVoltages[2], WithinAbs(0.0, 1e-12));
        CHECK_THAT(op->NodeVoltages[4], WithinAbs(0.0, 1e-12));
        CHECK_THAT(OperatingPointCurrent(*op, "L1"), WithinAbs(0.0, 1e-12));

        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = 20e3,
                                                 .StopFrequency = 20e3,
                                                 .PointsPerDecade = 1,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        const Complex v2 = AcNodePhasor(*ac, 2, 0);
        const Complex v4 = AcNodePhasor(*ac, 4, 0);
        RequireClosePhasor(v4, -v2, 1e-9);
        CHECK_THAT(std::abs(v2), WithinRel(0.999, 5e-3));
    }

    SECTION("Transient Trapezoidal and Gear-2 agree and honor winding initial currents with uic") {
        // Free decay of 3 coupled windings with initial current I0 = 1 A in L1, 0 A in L2 and L3
        constexpr double L = 1e-3;
        constexpr double K = 0.8;
        constexpr double R = 10.0;
        Nodalys::CircuitBuilder builder(4);
        builder.AddInductor("L1", 1, 0, L, 1.0);
        builder.AddInductor("L2", 2, 0, L, 0.0);
        builder.AddInductor("L3", 3, 0, L, 0.0);
        builder.AddMutualInductance("K1", {"L1", "L2", "L3"}, K);
        builder.AddResistor("R1", 1, 0, R);
        builder.AddResistor("R2", 2, 0, R);
        builder.AddResistor("R3", 3, 0, R);

        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto trap = Nodalys::ComputeTransient(*circuit,
                                                    {.StopTime = 200e-6,
                                                     .TimeStep = 0.5e-6,
                                                     .UseInitialConditions = true,
                                                     .Method = Nodalys::IntegrationMethod::TRAPEZOIDAL});
        const auto gear = Nodalys::ComputeTransient(*circuit,
                                                    {.StopTime = 200e-6,
                                                     .TimeStep = 0.5e-6,
                                                     .UseInitialConditions = true,
                                                     .Method = Nodalys::IntegrationMethod::GEAR2});
        REQUIRE(trap.has_value());
        REQUIRE(gear.has_value());

        const auto &i_l1_trap = TransientCurrent(*trap, "L1");
        const auto &i_l2_trap = TransientCurrent(*trap, "L2");
        const auto &i_l1_gear = TransientCurrent(*gear, "L1");
        const auto &i_l2_gear = TransientCurrent(*gear, "L2");

        // At t = 0 with uic, L1 starts at 1 A, L2 at 0 A
        CHECK_THAT(i_l1_trap.front(), WithinAbs(1.0, 1e-6));
        CHECK_THAT(i_l2_trap.front(), WithinAbs(0.0, 1e-6));

        // Analytical eigenvalues of L*I' + R*I = 0 for symmetric 3x3 L with diag L and off-diag k*L:
        //   tau_1 = L*(1 + 2k)/R (common mode: i1+i2+i3), tau_2 = L*(1 - k)/R (diff modes)
        //   i1(t) = (1/3)*exp(-t/tau_1) + (2/3)*exp(-t/tau_2)
        //   i2(t) = (1/3)*exp(-t/tau_1) - (1/3)*exp(-t/tau_2)
        const double t_check = 100e-6;
        const double tau_common = L * (1.0 + 2.0 * K) / R;
        const double tau_diff = L * (1.0 - K) / R;
        const double expected_i1 =
            (1.0 / 3.0) * std::exp(-t_check / tau_common) + (2.0 / 3.0) * std::exp(-t_check / tau_diff);
        const double expected_i2 =
            (1.0 / 3.0) * std::exp(-t_check / tau_common) - (1.0 / 3.0) * std::exp(-t_check / tau_diff);

        CHECK_THAT(SampleAtOrAfter(trap->Times, i_l1_trap, t_check), WithinAbs(expected_i1, 2e-3));
        CHECK_THAT(SampleAtOrAfter(trap->Times, i_l2_trap, t_check), WithinAbs(expected_i2, 2e-3));
        CHECK_THAT(SampleAtOrAfter(gear->Times, i_l1_gear, t_check), WithinAbs(expected_i1, 2e-3));
        CHECK_THAT(SampleAtOrAfter(gear->Times, i_l2_gear, t_check), WithinAbs(expected_i2, 2e-3));
    }

    SECTION("Pole-Zero computes exact poles of a coupled 3-winding RL network") {
        // Symmetric 3-winding coupled RL driven by V1 through R1 at node 1; loads R2, R3 on nodes 2, 3
        constexpr double L = 1e-3;
        constexpr double K = 0.5;
        constexpr double R = 10.0;
        Nodalys::CircuitBuilder builder(4);
        builder.AddVdc("V1", 1, 0, 0.0, 1.0, 0.0);
        builder.AddResistor("R1", 1, 2, R);
        builder.AddInductor("L1", 2, 0, L);
        builder.AddInductor("L2", 3, 0, L);
        builder.AddInductor("L3", 4, 0, L);
        builder.AddMutualInductance("K1", {"L1", "L2", "L3"}, K);
        builder.AddResistor("R2", 3, 0, R);
        builder.AddResistor("R3", 4, 0, R);

        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto pz =
            Nodalys::ComputePoleZero(*circuit,
                                     {.OutputNode = 3, .InputSource = "V1", .FindPoles = true, .FindZeros = true});
        REQUIRE(pz.has_value());
        // Poles: -R / (L * (1 + 2k)) = -5000 rad/s and -R / (L * (1 - k)) = -20000 rad/s
        std::vector<double> real_poles;
        for (const Complex &pole : pz->Poles) {
            CHECK_THAT(pole.imag(), WithinAbs(0.0, 1e-3));
            real_poles.push_back(pole.real());
        }
        std::ranges::sort(real_poles);
        REQUIRE(real_poles.size() >= 2);
        CHECK_THAT(real_poles.front(), WithinRel(-20'000.0, 1e-4));
        CHECK_THAT(real_poles.back(), WithinRel(-5'000.0, 1e-4));
    }

    SECTION("Harmonic Balance solves nonlinear diode rectifiers fed by a 3-winding transformer") {
        Nodalys::CircuitBuilder builder(5);
        builder.AddVsine("V1", 1, 0, {.Amplitude = 5.0, .Frequency = 10e3, .Offset = 0.0});
        builder.AddResistor("RS", 1, 2, 2.0);
        builder.AddInductor("L1", 2, 0, 10e-3);
        builder.AddInductor("L2", 3, 0, 10e-3);
        builder.AddInductor("L3", 0, 4, 10e-3);
        builder.AddMutualInductance("K1", {"L1", "L2", "L3"}, 0.99);
        const Nodalys::DiodeParameters diode{.SaturationCurrent = 1e-14,
                                             .EmissionCoefficient = 1.0,
                                             .SeriesResistance = 0.5};
        builder.AddDiode("D1", 3, 5, diode);
        builder.AddDiode("D2", 4, 5, diode);
        builder.AddResistor("RL", 5, 0, 50.0);
        builder.AddCapacitor("CF", 5, 0, 2e-6);

        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto hb = Nodalys::ComputeHarmonicBalance(*circuit, {.FundamentalFrequency = 10e3, .Harmonics = 9});
        REQUIRE(hb.has_value());
        // Full-wave center-tapped rectifier produces positive DC output at node 5
        CHECK(hb->NodePhasors[5][0].real() > 2.5);
    }
}

TEST_CASE("Four-winding partial coupling and independent coupled groups work together", "[nodalys][mutual]") {
    SECTION("Partial coupling inside a 4-winding connected component") {
        // L1-L2 coupled (k=0.8), L2-L3 coupled (k=0.3), L3-L4 coupled (k=0.4); L1-L3, L1-L4, L2-L4 uncoupled (k=0)
        // Drive L1 with 1A AC current at 10 kHz; secondary windings open (1G load) so V_r = j*omega*M_{r,1} * I1
        constexpr double L = 10e-3;
        constexpr double FREQ = 10e3;
        constexpr double OMEGA = TWO_PI * FREQ;

        Nodalys::CircuitBuilder builder(5);
        builder.AddIdc("I1", 0, 1, 0.0, 1.0, 0.0);
        builder.AddInductor("L1", 1, 0, L);
        builder.AddInductor("L2", 2, 0, L);
        builder.AddInductor("L3", 3, 0, L);
        builder.AddInductor("L4", 4, 0, L);
        builder.AddMutualInductance("K12", "L1", "L2", 0.8);
        builder.AddMutualInductance("K23", "L2", "L3", 0.3);
        builder.AddMutualInductance("K34", "L3", "L4", 0.4);
        builder.AddResistor("R1", 1, 0, 1e12);
        builder.AddResistor("R2", 2, 0, 1e12);
        builder.AddResistor("R3", 3, 0, 1e12);
        builder.AddResistor("R4", 4, 0, 1e12);

        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = FREQ,
                                                 .StopFrequency = FREQ,
                                                 .PointsPerDecade = 1,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        RequireClosePhasor(AcNodePhasor(*ac, 1, 0), Complex{0.0, OMEGA * L}, 1e-2);
        RequireClosePhasor(AcNodePhasor(*ac, 2, 0), Complex{0.0, OMEGA * 0.8 * L}, 1e-2);
        RequireClosePhasor(AcNodePhasor(*ac, 3, 0), Complex{0.0, 0.0}, 1e-5);
        RequireClosePhasor(AcNodePhasor(*ac, 4, 0), Complex{0.0, 0.0}, 1e-5);
    }

    SECTION("Two independent coupled groups and one uncoupled inductor coexist without crosstalk") {
        constexpr double L = 10e-3;
        constexpr double FREQ = 10e3;
        constexpr double OMEGA = TWO_PI * FREQ;

        Nodalys::CircuitBuilder builder(6);
        builder.AddIdc("I1", 0, 1, 0.0, 1.0, 0.0);
        builder.AddInductor("L1", 1, 0, L);
        builder.AddInductor("L2", 2, 0, L);
        builder.AddMutualInductance("K1", "L1", "L2", 0.9);

        builder.AddIdc("I2", 0, 3, 0.0, 2.0, 0.0);
        builder.AddInductor("L3", 3, 0, L);
        builder.AddInductor("L4", 4, 0, L);
        builder.AddMutualInductance("K2", "L3", "L4", 0.7);

        builder.AddInductor("L5", 5, 0, L);
        for (int node = 1; node <= 5; ++node) {
            builder.AddResistor("R" + std::to_string(node), node, 0, 1e9);
        }

        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = FREQ,
                                                 .StopFrequency = FREQ,
                                                 .PointsPerDecade = 1,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        RequireClosePhasor(AcNodePhasor(*ac, 2, 0), Complex{0.0, OMEGA * 0.9 * L * 1.0}, 1e-2);
        RequireClosePhasor(AcNodePhasor(*ac, 4, 0), Complex{0.0, OMEGA * 0.7 * L * 2.0}, 1e-2);
        RequireClosePhasor(AcNodePhasor(*ac, 5, 0), Complex{0.0, 0.0}, 1e-6);
    }
}

TEST_CASE("Mutual inductance compiler validates topology, bounds, and physical realizability", "[nodalys][mutual]") {
    SECTION("Rejects fewer than two inductors") {
        Nodalys::CircuitBuilder builder(2);
        builder.AddInductor("L1", 1, 0, 1e-3);
        builder.AddMutualInductance("K1", {"L1"}, 0.9);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("at least 2"));
    }

    SECTION("Rejects unknown inductor and non-inductor element") {
        Nodalys::CircuitBuilder unknown_builder(2);
        unknown_builder.AddInductor("L1", 1, 0, 1e-3);
        unknown_builder.AddMutualInductance("K1", "L1", "L_MISSING", 0.9);
        const auto unknown_res = unknown_builder.Build();
        REQUIRE_FALSE(unknown_res.has_value());
        CHECK_THAT(unknown_res.error(), ContainsSubstring("L_MISSING"));

        Nodalys::CircuitBuilder resistor_builder(3);
        resistor_builder.AddInductor("L1", 1, 0, 1e-3);
        resistor_builder.AddResistor("R1", 2, 0, 100.0);
        resistor_builder.AddMutualInductance("K1", "L1", "R1", 0.9);
        const auto resistor_res = resistor_builder.Build();
        REQUIRE_FALSE(resistor_res.has_value());
        CHECK_THAT(resistor_res.error(), ContainsSubstring("not an inductor"));
    }

    SECTION("Rejects duplicate inductor within one statement and duplicate pair across statements") {
        Nodalys::CircuitBuilder self_builder(2);
        self_builder.AddInductor("L1", 1, 0, 1e-3);
        self_builder.AddMutualInductance("K1", "L1", "L1", 0.9);
        const auto self_res = self_builder.Build();
        REQUIRE_FALSE(self_res.has_value());
        CHECK_THAT(self_res.error(), ContainsSubstring("duplicate"));

        Nodalys::CircuitBuilder dup_pair_builder(4);
        dup_pair_builder.AddInductor("L1", 1, 0, 1e-3);
        dup_pair_builder.AddInductor("L2", 2, 0, 1e-3);
        dup_pair_builder.AddInductor("L3", 3, 0, 1e-3);
        dup_pair_builder.AddMutualInductance("K1", {"L1", "L2", "L3"}, 0.5);
        dup_pair_builder.AddMutualInductance("K2", "L3", "L2", 0.5);
        const auto dup_res = dup_pair_builder.Build();
        REQUIRE_FALSE(dup_res.has_value());
        CHECK_THAT(dup_res.error(), ContainsSubstring("already coupled"));
    }

    SECTION("Rejects out-of-range or non-finite coupling coefficient") {
        for (const double bad_k : {1.01, -1.01, std::numeric_limits<double>::quiet_NaN()}) {
            Nodalys::CircuitBuilder builder(3);
            builder.AddInductor("L1", 1, 0, 1e-3);
            builder.AddInductor("L2", 2, 0, 1e-3);
            builder.AddMutualInductance("K1", "L1", "L2", bad_k);
            const auto built = builder.Build();
            REQUIRE_FALSE(built.has_value());
            CHECK_THAT(built.error(), ContainsSubstring("K1"));
        }
    }

    SECTION("Rejects non-PSD coupling matrices with clear diagnostic naming inductors") {
        // 3 inductors mutually coupled with k = -0.8 -> eigenvalue 1 + 2*(-0.8) = -0.6 < 0
        Nodalys::CircuitBuilder sym_bad(4);
        sym_bad.AddInductor("L1", 1, 0, 1e-3);
        sym_bad.AddInductor("L2", 2, 0, 1e-3);
        sym_bad.AddInductor("L3", 3, 0, 1e-3);
        sym_bad.AddMutualInductance("K1", {"L1", "L2", "L3"}, -0.8);
        const auto sym_res = sym_bad.Build();
        REQUIRE_FALSE(sym_res.has_value());
        CHECK_THAT(sym_res.error(), ContainsSubstring("positive semidefinite"));
        CHECK_THAT(sym_res.error(), ContainsSubstring("K1"));
        CHECK_THAT(sym_res.error(), ContainsSubstring("L1"));

        // Chain k12 = 0.9, k23 = 0.5, k13 = 0 -> eigenvalue 1 - sqrt(0.81 + 0.25) < 0
        Nodalys::CircuitBuilder chain_bad(4);
        chain_bad.AddInductor("L1", 1, 0, 1e-3);
        chain_bad.AddInductor("L2", 2, 0, 1e-3);
        chain_bad.AddInductor("L3", 3, 0, 1e-3);
        chain_bad.AddMutualInductance("K12", "L1", "L2", 0.9);
        chain_bad.AddMutualInductance("K23", "L2", "L3", 0.5);
        const auto chain_res = chain_bad.Build();
        REQUIRE_FALSE(chain_res.has_value());
        CHECK_THAT(chain_res.error(), ContainsSubstring("positive semidefinite"));

        // Zero-pivot indefinite: k12 = 1.0, k13 = 0.5, k23 = -0.5
        Nodalys::CircuitBuilder zero_pivot_bad(4);
        zero_pivot_bad.AddInductor("L1", 1, 0, 1e-3);
        zero_pivot_bad.AddInductor("L2", 2, 0, 1e-3);
        zero_pivot_bad.AddInductor("L3", 3, 0, 1e-3);
        zero_pivot_bad.AddMutualInductance("K12", "L1", "L2", 1.0);
        zero_pivot_bad.AddMutualInductance("K13", "L1", "L3", 0.5);
        zero_pivot_bad.AddMutualInductance("K23", "L2", "L3", -0.5);
        const auto zp_res = zero_pivot_bad.Build();
        REQUIRE_FALSE(zp_res.has_value());
        CHECK_THAT(zp_res.error(), ContainsSubstring("positive semidefinite"));
    }

    SECTION("Accepts boundary positive semidefinite matrices") {
        // 3 inductors mutually coupled with k = -0.5 -> eigenvalues 1.5, 1.5, 0
        Nodalys::CircuitBuilder boundary_builder(4);
        boundary_builder.AddInductor("L1", 1, 0, 1e-3);
        boundary_builder.AddInductor("L2", 2, 0, 1e-3);
        boundary_builder.AddInductor("L3", 3, 0, 1e-3);
        boundary_builder.AddMutualInductance("K1", {"L1", "L2", "L3"}, -0.5);
        CHECK(boundary_builder.Build().has_value());

        // Perfect k = 1.0 pair
        Nodalys::CircuitBuilder ideal_pair(3);
        ideal_pair.AddInductor("L1", 1, 0, 1e-3);
        ideal_pair.AddInductor("L2", 2, 0, 4e-3);
        ideal_pair.AddMutualInductance("K1", "L1", "L2", 1.0);
        CHECK(ideal_pair.Build().has_value());
    }
}

TEST_CASE("Netlist parser and SPICE subcircuits support K mutual inductance", "[nodalys][mutual][parser]") {
    SECTION("Netlist parses 2-winding and 3-winding K lines case-insensitively and preserves I(Lname)") {
        constexpr std::string_view NETLIST = R"(* Three-winding transformer netlist
V1 in 0 AC 1 SIN(0 5 10k)
R1 in p 1
L1 p 0 10m
L2 s1 0 40m
L3 s2 0 10m
k1 l1 L2 l3 0.99
RL1 s1 0 1k
RL2 s2 0 1k
.ac lin 1 10k 10k
.tran 1u 200u
.end
)";
        const auto parsed = Nodalys::ParseNetlist(NETLIST);
        REQUIRE(parsed.has_value());
        CHECK(parsed->Diagnostics.empty());

        const auto ac = Nodalys::ComputeACSweep(parsed->CircuitInstance,
                                                std::get<Nodalys::AcSweepConfig>(parsed->Analyses[0].Config));
        REQUIRE(ac.has_value());
        // Node ordering: in=1, p=2, s1=3, s2=4; turns ratios 1:2:1
        const double v_s1 = std::abs(AcNodePhasor(*ac, 3, 0));
        const double v_s2 = std::abs(AcNodePhasor(*ac, 4, 0));
        CHECK_THAT(v_s1 / v_s2, WithinRel(2.0, 1e-3));

        const auto tran = Nodalys::ComputeTransient(parsed->CircuitInstance,
                                                    std::get<Nodalys::TransientConfig>(parsed->Analyses[1].Config));
        REQUIRE(tran.has_value());
        // I(L1), I(L2), I(L3) traces are all preserved
        CHECK(TransientCurrent(*tran, "L1").size() == tran->Times.size());
        CHECK(TransientCurrent(*tran, "L2").size() == tran->Times.size());
        CHECK(TransientCurrent(*tran, "L3").size() == tran->Times.size());
    }

    SECTION("Netlist rejects malformed K lines") {
        CHECK_FALSE(Nodalys::ParseNetlist("* bad\nL1 1 0 1m\nK1 L1 0.9\n.end\n").has_value());
        CHECK_FALSE(Nodalys::ParseNetlist("* bad\nL1 1 0 1m\nL2 2 0 1m\nK1 L1 L2 abc\n.end\n").has_value());
    }

    SECTION("SPICE subcircuit with K coupling isolates multiple instances cleanly") {
        constexpr std::string_view NETLIST = R"(* Two independent transformer subcircuit instances
.subckt XFMR p1 p2 s1 s2 params: LPRI=10m LSEC=40m KVAL=0.98
K1 Lp Ls {KVAL}
Lp p1 p2 {LPRI}
Ls s1 s2 {LSEC}
.ends XFMR

V1 in1 0 AC 1
R1 in1 p1 1
X1 p1 0 out1 0 XFMR
RL1 out1 0 1meg

V2 in2 0 AC 2
R2 in2 p2 1
X2 p2 0 out2 0 XFMR LSEC=10m KVAL=0.5
RL2 out2 0 1meg

.ac lin 1 20k 20k
.end
)";
        const auto parsed = Nodalys::ParseNetlist(NETLIST);
        REQUIRE(parsed.has_value());
        CHECK(parsed->Diagnostics.empty());

        const auto ac = Nodalys::ComputeACSweep(parsed->CircuitInstance,
                                                std::get<Nodalys::AcSweepConfig>(parsed->Analyses[0].Config));
        REQUIRE(ac.has_value());
        // out1: Vin=1V, 1:2 step-up with k=0.98 -> ~1.96 V
        // out2: Vin=2V, 1:1 with k=0.5 -> ~1.0 V
        // Nodes: in1=1, p1=2, out1=3, in2=4, p2=5, out2=6
        CHECK_THAT(std::abs(AcNodePhasor(*ac, 3, 0)), WithinRel(1.96, 1e-2));
        CHECK_THAT(std::abs(AcNodePhasor(*ac, 6, 0)), WithinRel(1.0, 1e-2));
    }

    SECTION("AddSubcircuitText and CheckSubcircuitText support K coupling") {
        const Nodalys::SubcircuitText subckt{
            .Name = "COUPLED_XFMR",
            .Ports = {"P1", "P2", "S1", "S2"},
            .Body = "Lp P1 P2 10m\nLs S1 S2 40m\nK1 Lp Ls {K}\n",
        };
        CHECK_FALSE(Nodalys::CheckSubcircuitText(subckt, {{"K", 0.98}}).has_value());
        CHECK(Nodalys::CheckSubcircuitText(subckt, {{"K", 1.2}}).has_value());

        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("V1", 1, 0, 0.0, 1.0, 0.0);
        builder.AddResistor("R1", 1, 2, 1.0);
        builder.AddResistor("R2", 1, 3, 1.0);
        REQUIRE(Nodalys::AddSubcircuitText(builder,
                                           subckt,
                                           {.Prefix = "X1", .PortNodes = {2, 0, 4, 0}, .Parameters = {{"K", 0.98}}})
                    .has_value());
        REQUIRE(Nodalys::AddSubcircuitText(builder,
                                           subckt,
                                           {.Prefix = "X2", .PortNodes = {3, 0, 5, 0}, .Parameters = {{"K", -0.98}}})
                    .has_value());
        builder.AddResistor("RL1", 4, 0, 1e6);
        builder.AddResistor("RL2", 5, 0, 1e6);

        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = 20e3,
                                                 .StopFrequency = 20e3,
                                                 .PointsPerDecade = 1,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        RequireClosePhasor(AcNodePhasor(*ac, 5, 0), -AcNodePhasor(*ac, 4, 0), 1e-6);
    }
}
