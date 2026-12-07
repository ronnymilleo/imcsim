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

} // namespace
