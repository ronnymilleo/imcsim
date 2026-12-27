/**
 * @file    charge_pump_tests.cpp
 * @brief   Tests for DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044) devices covering validation, FAST_AVERAGED
 *          doubler/inverter regulation, current reflection and KCL, SWITCHED transient startup and ripple, AC
 *          impedance, and HB/PZ refusals.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <nodalys/nodalys.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

double FindCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

double SumChargePumpCurrents(const Nodalys::OperatingPointResult &op, const std::string &prefix) {
    return FindCurrent(op, prefix + ".VDD") + FindCurrent(op, prefix + ".GND") + FindCurrent(op, prefix + ".CAP_P")
         + FindCurrent(op, prefix + ".CAP_N") + FindCurrent(op, prefix + ".VOUT");
}

/// Summary statistics measured over the steady-state tail of a switched transient waveform.
struct SteadyStats {
    double Average = 0.0;
    double Min = 0.0;
    double Max = 0.0;
    double RippleVpp = 0.0;
};

SteadyStats MeasureTailStats(const Nodalys::TransientResult &tr, const int node, const double t_start) {
    const std::vector<double> &times = tr.Times;
    const std::vector<double> &values = tr.NodeVoltages[static_cast<std::size_t>(node)];
    double sum = 0.0;
    double min_v = std::numeric_limits<double>::infinity();
    double max_v = -std::numeric_limits<double>::infinity();
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= t_start) {
            const double v = values[i];
            sum += v;
            min_v = std::min(min_v, v);
            max_v = std::max(max_v, v);
            ++count;
        }
    }
    REQUIRE(count > 2);
    return {.Average = sum / static_cast<double>(count), .Min = min_v, .Max = max_v, .RippleVpp = max_v - min_v};
}

Nodalys::Circuit BuildAveragedCircuit(const Nodalys::ChargePumpTopology topology,
                                      const double v_supply,
                                      const double r_load,
                                      const double ac_mag = 0.0) {
    constexpr int VDD = 1;
    constexpr int CAP_P = 2;
    constexpr int CAP_N = 3;
    constexpr int VOUT = 4;

    Nodalys::ChargePumpParameters params;
    params.Topology = topology;
    params.SimulationMode = Nodalys::ChargePumpSimulationMode::FAST_AVERAGED;

    Nodalys::CircuitBuilder builder(4);
    builder.AddVdc("Vdd", VDD, 0, v_supply, ac_mag);
    builder.AddChargePump("Ucp", VDD, 0, CAP_P, CAP_N, VOUT, params);
    builder.AddCapacitor("Cfly", CAP_P, CAP_N, 10e-6);
    if (r_load > 0.0) {
        builder.AddResistor("Rload", VOUT, 0, r_load);
    }
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

} // namespace

TEST_CASE("Charge pump compiler rejects invalid parameters", "[charge_pump]") {
    auto build_with = [](const Nodalys::ChargePumpParameters &params) {
        Nodalys::CircuitBuilder builder(4);
        builder.AddVdc("Vdd", 1, 0, 9.0);
        builder.AddChargePump("Ucp", 1, 0, 2, 3, 4, params);
        return builder.Build();
    };

    Nodalys::ChargePumpParameters bad_freq;
    bad_freq.SwitchingFrequencyHz = 0.0;
    CHECK_FALSE(build_with(bad_freq).has_value());

    Nodalys::ChargePumpParameters bad_rout;
    bad_rout.OutputResistance = -1.0;
    CHECK_FALSE(build_with(bad_rout).has_value());

    Nodalys::ChargePumpParameters bad_rsw;
    bad_rsw.SwitchResistance = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(build_with(bad_rsw).has_value());

    Nodalys::ChargePumpParameters bad_imax;
    bad_imax.MaxOutputCurrent = 0.0;
    CHECK_FALSE(build_with(bad_imax).has_value());

    Nodalys::ChargePumpParameters bad_drop;
    bad_drop.DiodeDrop = -0.1;
    CHECK_FALSE(build_with(bad_drop).has_value());

    Nodalys::ChargePumpParameters bad_iq;
    bad_iq.QuiescentCurrent = -1e-3;
    CHECK_FALSE(build_with(bad_iq).has_value());
}

TEST_CASE("FAST_AVERAGED doubler regulates voltage, reflects input current, and obeys KCL", "[charge_pump]") {
    // Unloaded: 2 * 9 - 2 * 0.45 = 17.1 V
    Nodalys::Circuit unloaded = BuildAveragedCircuit(Nodalys::ChargePumpTopology::DOUBLER, 9.0, 0.0);
    auto op_unloaded = Nodalys::ComputeOperatingPoint(unloaded);
    REQUIRE(op_unloaded.has_value());
    CHECK_THAT(op_unloaded->NodeVoltages[4], WithinAbs(17.1, 0.05));
    CHECK_THAT(FindCurrent(*op_unloaded, "Ucp.VDD"), WithinAbs(2.5e-3, 2e-4));
    CHECK_THAT(SumChargePumpCurrents(*op_unloaded, "Ucp"), WithinAbs(0.0, 1e-12));

    // Loaded with 1 kOhm: Vout = 17.1 * 1000 / 1015 ≈ 16.85 V, Idd ≈ Iq + 2 * Iload
    Nodalys::Circuit loaded = BuildAveragedCircuit(Nodalys::ChargePumpTopology::DOUBLER, 9.0, 1000.0);
    auto op_loaded = Nodalys::ComputeOperatingPoint(loaded);
    REQUIRE(op_loaded.has_value());
    const double v_out = op_loaded->NodeVoltages[4];
    const double i_load = v_out / 1000.0;
    CHECK_THAT(v_out, WithinAbs(17.1 * 1000.0 / 1015.0, 0.05));
    CHECK_THAT(FindCurrent(*op_loaded, "Ucp.VDD"), WithinAbs(2.5e-3 + 2.0 * i_load, 5e-4));
    CHECK_THAT(FindCurrent(*op_loaded, "Ucp.VOUT"), WithinAbs(-i_load, 1e-6));
    CHECK_THAT(SumChargePumpCurrents(*op_loaded, "Ucp"), WithinAbs(0.0, 1e-12));
}

TEST_CASE("FAST_AVERAGED inverter produces negative rail, reflects input current, and obeys KCL", "[charge_pump]") {
    Nodalys::Circuit loaded = BuildAveragedCircuit(Nodalys::ChargePumpTopology::INVERTER, 9.0, 1000.0);
    auto op_loaded = Nodalys::ComputeOperatingPoint(loaded);
    REQUIRE(op_loaded.has_value());
    const double v_out = op_loaded->NodeVoltages[4];
    const double i_load = -v_out / 1000.0;
    CHECK_THAT(v_out, WithinAbs(-9.0 * 1000.0 / 1015.0, 0.05));
    CHECK_THAT(FindCurrent(*op_loaded, "Ucp.VDD"), WithinAbs(2.5e-3 + i_load, 5e-4));
    CHECK_THAT(FindCurrent(*op_loaded, "Ucp.VOUT"), WithinAbs(i_load, 1e-6));
    CHECK_THAT(SumChargePumpCurrents(*op_loaded, "Ucp"), WithinAbs(0.0, 1e-12));
}

TEST_CASE("FAST_AVERAGED charge pump supports AC sweep with exact small-signal gain and KCL", "[charge_pump]") {
    // 1 V AC on VDD, doubler unloaded has gain 2.0; with 1 kOhm load and Rout = 15 Ohm, gain ≈ 2 * 1000 / 1015
    Nodalys::Circuit loaded = BuildAveragedCircuit(Nodalys::ChargePumpTopology::DOUBLER, 9.0, 1000.0, 1.0);
    auto ac = Nodalys::ComputeACSweep(loaded, {.StartFrequency = 100.0, .StopFrequency = 1000.0, .PointsPerDecade = 2});
    REQUIRE(ac.has_value());
    REQUIRE(!ac->Frequencies.empty());
    const double expected_db = 20.0 * std::log10(2.0 * 1000.0 / 1015.0);
    CHECK_THAT(ac->NodeMagnitudesDecibels[4][0], WithinAbs(expected_db, 1e-2));
    CHECK_THAT(ac->NodePhasesDegrees[4][0], WithinAbs(0.0, 1e-2));

    auto find_ac_current = [&](const std::string &name) {
        constexpr double DEG_TO_RAD = 3.14159265358979323846 / 180.0;
        const auto mag_it = std::ranges::find(ac->CurrentMagnitudesDecibels, name, &Nodalys::ComponentTrace::Name);
        const auto phase_it = std::ranges::find(ac->CurrentPhasesDegrees, name, &Nodalys::ComponentTrace::Name);
        REQUIRE(mag_it != ac->CurrentMagnitudesDecibels.end());
        REQUIRE(phase_it != ac->CurrentPhasesDegrees.end());
        const double mag = std::pow(10.0, mag_it->Values[0] / 20.0);
        return std::polar(mag, phase_it->Values[0] * DEG_TO_RAD);
    };
    const std::complex<double> ac_sum = find_ac_current("Ucp.VDD") + find_ac_current("Ucp.GND")
                                      + find_ac_current("Ucp.CAP_P") + find_ac_current("Ucp.CAP_N")
                                      + find_ac_current("Ucp.VOUT");
    CHECK_THAT(std::abs(ac_sum), WithinAbs(0.0, 1e-9));
}

TEST_CASE("FAST_AVERAGED charge pump supports pole-zero and harmonic balance while SWITCHED refuses both",
          "[charge_pump]") {
    Nodalys::Circuit fast = BuildAveragedCircuit(Nodalys::ChargePumpTopology::DOUBLER, 9.0, 1000.0);
    auto pz_fast = Nodalys::ComputePoleZero(fast, {.OutputNode = 4, .InputSource = "Vdd"});
    CHECK(pz_fast.has_value());
    auto hb_fast = Nodalys::ComputeHarmonicBalance(fast, {.FundamentalFrequency = 1000.0, .Harmonics = 3});
    CHECK(hb_fast.has_value());

    Nodalys::ChargePumpParameters switched_params;
    switched_params.SimulationMode = Nodalys::ChargePumpSimulationMode::SWITCHED;
    Nodalys::CircuitBuilder builder(4);
    builder.AddVdc("Vdd", 1, 0, 9.0);
    builder.AddChargePump("Ucp", 1, 0, 2, 3, 4, switched_params);
    builder.AddCapacitor("Cfly", 2, 3, 10e-6);
    builder.AddCapacitor("Cout", 4, 0, 10e-6);
    builder.AddResistor("Rload", 4, 0, 1000.0);
    auto switched = builder.Build();
    REQUIRE(switched.has_value());

    auto pz_sw = Nodalys::ComputePoleZero(*switched, {.OutputNode = 4, .InputSource = "Vdd"});
    REQUIRE_FALSE(pz_sw.has_value());
    CHECK_THAT(pz_sw.error(), ContainsSubstring("switched charge pumps"));

    auto hb_sw = Nodalys::ComputeHarmonicBalance(*switched, {.FundamentalFrequency = 25e3, .Harmonics = 3});
    REQUIRE_FALSE(hb_sw.has_value());
    CHECK_THAT(hb_sw.error(), ContainsSubstring("switched charge pumps"));
}

TEST_CASE("SWITCHED doubler ramps from 0 V to steady doubled rail with 25 kHz ripple", "[charge_pump]") {
    Nodalys::ChargePumpParameters params;
    params.Topology = Nodalys::ChargePumpTopology::DOUBLER;
    params.SimulationMode = Nodalys::ChargePumpSimulationMode::SWITCHED;
    params.SwitchingFrequencyHz = 25.0e3;
    params.SwitchResistance = 4.0;
    params.DiodeDrop = 0.45;

    Nodalys::CircuitBuilder builder(4);
    builder.AddVdc("Vdd", 1, 0, 9.0);
    builder.AddChargePump("Ucp", 1, 0, 2, 3, 4, params);
    builder.AddCapacitor("Cfly", 2, 3, 10e-6);
    builder.AddCapacitor("Cout", 4, 0, 10e-6);
    builder.AddResistor("Rload", 4, 0, 1000.0);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    CHECK(op->NodeVoltages[4] >= 0.0);
    CHECK(op->NodeVoltages[4] < 9.0);
    CHECK_THAT(SumChargePumpCurrents(*op, "Ucp"), WithinAbs(0.0, 1e-12));

    auto tr = Nodalys::ComputeTransient(*circuit, {.StopTime = 3.0e-3, .TimeStep = 5.0e-6, .MaxStep = 5.0e-6});
    REQUIRE(tr.has_value());
    CHECK(tr->NodeVoltages[4].front() < 9.0);

    const SteadyStats tail = MeasureTailStats(*tr, 4, 2.5e-3);
    INFO("SWITCHED doubler steady avg=" << tail.Average << " V, ripple=" << tail.RippleVpp << " Vpp");
    CHECK(tail.Average > 15.8);
    CHECK(tail.Average < 17.3);
    CHECK(tail.RippleVpp > 0.01);
}

TEST_CASE("SWITCHED inverter ramps from 0 V to steady negative rail with 25 kHz ripple", "[charge_pump]") {
    Nodalys::ChargePumpParameters params;
    params.Topology = Nodalys::ChargePumpTopology::INVERTER;
    params.SimulationMode = Nodalys::ChargePumpSimulationMode::SWITCHED;
    params.SwitchingFrequencyHz = 25.0e3;
    params.SwitchResistance = 4.0;

    Nodalys::CircuitBuilder builder(4);
    builder.AddVdc("Vdd", 1, 0, 9.0);
    builder.AddChargePump("Ucp", 1, 0, 2, 3, 4, params);
    builder.AddCapacitor("Cfly", 2, 3, 10e-6);
    builder.AddCapacitor("Cout", 4, 0, 10e-6);
    builder.AddResistor("Rload", 4, 0, 1000.0);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[4], WithinAbs(0.0, 0.1));
    CHECK_THAT(SumChargePumpCurrents(*op, "Ucp"), WithinAbs(0.0, 1e-12));

    auto tr = Nodalys::ComputeTransient(*circuit, {.StopTime = 3.0e-3, .TimeStep = 5.0e-6, .MaxStep = 5.0e-6});
    REQUIRE(tr.has_value());
    CHECK_THAT(tr->NodeVoltages[4].front(), WithinAbs(0.0, 0.1));

    const SteadyStats tail = MeasureTailStats(*tr, 4, 2.5e-3);
    INFO("SWITCHED inverter steady avg=" << tail.Average << " V, ripple=" << tail.RippleVpp << " Vpp");
    CHECK(tail.Average < -8.0);
    CHECK(tail.Average > -9.05);
    CHECK(tail.RippleVpp > 0.01);
}
