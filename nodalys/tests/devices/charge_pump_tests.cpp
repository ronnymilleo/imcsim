/**
 * @file    charge_pump_tests.cpp
 * @brief   Tests for DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044) devices covering validation, FAST_AVERAGED
 *          doubler/inverter regulation, current reflection and KCL, SWITCHED transient startup and ripple, AC
 *          impedance, HB/PZ refusals, and composed single-converter dual-rail characterization.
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

SteadyStats MeasureWindowStats(const Nodalys::TransientResult &tr,
                               const int node,
                               const double t_start,
                               const double t_end = std::numeric_limits<double>::infinity()) {
    const std::vector<double> &times = tr.Times;
    const std::vector<double> &values = tr.NodeVoltages[static_cast<std::size_t>(node)];
    double sum = 0.0;
    double min_v = std::numeric_limits<double>::infinity();
    double max_v = -std::numeric_limits<double>::infinity();
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= t_start && times[i] <= t_end) {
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

/// Nominal supply voltage of the Klon-style dual-rail test bench, in Volts.
constexpr double DUAL_RAIL_VDD_VOLTS = 9.0;
/// Capacitance of both flying and reservoir capacitors in the dual-rail test bench, in Farads.
constexpr double DUAL_RAIL_CAP_FARADS = 10.0e-6;
/// Light-load resistance representing an essentially unloaded rail, in Ohms.
constexpr double LIGHT_LOAD_OHMS = 100.0e3;
/// Finite supply source resistance used to probe supply-mediated cross-rail coupling, in Ohms.
constexpr double FINITE_SOURCE_OHMS = 10.0;
/// Nominal TC1044SCPA pump frequency used in the baseline dual-rail tests, in Hertz.
constexpr double TC1044_BASE_PUMP_HZ = 10.0e3;
/// Default transient stop time for steady-state dual-rail runs, in seconds.
constexpr double DUAL_RAIL_STOP_SECONDS = 25.0e-3;
/// Default start of the steady-state averaging window, in seconds.
constexpr double DUAL_RAIL_TAIL_START_SECONDS = 20.0e-3;
/// Extended stop time for lightly loaded runs so reservoir capacitors settle before measuring power balance.
constexpr double LIGHT_LOAD_STOP_SECONDS = 40.0e-3;
/// Extended tail start for lightly loaded runs, in seconds.
constexpr double LIGHT_LOAD_TAIL_START_SECONDS = 35.0e-3;
/// Coarse transient step for dual-rail runs, in seconds.
constexpr double DUAL_RAIL_STEP_COARSE_SECONDS = 5.0e-6;
/// Fine transient step for step-size convergence checks, in seconds.
constexpr double DUAL_RAIL_STEP_FINE_SECONDS = 1.0e-6;
/// Upper bound on terminal KCL sum after per-channel dense-output clamping on uniform grid points, in Amperes.
constexpr double DENSE_OUTPUT_KCL_TOL_AMPS = 1.0e-8;
/// Real 1N5817 zero-bias junction capacitance, in Farads.
constexpr double SCHOTTKY_1N5817_CJO_FARADS = 110.0e-12;

/// Node assignment for the composed single-converter dual-rail circuit.
struct DualRailNodes {
    int Src = 1;
    int Vdd = 2;
    int CapP = 3;
    int CapN = 4;
    int VoutNeg = 5;
    int Junc = 6;
    int VoutPos = 7;
    int CtrlNeg = 8;
    int NegStep = 9;
    int CtrlPos = 10;
    int PosStep = 11;
};

/// Configuration for building the composed single-converter dual-rail test bench.
struct DualRailConfig {
    Nodalys::ChargePumpSimulationMode Mode = Nodalys::ChargePumpSimulationMode::SWITCHED;
    double SupplyVolts = DUAL_RAIL_VDD_VOLTS;
    double SourceResistance = 0.0;
    double PumpFrequencyHz = TC1044_BASE_PUMP_HZ;
    double NegLoadOhms = LIGHT_LOAD_OHMS;
    double PosLoadOhms = LIGHT_LOAD_OHMS;
    bool HasNegLoadStep = false;
    bool HasPosLoadStep = false;
    double StepLoadOhms = 1.5e3;
    double StepDelaySeconds = 15.0e-3;
    double StepWidthSeconds = 20.0e-3;
    /// Junction capacitance for D1/D2; 0 eliminates 2 ns switching displacement spikes during uniform-grid integration.
    double DiodeCjoFarads = SCHOTTKY_1N5817_CJO_FARADS;
};

/// Aggregate steady-state metrics captured from a dual-rail transient run.
struct DualRailMetrics {
    SteadyStats NegRail;
    SteadyStats PosRail;
    SteadyStats VddRail;
    double MaxAbsKcl = 0.0;
    double AvgInputCurrent = 0.0;
    double AvgPumpVddCurrent = 0.0;
    double AvgInputPower = 0.0;
    double AvgNegLoadPower = 0.0;
    double AvgPosLoadPower = 0.0;
    double AvgCapStoredPower = 0.0;
    double Efficiency = 0.0;
};

Nodalys::DiodeParameters MakeSchottky1N5817(const double junction_capacitance = SCHOTTKY_1N5817_CJO_FARADS) {
    // Matches Core's 1N5817 model (onsemi 1N5817/D)
    return {
        .SaturationCurrent = 31.7e-6,
        .EmissionCoefficient = 1.15,
        .SeriesResistance = 0.042,
        .BreakdownVoltage = 20.0,
        .BreakdownCurrent = 1.0e-3,
        .JunctionCapacitance = junction_capacitance,
        .JunctionPotential = 0.3,
        .GradingCoefficient = 0.35,
    };
}

Nodalys::ChargePumpParameters MakeTc1044InverterParams(const Nodalys::ChargePumpSimulationMode mode,
                                                       const double pump_freq_hz = TC1044_BASE_PUMP_HZ) {
    return {
        .Topology = Nodalys::ChargePumpTopology::INVERTER,
        .SimulationMode = mode,
        .SwitchingFrequencyHz = pump_freq_hz,
        .OutputResistance = 65.0,
        .SwitchResistance = 20.0,
        .DiodeDrop = 0.35,
        .QuiescentCurrent = 160.0e-6,
        .MaxOutputCurrent = 0.025,
    };
}

const std::vector<double> &FindTrace(const Nodalys::TransientResult &tr, const std::string &name) {
    const auto it = std::ranges::find(tr.Currents, name, &Nodalys::ComponentTrace::Name);
    REQUIRE(it != tr.Currents.end());
    return it->Values;
}

double AverageWindow(const std::vector<double> &times,
                     const std::vector<double> &values,
                     const double t_start,
                     const double t_end) {
    double integral = 0.0;
    double span = 0.0;
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i - 1] >= t_start && times[i] <= t_end) {
            const double dt = times[i] - times[i - 1];
            integral += 0.5 * (values[i - 1] + values[i]) * dt;
            span += dt;
        }
    }
    REQUIRE(span > 0.0);
    return integral / span;
}

double AverageBranchPower(const Nodalys::TransientResult &tr,
                          const int pos_node,
                          const int neg_node,
                          const std::vector<double> &current,
                          const double t_start,
                          const double t_end) {
    const std::vector<double> &times = tr.Times;
    const std::vector<double> &v_pos = tr.NodeVoltages[static_cast<std::size_t>(pos_node)];
    const std::vector<double> &v_neg = tr.NodeVoltages[static_cast<std::size_t>(neg_node)];
    double integral = 0.0;
    double span = 0.0;
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i - 1] >= t_start && times[i] <= t_end) {
            const double dt = times[i] - times[i - 1];
            const double p_prev = (v_pos[i - 1] - v_neg[i - 1]) * current[i - 1];
            const double p_curr = (v_pos[i] - v_neg[i]) * current[i];
            integral += 0.5 * (p_prev + p_curr) * dt;
            span += dt;
        }
    }
    REQUIRE(span > 0.0);
    return integral / span;
}

double
AverageSquaredVoltage(const Nodalys::TransientResult &tr, const int node, const double t_start, const double t_end) {
    const std::vector<double> &times = tr.Times;
    const std::vector<double> &v = tr.NodeVoltages[static_cast<std::size_t>(node)];
    double integral = 0.0;
    double span = 0.0;
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i - 1] >= t_start && times[i] <= t_end) {
            const double dt = times[i] - times[i - 1];
            integral += 0.5 * (v[i - 1] * v[i - 1] + v[i] * v[i]) * dt;
            span += dt;
        }
    }
    REQUIRE(span > 0.0);
    return integral / span;
}

double CapEnergyAt(const Nodalys::TransientResult &tr, const std::size_t idx, const int node_a, const int node_b) {
    const double dv =
        tr.NodeVoltages[static_cast<std::size_t>(node_a)][idx] - tr.NodeVoltages[static_cast<std::size_t>(node_b)][idx];
    return 0.5 * DUAL_RAIL_CAP_FARADS * dv * dv;
}

std::size_t FindFirstIndexAtOrAfter(const std::vector<double> &times, const double target) {
    const auto it = std::ranges::lower_bound(times, target);
    REQUIRE(it != times.end());
    return static_cast<std::size_t>(it - times.begin());
}

std::size_t FindLastIndexAtOrBefore(const std::vector<double> &times, const double target) {
    const auto it = std::ranges::upper_bound(times, target);
    REQUIRE(it != times.begin());
    return static_cast<std::size_t>((it - times.begin()) - 1);
}

void AddLoadStepBranch(Nodalys::CircuitBuilder &builder,
                       const std::string &prefix,
                       const int rail_node,
                       const int ctrl_node,
                       const int switched_node,
                       const DualRailConfig &config) {
    constexpr double SWITCH_RISE_FALL_SECONDS = 1.0e-6;
    constexpr double SWITCH_THRESHOLD_VOLTS = 2.5;
    constexpr double SWITCH_HYSTERESIS_VOLTS = 0.1;
    constexpr double SWITCH_ON_OHMS = 0.01;
    constexpr double SWITCH_OFF_OHMS = 1.0e9;

    const Nodalys::PulseParameters pulse{
        .Low = 0.0,
        .High = 5.0,
        .Delay = config.StepDelaySeconds,
        .RiseTime = SWITCH_RISE_FALL_SECONDS,
        .FallTime = SWITCH_RISE_FALL_SECONDS,
        .Width = config.StepWidthSeconds,
        .Period = 2.0 * (config.StepDelaySeconds + config.StepWidthSeconds),
    };
    builder.AddVpulse("V" + prefix, ctrl_node, 0, pulse);
    builder.AddSwitch("S" + prefix,
                      rail_node,
                      switched_node,
                      ctrl_node,
                      0,
                      {.Threshold = SWITCH_THRESHOLD_VOLTS,
                       .Hysteresis = SWITCH_HYSTERESIS_VOLTS,
                       .OnResistance = SWITCH_ON_OHMS,
                       .OffResistance = SWITCH_OFF_OHMS});
    builder.AddResistor("R" + prefix, switched_node, 0, config.StepLoadOhms);
}

Nodalys::Circuit BuildDualRailCircuit(const DualRailConfig &config) {
    const DualRailNodes n{};
    const int node_count = (config.HasNegLoadStep || config.HasPosLoadStep) ? n.PosStep : n.VoutPos;
    const int vdd_source_node = config.SourceResistance > 0.0 ? n.Src : n.Vdd;
    const Nodalys::DiodeParameters schottky = MakeSchottky1N5817(config.DiodeCjoFarads);

    Nodalys::CircuitBuilder builder(node_count);
    builder.AddVdc("Vdd", vdd_source_node, 0, config.SupplyVolts, 1.0);
    if (config.SourceResistance > 0.0) {
        builder.AddResistor("Rsrc", n.Src, n.Vdd, config.SourceResistance);
    }

    // Inverter IC wired with external flying capacitor and diode-capacitor positive multiplier on CAP_P
    builder.AddChargePump("Ucp",
                          n.Vdd,
                          0,
                          n.CapP,
                          n.CapN,
                          n.VoutNeg,
                          MakeTc1044InverterParams(config.Mode, config.PumpFrequencyHz));
    builder.AddCapacitor("Cfly1", n.CapP, n.CapN, DUAL_RAIL_CAP_FARADS);
    builder.AddCapacitor("CresNeg", n.VoutNeg, 0, DUAL_RAIL_CAP_FARADS);
    builder.AddCapacitor("Cfly2", n.CapP, n.Junc, DUAL_RAIL_CAP_FARADS);
    builder.AddDiode("D1", n.Vdd, n.Junc, schottky);
    builder.AddDiode("D2", n.Junc, n.VoutPos, schottky);
    builder.AddCapacitor("CresPos", n.VoutPos, 0, DUAL_RAIL_CAP_FARADS);
    builder.AddResistor("Rneg", n.VoutNeg, 0, config.NegLoadOhms);
    builder.AddResistor("Rpos", n.VoutPos, 0, config.PosLoadOhms);

    if (config.HasNegLoadStep) {
        AddLoadStepBranch(builder, "NegStep", n.VoutNeg, n.CtrlNeg, n.NegStep, config);
    }
    if (config.HasPosLoadStep) {
        AddLoadStepBranch(builder, "PosStep", n.VoutPos, n.CtrlPos, n.PosStep, config);
    }

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

double ComputeMaxChargePumpKcl(const Nodalys::TransientResult &tr) {
    const std::vector<double> &i_vdd = FindTrace(tr, "Ucp.VDD");
    const std::vector<double> &i_gnd = FindTrace(tr, "Ucp.GND");
    const std::vector<double> &i_capp = FindTrace(tr, "Ucp.CAP_P");
    const std::vector<double> &i_capn = FindTrace(tr, "Ucp.CAP_N");
    const std::vector<double> &i_vout = FindTrace(tr, "Ucp.VOUT");
    double max_abs = 0.0;
    for (std::size_t i = 0; i < tr.Times.size(); ++i) {
        const double sum = i_vdd[i] + i_gnd[i] + i_capp[i] + i_capn[i] + i_vout[i];
        max_abs = std::max(max_abs, std::abs(sum));
    }
    return max_abs;
}

double TotalDualRailCapEnergy(const Nodalys::TransientResult &tr, const std::size_t idx) {
    const DualRailNodes n{};
    return CapEnergyAt(tr, idx, n.CapP, n.CapN) + CapEnergyAt(tr, idx, n.VoutNeg, 0)
         + CapEnergyAt(tr, idx, n.CapP, n.Junc) + CapEnergyAt(tr, idx, n.VoutPos, 0);
}

DualRailMetrics MeasureDualRailMetrics(const Nodalys::TransientResult &tr,
                                       const DualRailConfig &config,
                                       const double t_start,
                                       const double t_end) {
    const DualRailNodes n{};
    const int src_node = config.SourceResistance > 0.0 ? n.Src : n.Vdd;
    const std::vector<double> &i_src = FindTrace(tr, "Vdd");
    const std::vector<double> &i_pump_vdd = FindTrace(tr, "Ucp.VDD");

    std::vector<double> i_supply_out(i_src.size(), 0.0);
    for (std::size_t i = 0; i < i_src.size(); ++i) {
        // Independent source branch current is positive from + to -, so delivered current is negated
        i_supply_out[i] = -i_src[i];
    }

    const std::size_t i_start = FindFirstIndexAtOrAfter(tr.Times, t_start);
    const std::size_t i_end = FindLastIndexAtOrBefore(tr.Times, t_end);
    const double dt_window = tr.Times[i_end] - tr.Times[i_start];
    REQUIRE(dt_window > 0.0);
    const double delta_energy = TotalDualRailCapEnergy(tr, i_end) - TotalDualRailCapEnergy(tr, i_start);

    const double avg_p_in = AverageBranchPower(tr, src_node, 0, i_supply_out, t_start, t_end);
    const double avg_p_neg = AverageSquaredVoltage(tr, n.VoutNeg, t_start, t_end) / config.NegLoadOhms;
    const double avg_p_pos = AverageSquaredVoltage(tr, n.VoutPos, t_start, t_end) / config.PosLoadOhms;
    const double avg_p_cap = delta_energy / dt_window;
    const double net_p_in = avg_p_in - avg_p_cap;

    return {
        .NegRail = MeasureWindowStats(tr, n.VoutNeg, t_start, t_end),
        .PosRail = MeasureWindowStats(tr, n.VoutPos, t_start, t_end),
        .VddRail = MeasureWindowStats(tr, n.Vdd, t_start, t_end),
        .MaxAbsKcl = ComputeMaxChargePumpKcl(tr),
        .AvgInputCurrent = AverageWindow(tr.Times, i_supply_out, t_start, t_end),
        .AvgPumpVddCurrent = AverageWindow(tr.Times, i_pump_vdd, t_start, t_end),
        .AvgInputPower = avg_p_in,
        .AvgNegLoadPower = avg_p_neg,
        .AvgPosLoadPower = avg_p_pos,
        .AvgCapStoredPower = avg_p_cap,
        .Efficiency = net_p_in > 0.0 ? (avg_p_neg + avg_p_pos) / net_p_in : 0.0,
    };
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

    const SteadyStats tail = MeasureWindowStats(*tr, 4, 2.5e-3);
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

    const SteadyStats tail = MeasureWindowStats(*tr, 4, 2.5e-3);
    INFO("SWITCHED inverter steady avg=" << tail.Average << " V, ripple=" << tail.RippleVpp << " Vpp");
    CHECK(tail.Average < -8.0);
    CHECK(tail.Average > -9.05);
    CHECK(tail.RippleVpp > 0.01);
}

TEST_CASE("Composed SWITCHED inverter generates dual rails across load cases with exact KCL and power balance",
          "[charge_pump]") {
    struct LoadCase {
        const char *Label;
        double NegOhms;
        double PosOhms;
        double StopSeconds;
        double TailStartSeconds;
        double DiodeCjo;
    };

    const std::vector<LoadCase> cases = {
        {"light_both_100k_cjo110p",
         LIGHT_LOAD_OHMS,
         LIGHT_LOAD_OHMS,
         LIGHT_LOAD_STOP_SECONDS,
         LIGHT_LOAD_TAIL_START_SECONDS,
         SCHOTTKY_1N5817_CJO_FARADS},
        {"light_both_100k_cjo0",
         LIGHT_LOAD_OHMS,
         LIGHT_LOAD_OHMS,
         LIGHT_LOAD_STOP_SECONDS,
         LIGHT_LOAD_TAIL_START_SECONDS,
         0.0},
        {"neg_only_1k_cjo0", 1.0e3, LIGHT_LOAD_OHMS, DUAL_RAIL_STOP_SECONDS, DUAL_RAIL_TAIL_START_SECONDS, 0.0},
        {"pos_only_2k_cjo0", LIGHT_LOAD_OHMS, 2.0e3, DUAL_RAIL_STOP_SECONDS, DUAL_RAIL_TAIL_START_SECONDS, 0.0},
        {"klon_asymmetric_1k8_2k2_cjo0", 1.8e3, 2.2e3, DUAL_RAIL_STOP_SECONDS, DUAL_RAIL_TAIL_START_SECONDS, 0.0},
        {"klon_asymmetric_1k8_2k2_cjo110p",
         1.8e3,
         2.2e3,
         DUAL_RAIL_STOP_SECONDS,
         DUAL_RAIL_TAIL_START_SECONDS,
         SCHOTTKY_1N5817_CJO_FARADS},
    };

    for (const LoadCase &load : cases) {
        const DualRailConfig config{
            .Mode = Nodalys::ChargePumpSimulationMode::SWITCHED,
            .NegLoadOhms = load.NegOhms,
            .PosLoadOhms = load.PosOhms,
            .DiodeCjoFarads = load.DiodeCjo,
        };
        Nodalys::Circuit circuit = BuildDualRailCircuit(config);
        const auto tr = Nodalys::ComputeTransient(circuit,
                                                  {.StopTime = load.StopSeconds,
                                                   .TimeStep = DUAL_RAIL_STEP_COARSE_SECONDS,
                                                   .MaxStep = DUAL_RAIL_STEP_COARSE_SECONDS});
        REQUIRE(tr.has_value());
        const DualRailMetrics m = MeasureDualRailMetrics(*tr, config, load.TailStartSeconds, load.StopSeconds);

        INFO("Case " << load.Label << ": Vneg=" << m.NegRail.Average << " V (" << m.NegRail.RippleVpp
                     << " Vpp), Vpos=" << m.PosRail.Average << " V (" << m.PosRail.RippleVpp
                     << " Vpp), Vdd=" << m.VddRail.Average << " V, Iin=" << m.AvgInputCurrent
                     << " A, Ipump=" << m.AvgPumpVddCurrent << " A, Pin=" << m.AvgInputPower
                     << " W, Pneg=" << m.AvgNegLoadPower << " W, Ppos=" << m.AvgPosLoadPower
                     << " W, Pcap=" << m.AvgCapStoredPower << " W, eta=" << m.Efficiency << ", maxKCL=" << m.MaxAbsKcl);
        CHECK(m.NegRail.Average < -7.0);
        CHECK(m.NegRail.Average > -9.05);
        CHECK(m.PosRail.Average > 14.0);
        CHECK(m.PosRail.Average < 17.9);
        CHECK_THAT(m.MaxAbsKcl, WithinAbs(0.0, DENSE_OUTPUT_KCL_TOL_AMPS));
        CHECK(m.AvgInputPower > m.AvgNegLoadPower + m.AvgPosLoadPower + m.AvgCapStoredPower);
        CHECK(m.Efficiency < 1.0);

        if (load.DiodeCjo == 0.0) {
            CHECK(m.Efficiency > 0.5);
        }
        if (std::string(load.Label) == "light_both_100k_cjo0") {
            // Single quiescent draw (160 uA) + reflected loads (~90 uA neg + ~356 uA pos) + diode reverse leakage
            CHECK(m.AvgInputCurrent > 160.0e-6);
            CHECK(m.AvgInputCurrent < 1.0e-3);
        }
    }
}

TEST_CASE("Composed SWITCHED inverter characterizes cross-rail load step coupling with ideal and resistive supply",
          "[charge_pump]") {
    constexpr double STEP_DELAY = 15.0e-3;
    constexpr double STEP_STOP = 30.0e-3;
    constexpr double PRE_START = 12.0e-3;
    constexpr double PRE_END = 14.9e-3;
    constexpr double POST_START = 25.0e-3;
    constexpr double POST_END = 29.9e-3;

    struct StepCase {
        const char *Label;
        bool StepNeg;
        double SourceOhms;
    };

    const std::vector<StepCase> cases = {
        {"neg_step_ideal_vdd", true, 0.0},
        {"neg_step_10ohm_vdd", true, FINITE_SOURCE_OHMS},
        {"pos_step_ideal_vdd", false, 0.0},
        {"pos_step_10ohm_vdd", false, FINITE_SOURCE_OHMS},
    };

    for (const StepCase &sc : cases) {
        const DualRailConfig config{
            .Mode = Nodalys::ChargePumpSimulationMode::SWITCHED,
            .SourceResistance = sc.SourceOhms,
            .NegLoadOhms = 10.0e3,
            .PosLoadOhms = 10.0e3,
            .HasNegLoadStep = sc.StepNeg,
            .HasPosLoadStep = !sc.StepNeg,
            .StepLoadOhms = 1.5e3,
            .StepDelaySeconds = STEP_DELAY,
            .StepWidthSeconds = 20.0e-3,
            .DiodeCjoFarads = 0.0,
        };
        Nodalys::Circuit circuit = BuildDualRailCircuit(config);
        const auto tr = Nodalys::ComputeTransient(circuit,
                                                  {.StopTime = STEP_STOP,
                                                   .TimeStep = DUAL_RAIL_STEP_COARSE_SECONDS,
                                                   .MaxStep = DUAL_RAIL_STEP_COARSE_SECONDS});
        REQUIRE(tr.has_value());

        const DualRailMetrics pre = MeasureDualRailMetrics(*tr, config, PRE_START, PRE_END);
        const DualRailMetrics post = MeasureDualRailMetrics(*tr, config, POST_START, POST_END);
        const double dv_neg = post.NegRail.Average - pre.NegRail.Average;
        const double dv_pos = post.PosRail.Average - pre.PosRail.Average;
        const double dv_vdd = post.VddRail.Average - pre.VddRail.Average;

        INFO("Step " << sc.Label << ": pre(Vneg=" << pre.NegRail.Average << ", Vpos=" << pre.PosRail.Average
                     << ", Vdd=" << pre.VddRail.Average << "), post(Vneg=" << post.NegRail.Average << ", Vpos="
                     << post.PosRail.Average << ", Vdd=" << post.VddRail.Average << "), delta(Vneg=" << dv_neg
                     << ", Vpos=" << dv_pos << ", Vdd=" << dv_vdd << "), maxKCL=" << post.MaxAbsKcl);
        CHECK_THAT(post.MaxAbsKcl, WithinAbs(0.0, DENSE_OUTPUT_KCL_TOL_AMPS));
        if (sc.StepNeg) {
            CHECK(dv_neg > 0.5);
            CHECK(dv_pos < -0.1);
        } else {
            CHECK(dv_pos < -0.5);
            CHECK(dv_neg > 0.1);
        }
    }
}

TEST_CASE("Composed SWITCHED inverter dual-rail steady state converges under smaller MaxStep", "[charge_pump]") {
    const DualRailConfig config{
        .Mode = Nodalys::ChargePumpSimulationMode::SWITCHED,
        .NegLoadOhms = 1.8e3,
        .PosLoadOhms = 2.2e3,
        .DiodeCjoFarads = 0.0,
    };
    Nodalys::Circuit circuit = BuildDualRailCircuit(config);

    const auto tr_coarse = Nodalys::ComputeTransient(circuit,
                                                     {.StopTime = DUAL_RAIL_STOP_SECONDS,
                                                      .TimeStep = DUAL_RAIL_STEP_COARSE_SECONDS,
                                                      .MaxStep = DUAL_RAIL_STEP_COARSE_SECONDS});
    const auto tr_fine = Nodalys::ComputeTransient(circuit,
                                                   {.StopTime = DUAL_RAIL_STOP_SECONDS,
                                                    .TimeStep = DUAL_RAIL_STEP_FINE_SECONDS,
                                                    .MaxStep = DUAL_RAIL_STEP_FINE_SECONDS});
    REQUIRE(tr_coarse.has_value());
    REQUIRE(tr_fine.has_value());

    const DualRailMetrics coarse =
        MeasureDualRailMetrics(*tr_coarse, config, DUAL_RAIL_TAIL_START_SECONDS, DUAL_RAIL_STOP_SECONDS);
    const DualRailMetrics fine =
        MeasureDualRailMetrics(*tr_fine, config, DUAL_RAIL_TAIL_START_SECONDS, DUAL_RAIL_STOP_SECONDS);

    INFO("Coarse(5us): Vneg=" << coarse.NegRail.Average << " (" << coarse.NegRail.RippleVpp
                              << " Vpp), Vpos=" << coarse.PosRail.Average << " (" << coarse.PosRail.RippleVpp
                              << " Vpp), Iin=" << coarse.AvgInputCurrent << " A, eta=" << coarse.Efficiency);
    INFO("Fine(1us):   Vneg=" << fine.NegRail.Average << " (" << fine.NegRail.RippleVpp
                              << " Vpp), Vpos=" << fine.PosRail.Average << " (" << fine.PosRail.RippleVpp
                              << " Vpp), Iin=" << fine.AvgInputCurrent << " A, eta=" << fine.Efficiency);
    CHECK_THAT(coarse.NegRail.Average, WithinAbs(fine.NegRail.Average, 0.05));
    CHECK_THAT(coarse.PosRail.Average, WithinAbs(fine.PosRail.Average, 0.05));
    CHECK_THAT(coarse.AvgInputCurrent, WithinRel(fine.AvgInputCurrent, 0.02));
    CHECK_THAT(fine.MaxAbsKcl, WithinAbs(0.0, DENSE_OUTPUT_KCL_TOL_AMPS));
}

TEST_CASE("FAST_AVERAGED inverter keeps flying-cap pins grounded and cannot drive an external positive doubler",
          "[charge_pump]") {
    const DualRailNodes n{};
    const DualRailConfig config{
        .Mode = Nodalys::ChargePumpSimulationMode::FAST_AVERAGED,
        .NegLoadOhms = 1.8e3,
        .PosLoadOhms = 2.2e3,
    };
    Nodalys::Circuit circuit = BuildDualRailCircuit(config);

    const auto op = Nodalys::ComputeOperatingPoint(circuit);
    REQUIRE(op.has_value());
    const auto tr = Nodalys::ComputeTransient(circuit,
                                              {.StopTime = DUAL_RAIL_STOP_SECONDS,
                                               .TimeStep = DUAL_RAIL_STEP_COARSE_SECONDS,
                                               .MaxStep = DUAL_RAIL_STEP_COARSE_SECONDS});
    REQUIRE(tr.has_value());

    const SteadyStats neg = MeasureWindowStats(*tr, n.VoutNeg, DUAL_RAIL_TAIL_START_SECONDS);
    const SteadyStats pos = MeasureWindowStats(*tr, n.VoutPos, DUAL_RAIL_TAIL_START_SECONDS);
    const SteadyStats cap_p = MeasureWindowStats(*tr, n.CapP, DUAL_RAIL_TAIL_START_SECONDS);
    const SteadyStats cap_n = MeasureWindowStats(*tr, n.CapN, DUAL_RAIL_TAIL_START_SECONDS);

    INFO("FAST_AVERAGED OP: Vneg=" << op->NodeVoltages[n.VoutNeg] << ", Vpos=" << op->NodeVoltages[n.VoutPos]
                                   << ", VcapP=" << op->NodeVoltages[n.CapP] << ", VcapN=" << op->NodeVoltages[n.CapN]);
    INFO("FAST_AVERAGED Tran: Vneg=" << neg.Average << ", Vpos=" << pos.Average << " (" << pos.RippleVpp
                                     << " Vpp), VcapP=" << cap_p.Average << ", VcapN=" << cap_n.Average);
    // Negative rail regulates via the averaged inverter stage
    CHECK(neg.Average < -8.0);
    // Stationary CAP_P/CAP_N tied to GND via AVERAGED_CAP_BLEED cannot pump the external doubler above VDD
    CHECK_THAT(cap_p.Average, WithinAbs(0.0, 0.05));
    CHECK_THAT(cap_n.Average, WithinAbs(0.0, 0.05));
    CHECK(pos.Average < DUAL_RAIL_VDD_VOLTS);
    CHECK(pos.Average > 0.0);
}

TEST_CASE("Composed dual-rail analyses support matrix matches FAST_AVERAGED and SWITCHED modes", "[charge_pump]") {
    const DualRailNodes n{};

    const DualRailConfig fast_cfg{.Mode = Nodalys::ChargePumpSimulationMode::FAST_AVERAGED,
                                  .NegLoadOhms = 1.8e3,
                                  .PosLoadOhms = 2.2e3};
    Nodalys::Circuit fast = BuildDualRailCircuit(fast_cfg);

    const auto op_fast = Nodalys::ComputeOperatingPoint(fast);
    const auto dc_fast =
        Nodalys::ComputeDCSweep(fast, {.SweptSource = "Vdd", .SweptStart = 0.0, .SweptStop = 9.0, .SweptStep = 3.0});
    const auto ac_fast =
        Nodalys::ComputeACSweep(fast, {.StartFrequency = 100.0, .StopFrequency = 10.0e3, .PointsPerDecade = 2});
    const auto pz_fast = Nodalys::ComputePoleZero(fast, {.OutputNode = n.VoutNeg, .InputSource = "Vdd"});
    const auto hb_fast = Nodalys::ComputeHarmonicBalance(fast, {.FundamentalFrequency = 1.0e3, .Harmonics = 3});
    REQUIRE(op_fast.has_value());
    REQUIRE(dc_fast.has_value());
    REQUIRE(ac_fast.has_value());
    CHECK(pz_fast.has_value());
    CHECK(hb_fast.has_value());
    INFO("FAST_AVERAGED matrix: OP(Vneg=" << op_fast->NodeVoltages[n.VoutNeg]
                                          << ", Vpos=" << op_fast->NodeVoltages[n.VoutPos]
                                          << "), DC_pts=" << dc_fast->SweptValues.size()
                                          << ", AC_Vneg_100Hz_dB=" << ac_fast->NodeMagnitudesDecibels[n.VoutNeg][0]
                                          << ", AC_Vpos_100Hz_dB=" << ac_fast->NodeMagnitudesDecibels[n.VoutPos][0]);

    const DualRailConfig sw_cfg{.Mode = Nodalys::ChargePumpSimulationMode::SWITCHED,
                                .NegLoadOhms = 1.8e3,
                                .PosLoadOhms = 2.2e3};
    Nodalys::Circuit sw = BuildDualRailCircuit(sw_cfg);

    const auto op_sw = Nodalys::ComputeOperatingPoint(sw);
    const auto dc_sw =
        Nodalys::ComputeDCSweep(sw, {.SweptSource = "Vdd", .SweptStart = 0.0, .SweptStop = 9.0, .SweptStep = 3.0});
    const auto ac_sw =
        Nodalys::ComputeACSweep(sw, {.StartFrequency = 100.0, .StopFrequency = 10.0e3, .PointsPerDecade = 2});
    const auto pz_sw = Nodalys::ComputePoleZero(sw, {.OutputNode = n.VoutNeg, .InputSource = "Vdd"});
    const auto hb_sw = Nodalys::ComputeHarmonicBalance(sw, {.FundamentalFrequency = 10.0e3, .Harmonics = 3});
    REQUIRE(op_sw.has_value());
    REQUIRE(dc_sw.has_value());
    REQUIRE(ac_sw.has_value());
    CHECK_FALSE(pz_sw.has_value());
    CHECK_FALSE(hb_sw.has_value());
    INFO("SWITCHED matrix: OP(Vneg=" << op_sw->NodeVoltages[n.VoutNeg] << ", Vpos=" << op_sw->NodeVoltages[n.VoutPos]
                                     << "), DC_pts=" << dc_sw->SweptValues.size()
                                     << ", AC_Vneg_100Hz_dB=" << ac_sw->NodeMagnitudesDecibels[n.VoutNeg][0]
                                     << ", AC_Vpos_100Hz_dB=" << ac_sw->NodeMagnitudesDecibels[n.VoutPos][0]);
}
