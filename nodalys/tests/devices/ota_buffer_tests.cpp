/**
 * @file    ota_buffer_tests.cpp
 * @brief   Tests for the uncommitted LM13700 NPN Darlington output buffer macromodel across validation, DC level
 *          shift vs load, input loading, output impedance, swing/clipping, transient asymmetric slew, exact
 *          3-terminal KCL, unloaded convergence, and independence from the OTA core bias current.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <nodalys/nodalys.h>
#include <numbers>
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

std::complex<double>
FindAcCurrent(const Nodalys::AcSweepResult &ac, const std::string &name, const std::size_t index = 0) {
    for (std::size_t i = 0; i < ac.CurrentMagnitudesDecibels.size(); ++i) {
        if (ac.CurrentMagnitudesDecibels[i].Name == name) {
            const double mag = std::pow(10.0, ac.CurrentMagnitudesDecibels[i].Values[index] / 20.0);
            const double phase_rad = ac.CurrentPhasesDegrees[i].Values[index] * (std::numbers::pi / 180.0);
            return std::polar(mag, phase_rad);
        }
    }
    REQUIRE(false);
    return {0.0, 0.0};
}

double FindTraceSample(const Nodalys::TransientResult &tran, const std::string &name, const std::size_t index) {
    for (const Nodalys::ComponentTrace &trace : tran.Currents) {
        if (trace.Name == name) {
            return trace.Values[index];
        }
    }
    REQUIRE(false);
    return 0.0;
}

Nodalys::OperatingPointResult SolveResistorLoadOp(const double vin_volts,
                                                  const double r_load_ohms,
                                                  const double vdd_volts = 15.0,
                                                  const double vee_volts = -15.0,
                                                  const double r_src_ohms = 0.0) {
    Nodalys::CircuitBuilder builder;
    const Nodalys::NodeId in = builder.AddNode();
    const Nodalys::NodeId src = (r_src_ohms > 0.0) ? builder.AddNode() : in;
    const Nodalys::NodeId vdd = builder.AddNode();
    const Nodalys::NodeId vee = builder.AddNode();
    const Nodalys::NodeId out = builder.AddNode();

    builder.AddVdc("Vdd", vdd, 0, vdd_volts)
        .AddVdc("Vee", vee, 0, vee_volts)
        .AddVdc("Vin", src, 0, vin_volts)
        .AddResistor("Rload", out, vee, r_load_ohms)
        .AddOtaBuffer("U1B", in, vdd, out);
    if (r_src_ohms > 0.0) {
        builder.AddResistor("Rsrc", src, in, r_src_ohms);
    }

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    return *op;
}

Nodalys::OperatingPointResult SolveCurrentSinkOp(const double vin_volts, const double i_sink_amps) {
    Nodalys::CircuitBuilder builder;
    const Nodalys::NodeId in = builder.AddNode();
    const Nodalys::NodeId vdd = builder.AddNode();
    const Nodalys::NodeId vee = builder.AddNode();
    const Nodalys::NodeId out = builder.AddNode();

    builder.AddVdc("Vdd", vdd, 0, 15.0)
        .AddVdc("Vee", vee, 0, -15.0)
        .AddVdc("Vin", in, 0, vin_volts)
        .AddIdc("Isink", out, vee, i_sink_amps)
        .AddOtaBuffer("U1B", in, vdd, out);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    return *op;
}

double MeasureOutputImpedance(const double i_sink_amps) {
    Nodalys::CircuitBuilder builder;
    const Nodalys::NodeId in = builder.AddNode();
    const Nodalys::NodeId vdd = builder.AddNode();
    const Nodalys::NodeId vee = builder.AddNode();
    const Nodalys::NodeId out = builder.AddNode();

    builder.AddVdc("Vdd", vdd, 0, 15.0)
        .AddVdc("Vee", vee, 0, -15.0)
        .AddVdc("Vin", in, 0, 0.0)
        .AddIdc("Isink", out, vee, i_sink_amps)
        .AddIdc("Itest", 0, out, 0.0, 1.0, 0.0)
        .AddOtaBuffer("U1B", in, vdd, out);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    auto ac =
        Nodalys::ComputeACSweep(*circuit, {.StartFrequency = 100.0, .StopFrequency = 100.0, .PointsPerDecade = 1});
    REQUIRE(ac.has_value());
    return std::pow(10.0, ac->NodeMagnitudesDecibels[static_cast<std::size_t>(out)][0] / 20.0);
}

} // namespace

TEST_CASE("OTA buffer rejects invalid Gummel-Poon parameters at build time", "[ota][ota_buffer]") {
    const auto expect_error = [](const Nodalys::OtaBufferParameters &params, const std::string &snippet) {
        Nodalys::CircuitBuilder builder;
        const Nodalys::NodeId in = builder.AddNode();
        const Nodalys::NodeId vdd = builder.AddNode();
        const Nodalys::NodeId out = builder.AddNode();
        builder.AddOtaBuffer("U1B", in, vdd, out, params);
        const auto circuit = builder.Build();
        REQUIRE_FALSE(circuit.has_value());
        CHECK_THAT(circuit.error(), ContainsSubstring(snippet));
    };

    Nodalys::OtaBufferParameters bad;
    bad.SaturationCurrent = 0.0;
    expect_error(bad, "saturation current");

    bad = {};
    bad.ForwardBeta = -10.0;
    expect_error(bad, "forward beta");

    bad = {};
    bad.OutputAreaScale = 0.0;
    expect_error(bad, "area scale");

    bad = {};
    bad.EarlyVoltage = -1.0;
    expect_error(bad, "Early voltage");

    bad = {};
    bad.EmitterResistance = -1.0;
    expect_error(bad, "resistances");

    bad = {};
    bad.TransitTime = -1e-9;
    expect_error(bad, "transit time");
}

TEST_CASE("OTA buffer reproduces LM13700 DC level shift, input loading, and load-dependent output impedance",
          "[ota][ota_buffer]") {
    // SNOSBW2 reference condition: +/-15 V supplies, R_OUT = 5 kOhm to V-.
    const auto ref_op = SolveResistorLoadOp(0.0, 5.0e3);
    const double vout_5k = ref_op.NodeVoltages[4];
    const double shift_5k = 0.0 - vout_5k;
    const double i_in_5k = FindCurrent(ref_op, "U1B.IN");
    const double i_vdd_5k = FindCurrent(ref_op, "U1B.VDD");
    const double i_out_5k = FindCurrent(ref_op, "U1B.OUT");
    CHECK(shift_5k > 1.1);
    CHECK(shift_5k < 1.55);
    CHECK(i_in_5k > 0.1e-6);
    CHECK(i_in_5k < 2.0e-6); // SNOSBW2 max input bias current is 2.0 uA.
    CHECK(i_vdd_5k > 2.5e-3);
    // Default Newton tolerance (RelTol = 1e-3) leaves ~nA residual on the internal Darlington node at 2.7 mA load
    CHECK_THAT(i_in_5k + i_vdd_5k + i_out_5k, WithinAbs(0.0, 1e-7));

    // Lighter resistive loads reduce I_E and therefore lower the 2 * V_BE DC level shift.
    const double shift_10k = 0.0 - SolveResistorLoadOp(0.0, 10.0e3).NodeVoltages[4];
    const double shift_100k = 0.0 - SolveResistorLoadOp(0.0, 100.0e3).NodeVoltages[4];
    CHECK(shift_100k < shift_10k);
    CHECK(shift_10k < shift_5k);

    // Current-sink sweep confirms monotonic 2 * V_BE rise across 0.5 mA -> 2.7 mA -> 10 mA.
    const double shift_half_ma = 0.0 - SolveCurrentSinkOp(0.0, 0.5e-3).NodeVoltages[4];
    const double shift_nom_ma = 0.0 - SolveCurrentSinkOp(0.0, 2.7e-3).NodeVoltages[4];
    const double shift_ten_ma = 0.0 - SolveCurrentSinkOp(0.0, 10.0e-3).NodeVoltages[4];
    CHECK(shift_half_ma < shift_nom_ma);
    CHECK(shift_nom_ma < shift_ten_ma);

    // High-Z source loading: 150 kOhm driving BUF.IN loses less than 0.15 V to Darlington base current.
    const auto loaded_src_op = SolveResistorLoadOp(0.0, 5.0e3, 15.0, -15.0, 150.0e3);
    CHECK(std::abs(loaded_src_op.NodeVoltages[1]) < 0.15);

    // Output impedance drops as emitter sink current increases.
    const double r_out_half_ma = MeasureOutputImpedance(0.5e-3);
    const double r_out_nom_ma = MeasureOutputImpedance(2.7e-3);
    const double r_out_ten_ma = MeasureOutputImpedance(10.0e-3);
    CHECK(r_out_ten_ma < r_out_nom_ma);
    CHECK(r_out_nom_ma < r_out_half_ma);
    CHECK(r_out_nom_ma > 5.0);
    CHECK(r_out_nom_ma < 100.0);
}

TEST_CASE("OTA buffer handles rail swing, clipping, unloaded convergence, and exact AC/transient KCL",
          "[ota][ota_buffer]") {
    // Positive swing reaches near V+ (SNOSBW2 guarantees >= 10 V at +/-15 V with 5 kOhm to V-).
    const auto pos_op = SolveResistorLoadOp(14.5, 5.0e3);
    CHECK(pos_op.NodeVoltages[4] > 12.5);
    CHECK(pos_op.NodeVoltages[4] < 14.5);

    // Negative swing clips cleanly at the pull-down floor (V-) with buffer cut off (~nA Gmin/cutoff leakage at 30 V).
    const auto neg_op = SolveResistorLoadOp(-15.0, 5.0e3);
    CHECK_THAT(neg_op.NodeVoltages[4], WithinAbs(-15.0, 1e-3));
    CHECK(std::abs(FindCurrent(neg_op, "U1B.VDD")) < 1e-8);

    // High-Z load (1 MOhm) and open-output (unconnected) buffer both converge with ~0 idle current.
    const auto high_z_op = SolveResistorLoadOp(0.0, 1.0e6);
    CHECK(std::isfinite(high_z_op.NodeVoltages[4]));
    CHECK(std::abs(FindCurrent(high_z_op, "U1B.VDD")) < 20e-6);

    {
        Nodalys::CircuitBuilder builder;
        const Nodalys::NodeId in = builder.AddNode();
        const Nodalys::NodeId vdd = builder.AddNode();
        const Nodalys::NodeId out = builder.AddNode();
        builder.AddVdc("Vdd", vdd, 0, 15.0).AddVdc("Vin", in, 0, 0.0).AddOtaBuffer("U1B", in, vdd, out);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto open_op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE(open_op.has_value());
        CHECK(std::abs(FindCurrent(*open_op, "U1B.VDD")) < 1e-8);
        CHECK(std::abs(FindCurrent(*open_op, "U1B.IN")) < 1e-8);
        CHECK(std::abs(FindCurrent(*open_op, "U1B.OUT")) < 1e-8);
    }

    // Exact 3-terminal KCL in AC analysis.
    {
        Nodalys::CircuitBuilder builder;
        const Nodalys::NodeId in = builder.AddNode();
        const Nodalys::NodeId vdd = builder.AddNode();
        const Nodalys::NodeId vee = builder.AddNode();
        const Nodalys::NodeId out = builder.AddNode();
        builder.AddVdc("Vdd", vdd, 0, 15.0)
            .AddVdc("Vee", vee, 0, -15.0)
            .AddVdc("Vin", in, 0, 0.0, 1.0, 0.0)
            .AddResistor("Rload", out, vee, 5.0e3)
            .AddOtaBuffer("U1B", in, vdd, out);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto ac =
            Nodalys::ComputeACSweep(*circuit,
                                    {.StartFrequency = 100.0, .StopFrequency = 100.0e3, .PointsPerDecade = 1});
        REQUIRE(ac.has_value());
        for (std::size_t i = 0; i < ac->Frequencies.size(); ++i) {
            const std::complex<double> kcl =
                FindAcCurrent(*ac, "U1B.IN", i) + FindAcCurrent(*ac, "U1B.VDD", i) + FindAcCurrent(*ac, "U1B.OUT", i);
            CHECK(std::abs(kcl) < 1e-9);
        }
    }

    // Transient asymmetric negative slew into capacitive load: falling edge is limited by -I_sink / C_L.
    {
        constexpr double I_SINK = 0.5e-3;
        constexpr double C_LOAD = 100.0e-9; // Expected negative slew: -5,000 V/s = -5 V/ms.
        Nodalys::CircuitBuilder builder;
        const Nodalys::NodeId in = builder.AddNode();
        const Nodalys::NodeId vdd = builder.AddNode();
        const Nodalys::NodeId vee = builder.AddNode();
        const Nodalys::NodeId out = builder.AddNode();
        const Nodalys::PulseParameters step{.Low = 5.0,
                                            .High = -5.0,
                                            .Delay = 0.1e-3,
                                            .RiseTime = 1.0e-6,
                                            .FallTime = 1.0e-6,
                                            .Width = 2.0e-3,
                                            .Period = 4.0e-3};
        builder.AddVdc("Vdd", vdd, 0, 15.0)
            .AddVdc("Vee", vee, 0, -15.0)
            .AddVpulse("Vin", in, 0, step)
            .AddIdc("Isink", out, vee, I_SINK)
            .AddCapacitor("Cload", out, 0, C_LOAD)
            .AddOtaBuffer("U1B", in, vdd, out);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 0.6e-3, .TimeStep = 10.0e-6});
        REQUIRE(tran.has_value());
        for (std::size_t i = 0; i < tran->Times.size(); ++i) {
            const double kcl = FindTraceSample(*tran, "U1B.IN", i) + FindTraceSample(*tran, "U1B.VDD", i)
                             + FindTraceSample(*tran, "U1B.OUT", i);
            CHECK(std::abs(kcl) < 1e-8);
        }
        const auto sample_at = [&](const double t_target) {
            const auto it = std::lower_bound(tran->Times.begin(), tran->Times.end(), t_target);
            const auto idx = static_cast<std::size_t>(std::distance(tran->Times.begin(), it));
            return std::pair{tran->Times[idx], tran->NodeVoltages[static_cast<std::size_t>(out)][idx]};
        };
        const auto [t1, v1] = sample_at(0.2e-3);
        const auto [t2, v2] = sample_at(0.5e-3);
        const double measured_slew = (v2 - v1) / (t2 - t1);
        CHECK_THAT(measured_slew, WithinRel(-I_SINK / C_LOAD, 0.05));
    }
}

TEST_CASE("OTA buffer bias stays independent of paired OTA I_ABC and direct OTA output stays accessible",
          "[ota][ota_buffer]") {
    const auto run_paired = [](const double i_abc_amps) {
        Nodalys::CircuitBuilder builder;
        const Nodalys::NodeId in_pos = builder.AddNode();
        const Nodalys::NodeId i_abc = builder.AddNode();
        const Nodalys::NodeId vdd = builder.AddNode();
        const Nodalys::NodeId vee = builder.AddNode();
        const Nodalys::NodeId ota_out = builder.AddNode();
        const Nodalys::NodeId buf_out = builder.AddNode();
        builder.AddVdc("Vdd", vdd, 0, 15.0)
            .AddVdc("Vee", vee, 0, -15.0)
            .AddVdc("Vin", in_pos, 0, 0.0)
            .AddIdc("Iabc", 0, i_abc, i_abc_amps)
            .AddResistor("Rota", ota_out, 0, 150.0e3)
            .AddResistor("Rbuf", buf_out, vee, 5.0e3)
            .AddOta("U1A", in_pos, 0, i_abc, vdd, vee, ota_out)
            .AddOtaBuffer("U1B", ota_out, vdd, buf_out);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE(op.has_value());
        return std::pair{op->NodeVoltages[static_cast<std::size_t>(ota_out)],
                         op->NodeVoltages[static_cast<std::size_t>(buf_out)]};
    };

    const auto [ota_low, buf_low] = run_paired(20.0e-6);
    const auto [ota_high, buf_high] = run_paired(500.0e-6);
    CHECK_THAT(ota_low - buf_low, WithinAbs(ota_high - buf_high, 1e-3));
}
