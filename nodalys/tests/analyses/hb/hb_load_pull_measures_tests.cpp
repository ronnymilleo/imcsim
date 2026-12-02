/**
 * @file    hb_load_pull_measures_tests.cpp
 * @brief   Tests of the figures of one load of a load-pull: its impedance, output power, gain and PAE.
 */

#include "analyses/hb/hb_load_pull_measures.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

TEST_CASE("A load reflection converts to the impedance and admittance it stands for", "[nodalys][hb][load_pull]") {
    const std::complex<double> reflection(0.2, -0.4);
    const std::complex<double> impedance = Nodalys::ReflectionToImpedance(reflection, 50.0);
    const std::complex<double> admittance = Nodalys::ReflectionToAdmittance(reflection, 50.0);
    CHECK_THAT(std::abs(impedance * admittance - 1.0), WithinAbs(0.0, 1e-12));
    CHECK_THAT(std::abs((impedance - 50.0) / (impedance + 50.0) - reflection), WithinAbs(0.0, 1e-12));
    CHECK_THAT(Nodalys::ReflectionToImpedance({0.0, 0.0}, 75.0).real(), WithinRel(75.0, 1e-12));
}

TEST_CASE("One load of a load-pull reads its output power, gain and efficiency from the voltage across it",
          "[nodalys][hb][load_pull]") {
    // A 1 V peak across 50 Ohm takes 10 mW, 10 dBm; the source makes 1 mW available, |a1|^2 / 2
    const Nodalys::LoadPullPoint point = Nodalys::MeasureLoadPullPoint({.Incident = std::sqrt(2e-3),
                                                                        .LoadVoltage = {0.0, 1.0},
                                                                        .LoadReflection = {0.0, 0.0},
                                                                        .ReferenceOhms = 50.0,
                                                                        .SupplyPowerWatts = 0.1});
    CHECK_THAT(point.OutputPowerDbm, WithinAbs(10.0, 1e-9));
    CHECK_THAT(point.GainDecibels, WithinAbs(10.0, 1e-9));
    CHECK_THAT(point.LoadImpedance.real(), WithinRel(50.0, 1e-12));
    REQUIRE(point.PowerAddedEfficiencyPercent.has_value());
    CHECK_THAT(*point.PowerAddedEfficiencyPercent, WithinRel(100.0 * (10e-3 - 1e-3) / 0.1, 1e-9));

    // A dead output still reads as a number, and a circuit without a supply has no efficiency
    const Nodalys::LoadPullPoint dead = Nodalys::MeasureLoadPullPoint(
        {.Incident = 1e-3, .LoadVoltage = {0.0, 0.0}, .LoadReflection = {0.5, 0.0}, .ReferenceOhms = 50.0});
    CHECK(std::isfinite(dead.GainDecibels));
    CHECK_FALSE(dead.PowerAddedEfficiencyPercent.has_value());
}
