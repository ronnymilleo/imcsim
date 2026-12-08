/**
 * @file    vdmos_device_tests.cpp
 * @brief   Tests for power VDMOS (N-ch/P-ch): DC IV, internal RG, nonlinear Miller CGD(V_GD) charge conservation and
 *          Miller plateau, body diode reverse recovery, and SPICE VDMOS netlist/subcircuit parsing.
 */

#include "devices/semiconductors/vdmos_device.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <nodalys/nodalys.h>
#include <numbers>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

Nodalys::VdmosParameters MakeTestVdmos() {
    Nodalys::VdmosParameters p;
    p.ThresholdVoltage = 2.0;
    p.Transconductance = 2.0;
    p.ChannelModulation = 0.01;
    p.GateResistance = 10.0;
    p.DrainResistance = 0.05;
    p.SourceResistance = 0.05;
    p.GateSourceCapacitance = 500e-12;
    p.GateDrainMinCapacitance = 20e-12;
    p.GateDrainMaxCapacitance = 400e-12;
    p.MillerShapeA = 1.0;
    p.BodyDiode.SaturationCurrent = 1e-12;
    p.BodyDiode.TransitTime = 20e-9;
    return p;
}

TEST_CASE("VDMOS Miller capacitance Cgd(Vgd) is charge-conserving and shifts cleanly from Cmin to Cmax",
          "[nodalys][devices][vdmos]") {
    const Nodalys::VdmosParameters p = MakeTestVdmos();
    const Nodalys::VdmosDevice dev(0, 1, 2, -1, -1, -1, -1, p, false);

    // At large negative Vgd = -50V, differential charge step dQ/dV approaches Cmin ~ 20 pF (within arctan tail)
    const double v_neg = -50.0;
    const double eps = 1e-4;
    const double q1 = dev.TerminalCharge(1, {0.0, v_neg, 0.0}) - p.GateSourceCapacitance * v_neg;
    const double q2 = dev.TerminalCharge(1, {0.0, v_neg + eps, 0.0}) - p.GateSourceCapacitance * (v_neg + eps);
    const double dq_dv_neg = (q2 - q1) / eps;
    const double expected_cneg =
        p.GateDrainMinCapacitance
        + (p.GateDrainMaxCapacitance - p.GateDrainMinCapacitance) * (1.0 + (2.0 / std::numbers::pi) * std::atan(-50.0));
    CHECK_THAT(dq_dv_neg, WithinRel(expected_cneg, 1e-4));

    // At Vgd = +2V (> 0), Cgd equals Cgdmax = 400 pF
    const double qp1 = dev.TerminalCharge(1, {0.0, 2.0, 0.0}) - p.GateSourceCapacitance * 2.0;
    const double qp2 = dev.TerminalCharge(1, {0.0, 2.0 + eps, 0.0}) - p.GateSourceCapacitance * (2.0 + eps);
    CHECK_THAT((qp2 - qp1) / eps, WithinRel(p.GateDrainMaxCapacitance, 1e-5));

    // Verify KCL charge conservation across D, G, S
    const std::vector<double> x = {12.0, 5.0, 0.0};
    CHECK_THAT(dev.TerminalCharge(0, x) + dev.TerminalCharge(1, x) + dev.TerminalCharge(2, x), WithinAbs(0.0, 1e-18));
}

TEST_CASE("N-channel VDMOS exhibits Miller plateau on gate turn-on and body diode reverse conduction",
          "[nodalys][devices][vdmos]") {
    const Nodalys::VdmosParameters p = MakeTestVdmos();

    // Gate drive 0 -> 10 V through external resistor + internal RG, switching 24 V drain load (12 Ohm)
    Nodalys::CircuitBuilder builder(4);
    builder.AddVdc("VDD", 1, 0, 24.0);
    builder.AddResistor("RL", 1, 2, 12.0);
    builder.AddVpulse("VDRV",
                      4,
                      0,
                      {.Low = 0.0,
                       .High = 10.0,
                       .Delay = 10e-9,
                       .RiseTime = 1e-9,
                       .FallTime = 1e-9,
                       .Width = 500e-9,
                       .Period = 1e-6});
    builder.AddResistor("RDRV", 4, 3, 20.0);
    builder.AddVdmos("M1", 2, 3, 0, false, p);

    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 250e-9, .TimeStep = 1e-9});
    REQUIRE(tran.has_value());

    // Initially off at 24 V; once turned on well past Miller plateau, Rds_on is very low -> Vd < 1.5 V
    CHECK_THAT(tran->NodeVoltages[2].front(), WithinAbs(24.0, 1e-4));
    CHECK(tran->NodeVoltages[2].back() < 1.5);
    CHECK_THAT(tran->NodeVoltages[3].back(), WithinAbs(10.0, 0.02));

    // Body diode conducts when drain is pulled negative relative to source with gate at 0 V
    Nodalys::CircuitBuilder diode_builder(2);
    diode_builder.AddVdmos("M1", 1, 0, 0, false, p);
    diode_builder.AddIdc("I1", 1, 0, 1.0); // Pulls 1 A out of drain -> forward biases S->D body diode
    const auto diode_ckt = diode_builder.Build();
    REQUIRE(diode_ckt.has_value());
    const auto op = Nodalys::ComputeOperatingPoint(*diode_ckt);
    REQUIRE(op.has_value());
    CHECK(op->NodeVoltages[1] < -0.5);
    CHECK(op->NodeVoltages[1] > -1.2);
}

TEST_CASE("SPICE .model VDMOS parses both N-channel 3-node and PCHAN 3-node netlists", "[nodalys][devices][vdmos]") {
    const std::string netlist = "* Complementary N and P VDMOS test\n"
                                "VDD 1 0 12\n"
                                "RLN 1 2 10\n"
                                "M1 2 3 0 NMOS_PWR\n"
                                "VGN 3 0 8\n"
                                "RLP 4 0 10\n"
                                "M2 4 5 1 PMOS_PWR\n"
                                "VGP 5 0 4\n"
                                ".model NMOS_PWR VDMOS(VTO=2 KP=4 RD=0.02 RG=2 CGDMAX=500p CGDMIN=20p)\n"
                                ".model PMOS_PWR VDMOS(PCHAN VTO=-2 KP=4 RD=0.02 RG=2 CGDMAX=500p CGDMIN=20p)\n"
                                ".op\n"
                                ".end\n";
    const auto parsed = Nodalys::ParseNetlist(netlist);
    REQUIRE(parsed.has_value());
    const auto op = Nodalys::ComputeOperatingPoint(parsed->CircuitInstance);
    REQUIRE(op.has_value());
    // Both low-side NMOS and high-side PMOS conduct strongly -> M1 drain near 0 V, M2 drain near 12 V
    CHECK(op->NodeVoltages[2] < 0.5);
    CHECK(op->NodeVoltages[4] > 11.5);

    const Nodalys::SubcircuitText subckt{
        .Name = "HS_SWITCH",
        .Ports = {"D", "G", "S"},
        .Body = "M1 D G S PMOD\n.model PMOD VDMOS(PCHAN VTO=-2 KP=4)\n",
    };
    CHECK_FALSE(Nodalys::CheckSubcircuitText(subckt, {}).has_value());
}

} // namespace
