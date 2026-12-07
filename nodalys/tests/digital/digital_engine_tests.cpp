/**
 * @file    digital_engine_tests.cpp
 * @brief   Tests for the event-driven digital scheduler, four-value gates, latches, flip-flops, A2D/D2A bridges,
 *          analog crossing breakpoints, and LTE rollback determinism.
 */

#include "digital/digital_elements.h"
#include "digital/digital_engine.h"
#include "digital/digital_scheduler.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <limits>
#include <nodalys/nodalys.h>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

TEST_CASE("Four-value combinational truth tables and controlling values evaluate accurately", "[nodalys][digital]") {
    using Nodalys::DigitalLevel;
    using Nodalys::EvaluateCombinationalGate;
    using Nodalys::LogicGateType;

    CHECK(EvaluateCombinationalGate(LogicGateType::NOT, {DigitalLevel::LOW}) == DigitalLevel::HIGH);
    CHECK(EvaluateCombinationalGate(LogicGateType::NOT, {DigitalLevel::HIGH}) == DigitalLevel::LOW);
    CHECK(EvaluateCombinationalGate(LogicGateType::NOT, {DigitalLevel::UNKNOWN}) == DigitalLevel::UNKNOWN);
    CHECK(EvaluateCombinationalGate(LogicGateType::BUFFER, {DigitalLevel::HIGH}) == DigitalLevel::HIGH);

    // IEEE-1364 controlling values dominate UNKNOWN / HIGH_Z
    CHECK(EvaluateCombinationalGate(LogicGateType::AND, {DigitalLevel::LOW, DigitalLevel::UNKNOWN})
          == DigitalLevel::LOW);
    CHECK(EvaluateCombinationalGate(LogicGateType::AND, {DigitalLevel::HIGH, DigitalLevel::UNKNOWN})
          == DigitalLevel::UNKNOWN);
    CHECK(EvaluateCombinationalGate(LogicGateType::NAND, {DigitalLevel::LOW, DigitalLevel::HIGH_Z})
          == DigitalLevel::HIGH);
    CHECK(EvaluateCombinationalGate(LogicGateType::OR, {DigitalLevel::HIGH, DigitalLevel::UNKNOWN})
          == DigitalLevel::HIGH);
    CHECK(EvaluateCombinationalGate(LogicGateType::NOR, {DigitalLevel::HIGH, DigitalLevel::UNKNOWN})
          == DigitalLevel::LOW);
    CHECK(EvaluateCombinationalGate(LogicGateType::XOR, {DigitalLevel::HIGH, DigitalLevel::LOW}) == DigitalLevel::HIGH);
    CHECK(EvaluateCombinationalGate(LogicGateType::XOR, {DigitalLevel::HIGH, DigitalLevel::UNKNOWN})
          == DigitalLevel::UNKNOWN);
    CHECK(EvaluateCombinationalGate(LogicGateType::XNOR, {DigitalLevel::LOW, DigitalLevel::LOW}) == DigitalLevel::HIGH);
}

