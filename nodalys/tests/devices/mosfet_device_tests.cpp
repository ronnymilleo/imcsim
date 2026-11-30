/**
 * @file    mosfet_device_tests.cpp
 * @brief   Tests for the channel frame of the MOSFET, which every method reads from one evaluation of the channel,
 *          and for its body diode: the default junction, the series resistance, the stored charge and its recovery,
 *          and the temperature.
 */

#include "devices/semiconductors/mosfet_device.h"

#include "devices/pn_junction.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <complex>
#include <nodalys/nodalys.h>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr int DRAIN = 0;
constexpr int GATE = 1;
constexpr int SOURCE = 2;
constexpr int NO_INTERNAL_NODE = -1;
constexpr int TERMINAL_COUNT = 3;

Nodalys::MosfetParameters MakeParameters(const bool is_pmos) {
    Nodalys::MosfetParameters parameters;
    // SPICE gives the threshold of a PMOS as a negative number
    parameters.ThresholdVoltage = is_pmos ? -0.8 : 0.8;
    parameters.Transconductance = 100e-6;
    parameters.ChannelModulation = 0.02;
    parameters.GateSourceOverlap = 1e-9;
    parameters.GateDrainOverlap = 2e-9;
    parameters.Width = 20e-6;
    parameters.Length = 2e-6;
    return parameters;
}

/**
 * @brief   The parameters of a transistor whose channel stays off while its body diode conducts, and whose overlap
 *          capacitances leave the charge and the current of the drain to the diode.
 */
Nodalys::MosfetParameters MakeBodyDiodeParameters(const bool is_pmos) {
    // The drain falls up to 1.5 V below the grounded gate and source, which reverses the channel, so a threshold of
    // 2 V keeps it off
    constexpr double OFF_THRESHOLD_VOLTS = 2.0;
    Nodalys::MosfetParameters parameters = MakeParameters(is_pmos);
    parameters.ThresholdVoltage = is_pmos ? -OFF_THRESHOLD_VOLTS : OFF_THRESHOLD_VOLTS;
    parameters.GateSourceOverlap = 0.0;
    parameters.GateDrainOverlap = 0.0;
    return parameters;
}

Nodalys::MosfetDevice MakeTransistor(const bool is_pmos) {
    return {DRAIN,
            GATE,
            SOURCE,
            NO_INTERNAL_NODE,
            NO_INTERNAL_NODE,
            NO_INTERNAL_NODE,
            MakeParameters(is_pmos),
            is_pmos};
}

/// Node of the drain in the circuits that drive the body diode; the gate and the source are grounded.
constexpr Nodalys::NodeId DRAIN_NODE = 1;
/// Node of the source that drives the drain through a resistor.
constexpr Nodalys::NodeId DRIVE_NODE = 2;

/**
 * @brief   A MOSFET held off, with its gate and source grounded, whose body diode a DC current source forces forward.
 * @details An NMOS conducts from the source to the drain, so the current is pulled out of the drain, and a PMOS from
 *          the drain to the source, so the current is pushed into it.
 */
Nodalys::Circuit BuildForcedBodyDiode(const Nodalys::MosfetParameters &params,
                                      const bool is_pmos,
                                      const double forward_amps,
                                      const double temperature_celsius) {
    Nodalys::CircuitBuilder builder;
    builder.SetTemperature(temperature_celsius);
    builder.AddMosfet("M1", DRAIN_NODE, 0, 0, !is_pmos, params);
    builder.AddIdc("I1", DRAIN_NODE, 0, is_pmos ? -forward_amps : forward_amps);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

/**
 * @brief   The forward voltage of the body diode of a MOSFET held off, at a forced current.
 */
double FindBodyDiodeDrop(const Nodalys::MosfetParameters &params,
                         const bool is_pmos,
                         const double forward_amps,
                         const double temperature_celsius = 27.0) {
    const auto result =
        Nodalys::ComputeOperatingPoint(BuildForcedBodyDiode(params, is_pmos, forward_amps, temperature_celsius));
    REQUIRE(result.has_value());
    const double drain_volts = result->NodeVoltages[DRAIN_NODE];
    return is_pmos ? drain_volts : -drain_volts;
}

/**
 * @brief   The forward voltage of a diode at a forced current.
 */
double
FindDiodeDrop(const Nodalys::DiodeParameters &params, const double forward_amps, const double temperature_celsius) {
    Nodalys::CircuitBuilder builder;
    builder.SetTemperature(temperature_celsius);
    builder.AddDiode("D1", DRAIN_NODE, 0, params);
    builder.AddIdc("I1", 0, DRAIN_NODE, forward_amps);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    const auto result = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(result.has_value());
    return result->NodeVoltages[DRAIN_NODE];
}

/**
 * @brief   The current a transient reports for a name.
 */
const std::vector<double> &FindTransientCurrent(const Nodalys::TransientResult &result, const std::string_view name) {
    const auto current = std::ranges::find(result.Currents, name, &Nodalys::ComponentTrace::Name);
    REQUIRE(current != result.Currents.end());
    return current->Values;
}

/**
 * @brief   The charge a current carries from an instant to the end of the run, by the trapezoid over the points.
 */
double FindChargeAfter(const Nodalys::TransientResult &result, const std::vector<double> &current, const double from) {
    double charge = 0.0;
    for (std::size_t index = 1; index < result.Times.size(); ++index) {
        if (result.Times[index - 1] >= from) {
            charge += 0.5 * (current[index] + current[index - 1]) * (result.Times[index] - result.Times[index - 1]);
        }
    }
    return charge;
}

std::vector<double> Negated(std::vector<double> voltages) {
    for (double &voltage : voltages) {
        voltage = -voltage;
    }
    return voltages;
}

} // namespace

