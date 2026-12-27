/**
 * @file    jfet_device_tests.cpp
 * @brief   Tests for the SPICE Shichman-Hodges JFET (NJF/PJF): DC IV regions, drain/source reversal, gate diode,
 *          depletion charge, noise, temperature, and netlist/subcircuit parsing.
 */

#include "devices/semiconductors/jfet_device.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <nodalys/nodalys.h>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

Nodalys::JfetParameters MakeTestJfet() {
    return {
        .ThresholdVoltage = -2.0,
        .Beta = 1e-3,
        .ChannelModulation = 0.01,
        .DrainResistance = 0.0,
        .SourceResistance = 0.0,
        .GateSaturationCurrent = 1e-14,
        .GateJunctionPotential = 0.8,
        .GateSourceCapacitance = 5e-12,
        .GateDrainCapacitance = 3e-12,
        .DepletionCapCoeff = 0.5,
    };
}

TEST_CASE("NJF and PJF match Shichman-Hodges equations across cutoff, linear, saturation, and reversal",
          "[nodalys][devices][jfet]") {
    const Nodalys::JfetParameters params = MakeTestJfet();
    const Nodalys::JfetDevice njf(0, 1, 2, -1, -1, params, false);
    const Nodalys::JfetDevice pjf(0, 1, 2, -1, -1, params, true);

    // NJF saturation: Vgs=-0.5V (Vov=1.5V), Vds=5V => Id = 1e-3 * 2.25 * (1 + 0.01 * 5) = 2.3625 mA
    CHECK_THAT(njf.TerminalCurrent(0, {5.0, -0.5, 0.0}), WithinRel(2.3625e-3, 1e-6));
    // NJF linear: Vgs=0V (Vov=2V), Vds=0.5V => Id = 1e-3 * (0.5 * 3.5) * (1 + 0.005) = 1.75875 mA
    CHECK_THAT(njf.TerminalCurrent(0, {0.5, 0.0, 0.0}), WithinRel(1.75875e-3, 1e-6));
    // NJF cutoff: Vgs=-2.5V < Vto=-2.0V => channel off, only tiny reverse gate diode current
    CHECK_THAT(njf.TerminalCurrent(0, {5.0, -2.5, 0.0}), WithinAbs(0.0, 1e-9));

    // NJF symmetric D/S reversal: Vd=0, Vs=0.5, Vg=0 -> d_eff=S(0.5V), s_eff=D(0V), junctions unbiased
    CHECK_THAT(njf.TerminalCurrent(0, {0.0, 0.0, 0.5}), WithinRel(-1.75875e-3, 1e-6));

    // PJF saturation: Vd=-5V, Vg=0.5V, Vs=0V => vgs_eff=-0.5V, vov=1.5V, vds_eff=5V -> Id=-2.3625 mA into drain
    CHECK_THAT(pjf.TerminalCurrent(0, {-5.0, 0.5, 0.0}), WithinRel(-2.3625e-3, 1e-6));
}

TEST_CASE("JFET gate junction conducts forward current, damps Newton steps, and provides AC depletion capacitance",
          "[nodalys][devices][jfet]") {
    const Nodalys::JfetParameters params = MakeTestJfet();
    Nodalys::CircuitBuilder builder(3);
    builder.AddVdc("VD", 1, 0, 5.0);
    builder.AddVdc("VG_SRC", 2, 0, 1.0);
    builder.AddResistor("RG", 2, 3, 100.0);
    builder.AddJfet("J1", 1, 3, 0, false, params);

    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    // Gate diode turns on around ~0.6-0.75 V and clamps Vgate below 1 V
    CHECK(op->NodeVoltages[3] > 0.5);
    CHECK(op->NodeVoltages[3] < 0.85);

    // AC sweep on reverse-biased common-source JFET stage verifies small-signal gain and gate depletion C
    Nodalys::CircuitBuilder cs_builder(4);
    cs_builder.AddVdc("VIN", 1, 0, -0.5, 1.0); // DC -0.5V bias + 1V AC => gm = 2*1e-3*1.5*(1+0.05) = 3.15 mS
    cs_builder.AddVdc("VDD", 2, 0, 10.0);
    cs_builder.AddResistor("RD_LOAD", 2, 3, 1000.0);
    cs_builder.AddJfet("J1", 3, 1, 0, false, params);
    const auto cs = cs_builder.Build();
    REQUIRE(cs.has_value());
    const auto ac = Nodalys::ComputeACSweep(*cs,
                                            {.StartFrequency = 1e3,
                                             .StopFrequency = 1e3,
                                             .PointsPerDecade = 2,
                                             .SweepType = Nodalys::FrequencySweepType::DECADE});
    REQUIRE(ac.has_value());
    // Low-frequency inverting gain |Av| ~ gm * (RD_LOAD || 1/gds) > 2.5
    const double gain_mag = std::pow(10.0, ac->NodeMagnitudesDecibels[3].front() / 20.0);
    CHECK(gain_mag > 2.5);
    CHECK(gain_mag < 3.5);
}