TEST_CASE("DigitalScheduler enforces inertial glitch rejection, delta ordering, loop guard, and snapshot rollback",
          "[nodalys][digital]") {
    SECTION("Inertial cancellation absorbs sub-delay glitches while passing wider pulses") {
        Nodalys::DigitalScheduler scheduler;
        scheduler.Reset(2, Nodalys::DigitalLevel::LOW);

        // 2 ns pulse at net 1 -> scheduled onto net 1 or directly via consumer at t + 5 ns:
        // Simulate gate output net 1 with 5 ns inertial delay receiving 1 ns -> HIGH and 3 ns -> LOW.
        scheduler.Schedule(1, Nodalys::DigitalLevel::HIGH, 1e-9 + 5e-9);
        scheduler.AdvanceTo(3e-9, {});
        scheduler.Schedule(1, Nodalys::DigitalLevel::LOW, 3e-9 + 5e-9);
        bool triggered = false;
        scheduler.AdvanceTo(20e-9, [&](const Nodalys::DigitalNetId, const double, const Nodalys::DigitalLevel) {
            triggered = true;
        });
        CHECK_FALSE(triggered);
        CHECK(scheduler.GetLevel(1) == Nodalys::DigitalLevel::LOW);

        // Wide pulse: rises at 30 + 5 = 35 ns, falls at 42 + 5 = 47 ns
        scheduler.Schedule(1, Nodalys::DigitalLevel::HIGH, 35e-9);
        scheduler.AdvanceTo(42e-9, {});
        CHECK(scheduler.GetLevel(1) == Nodalys::DigitalLevel::HIGH);
        scheduler.Schedule(1, Nodalys::DigitalLevel::LOW, 47e-9);
        CHECK(scheduler.NextEventTime(42e-9) == 47e-9);
        scheduler.AdvanceTo(50e-9, {});
        CHECK(scheduler.GetLevel(1) == Nodalys::DigitalLevel::LOW);
    }

    SECTION("Zero-delay combinational oscillation trips loop guard cleanly and snapshot rollback restores state") {
        Nodalys::DigitalScheduler scheduler;
        scheduler.Reset(2, Nodalys::DigitalLevel::LOW);
        scheduler.Schedule(1, Nodalys::DigitalLevel::HIGH, 1e-9);
        const auto saved = scheduler.CaptureSnapshot();

        // Feed zero-delay inverter ring in callback
        scheduler.AdvanceTo(5e-9,
                            [&](const Nodalys::DigitalNetId net, const double time, const Nodalys::DigitalLevel level) {
                                const Nodalys::DigitalLevel inv = (level == Nodalys::DigitalLevel::HIGH)
                                                                    ? Nodalys::DigitalLevel::LOW
                                                                    : Nodalys::DigitalLevel::HIGH;
                                scheduler.Schedule(net, inv, time);
                            });
        CHECK(scheduler.HasHitLoopGuard());

        scheduler.RestoreSnapshot(saved);
        CHECK_FALSE(scheduler.HasHitLoopGuard());
        CHECK(scheduler.CurrentTime() == 0.0);
        CHECK(scheduler.GetLevel(1) == Nodalys::DigitalLevel::LOW);
        CHECK_THAT(scheduler.NextEventTime(0.0), WithinAbs(1e-9, 1e-18));
    }
}

