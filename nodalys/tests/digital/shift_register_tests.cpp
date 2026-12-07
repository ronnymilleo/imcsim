/**
 * @file    shift_register_tests.cpp
 * @brief   Tests for the native event-driven 8-bit latched shift register (`74HC595` and `TPIC6B595`).
 */

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <format>
#include <nodalys/nodalys.h>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;

Nodalys::TransientConfig MakeDigitalTransientConfig(const double stop_time) {
    return {.StopTime = stop_time, .TimeStep = 50e-9};
}

double SampleAt(const Nodalys::TransientResult &res, const Nodalys::NodeId node, const double t) {
    const auto &times = res.Times;
    const auto &volts = res.NodeVoltages[static_cast<std::size_t>(node)];
    std::size_t best = 0;
    double best_err = std::abs(times[0] - t);
    for (std::size_t i = 1; i < times.size(); ++i) {
        const double err = std::abs(times[i] - t);
        if (err < best_err) {
            best_err = err;
            best = i;
        }
    }
    return volts[best];
}

} // namespace

TEST_CASE("74HC595 shifts 8 bits, isolates outputs until RCLK, clears on /SRCLR, and tri-states on /OE",
          "[nodalys][digital]") {
    Nodalys::CircuitBuilder b;
    const Nodalys::NodeId vcc5 = b.AddNode();
    const Nodalys::NodeId ser = b.AddNode();
    const Nodalys::NodeId srclk = b.AddNode();
    const Nodalys::NodeId rclk = b.AddNode();
    const Nodalys::NodeId srclr = b.AddNode();
    const Nodalys::NodeId oe = b.AddNode();
    const Nodalys::NodeId qh_prime = b.AddNode();
    std::array<Nodalys::NodeId, 8> q{};
    for (std::size_t i = 0; i < 8; ++i) {
        q[i] = b.AddNode();
    }

    b.AddVdc("VCC", vcc5, 0, 5.0);
    // Pattern shifted in at 1..8 us: {1, 0, 1, 1, 0, 0, 1, 0} -> ends up at {Q7..Q0}
    b.AddVpwl("VSER",
              ser,
              0,
              {.Points = {{0.0, 0.0},
                          {0.8e-6, 5.0},
                          {1.5e-6, 5.0},
                          {1.6e-6, 0.0},
                          {2.5e-6, 0.0},
                          {2.6e-6, 5.0},
                          {4.5e-6, 5.0},
                          {4.6e-6, 0.0},
                          {6.5e-6, 0.0},
                          {6.6e-6, 5.0},
                          {7.5e-6, 5.0},
                          {7.6e-6, 0.0},
                          {15.0e-6, 0.0}}});
    b.AddVpwl(
        "VSRCLK",
        srclk,
        0,
        {.Points = {{0.0, 0.0},     {0.99e-6, 0.0}, {1.0e-6, 5.0},  {1.2e-6, 5.0},  {1.21e-6, 0.0}, {1.99e-6, 0.0},
                    {2.0e-6, 5.0},  {2.2e-6, 5.0},  {2.21e-6, 0.0}, {2.99e-6, 0.0}, {3.0e-6, 5.0},  {3.2e-6, 5.0},
                    {3.21e-6, 0.0}, {3.99e-6, 0.0}, {4.0e-6, 5.0},  {4.2e-6, 5.0},  {4.21e-6, 0.0}, {4.99e-6, 0.0},
                    {5.0e-6, 5.0},  {5.2e-6, 5.0},  {5.21e-6, 0.0}, {5.99e-6, 0.0}, {6.0e-6, 5.0},  {6.2e-6, 5.0},
                    {6.21e-6, 0.0}, {6.99e-6, 0.0}, {7.0e-6, 5.0},  {7.2e-6, 5.0},  {7.21e-6, 0.0}, {7.99e-6, 0.0},
                    {8.0e-6, 5.0},  {8.2e-6, 5.0},  {8.21e-6, 0.0}, {15.0e-6, 0.0}}});
    b.AddVpwl("VRCLK",
              rclk,
              0,
              {.Points = {{0.0, 0.0},
                          {8.99e-6, 0.0},
                          {9.0e-6, 5.0},
                          {9.2e-6, 5.0},
                          {9.21e-6, 0.0},
                          {11.99e-6, 0.0},
                          {12.0e-6, 5.0},
                          {12.2e-6, 5.0},
                          {12.21e-6, 0.0},
                          {15.0e-6, 0.0}}});
    b.AddVpwl(
        "VSRCLR",
        srclr,
        0,
        {.Points = {{0.0, 5.0}, {10.49e-6, 5.0}, {10.5e-6, 0.0}, {10.8e-6, 0.0}, {10.81e-6, 5.0}, {15.0e-6, 5.0}}});
    b.AddVpwl("VOE",
              oe,
              0,
              {.Points = {{0.0, 0.0}, {9.79e-6, 0.0}, {9.8e-6, 5.0}, {10.2e-6, 5.0}, {10.21e-6, 0.0}, {15.0e-6, 0.0}}});

    // Mid-rail 2.5 V reference via 100 kOhm onto Q7 verifies Hi-Z floats Q7 to ~2.5 V when /OE is high
    const Nodalys::NodeId vmid = b.AddNode();
    b.AddVdc("VMID", vmid, 0, 2.5);
    b.AddResistor("RPULL7", q[7], vmid, 100e3);

    b.AddDigitalShiftRegister8(
        "U1",
        {.Ser = ser, .SrClk = srclk, .RClk = rclk, .SrClr = srclr, .Oe = oe, .Q = q, .QhPrime = qh_prime},
        Nodalys::Make74HC595Parameters());

    const auto circuit = b.Build();
    REQUIRE(circuit.has_value());
    const auto res = Nodalys::ComputeTransient(*circuit, MakeDigitalTransientConfig(13.0e-6));
    REQUIRE(res.has_value());

    // Before RCLK (8.5 us), storage latch outputs Q remain LOW even though shift register Q7' is HIGH
    CHECK_THAT(SampleAt(*res, q[7], 8.5e-6), WithinAbs(0.0, 0.05));
    CHECK_THAT(SampleAt(*res, qh_prime, 8.5e-6), WithinAbs(5.0, 0.05));

    // After RCLK at 9.0 us (sampled at 9.5 us), outputs reflect {Q0..Q7} = {0, 1, 0, 0, 1, 1, 0, 1}
    const std::array<double, 8> expected = {0.0, 5.0, 0.0, 0.0, 5.0, 5.0, 0.0, 5.0};
    for (std::size_t i = 0; i < 8; ++i) {
        CAPTURE(i);
        CHECK_THAT(SampleAt(*res, q[i], 9.5e-6), WithinAbs(expected[i], 0.05));
    }

    // With /OE high at 10.0 us, Q7 releases into HIGH_Z (pulled to 2.5 V) while QH' stays driven push-pull at 5 V
    CHECK_THAT(SampleAt(*res, q[7], 10.0e-6), WithinAbs(2.5, 0.05));
    CHECK_THAT(SampleAt(*res, qh_prime, 10.0e-6), WithinAbs(5.0, 0.05));

    // After /SRCLR low at 10.5 us (sampled at 11.2 us with /OE low again): QH' clears while latch holds
    CHECK_THAT(SampleAt(*res, qh_prime, 11.2e-6), WithinAbs(0.0, 0.05));
    CHECK_THAT(SampleAt(*res, q[7], 11.2e-6), WithinAbs(5.0, 0.05));

    // After second RCLK at 12.0 us (sampled at 12.5 us), cleared shift bits transfer into latch Q0..Q7 = 0 V
    CHECK_THAT(SampleAt(*res, q[7], 12.5e-6), WithinAbs(0.0, 0.05));
}