TEST_CASE("A PMOS carries the opposite currents of an NMOS at mirrored voltages", "[mosfet]") {
    const Nodalys::MosfetDevice nmos = MakeTransistor(false);
    const Nodalys::MosfetDevice pmos = MakeTransistor(true);
    const std::vector<double> nmos_voltages = {3.0, 2.0, 0.0};
    const std::vector<double> pmos_voltages = Negated(nmos_voltages);

    for (int terminal = 0; terminal < TERMINAL_COUNT; ++terminal) {
        CHECK(pmos.TerminalCurrent(terminal, pmos_voltages) == -nmos.TerminalCurrent(terminal, nmos_voltages));
    }
    CHECK(nmos.TerminalCurrent(DRAIN, nmos_voltages) > 0.0);
}

TEST_CASE("A MOSFET swaps its drain and source when the channel runs backwards", "[mosfet]") {
    const Nodalys::MosfetDevice nmos = MakeTransistor(false);
    // The terminal at 0 V acts as the source in both, with the same gate drive of 2 V and 0.1 V across the channel
    const std::vector<double> forward = {0.1, 2.0, 0.0};
    const std::vector<double> backward = {0.0, 2.0, 0.1};

    CHECK(nmos.TerminalCurrent(DRAIN, forward) > 0.0);
    CHECK(nmos.TerminalCurrent(DRAIN, backward) < 0.0);
    // The body diode, forward biased by 0.1 V when reversed, adds a few picoamperes to the mirrored current
    CHECK_THAT(nmos.TerminalCurrent(DRAIN, backward), WithinRel(-nmos.TerminalCurrent(DRAIN, forward), 1e-6));
}

TEST_CASE("A MOSFET with a reversed channel drives the small-signal current the other way", "[mosfet]") {
    const Nodalys::MosfetDevice nmos = MakeTransistor(false);
    const std::vector<std::complex<double>> gate_perturbation = {{0.0, 0.0}, {1e-3, 0.0}, {0.0, 0.0}};
    // At zero frequency the overlap capacitances carry nothing, so only the channel is left
    constexpr double OMEGA = 0.0;

    const std::complex<double> forward = nmos.AcTerminalCurrent(DRAIN, {3.0, 2.0, 0.0}, gate_perturbation, OMEGA);
    const std::complex<double> backward = nmos.AcTerminalCurrent(DRAIN, {0.0, 2.0, 3.0}, gate_perturbation, OMEGA);
    CHECK(forward.real() > 0.0);
    CHECK(backward == -forward);
}

TEST_CASE("The default body diode is the 10 fA junction of level 1, with no breakdown", "[mosfet]") {
    const Nodalys::MosfetDevice nmos = MakeTransistor(false);
    // With the drain 0.6 V below the grounded source and gate, the channel is off and only the diode conducts
    constexpr double FORWARD_VOLTS = 0.6;
    constexpr double SATURATION_CURRENT = 1e-14;
    const double expected = SATURATION_CURRENT * (std::exp(FORWARD_VOLTS / Nodalys::THERMAL_VOLTAGE) - 1.0);
    CHECK_THAT(nmos.TerminalCurrent(DRAIN, {-FORWARD_VOLTS, 0.0, 0.0}), WithinRel(-expected, 1e-12));
    // Far in reverse it still blocks, where a diode with the default BV of 100 V would break down
    constexpr double REVERSE_VOLTS = 500.0;
    CHECK_THAT(nmos.TerminalCurrent(DRAIN, {REVERSE_VOLTS, 0.0, 0.0}), WithinAbs(SATURATION_CURRENT, 1e-20));
}