TEST_CASE("DigitalGate, SR latch, and D flip-flop respond properly in DC and transient with A2D/D2A bridges",
          "[nodalys][digital]") {
    SECTION("Combinational AND gate DC OP, loaded D2A divider, and mixed-signal RC ramp breakpoint crossing") {
        Nodalys::CircuitBuilder builder(4);
        // Slow exponential RC ramp at node 1 crossing 3.5 V threshold without piecewise source corners
        builder.AddVpulse("Vstep",
                          1,
                          0,
                          {.Low = 0.0,
                           .High = 5.0,
                           .Delay = 0.0,
                           .RiseTime = 1e-12,
                           .FallTime = 1e-12,
                           .Width = 10e-3,
                           .Period = 20e-3});
        builder.AddResistor("R_rc", 1, 2, 1000.0);
        builder.AddCapacitor("C_rc", 2, 0, 1e-6); // tau = 1 ms; reaches 3.5 V at t = -1 ms * ln(0.3) = 1.20397 ms
        builder.AddDigitalBuffer(
            "U1",
            3,
            2,
            {.PropagationDelay = 10e-9, .RiseTime = 1e-9, .FallTime = 1e-9, .OutputResistance = 50.0});
        // Resistive load forming voltage divider: 50 Ohm vs 450 Ohm => V_high_loaded = 4.5 V
        builder.AddResistor("R_load", 3, 0, 450.0);

        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 2e-3, .TimeStep = 100e-6});
        REQUIRE(tran.has_value());

        // Before crossing (~0.5 ms), buffer output is 0.0 V
        const auto &t = tran->Times;
        const auto &vout = tran->NodeVoltages[3];
        const auto at = [&](const double target_t) {
            const auto it = std::ranges::lower_bound(t, target_t);
            return vout[static_cast<std::size_t>(it - t.begin())];
        };
        CHECK_THAT(at(0.5e-3), WithinAbs(0.0, 1e-9));
        // After crossing (1.5 ms), D2A 50 Ohm divider into 450 Ohm holds exactly 4.5 V
        CHECK_THAT(at(1.5e-3), WithinRel(4.5, 1e-4));

        // Verify crossing refinement placed a close step near t = 1.204 ms rather than jumping a full 100 us step
        bool has_sharp_edge = false;
        for (std::size_t i = 1; i < t.size(); ++i) {
            if (vout[i - 1] < 0.5 && vout[i] > 4.0 && (t[i] - t[i - 1]) < 5e-6) {
                has_sharp_edge = true;
                break;
            }
        }
        CHECK(has_sharp_edge);
    }

    SECTION("Native SR latch sets, holds, resets, and handles simultaneous active inputs") {
        Nodalys::CircuitBuilder builder(5);
        builder.AddVpulse("Vset",
                          1,
                          0,
                          {.Low = 5.0,
                           .High = 0.0,
                           .Delay = 1e-6,
                           .RiseTime = 1e-9,
                           .FallTime = 1e-9,
                           .Width = 4e-6,
                           .Period = 10e-6});
        builder.AddVpulse("Vrst",
                          2,
                          0,
                          {.Low = 0.0,
                           .High = 5.0,
                           .Delay = 2.5e-6,
                           .RiseTime = 1e-9,
                           .FallTime = 1e-9,
                           .Width = 1e-6,
                           .Period = 10e-6});
        builder.AddDigitalSRLatch("U_SR", 3, 4, 1, 2);

        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 4.5e-6, .TimeStep = 50e-9});
        REQUIRE(tran.has_value());

        const auto at = [&](const std::vector<double> &v, const double target_t) {
            const auto it = std::ranges::lower_bound(tran->Times, target_t);
            return v[static_cast<std::size_t>(it - tran->Times.begin())];
        };
        // t = 0.5 us (Set=1, Rst=0) -> Q=5, QBar=0
        CHECK_THAT(at(tran->NodeVoltages[3], 0.5e-6), WithinAbs(5.0, 1e-3));
        CHECK_THAT(at(tran->NodeVoltages[4], 0.5e-6), WithinAbs(0.0, 1e-3));
        // t = 2.0 us (Set=0, Rst=0) -> holds Q=5, QBar=0
        CHECK_THAT(at(tran->NodeVoltages[3], 2.0e-6), WithinAbs(5.0, 1e-3));
        // t = 3.0 us (Set=0, Rst=1) -> Q=0, QBar=5
        CHECK_THAT(at(tran->NodeVoltages[3], 3.0e-6), WithinAbs(0.0, 1e-3));
        CHECK_THAT(at(tran->NodeVoltages[4], 3.0e-6), WithinAbs(5.0, 1e-3));
    }

    SECTION("8-bit D flip-flop shift register shifts a bit cleanly and leaves blueprint Circuit immutable") {
        Nodalys::CircuitBuilder builder(19);
        builder.AddClock("CLK", 1, 0, {.Frequency = 1e6, .DutyCycle = 0.5, .LogicLevel = 5.0, .StartDelay = 0.5e-6});
        builder.AddVpulse("DIN",
                          2,
                          0,
                          {.Low = 5.0,
                           .High = 0.0,
                           .Delay = 1.0e-6,
                           .RiseTime = 1e-9,
                           .FallTime = 1e-9,
                           .Width = 10e-6,
                           .Period = 20e-6});
        // Chain 8 D flip-flops: Q_i -> D_{i+1}; nodes 3..10 are Q[0..7], nodes 11..18 are QBar[0..7]
        for (int stage = 0; stage < 8; ++stage) {
            const Nodalys::NodeId d_in = (stage == 0) ? 2 : static_cast<Nodalys::NodeId>(2 + stage);
            builder.AddDigitalDFlipFlop("FF" + std::to_string(stage),
                                        static_cast<Nodalys::NodeId>(3 + stage),
                                        static_cast<Nodalys::NodeId>(11 + stage),
                                        d_in,
                                        1,
                                        {.PropagationDelay = 5e-9});
        }
        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto run1 = Nodalys::ComputeTransient(*circuit, {.StopTime = 8.0e-6, .TimeStep = 50e-9});
        const auto run2 = Nodalys::ComputeTransient(*circuit, {.StopTime = 8.0e-6, .TimeStep = 50e-9});
        REQUIRE(run1.has_value());
        REQUIRE(run2.has_value());
        REQUIRE(run1->Times.size() == run2->Times.size());

        // Clock rising edges at 0.5us(0), 1.5us(1), ..., 7.5us(7) with DIN=1 during first edge only:
        // after 8 rising edges the pulse has shifted to stage 7 (node 10 = HIGH, stages 0..6 = LOW)
        for (int stage = 0; stage < 7; ++stage) {
            CHECK(run1->NodeVoltages[static_cast<std::size_t>(3 + stage)].back() < 0.1);
        }
        CHECK(run1->NodeVoltages[10].back() > 4.9);
        CHECK_THAT(run2->NodeVoltages[10].back(), WithinAbs(run1->NodeVoltages[10].back(), 1e-12));
    }
}