TEST_CASE("Tied SRCLK and RCLK latches the pre-shift register state matching 74HC595 timing", "[nodalys][digital]") {
    Nodalys::CircuitBuilder b;
    const Nodalys::NodeId v5 = b.AddNode();
    const Nodalys::NodeId clk = b.AddNode();
    const Nodalys::NodeId qh_prime = b.AddNode();
    std::array<Nodalys::NodeId, 8> q{};
    for (std::size_t i = 0; i < 8; ++i) {
        q[i] = b.AddNode();
    }
    b.AddVdc("V5", v5, 0, 5.0);
    // One rising clock edge at t = 1 us with SRCLK and RCLK tied together and SER = 5 V
    b.AddVpwl("VCLK",
              clk,
              0,
              {.Points = {{0.0, 0.0}, {0.99e-6, 0.0}, {1.0e-6, 5.0}, {1.5e-6, 5.0}, {1.51e-6, 0.0}, {3.0e-6, 0.0}}});
    b.AddDigitalShiftRegister8(
        "U1",
        {.Ser = v5, .SrClk = clk, .RClk = clk, .SrClr = v5, .Oe = 0, .Q = q, .QhPrime = qh_prime},
        Nodalys::Make74HC595Parameters());

    const auto circuit = b.Build();
    REQUIRE(circuit.has_value());
    const auto res = Nodalys::ComputeTransient(*circuit, MakeDigitalTransientConfig(2.5e-6));
    REQUIRE(res.has_value());
    // Single tied edge stores pre-shift Q0=0 into latch while shifting SER=1 into shift register bit 0
    CHECK_THAT(res->NodeVoltages[static_cast<std::size_t>(q[0])].back(), WithinAbs(0.0, 0.05));
}