TEST_CASE("The series resistance of the body diode adds its drop at high current", "[mosfet]") {
    const bool is_pmos = GENERATE(false, true);
    constexpr double FORWARD_AMPS = 10.0;
    constexpr double SERIES_OHMS = 0.05;
    Nodalys::MosfetParameters params = MakeBodyDiodeParameters(is_pmos);
    const double junction_drop = FindBodyDiodeDrop(params, is_pmos, FORWARD_AMPS);
    params.BodyDiode.SeriesResistance = SERIES_OHMS;
    const double total_drop = FindBodyDiodeDrop(params, is_pmos, FORWARD_AMPS);

    // The junction drops IS-law volts at 10 A, about 0.95 V, and the resistance 0.5 V on top
    CHECK_THAT(junction_drop,
               WithinRel(Nodalys::THERMAL_VOLTAGE * std::log(FORWARD_AMPS / params.BodyDiode.SaturationCurrent), 1e-6));
    // Within the voltage tolerance of Newton at about 1.5 V
    constexpr double DROP_TOLERANCE_VOLTS = 1e-4;
    CHECK_THAT(total_drop - junction_drop, WithinAbs(FORWARD_AMPS * SERIES_OHMS, DROP_TOLERANCE_VOLTS));
}

TEST_CASE("A conducting body diode stores its transit time times its forward current", "[mosfet]") {
    constexpr double TRANSIT_SECONDS = 1e-6;
    Nodalys::MosfetParameters params = MakeBodyDiodeParameters(false);
    params.BodyDiode.TransitTime = TRANSIT_SECONDS;
    const Nodalys::MosfetDevice
        nmos(DRAIN, GATE, SOURCE, NO_INTERNAL_NODE, NO_INTERNAL_NODE, NO_INTERNAL_NODE, params, false);
    const std::vector<double> forward = {-0.7, 0.0, 0.0};

    const double drain_current = nmos.TerminalCurrent(DRAIN, forward);
    CHECK_THAT(nmos.TerminalCharge(DRAIN, forward), WithinRel(TRANSIT_SECONDS * drain_current, 1e-12));
    CHECK(nmos.TerminalCharge(SOURCE, forward) == -nmos.TerminalCharge(DRAIN, forward));
}

TEST_CASE("A body diode switched off hard sweeps out its transit time times the forward current", "[mosfet]") {
    // About 0.1 A flows forward through 10 Ohm, then the drive jumps to 100 V and pulls about 10 A back, so the
    // junction barely recombines during the recovery and nearly all the stored charge TT * IF comes out
    constexpr double TRANSIT_SECONDS = 1e-6;
    constexpr double DRIVE_OHMS = 10.0;
    constexpr double SWITCH_SECONDS = 100e-9;
    constexpr double EDGE_SECONDS = 1e-9;
    constexpr double STEP_SECONDS = 1e-9;
    constexpr double STOP_SECONDS = 400e-9;
    Nodalys::MosfetParameters params = MakeBodyDiodeParameters(false);
    params.BodyDiode.TransitTime = TRANSIT_SECONDS;
    Nodalys::CircuitBuilder builder;
    builder.AddMosfet("M1", DRAIN_NODE, 0, 0, true, params);
    builder.AddResistor("R1", DRIVE_NODE, DRAIN_NODE, DRIVE_OHMS);
    builder.AddVpwl("V1",
                    DRIVE_NODE,
                    0,
                    {.Points = {{0.0, -1.77}, {SWITCH_SECONDS, -1.77}, {SWITCH_SECONDS + EDGE_SECONDS, 100.0}}});
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    const Nodalys::TransientConfig config{.StopTime = STOP_SECONDS, .TimeStep = STEP_SECONDS, .MaxStep = STEP_SECONDS};
    const auto result = Nodalys::ComputeTransient(*circuit, config);
    REQUIRE(result.has_value());

    const std::vector<double> &drain_current = FindTransientCurrent(*result, "M1.D");
    const double forward_amps = -drain_current.front();
    REQUIRE_THAT(forward_amps, WithinRel(0.1, 0.05));
    // Once recovered, the diode blocks and only its saturation current is left
    CHECK_THAT(drain_current.back(), WithinAbs(0.0, 1e-9));
    const double recovered_charge = FindChargeAfter(*result, drain_current, SWITCH_SECONDS);
    CHECK_THAT(recovered_charge, WithinRel(TRANSIT_SECONDS * forward_amps, 0.02));
}

TEST_CASE("The body diode follows the temperature as a diode with the same figures does", "[mosfet]") {
    constexpr double FORWARD_AMPS = 1e-3;
    constexpr double HOT_CELSIUS = 100.0;
    Nodalys::MosfetParameters params = MakeBodyDiodeParameters(false);
    params.BodyDiode.SaturationCurrent = 1e-12;
    params.BodyDiode.EmissionCoefficient = 1.2;
    const double hot_drop = FindBodyDiodeDrop(params, false, FORWARD_AMPS, HOT_CELSIUS);

    CHECK_THAT(hot_drop, WithinAbs(FindDiodeDrop(params.BodyDiode, FORWARD_AMPS, HOT_CELSIUS), 1e-9));
    // A hot junction drops less at the same current
    CHECK(hot_drop < FindBodyDiodeDrop(params, false, FORWARD_AMPS));
}