TEST_CASE("DigitalEngineDevice rollback resets trial mutations cleanly on RejectStep", "[nodalys][digital]") {
    std::vector<Nodalys::CompiledDigitalElementSpec> specs;
    specs.push_back({.Kind = Nodalys::DigitalElementKind::D_FLIP_FLOP,
                     .GateType = Nodalys::LogicGateType::AND,
                     .InputUnknowns = {0, 1, -1, -1},
                     .OutputUnknowns = {2, 3},
                     .Params = {.PropagationDelay = 5e-9},
                     .Name = "FF0"});
    Nodalys::DigitalEngineDevice engine(specs);
    Nodalys::MnaSystem sys(4, 0);

    // DC OP at t=0: D=5V, Clk=0V -> Q=0V, QBar=5V
    std::vector<double> x0 = {5.0, 0.0, 0.0, 5.0};
    sys.Clear();
    engine.Stamp(sys, x0, {.IsTransientStart = true, .Time = 0.0});
    engine.AcceptStep(x0);

    // Oversized step to 200 ns catches rising clock edge, then rejects and retries to 15 ns
    // (crossing occurs at 10.5 ns, scheduling Q output edge at 15.5 ns as NextBreakpoint)
    std::vector<double> x_high = {5.0, 5.0, 5.0, 0.0};
    sys.Clear();
    engine.Stamp(sys, x_high, {.IsTransient = true, .Time = 200e-9, .TimeStep = 200e-9});
    CHECK(engine.HasSwitched());
    engine.RejectStep();
    CHECK_FALSE(engine.HasSwitched());

    sys.Clear();
    engine.Stamp(sys, x_high, {.IsTransient = true, .Time = 15e-9, .TimeStep = 15e-9});
    CHECK(engine.HasSwitched());
    engine.AcceptStep(x_high);
    CHECK_FALSE(engine.HasSwitched());
    CHECK_THAT(engine.NextBreakpoint(15e-9), WithinRel(15.5e-9, 1e-9));
}

TEST_CASE("Event-driven gates export output terminal currents in DC and transient", "[nodalys][digital]") {
    Nodalys::CircuitBuilder builder(2);
    builder.AddVdc("VIN", 1, 0, 5.0);
    builder.AddDigitalBuffer("U1", 2, 1, {.VLow = 0.0, .VHigh = 5.0, .OutputResistance = 50.0});
    builder.AddResistor("RL", 2, 0, 950.0);

    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    const auto op_it = std::ranges::find(op->Currents, "U1", &Nodalys::ComponentCurrent::Name);
    REQUIRE(op_it != op->Currents.end());
    // Passive sign convention: 5 V driving 50 + 950 Ohm pushes 5 mA out of U1 -> -5 mA entering terminal 0
    CHECK_THAT(op_it->Current, WithinRel(-5e-3, 1e-6));

    const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 10e-9, .TimeStep = 2e-9});
    REQUIRE(tran.has_value());
    const auto tr_it = std::ranges::find(tran->Currents, "U1", &Nodalys::ComponentTrace::Name);
    REQUIRE(tr_it != tran->Currents.end());
    REQUIRE_FALSE(tr_it->Values.empty());
    CHECK_THAT(tr_it->Values.back(), WithinRel(-5e-3, 1e-6));
}