TEST_CASE("TPIC6B595 sinks 12 V pull-up loads on active latched bits and cascades 5 V push-pull on QH'",
          "[nodalys][digital]") {
    Nodalys::CircuitBuilder b;
    const Nodalys::NodeId v12 = b.AddNode();
    const Nodalys::NodeId v5 = b.AddNode();
    const Nodalys::NodeId srclk = b.AddNode();
    const Nodalys::NodeId rclk = b.AddNode();
    const Nodalys::NodeId g_enable = b.AddNode();
    const Nodalys::NodeId qh_prime = b.AddNode();
    std::array<Nodalys::NodeId, 8> drain{};
    for (std::size_t i = 0; i < 8; ++i) {
        drain[i] = b.AddNode();
        b.AddResistor(std::format("RPU{}", i), drain[i], v12, 1000.0);
    }

    b.AddVdc("V12", v12, 0, 12.0);
    b.AddVdc("V5", v5, 0, 5.0);
    b.AddVpwl(
        "VSRCLK",
        srclk,
        0,
        {.Points = {{0.0, 0.0},     {0.99e-6, 0.0}, {1.0e-6, 5.0},  {1.2e-6, 5.0},  {1.21e-6, 0.0}, {1.99e-6, 0.0},
                    {2.0e-6, 5.0},  {2.2e-6, 5.0},  {2.21e-6, 0.0}, {2.99e-6, 0.0}, {3.0e-6, 5.0},  {3.2e-6, 5.0},
                    {3.21e-6, 0.0}, {3.99e-6, 0.0}, {4.0e-6, 5.0},  {4.2e-6, 5.0},  {4.21e-6, 0.0}, {4.99e-6, 0.0},
                    {5.0e-6, 5.0},  {5.2e-6, 5.0},  {5.21e-6, 0.0}, {5.99e-6, 0.0}, {6.0e-6, 5.0},  {6.2e-6, 5.0},
                    {6.21e-6, 0.0}, {6.99e-6, 0.0}, {7.0e-6, 5.0},  {7.2e-6, 5.0},  {7.21e-6, 0.0}, {7.99e-6, 0.0},
                    {8.0e-6, 5.0},  {8.2e-6, 5.0},  {8.21e-6, 0.0}, {12.0e-6, 0.0}}});
    b.AddVpwl("VRCLK",
              rclk,
              0,
              {.Points = {{0.0, 0.0}, {8.99e-6, 0.0}, {9.0e-6, 5.0}, {9.2e-6, 5.0}, {9.21e-6, 0.0}, {12.0e-6, 0.0}}});
    b.AddVpwl("VG", g_enable, 0, {.Points = {{0.0, 0.0}, {9.99e-6, 0.0}, {10.0e-6, 5.0}, {12.0e-6, 5.0}}});

    b.AddDigitalShiftRegister8(
        "U1",
        {.Ser = v5, .SrClk = srclk, .RClk = rclk, .SrClr = v5, .Oe = g_enable, .Q = drain, .QhPrime = qh_prime},
        Nodalys::MakeTPIC6B595Parameters());

    const auto circuit = b.Build();
    REQUIRE(circuit.has_value());
    const auto res = Nodalys::ComputeTransient(*circuit, MakeDigitalTransientConfig(11.0e-6));
    REQUIRE(res.has_value());

    // Before RCLK (8.5 us): open-drain outputs stay released near 12 V
    CHECK_THAT(SampleAt(*res, drain[0], 8.5e-6), WithinAbs(12.0, 0.05));
    // After RCLK with /G = 0 (9.5 us): active DMOS sink (~5 Ohm) pulls 1 kOhm/12 V load down to ~0.06 V
    CHECK_THAT(SampleAt(*res, drain[0], 9.5e-6), WithinAbs(12.0 * 5.0 / 1005.0, 0.01));
    CHECK_THAT(SampleAt(*res, drain[7], 9.5e-6), WithinAbs(12.0 * 5.0 / 1005.0, 0.01));
    // After /G = 5 V (10.5 us): drains release to 12 V while QH' stays 5 V push-pull
    CHECK_THAT(SampleAt(*res, drain[0], 10.5e-6), WithinAbs(12.0, 0.05));
    CHECK_THAT(SampleAt(*res, qh_prime, 10.5e-6), WithinAbs(5.0, 0.05));
}

