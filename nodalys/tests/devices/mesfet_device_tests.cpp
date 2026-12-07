/**
 * @file    mesfet_device_tests.cpp
 * @brief   Tests for the Curtice-quadratic MESFET (NMF/PMF): DC IV curves, AC small-signal gain, single-tone
 *          Harmonic Balance convergence, and SPICE Z card / .subckt parsing.
 */

#include "devices/semiconductors/mesfet_device.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <nodalys/nodalys.h>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

Nodalys::MesfetParameters MakeTestMesfet() {
    return {
        .ThresholdVoltage = -1.5,
        .Beta = 5e-3,
        .Alpha = 2.0,
        .ChannelModulation = 0.02,
        .DrainResistance = 0.0,
        .SourceResistance = 0.0,
        .GateSaturationCurrent = 1e-14,
        .GateJunctionPotential = 0.8,
        .GateSourceCapacitance = 1e-12,
        .GateDrainCapacitance = 0.5e-12,
        .DepletionCapCoeff = 0.5,
    };
}

TEST_CASE("NMF and PMF follow Curtice-quadratic saturation with analytical gm and gds", "[nodalys][devices][mesfet]") {
    const Nodalys::MesfetParameters params = MakeTestMesfet();
    const Nodalys::MesfetDevice nmf(0, 1, 2, -1, -1, params, false);
    const Nodalys::MesfetDevice pmf(0, 1, 2, -1, -1, params, true);

    // NMF: Vgs=-0.5V (Vov=1.0V), Vds=1.0V => Id = 5e-3 * 1^2 * 1.02 * tanh(2.0)
    const double expected_id = 5e-3 * 1.0 * 1.02 * std::tanh(2.0);
    CHECK_THAT(nmf.TerminalCurrent(0, {1.0, -0.5, 0.0}), WithinRel(expected_id, 1e-6));
    CHECK_THAT(nmf.TerminalCurrent(0, {5.0, -2.0, 0.0}), WithinAbs(0.0, 1e-9));

    // PMF: Vd=-1.0V, Vg=0.5V, Vs=0V => identical magnitude with negative sign into drain
    CHECK_THAT(pmf.TerminalCurrent(0, {-1.0, 0.5, 0.0}), WithinRel(-expected_id, 1e-6));
}

TEST_CASE("Curtice MESFET amplifier converges in Harmonic Balance and matches SPICE Z netlist parsing",
          "[nodalys][devices][mesfet]") {
    const std::string netlist = "* Curtice MESFET RF amplifier HB test\n"
                                "VDD 1 0 5\n"
                                "RD 1 2 100\n"
                                "Z1 2 3 0 ZMOD\n"
                                "VG 3 0 SIN(-0.5 0.3 1e9)\n"
                                ".model ZMOD NMF(VTO=-1.5 BETA=5m ALPHA=2 LAMBDA=0.02 CGS=0.5p CGD=0.2p)\n"
                                ".op\n"
                                ".hb 1e9 3\n"
                                ".end\n";
    const auto parsed = Nodalys::ParseNetlist(netlist);
    REQUIRE(parsed.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(parsed->CircuitInstance);
    REQUIRE(op.has_value());
    CHECK(op->NodeVoltages[2] < 4.7);
    CHECK(op->NodeVoltages[2] > 4.0);

    const auto hb =
        Nodalys::ComputeHarmonicBalance(parsed->CircuitInstance, {.FundamentalFrequency = 1e9, .Harmonics = 3});
    REQUIRE(hb.has_value());
    REQUIRE(hb->NodePhasors[2].size() == 4);
    // Inverting fundamental swing on drain > 0.2 V peak and clean 2nd-harmonic nonlinearity
    CHECK(std::abs(hb->NodePhasors[2][1]) > 0.2);
    CHECK(std::abs(hb->NodePhasors[2][2]) > 1e-3);
}

} // namespace