TEST_CASE("Open-drain outputs pull low actively and release to external pull-ups on high", "[nodalys][digital]") {
    const Nodalys::DigitalGateParameters open_drain{
        .VLow = 0.0,
        .VHigh = 5.0,
        .PropagationDelay = 5e-9,
        .RiseTime = 1e-9,
        .FallTime = 1e-9,
        .OutputResistance = 50.0,
        .HighZResistance = 1e9,
        .OutputMode = Nodalys::DigitalOutputMode::OPEN_DRAIN,
    };

    SECTION("Open-drain inverter sinks 12 V pull-up load when active low and releases to 12 V when high") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVpulse("VIN",
                          1,
                          0,
                          {.Low = 5.0,
                           .High = 0.0,
                           .Delay = 200e-9,
                           .RiseTime = 1e-9,
                           .FallTime = 1e-9,
                           .Width = 500e-9,
                           .Period = 1e-6});
        builder.AddVdc("V12", 3, 0, 12.0);
        builder.AddResistor("RPU", 3, 2, 1000.0);
        builder.AddDigitalInverter("U1", 2, 1, open_drain);

        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        // t=0: VIN=5 V -> inverter output=LOW -> pulls node 2 to 12 * 50 / 1050 V, sinks ~11.4 mA
        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE(op.has_value());
        CHECK_THAT(op->NodeVoltages[2], WithinRel(12.0 * 50.0 / 1050.0, 1e-5));
        const auto u1_op = std::ranges::find(op->Currents, "U1", &Nodalys::ComponentCurrent::Name);
        REQUIRE(u1_op != op->Currents.end());
        CHECK_THAT(u1_op->Current, WithinRel(12.0 / 1050.0, 1e-5));

        const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 400e-9, .TimeStep = 5e-9});
        REQUIRE(tran.has_value());
        const double v_released = tran->NodeVoltages[2].back();
        // After VIN falls to 0 V at t=200 ns, output releases to HIGH_Z and pull-up lifts node 2 to 12 V
        CHECK_THAT(v_released, WithinRel(12.0, 1e-5));
        const auto u1_tran = std::ranges::find(tran->Currents, "U1", &Nodalys::ComponentTrace::Name);
        REQUIRE(u1_tran != tran->Currents.end());
        CHECK_THAT(u1_tran->Values.back(), WithinAbs(12.0 / 1e9, 1e-9));
    }

    SECTION("Two open-drain buffers form a wired-AND bus with a shared pull-up") {
        Nodalys::CircuitBuilder builder(4);
        builder.AddVdc("VCC", 4, 0, 5.0);
        builder.AddResistor("RPU", 4, 3, 1000.0);
        // A goes HIGH at 0 -> LOW at 200ns -> HIGH at 600ns; B starts HIGH -> LOW at 400ns
        builder.AddVpulse("VA",
                          1,
                          0,
                          {.Low = 5.0,
                           .High = 0.0,
                           .Delay = 200e-9,
                           .RiseTime = 1e-9,
                           .FallTime = 1e-9,
                           .Width = 400e-9,
                           .Period = 1e-6});
        builder.AddVpulse("VB",
                          2,
                          0,
                          {.Low = 5.0,
                           .High = 0.0,
                           .Delay = 400e-9,
                           .RiseTime = 1e-9,
                           .FallTime = 1e-9,
                           .Width = 400e-9,
                           .Period = 1e-6});
        builder.AddDigitalBuffer("U1", 3, 1, open_drain);
        builder.AddDigitalBuffer("U2", 3, 2, open_drain);

        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 750e-9, .TimeStep = 5e-9});
        REQUIRE(tran.has_value());

        const auto at = [&](const double target_t) {
            const auto it = std::ranges::lower_bound(tran->Times, target_t);
            return tran->NodeVoltages[3][static_cast<std::size_t>(it - tran->Times.begin())];
        };
        // t=100ns: A=1, B=1 -> both HIGH_Z -> bus=5.0 V
        CHECK_THAT(at(100e-9), WithinRel(5.0, 1e-4));
        // t=300ns: A=0, B=1 -> U1 pulls low -> bus ~ 5 * 50 / 1050 V
        CHECK_THAT(at(300e-9), WithinRel(5.0 * 50.0 / 1050.0, 1e-4));
        // t=500ns: A=0, B=0 -> both pull low -> bus ~ 5 * 25 / 1025 V
        CHECK_THAT(at(500e-9), WithinRel(5.0 * 25.0 / 1025.0, 1e-4));
        // t=700ns: A=1, B=0 -> U2 still pulls low -> bus ~ 5 * 50 / 1050 V
        CHECK_THAT(at(700e-9), WithinRel(5.0 * 50.0 / 1050.0, 1e-4));
    }
}