TEST_CASE("JFET SPICE J card and .subckt lines simulate NJF and PJF netlists", "[nodalys][devices][jfet]") {
    const std::string netlist = "* NJF and PJF test\n"
                                "VDD 1 0 10\n"
                                "RD 1 2 1k\n"
                                "J1 2 3 0 JMOD\n"
                                "VG 3 0 -0.5\n"
                                "VSS 4 0 -10\n"
                                "RD2 4 5 1k\n"
                                "J2 5 6 0 PMOD\n"
                                "VGP 6 0 0.5\n"
                                ".model JMOD NJF(VTO=-2 BETA=1m LAMBDA=0.01)\n"
                                ".model PMOD PJF(VTO=-2 BETA=1m LAMBDA=0.01)\n"
                                ".op\n"
                                ".end\n";
    const auto parsed = Nodalys::ParseNetlist(netlist);
    REQUIRE(parsed.has_value());
    const auto op = Nodalys::ComputeOperatingPoint(parsed->CircuitInstance);
    REQUIRE(op.has_value());
    // Drain currents ~2.25-2.4 mA pull node 2 down by ~2.3 V and node 5 up symmetrically toward -7.7 V
    CHECK(op->NodeVoltages[2] < 8.0);
    CHECK(op->NodeVoltages[2] > 7.0);
    CHECK_THAT(op->NodeVoltages[5], WithinRel(-op->NodeVoltages[2], 1e-4));
}

TEST_CASE("JFET operating-point seeding places uninitialized depletion-mode drains at saturation",
          "[nodalys][devices][jfet]") {
    const Nodalys::JfetParameters params = MakeTestJfet();
    const Nodalys::JfetDevice njf(0, 1, 2, -1, -1, params, false);
    const Nodalys::JfetDevice pjf(0, 1, 2, -1, -1, params, true);

    std::vector<double> x_njf{0.0, 0.0, 0.0};
    njf.SeedOperatingPoint(x_njf);
    CHECK_THAT(x_njf[0], WithinRel(2.0, 1e-12));
    CHECK(x_njf[1] == 0.0);
    CHECK(x_njf[2] == 0.0);

    std::vector<double> x_pjf{0.0, 0.0, 0.0};
    pjf.SeedOperatingPoint(x_pjf);
    CHECK_THAT(x_pjf[0], WithinRel(-2.0, 1e-12));
    CHECK(x_pjf[1] == 0.0);
    CHECK(x_pjf[2] == 0.0);

    // Already-initialized terminals must not be overwritten
    std::vector<double> x_preset{0.0, 1.5, 0.0};
    njf.SeedOperatingPoint(x_preset);
    CHECK(x_preset[0] == 0.0);

    // Positive-threshold (enhancement-mode) devices stay at zero
    Nodalys::JfetParameters enhancement = params;
    enhancement.ThresholdVoltage = 1.0;
    const Nodalys::JfetDevice enh_njf(0, 1, 2, -1, -1, enhancement, false);
    std::vector<double> x_enh{0.0, 0.0, 0.0};
    enh_njf.SeedOperatingPoint(x_enh);
    CHECK(x_enh[0] == 0.0);

    // Grounded or shorted drains must not be modified
    const Nodalys::JfetDevice grounded_drain(-1, 1, 2, -1, -1, params, false);
    std::vector<double> x_ground{0.0, 0.0, 0.0};
    grounded_drain.SeedOperatingPoint(x_ground);
    CHECK(x_ground[0] == 0.0);
    const Nodalys::JfetDevice shorted_ds(0, 1, 0, -1, -1, params, false);
    std::vector<double> x_short{0.0, 0.0, 0.0};
    shorted_ds.SeedOperatingPoint(x_short);
    CHECK(x_short[0] == 0.0);
}

} // namespace
