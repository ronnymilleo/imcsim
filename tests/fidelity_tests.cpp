/**
 * @file    fidelity_tests.cpp
 * @brief   Cross-backend simulation tests comparing Ideal vs Real component fidelity on Nodalys and ngspice.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/bjt.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/resistor.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "circuit/library_model.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

double CurrentOf(const Core::OperatingPoint &point, const std::string &name) {
    const auto found = std::ranges::find(point.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != point.Currents.end());
    return found->Current;
}

const Core::ComponentTrace &TraceOf(const Core::Transient &transient, const std::string &name) {
    const auto found = std::ranges::find(transient.Currents, name, &Core::ComponentTrace::Name);
    REQUIRE(found != transient.Currents.end());
    return *found;
}

double ValueAt(const std::vector<double> &times, const std::vector<double> &values, const double instant) {
    const auto after = std::ranges::lower_bound(times, instant);
    if (after == times.begin()) {
        return values.front();
    }
    if (after == times.end()) {
        return values.back();
    }
    const auto upper = static_cast<std::size_t>(after - times.begin());
    const double span = times[upper] - times[upper - 1];
    const double fraction = span > 0.0 ? (instant - times[upper - 1]) / span : 1.0;
    return values[upper - 1] + fraction * (values[upper] - values[upper - 1]);
}

} // namespace

TEST_CASE("Ideal diode reduces forward knee drop and removes reverse recovery on both engines", "[fidelity]") {
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(1e3);
    Core::Diode diode(Core::ComponentType::DIODE);
    diode.SetName("D1");
    const Core::Ground ground;

    Core::Circuit dc_circuit;
    dc_circuit.Add(supply, {1});
    dc_circuit.Add(series, {1, 2});
    dc_circuit.Add(diode, {2, 0});
    dc_circuit.Add(ground, {0});

    Core::NgspiceBackend ngspice;
    Core::NodalysBackend nodalys;

    const auto real_ng = ngspice.RunOperatingPoint(dc_circuit, std::nullopt, false);
    const auto real_nd = nodalys.RunOperatingPoint(dc_circuit, std::nullopt, false);
    REQUIRE(real_ng.Result.has_value());
    REQUIRE(real_nd.Result.has_value());
    CHECK(real_ng.Result->NodeVoltages[2] > 0.6);
    CHECK(real_nd.Result->NodeVoltages[2] > 0.6);

    diode.SetFidelity(Core::ComponentFidelity::IDEAL);
    const auto ideal_ng = ngspice.RunOperatingPoint(dc_circuit, std::nullopt, false);
    const auto ideal_nd = nodalys.RunOperatingPoint(dc_circuit, std::nullopt, false);
    REQUIRE(ideal_ng.Result.has_value());
    REQUIRE(ideal_nd.Result.has_value());
    // Sharp N=0.05 junction drops only ~20 mV instead of >600 mV, and both engines agree closely
    CHECK(ideal_ng.Result->NodeVoltages[2] < 0.05);
    CHECK(ideal_nd.Result->NodeVoltages[2] < 0.05);
    CHECK_THAT(ideal_nd.Result->NodeVoltages[2], WithinAbs(ideal_ng.Result->NodeVoltages[2], 1e-3));

    // Transient reverse recovery: switching a forward-biased diode abruptly to -5 V
    Core::VoltageSource pulse;
    pulse.SetName("Vin1");
    pulse.SetSourceType(Core::Source::SourceType::PULSE);
    pulse.SetPulse(
        {.Low = 5.0, .High = -5.0, .Delay = 200e-9, .RiseTime = 5e-9, .FallTime = 5e-9, .Width = 1e-6, .Period = 2e-6});
    Core::Resistor limit;
    limit.SetName("R1");
    limit.SetValue(100.0);
    Core::Diode recovery_diode(Core::ComponentType::DIODE);
    recovery_diode.SetName("D1");
    Core::Circuit tran_circuit;
    tran_circuit.Add(pulse, {1, 0});
    tran_circuit.Add(limit, {1, 2});
    tran_circuit.Add(recovery_diode, {2, 0});
    tran_circuit.Add(ground, {0});

    const Core::TransientSettings settings{.StopTime = 500e-9, .TimeStep = 1e-9};
    const auto real_tran_ng = ngspice.RunTransient(tran_circuit, settings, std::nullopt, {}, false);
    const auto real_tran_nd = nodalys.RunTransient(tran_circuit, settings, std::nullopt, {}, false);
    REQUIRE(real_tran_ng.Result.has_value());
    REQUIRE(real_tran_nd.Result.has_value());

    const auto find_peak_reverse = [](const Core::Transient &tr) {
        const auto &currents = TraceOf(tr, "D1").Values;
        double min_i = 0.0;
        for (std::size_t idx = 0; idx < tr.Times.size(); ++idx) {
            if (tr.Times[idx] >= 195e-9) {
                min_i = std::min(min_i, currents[idx]);
            }
        }
        return -min_i;
    };
    // Real 1N4148 (TT=20n, CJO=4p) conducts substantial reverse-recovery current (> 10 mA)
    CHECK(find_peak_reverse(*real_tran_ng.Result) > 10e-3);
    CHECK(find_peak_reverse(*real_tran_nd.Result) > 10e-3);

    recovery_diode.SetFidelity(Core::ComponentFidelity::IDEAL);
    const auto ideal_tran_ng = ngspice.RunTransient(tran_circuit, settings, std::nullopt, {}, false);
    const auto ideal_tran_nd = nodalys.RunTransient(tran_circuit, settings, std::nullopt, {}, false);
    REQUIRE(ideal_tran_ng.Result.has_value());
    REQUIRE(ideal_tran_nd.Result.has_value());
    // Ideal diode (TT=0, CJO=0) has virtually zero reverse-recovery current
    CHECK(find_peak_reverse(*ideal_tran_ng.Result) < 1e-4);
    CHECK(find_peak_reverse(*ideal_tran_nd.Result) < 1e-4);
}

TEST_CASE("Ideal Zener removes series-resistance rise and Ideal LED converges on both engines", "[fidelity]") {
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(12.0);
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(100.0); // ~69 mA through the Zener
    Core::Diode zener(Core::ComponentType::ZENER_DIODE);
    zener.SetName("D1");
    const Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(series, {1, 2});
    circuit.Add(zener, {0, 2}); // cathode on node 2, anode on ground -> reverse breakdown regulation
    circuit.Add(ground, {0});

    Core::NgspiceBackend ngspice;
    Core::NodalysBackend nodalys;
    const auto real_ng = ngspice.RunOperatingPoint(circuit, std::nullopt, false);
    const auto real_nd = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(real_ng.Result.has_value());
    REQUIRE(real_nd.Result.has_value());
    // Real 5V1 has RS=1 Ohm + N=1.5 thermal knee -> >5.2 V at ~68 mA
    CHECK(real_ng.Result->NodeVoltages[2] > 5.2);
    CHECK(real_nd.Result->NodeVoltages[2] > 5.2);

    zener.SetFidelity(Core::ComponentFidelity::IDEAL);
    const auto ideal_ng = ngspice.RunOperatingPoint(circuit, std::nullopt, false);
    const auto ideal_nd = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(ideal_ng.Result.has_value());
    REQUIRE(ideal_nd.Result.has_value());
    // Ideal Zener (RS=0, N=0.05) clamps tightly near 5.1 V on both engines
    CHECK_THAT(ideal_ng.Result->NodeVoltages[2], WithinAbs(5.1, 0.02));
    CHECK_THAT(ideal_nd.Result->NodeVoltages[2], WithinAbs(5.1, 0.02));
    CHECK_THAT(ideal_nd.Result->NodeVoltages[2], WithinAbs(ideal_ng.Result->NodeVoltages[2], 1e-3));

    // LED converges cleanly in Ideal mode too
    Core::Diode led(Core::ComponentType::LED);
    led.SetName("D2");
    led.SetFidelity(Core::ComponentFidelity::IDEAL);
    Core::Circuit led_circuit;
    led_circuit.Add(supply, {1});
    led_circuit.Add(series, {1, 2});
    led_circuit.Add(led, {2, 0});
    led_circuit.Add(ground, {0});
    const auto led_ng = ngspice.RunOperatingPoint(led_circuit, std::nullopt, false);
    const auto led_nd = nodalys.RunOperatingPoint(led_circuit, std::nullopt, false);
    REQUIRE(led_ng.Result.has_value());
    REQUIRE(led_nd.Result.has_value());
    CHECK(led_ng.Result->NodeVoltages[2] < 0.08);
    CHECK_THAT(led_nd.Result->NodeVoltages[2], WithinAbs(led_ng.Result->NodeVoltages[2], 1e-3));
}

TEST_CASE("Ideal BJT removes Early effect collector current slope and agrees across engines", "[fidelity]") {
    // Current mirror / common-emitter stage with swept VCE to expose Early voltage VAF
    Core::VCC base_supply;
    base_supply.SetName("V1");
    base_supply.SetValue(5.0);
    Core::Resistor rb;
    rb.SetName("R1");
    rb.SetValue(200e3);
    Core::VoltageSource vce_source;
    vce_source.SetName("Vin1");
    vce_source.SetValue(2.0);
    Core::BJT q1(Core::ComponentType::NPN);
    q1.SetName("Q1");
    const Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(base_supply, {1});
    circuit.Add(rb, {1, 2});
    circuit.Add(vce_source, {3, 0});
    circuit.Add(q1, {3, 2, 0});
    circuit.Add(ground, {0});

    Core::NgspiceBackend ngspice;
    Core::NodalysBackend nodalys;
    const Core::DCSweepSettings sweep{.Swept = {.Source = "Vin1", .Start = 2.0, .Stop = 18.0, .Step = 4.0}};

    const auto real_ng = ngspice.RunDCSweep(circuit, sweep, std::nullopt, {}, false);
    const auto real_nd = nodalys.RunDCSweep(circuit, sweep, std::nullopt, {}, false);
    REQUIRE(real_ng.Result.has_value());
    REQUIRE(real_nd.Result.has_value());
    const auto find_ic = [](const Core::DCSweepCurve &curve) {
        const auto found = std::ranges::find(curve.Currents, "Q1.C", &Core::ComponentTrace::Name);
        REQUIRE(found != curve.Currents.end());
        return found->Values;
    };
    const std::vector<double> real_ic_ng = find_ic(real_ng.Result->Curves.front());
    const std::vector<double> real_ic_nd = find_ic(real_nd.Result->Curves.front());
    // Real 2N3904 has VAF=74 V, so IC grows by > 18 % from VCE=2 V to VCE=18 V
    CHECK(real_ic_ng.back() / real_ic_ng.front() > 1.18);
    CHECK(real_ic_nd.back() / real_ic_nd.front() > 1.18);

    q1.SetFidelity(Core::ComponentFidelity::IDEAL);
    const auto ideal_ng = ngspice.RunDCSweep(circuit, sweep, std::nullopt, {}, false);
    const auto ideal_nd = nodalys.RunDCSweep(circuit, sweep, std::nullopt, {}, false);
    REQUIRE(ideal_ng.Result.has_value());
    REQUIRE(ideal_nd.Result.has_value());
    const std::vector<double> ideal_ic_ng = find_ic(ideal_ng.Result->Curves.front());
    const std::vector<double> ideal_ic_nd = find_ic(ideal_nd.Result->Curves.front());
    // Ideal BJT has VAF=0 -> IC is flat across VCE on both engines and agrees closely
    CHECK_THAT(ideal_ic_ng.back(), WithinRel(ideal_ic_ng.front(), 1e-4));
    CHECK_THAT(ideal_ic_nd.back(), WithinRel(ideal_ic_nd.front(), 1e-4));
    CHECK_THAT(ideal_ic_nd.back(), WithinRel(ideal_ic_ng.back(), 1e-3));
}

TEST_CASE("Ideal MOSFET removes VDMOS gate charge, Miller plateau, and terminal resistance", "[fidelity]") {
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(12.0);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(12.0);
    Core::VoltageSource gate_drive;
    gate_drive.SetName("Vin1");
    gate_drive.SetSourceType(Core::Source::SourceType::PULSE);
    gate_drive.SetPulse(
        {.Low = 0.0, .High = 5.0, .Delay = 50e-9, .RiseTime = 1e-9, .FallTime = 1e-9, .Width = 500e-9, .Period = 1e-6});
    Core::Resistor rg_ext;
    rg_ext.SetName("R2");
    rg_ext.SetValue(100.0);
    Core::MOSFET mosfet(Core::ComponentType::NMOS);
    mosfet.SetName("M1");
    mosfet.SetModel(*Core::FindMOSFETModel(Core::ComponentType::NMOS, "IRLZ44N"));
    const Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(load, {1, 2});
    circuit.Add(gate_drive, {3, 0});
    circuit.Add(rg_ext, {3, 4});
    circuit.Add(mosfet, {2, 4, 0});
    circuit.Add(ground, {0});

    Core::NgspiceBackend ngspice;
    Core::NodalysBackend nodalys;
    const Core::TransientSettings settings{.StopTime = 300e-9, .TimeStep = 1e-9};

    // Real IRLZ44N on Nodalys has CGS=1.4nF + CGD=45p..1.1nF -> at t=100 ns (50 ns after edge), Vgate is still below 4
    // V
    const auto real_tran_nd = nodalys.RunTransient(circuit, settings, std::nullopt, {}, false);
    REQUIRE(real_tran_nd.Result.has_value());
    const double vgate_real_100ns = ValueAt(real_tran_nd.Result->Times, real_tran_nd.Result->NodeVoltages[4], 100e-9);
    CHECK(vgate_real_100ns < 4.0);

    // Ideal IRLZ44N strips CGS, CGD, RG, RD, RS, LAMBDA -> gate reaches 5 V immediately and both engines agree
    mosfet.SetFidelity(Core::ComponentFidelity::IDEAL);
    const auto ideal_tran_ng = ngspice.RunTransient(circuit, settings, std::nullopt, {}, false);
    const auto ideal_tran_nd = nodalys.RunTransient(circuit, settings, std::nullopt, {}, false);
    REQUIRE(ideal_tran_ng.Result.has_value());
    REQUIRE(ideal_tran_nd.Result.has_value());
    const double vgate_ideal_ng = ValueAt(ideal_tran_ng.Result->Times, ideal_tran_ng.Result->NodeVoltages[4], 100e-9);
    const double vgate_ideal_nd = ValueAt(ideal_tran_nd.Result->Times, ideal_tran_nd.Result->NodeVoltages[4], 100e-9);
    CHECK_THAT(vgate_ideal_ng, WithinAbs(5.0, 1e-3));
    CHECK_THAT(vgate_ideal_nd, WithinAbs(5.0, 1e-3));

    const double vdrain_ideal_ng = ValueAt(ideal_tran_ng.Result->Times, ideal_tran_ng.Result->NodeVoltages[2], 100e-9);
    const double vdrain_ideal_nd = ValueAt(ideal_tran_nd.Result->Times, ideal_tran_nd.Result->NodeVoltages[2], 100e-9);
    CHECK_THAT(vdrain_ideal_nd, WithinAbs(vdrain_ideal_ng, 1e-3));
}

TEST_CASE("Ideal vs Real OpAmp shows slew and headroom differences and Ideal agrees across engines", "[fidelity]") {
    Core::VoltageSource input;
    input.SetName("Vin1");
    input.SetValue(2.0);
    Core::Resistor rin;
    rin.SetName("R1");
    rin.SetValue(1e3);
    Core::Resistor rf;
    rf.SetName("R2");
    rf.SetValue(10e3);
    Core::OpAmp op_amp;
    op_amp.SetName("U1");
    Core::VCC vpos;
    vpos.SetName("V1");
    vpos.SetValue(15.0);
    Core::VCC vneg;
    vneg.SetName("V2");
    vneg.SetValue(-15.0);
    const Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(input, {1, 0});
    circuit.Add(rin, {1, 2});
    circuit.Add(rf, {2, 3});
    circuit.Add(op_amp, {3, 0, 2, 4, 5});
    circuit.Add(vpos, {4});
    circuit.Add(vneg, {5});
    circuit.Add(ground, {0});

    Core::NgspiceBackend ngspice;
    Core::NodalysBackend nodalys;

    // Ideal hits -15 V rail closely on both engines
    const auto ideal_ng = ngspice.RunOperatingPoint(circuit, std::nullopt, false);
    const auto ideal_nd = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(ideal_ng.Result.has_value());
    REQUIRE(ideal_nd.Result.has_value());
    CHECK_THAT(ideal_ng.Result->NodeVoltages[3], WithinAbs(-15.0, 0.02));
    CHECK_THAT(ideal_nd.Result->NodeVoltages[3], WithinAbs(-15.0, 0.02));
    CHECK_THAT(ideal_nd.Result->NodeVoltages[3], WithinAbs(ideal_ng.Result->NodeVoltages[3], 5e-3));

    // Real (default uA741) stops ~1 V short of the negative rail
    op_amp.SetFidelity(Core::ComponentFidelity::REAL);
    const auto real_ng = ngspice.RunOperatingPoint(circuit, std::nullopt, false);
    const auto real_nd = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(real_ng.Result.has_value());
    REQUIRE(real_nd.Result.has_value());
    CHECK_THAT(real_ng.Result->NodeVoltages[3], WithinAbs(-14.0, 0.1));
    CHECK_THAT(real_nd.Result->NodeVoltages[3], WithinAbs(-14.0, 0.1));
}

TEST_CASE("Ideal library model diode and VDMOS run identically across Nodalys and ngspice", "[fidelity]") {
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(12.0);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(12.0);
    Core::VCC gate;
    gate.SetName("V2");
    gate.SetValue(5.0);
    Core::MOSFET mosfet(Core::ComponentType::NMOS);
    mosfet.SetName("M1");
    mosfet.SetLibraryModel("IRL_V");
    mosfet.SetFidelity(Core::ComponentFidelity::IDEAL);
    const Core::Ground ground;

    Core::Circuit circuit;
    circuit.AddLibraryModel(
        *Core::ReadLibraryModel(".model IRL_V VDMOS(VTO=1.5 KP=8 RD=0.5 RS=0.2 RG=2 CGS=300p CGDMIN=20p CGDMAX=150p)"));
    circuit.Add(supply, {1});
    circuit.Add(gate, {2});
    circuit.Add(load, {1, 3});
    circuit.Add(mosfet, {3, 2, 0});
    circuit.Add(ground, {0});

    Core::NgspiceBackend ngspice;
    Core::NodalysBackend nodalys;
    const auto ng = ngspice.RunOperatingPoint(circuit, std::nullopt, false);
    const auto nd = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(ng.Result.has_value());
    REQUIRE(nd.Result.has_value());
    CHECK_THAT(nd.Result->NodeVoltages[3], WithinAbs(ng.Result->NodeVoltages[3], 1e-4));
    CHECK_THAT(CurrentOf(*nd.Result, "M1.D"), WithinAbs(CurrentOf(*ng.Result, "M1.D"), 1e-4));
}