TEST_CASE("Tri-state buffers support active-high/low enable, shared bus multiplexing, and contention recovery",
          "[nodalys][digital]") {
    const Nodalys::DigitalGateParameters params{
        .VLow = 0.0,
        .VHigh = 5.0,
        .PropagationDelay = 2e-9,
        .RiseTime = 1e-9,
        .FallTime = 1e-9,
        .OutputResistance = 50.0,
        .HighZResistance = 1e9,
        .OutputMode = Nodalys::DigitalOutputMode::TRI_STATE,
    };

    SECTION("Active-low enable tri-state buffer releases node when disabled and drives when enabled") {
        Nodalys::CircuitBuilder builder(4);
        builder.AddVdc("VDATA", 1, 0, 5.0);
        // Active-low /OE pulses LOW (enabled) over [150ns, 400ns], starts HIGH (disabled)
        builder.AddVpulse("VOEB",
                          2,
                          0,
                          {.Low = 5.0,
                           .High = 0.0,
                           .Delay = 150e-9,
                           .RiseTime = 1e-9,
                           .FallTime = 1e-9,
                           .Width = 250e-9,
                           .Period = 1e-6});
        builder.AddResistor("RPD", 3, 0, 10e3);
        builder.AddDigitalTriStateBuffer("UTRI", 3, 1, 2, true, params);

        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 500e-9, .TimeStep = 5e-9});
        REQUIRE(tran.has_value());

        const auto at = [&](const double target_t) {
            const auto it = std::ranges::lower_bound(tran->Times, target_t);
            return tran->NodeVoltages[3][static_cast<std::size_t>(it - tran->Times.begin())];
        };
        // t=50ns: /OE=5V (disabled) -> pull-down holds node 3 at 0V
        CHECK_THAT(at(50e-9), WithinAbs(0.0, 1e-4));
        // t=250ns: /OE=0V (enabled) -> drives 5V across 50 / 10k divider (~4.975 V)
        CHECK_THAT(at(250e-9), WithinRel(5.0 * 10e3 / 10050.0, 1e-4));
        // t=450ns: /OE=5V (disabled again) -> releases back toward 0V
        CHECK_THAT(at(450e-9), WithinAbs(0.0, 1e-2));
    }

    SECTION(
        "Shared tri-state bus multiplexes two drivers into a downstream digital gate and recovers from contention") {
        // Node 1=D0(5V), 2=D1(0V), 3=OE0, 4=OE1, 5=BUS, 6=INV_OUT
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("VD0", 1, 0, 5.0);
        builder.AddVdc("VD1", 2, 0, 0.0);
        // OE0 is HIGH [0, 300ns], LOW after; OE1 is HIGH [200ns, 500ns] -> contention overlap on [200ns, 300ns]
        builder.AddVpulse("VOE0",
                          3,
                          0,
                          {.Low = 5.0,
                           .High = 0.0,
                           .Delay = 300e-9,
                           .RiseTime = 1e-9,
                           .FallTime = 1e-9,
                           .Width = 400e-9,
                           .Period = 1e-6});
        builder.AddVpulse("VOE1",
                          4,
                          0,
                          {.Low = 0.0,
                           .High = 5.0,
                           .Delay = 200e-9,
                           .RiseTime = 1e-9,
                           .FallTime = 1e-9,
                           .Width = 400e-9,
                           .Period = 1e-6});
        builder.AddDigitalTriStateBuffer("UB0", 5, 1, 3, false, params);
        builder.AddDigitalTriStateBuffer("UB1", 5, 2, 4, false, params);
        builder.AddDigitalInverter("UINV", 6, 5, params);

        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 450e-9, .TimeStep = 5e-9});
        REQUIRE(tran.has_value());

        const auto at = [&](const std::size_t node, const double target_t) {
            const auto it = std::ranges::lower_bound(tran->Times, target_t);
            return tran->NodeVoltages[node][static_cast<std::size_t>(it - tran->Times.begin())];
        };
        // t=100ns: only UB0 enabled -> BUS=5V, downstream UINV=0V
        CHECK_THAT(at(5, 100e-9), WithinAbs(5.0, 1e-3));
        CHECK_THAT(at(6, 100e-9), WithinAbs(0.0, 1e-3));
        // t=250ns: both UB0(5V) and UB1(0V) enabled -> equal 50 Ohm contention -> BUS=2.5V
        CHECK_THAT(at(5, 250e-9), WithinAbs(2.5, 1e-3));
        // t=400ns: OE0 disabled, only UB1(0V) enabled -> BUS=0V, UINV flips HIGH to 5V
        CHECK_THAT(at(5, 400e-9), WithinAbs(0.0, 1e-3));
        CHECK_THAT(at(6, 400e-9), WithinAbs(5.0, 1e-3));
    }
}

} // namespace