TEST_CASE("Two cascaded 74HC595 registers shift 16 bits across QH' to SER", "[nodalys][digital]") {
    Nodalys::CircuitBuilder b;
    const Nodalys::NodeId v5 = b.AddNode();
    const Nodalys::NodeId ser1 = b.AddNode();
    const Nodalys::NodeId srclk = b.AddNode();
    const Nodalys::NodeId rclk = b.AddNode();
    const Nodalys::NodeId qh1 = b.AddNode();
    const Nodalys::NodeId qh2 = b.AddNode();
    std::array<Nodalys::NodeId, 8> q1{};
    std::array<Nodalys::NodeId, 8> q2{};
    for (std::size_t i = 0; i < 8; ++i) {
        q1[i] = b.AddNode();
        q2[i] = b.AddNode();
    }
    b.AddVdc("V5", v5, 0, 5.0);
    // Feed a single '1' bit for the first shift clock at 1 us, then 0 for remaining 9 clocks
    b.AddVpwl("VSER", ser1, 0, {.Points = {{0.0, 5.0}, {1.5e-6, 5.0}, {1.6e-6, 0.0}, {12.0e-6, 0.0}}});
    std::vector<Nodalys::PwlPoint> clk_pts{{0.0, 0.0}};
    for (int k = 1; k <= 10; ++k) {
        const double t = static_cast<double>(k) * 1e-6;
        clk_pts.push_back({t - 0.01e-6, 0.0});
        clk_pts.push_back({t, 5.0});
        clk_pts.push_back({t + 0.2e-6, 5.0});
        clk_pts.push_back({t + 0.21e-6, 0.0});
    }
    clk_pts.push_back({12.0e-6, 0.0});
    b.AddVpwl("VSRCLK", srclk, 0, {.Points = clk_pts});
    b.AddVpwl(
        "VRCLK",
        rclk,
        0,
        {.Points = {{0.0, 0.0}, {10.99e-6, 0.0}, {11.0e-6, 5.0}, {11.2e-6, 5.0}, {11.21e-6, 0.0}, {12.0e-6, 0.0}}});

    const auto params = Nodalys::Make74HC595Parameters();
    b.AddDigitalShiftRegister8(
        "U1",
        {.Ser = ser1, .SrClk = srclk, .RClk = rclk, .SrClr = v5, .Oe = 0, .Q = q1, .QhPrime = qh1},
        params);
    b.AddDigitalShiftRegister8(
        "U2",
        {.Ser = qh1, .SrClk = srclk, .RClk = rclk, .SrClr = v5, .Oe = 0, .Q = q2, .QhPrime = qh2},
        params);

    const auto circuit = b.Build();
    REQUIRE(circuit.has_value());
    const auto res = Nodalys::ComputeTransient(*circuit, MakeDigitalTransientConfig(11.5e-6));
    REQUIRE(res.has_value());

    // After 10 clocks, the single '1' has shifted 8 stages through U1 plus 2 stages into U2 -> U2.Q1 = 5 V
    CHECK_THAT(res->NodeVoltages[static_cast<std::size_t>(q2[0])].back(), WithinAbs(0.0, 0.05));
    CHECK_THAT(res->NodeVoltages[static_cast<std::size_t>(q2[1])].back(), WithinAbs(5.0, 0.05));
    CHECK_THAT(res->NodeVoltages[static_cast<std::size_t>(q2[2])].back(), WithinAbs(0.0, 0.05));
    CHECK_THAT(res->NodeVoltages[static_cast<std::size_t>(q1[7])].back(), WithinAbs(0.0, 0.05));
}
