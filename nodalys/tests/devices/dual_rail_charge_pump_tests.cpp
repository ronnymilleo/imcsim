/**
 * @file    dual_rail_charge_pump_tests.cpp
 * @brief   Tests for the six-terminal single-converter dual-rail charge pump in FAST_AVERAGED and SWITCHED modes.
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

constexpr double VDD_VOLTS = 9.0;
constexpr double CAP_FARADS = 10.0e-6;
constexpr double LIGHT_LOAD_OHMS = 100.0e3;
constexpr double SOURCE_RESISTANCE_OHMS = 10.0;
constexpr double STOP_SECONDS = 25.0e-3;
constexpr double TAIL_START_SECONDS = 20.0e-3;
constexpr double LIGHT_STOP_SECONDS = 40.0e-3;
constexpr double LIGHT_TAIL_START_SECONDS = 35.0e-3;
constexpr double COARSE_STEP_SECONDS = 5.0e-6;
constexpr double FINE_STEP_SECONDS = 1.0e-6;
/// Upper bound on terminal KCL residual across dense-output uniform-grid points at `5 us` MaxStep.
constexpr double DENSE_OUTPUT_KCL_COARSE_TOL_AMPS = 2.0e-4;
/// Upper bound on terminal KCL residual across dense-output uniform-grid points at `1 us` MaxStep.
constexpr double DENSE_OUTPUT_KCL_FINE_TOL_AMPS = 1.0e-5;
constexpr double EXACT_KCL_TOL_AMPS = 1.0e-12;
constexpr double PI = 3.14159265358979323846;

/// Node assignments for the dual-rail charge pump test bench.
struct BenchNodes {
    int Src = 1;
    int Vdd = 2;
    int CapP = 3;
    int CapN = 4;
    int VoutNeg = 5;
    int VoutPos = 6;
    int CtrlNeg = 7;
    int NegStep = 8;
    int CtrlPos = 9;
    int PosStep = 10;
};

/// Circuit and load configuration for building a dual-rail charge pump test bench.
struct BenchConfig {
    Nodalys::DualRailChargePumpParameters Params;
    double SupplyVolts = VDD_VOLTS;
    double SourceResistance = 0.0;
    double NegLoadOhms = LIGHT_LOAD_OHMS;
    double PosLoadOhms = LIGHT_LOAD_OHMS;
    double AcMag = 0.0;
    bool HasNegLoadStep = false;
    bool HasPosLoadStep = false;
    double StepLoadOhms = 1.5e3;
    double StepDelaySeconds = 15.0e-3;
    double StepWidthSeconds = 20.0e-3;
};

/// Steady-state average and peak-to-peak ripple measured on a rail node.
struct SteadyStats {
    double Average = 0.0;
    double RippleVpp = 0.0;
};

/// Aggregate voltage, current, power, and KCL metrics over a transient window.
struct BenchMetrics {
    SteadyStats NegRail;
    SteadyStats PosRail;
    SteadyStats VddRail;
    double AvgInputCurrent = 0.0;
    double AvgPumpVddCurrent = 0.0;
    double AvgInputPower = 0.0;
    double AvgNegLoadPower = 0.0;
    double AvgPosLoadPower = 0.0;
    double AvgExtCapPower = 0.0;
    double MaxAbsKcl = 0.0;
};

double FindCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

double SumOpCurrents(const Nodalys::OperatingPointResult &op, const std::string &prefix) {
    return FindCurrent(op, prefix + ".VDD") + FindCurrent(op, prefix + ".GND") + FindCurrent(op, prefix + ".CAP_P")
         + FindCurrent(op, prefix + ".CAP_N") + FindCurrent(op, prefix + ".VOUT_NEG")
         + FindCurrent(op, prefix + ".VOUT_POS");
}

const std::vector<double> &FindTrace(const Nodalys::TransientResult &tr, const std::string &name) {
    const auto it = std::ranges::find(tr.Currents, name, &Nodalys::ComponentTrace::Name);
    REQUIRE(it != tr.Currents.end());
    return it->Values;
}

void AddLoadStep(Nodalys::CircuitBuilder &builder,
                 const std::string &prefix,
                 const int rail_node,
                 const int ctrl_node,
                 const int switched_node,
                 const BenchConfig &config) {
    const Nodalys::PulseParameters pulse{
        .Low = 0.0,
        .High = 5.0,
        .Delay = config.StepDelaySeconds,
        .RiseTime = 1.0e-6,
        .FallTime = 1.0e-6,
        .Width = config.StepWidthSeconds,
        .Period = 2.0 * (config.StepDelaySeconds + config.StepWidthSeconds),
    };
    builder.AddVpulse("V" + prefix, ctrl_node, 0, pulse);
    builder.AddSwitch("S" + prefix,
                      rail_node,
                      switched_node,
                      ctrl_node,
                      0,
                      {.Threshold = 2.5, .Hysteresis = 0.1, .OnResistance = 0.01, .OffResistance = 1.0e9});
    builder.AddResistor("R" + prefix, switched_node, 0, config.StepLoadOhms);
}

Nodalys::Circuit BuildBench(const BenchConfig &config) {
    const BenchNodes n{};
    const int node_count = (config.HasNegLoadStep || config.HasPosLoadStep) ? n.PosStep : n.VoutPos;
    const int vdd_src_node = config.SourceResistance > 0.0 ? n.Src : n.Vdd;

    Nodalys::CircuitBuilder builder(node_count);
    builder.AddVdc("Vdd", vdd_src_node, 0, config.SupplyVolts, config.AcMag);
    if (config.SourceResistance > 0.0) {
        builder.AddResistor("Rsrc", n.Src, n.Vdd, config.SourceResistance);
    }
    builder.AddDualRailChargePump("Udr", n.Vdd, 0, n.CapP, n.CapN, n.VoutNeg, n.VoutPos, config.Params);
    builder.AddCapacitor("Cfly", n.CapP, n.CapN, CAP_FARADS);
    builder.AddCapacitor("CresNeg", n.VoutNeg, 0, CAP_FARADS);
    builder.AddCapacitor("CresPos", n.VoutPos, 0, CAP_FARADS);
    if (config.NegLoadOhms > 0.0) {
        builder.AddResistor("Rneg", n.VoutNeg, 0, config.NegLoadOhms);
    }
    if (config.PosLoadOhms > 0.0) {
        builder.AddResistor("Rpos", n.VoutPos, 0, config.PosLoadOhms);
    }
    if (config.HasNegLoadStep) {
        AddLoadStep(builder, "NegStep", n.VoutNeg, n.CtrlNeg, n.NegStep, config);
    }
    if (config.HasPosLoadStep) {
        AddLoadStep(builder, "PosStep", n.VoutPos, n.CtrlPos, n.PosStep, config);
    }
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

SteadyStats MeasureNodeStats(const Nodalys::TransientResult &tr,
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
            sum += values[i];
            min_v = std::min(min_v, values[i]);
            max_v = std::max(max_v, values[i]);
            ++count;
        }
    }
    REQUIRE(count > 2);
    return {.Average = sum / static_cast<double>(count), .RippleVpp = max_v - min_v};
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

double AverageBranchPower(const Nodalys::TransientResult &tr,
                          const int node,
                          const std::vector<double> &current,
                          const double t_start,
                          const double t_end) {
    const std::vector<double> &times = tr.Times;
    const std::vector<double> &v = tr.NodeVoltages[static_cast<std::size_t>(node)];
    double integral = 0.0;
    double span = 0.0;
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i - 1] >= t_start && times[i] <= t_end) {
            const double dt = times[i] - times[i - 1];
            integral += 0.5 * (v[i - 1] * current[i - 1] + v[i] * current[i]) * dt;
            span += dt;
        }
    }
    REQUIRE(span > 0.0);
    return integral / span;
}

double CapEnergyAt(const Nodalys::TransientResult &tr, const std::size_t idx, const int node_a, const int node_b) {
    const double dv =
        tr.NodeVoltages[static_cast<std::size_t>(node_a)][idx] - tr.NodeVoltages[static_cast<std::size_t>(node_b)][idx];
    return 0.5 * CAP_FARADS * dv * dv;
}

double ComputeMaxKcl(const Nodalys::TransientResult &tr) {
    const std::vector<double> &i_vdd = FindTrace(tr, "Udr.VDD");
    const std::vector<double> &i_gnd = FindTrace(tr, "Udr.GND");
    const std::vector<double> &i_capp = FindTrace(tr, "Udr.CAP_P");
    const std::vector<double> &i_capn = FindTrace(tr, "Udr.CAP_N");
    const std::vector<double> &i_vneg = FindTrace(tr, "Udr.VOUT_NEG");
    const std::vector<double> &i_vpos = FindTrace(tr, "Udr.VOUT_POS");
    double max_abs = 0.0;
    for (std::size_t i = 0; i < tr.Times.size(); ++i) {
        const double sum = i_vdd[i] + i_gnd[i] + i_capp[i] + i_capn[i] + i_vneg[i] + i_vpos[i];
        max_abs = std::max(max_abs, std::abs(sum));
    }
    return max_abs;
}

BenchMetrics MeasureMetrics(const Nodalys::TransientResult &tr,
                            const BenchConfig &config,
                            const double t_start,
                            const double t_end) {
    const BenchNodes n{};
    const int src_node = config.SourceResistance > 0.0 ? n.Src : n.Vdd;
    const std::vector<double> &i_src = FindTrace(tr, "Vdd");
    std::vector<double> i_in(i_src.size(), 0.0);
    for (std::size_t i = 0; i < i_src.size(); ++i) {
        i_in[i] = -i_src[i];
    }

    const auto it_start = std::ranges::lower_bound(tr.Times, t_start);
    const auto it_end = std::ranges::upper_bound(tr.Times, t_end);
    REQUIRE(it_start != tr.Times.end());
    REQUIRE(it_end != tr.Times.begin());
    const std::size_t i_start = static_cast<std::size_t>(it_start - tr.Times.begin());
    const std::size_t i_end = static_cast<std::size_t>((it_end - tr.Times.begin()) - 1);
    const double dt_window = tr.Times[i_end] - tr.Times[i_start];
    REQUIRE(dt_window > 0.0);

    const double e_start = CapEnergyAt(tr, i_start, n.CapP, n.CapN) + CapEnergyAt(tr, i_start, n.VoutNeg, 0)
                         + CapEnergyAt(tr, i_start, n.VoutPos, 0);
    const double e_end = CapEnergyAt(tr, i_end, n.CapP, n.CapN) + CapEnergyAt(tr, i_end, n.VoutNeg, 0)
                       + CapEnergyAt(tr, i_end, n.VoutPos, 0);

    return {
        .NegRail = MeasureNodeStats(tr, n.VoutNeg, t_start, t_end),
        .PosRail = MeasureNodeStats(tr, n.VoutPos, t_start, t_end),
        .VddRail = MeasureNodeStats(tr, n.Vdd, t_start, t_end),
        .AvgInputCurrent = AverageWindow(tr.Times, i_in, t_start, t_end),
        .AvgPumpVddCurrent = AverageWindow(tr.Times, FindTrace(tr, "Udr.VDD"), t_start, t_end),
        .AvgInputPower = AverageBranchPower(tr, src_node, i_in, t_start, t_end),
        .AvgNegLoadPower = AverageSquaredVoltage(tr, n.VoutNeg, t_start, t_end) / config.NegLoadOhms,
        .AvgPosLoadPower = AverageSquaredVoltage(tr, n.VoutPos, t_start, t_end) / config.PosLoadOhms,
        .AvgExtCapPower = (e_end - e_start) / dt_window,
        .MaxAbsKcl = ComputeMaxKcl(tr),
    };
}

} // namespace

TEST_CASE("Dual-rail charge pump compiler rejects invalid parameters", "[charge_pump][dual_rail]") {
    auto build_with = [](const Nodalys::DualRailChargePumpParameters &params) {
        Nodalys::CircuitBuilder builder(5);
        builder.AddVdc("Vdd", 1, 0, VDD_VOLTS);
        builder.AddDualRailChargePump("Udr", 1, 0, 2, 3, 4, 5, params);
        return builder.Build();
    };

    Nodalys::DualRailChargePumpParameters bad_freq;
    bad_freq.SwitchingFrequencyHz = 0.0;
    CHECK_FALSE(build_with(bad_freq).has_value());

    Nodalys::DualRailChargePumpParameters bad_rout;
    bad_rout.OutputResistance = -5.0;
    CHECK_FALSE(build_with(bad_rout).has_value());

    Nodalys::DualRailChargePumpParameters bad_rsw;
    bad_rsw.SwitchResistance = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(build_with(bad_rsw).has_value());

    Nodalys::DualRailChargePumpParameters bad_imax;
    bad_imax.MaxOutputCurrent = std::numeric_limits<double>::infinity();
    CHECK_FALSE(build_with(bad_imax).has_value());

    Nodalys::DualRailChargePumpParameters bad_cboost;
    bad_cboost.BoostCapacitance = 0.0;
    CHECK_FALSE(build_with(bad_cboost).has_value());

    Nodalys::DualRailChargePumpParameters bad_drop;
    bad_drop.DiodeDrop = -0.1;
    CHECK_FALSE(build_with(bad_drop).has_value());

    Nodalys::DualRailChargePumpParameters bad_iq;
    bad_iq.QuiescentCurrent = -1.0e-3;
    CHECK_FALSE(build_with(bad_iq).has_value());

    Nodalys::DualRailChargePumpParameters bad_k_neg;
    bad_k_neg.CrossCouplingFactor = -0.01;
    CHECK_FALSE(build_with(bad_k_neg).has_value());

    Nodalys::DualRailChargePumpParameters bad_k_high;
    bad_k_high.CrossCouplingFactor = 0.95;
    CHECK_FALSE(build_with(bad_k_high).has_value());

    Nodalys::DualRailChargePumpParameters bad_k_nan;
    bad_k_nan.CrossCouplingFactor = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(build_with(bad_k_nan).has_value());
}

TEST_CASE("FAST_AVERAGED dual-rail charge pump models coupled regulation, single Iq, and exact KCL",
          "[charge_pump][dual_rail]") {
    const BenchNodes n{};
    const Nodalys::DualRailChargePumpParameters params{
        .SimulationMode = Nodalys::ChargePumpSimulationMode::FAST_AVERAGED,
        .OutputResistance = 15.0,
        .DiodeDrop = 0.45,
        .QuiescentCurrent = 2.5e-3,
        .MaxOutputCurrent = 0.10,
        .CrossCouplingFactor = 0.5,
    };

    // Unloaded with CrossCouplingFactor = 0.0: rails regulate independently with zero mutual droop
    auto k0_params = params;
    k0_params.CrossCouplingFactor = 0.0;
    Nodalys::Circuit k0_neg_only = BuildBench({.Params = k0_params, .NegLoadOhms = 1.0e3, .PosLoadOhms = 0.0});
    const auto op_k0 = Nodalys::ComputeOperatingPoint(k0_neg_only);
    REQUIRE(op_k0.has_value());
    CHECK_THAT(op_k0->NodeVoltages[n.VoutNeg], WithinAbs(-9.0 * 1000.0 / 1015.0, 0.02));
    CHECK_THAT(op_k0->NodeVoltages[n.VoutPos], WithinAbs(17.1, 0.02));
    CHECK_THAT(SumOpCurrents(*op_k0, "Udr"), WithinAbs(0.0, EXACT_KCL_TOL_AMPS));

    // Unloaded: single Iq plus softplus reflection floor (3 * CURRENT_SMOOTH_WIDTH * ln(2) ≈ 207.9 uA)
    constexpr double SOFTPLUS_REFLECTION_FLOOR = 3.0 * 1.0e-4 * 0.6931471805599453;
    Nodalys::Circuit unloaded = BuildBench({.Params = params, .NegLoadOhms = 0.0, .PosLoadOhms = 0.0});
    const auto op_unloaded = Nodalys::ComputeOperatingPoint(unloaded);
    REQUIRE(op_unloaded.has_value());
    CHECK_THAT(op_unloaded->NodeVoltages[n.VoutNeg], WithinAbs(-9.0, 0.02));
    CHECK_THAT(op_unloaded->NodeVoltages[n.VoutPos], WithinAbs(17.1, 0.02));
    CHECK_THAT(FindCurrent(*op_unloaded, "Udr.VDD"), WithinAbs(2.5e-3 + SOFTPLUS_REFLECTION_FLOOR, 1.0e-5));
    CHECK_THAT(SumOpCurrents(*op_unloaded, "Udr"), WithinAbs(0.0, EXACT_KCL_TOL_AMPS));

    // Negative-only load (1 kOhm): unloaded Vpos droops by R_cross * I_neg
    Nodalys::Circuit neg_only = BuildBench({.Params = params, .NegLoadOhms = 1.0e3, .PosLoadOhms = 0.0});
    const auto op_neg = Nodalys::ComputeOperatingPoint(neg_only);
    REQUIRE(op_neg.has_value());
    const double i_neg_only = -op_neg->NodeVoltages[n.VoutNeg] / 1.0e3;
    CHECK_THAT(op_neg->NodeVoltages[n.VoutNeg], WithinAbs(-9.0 * 1000.0 / 1015.0, 0.02));
    CHECK_THAT(op_neg->NodeVoltages[n.VoutPos], WithinAbs(17.1 - 7.5 * i_neg_only, 0.02));
    CHECK_THAT(FindCurrent(*op_neg, "Udr.VOUT_NEG"), WithinAbs(i_neg_only, 1.0e-6));
    CHECK_THAT(FindCurrent(*op_neg, "Udr.VDD"), WithinAbs(2.5e-3 + i_neg_only, 3.0e-4));
    CHECK_THAT(SumOpCurrents(*op_neg, "Udr"), WithinAbs(0.0, EXACT_KCL_TOL_AMPS));

    // Positive-only load (1 kOhm): unloaded Vneg droops by R_cross * I_pos
    Nodalys::Circuit pos_only = BuildBench({.Params = params, .NegLoadOhms = 0.0, .PosLoadOhms = 1.0e3});
    const auto op_pos = Nodalys::ComputeOperatingPoint(pos_only);
    REQUIRE(op_pos.has_value());
    const double i_pos_only = op_pos->NodeVoltages[n.VoutPos] / 1.0e3;
    CHECK_THAT(op_pos->NodeVoltages[n.VoutPos], WithinAbs(17.1 * 1000.0 / 1015.0, 0.02));
    CHECK_THAT(op_pos->NodeVoltages[n.VoutNeg], WithinAbs(-9.0 + 7.5 * i_pos_only, 0.02));
    CHECK_THAT(FindCurrent(*op_pos, "Udr.VOUT_POS"), WithinAbs(-i_pos_only, 1.0e-6));
    CHECK_THAT(FindCurrent(*op_pos, "Udr.VDD"), WithinAbs(2.5e-3 + 2.0 * i_pos_only, 3.0e-4));
    CHECK_THAT(SumOpCurrents(*op_pos, "Udr"), WithinAbs(0.0, EXACT_KCL_TOL_AMPS));

    // Asymmetric simultaneous loads (1.8 kOhm neg, 2.2 kOhm pos)
    Nodalys::Circuit asym = BuildBench({.Params = params, .NegLoadOhms = 1.8e3, .PosLoadOhms = 2.2e3});
    const auto op_asym = Nodalys::ComputeOperatingPoint(asym);
    REQUIRE(op_asym.has_value());
    const double i_neg_a = -op_asym->NodeVoltages[n.VoutNeg] / 1.8e3;
    const double i_pos_a = op_asym->NodeVoltages[n.VoutPos] / 2.2e3;
    CHECK_THAT(op_asym->NodeVoltages[n.VoutNeg], WithinAbs(-9.0 + 15.0 * i_neg_a + 7.5 * i_pos_a, 0.02));
    CHECK_THAT(op_asym->NodeVoltages[n.VoutPos], WithinAbs(17.1 - 15.0 * i_pos_a - 7.5 * i_neg_a, 0.02));
    CHECK_THAT(FindCurrent(*op_asym, "Udr.VDD"), WithinAbs(2.5e-3 + i_neg_a + 2.0 * i_pos_a, 3.0e-4));
    CHECK_THAT(SumOpCurrents(*op_asym, "Udr"), WithinAbs(0.0, EXACT_KCL_TOL_AMPS));
}

TEST_CASE("FAST_AVERAGED dual-rail charge pump supports AC sweep, pole-zero, and harmonic balance",
          "[charge_pump][dual_rail]") {
    const BenchNodes n{};
    const Nodalys::DualRailChargePumpParameters params{
        .SimulationMode = Nodalys::ChargePumpSimulationMode::FAST_AVERAGED,
        .OutputResistance = 15.0,
        .DiodeDrop = 0.45,
        .QuiescentCurrent = 2.5e-3,
        .MaxOutputCurrent = 0.10,
        .CrossCouplingFactor = 0.5,
    };

    // Unloaded AC well below the ~1 kHz (Rout * Cres) corner: Vneg is -1 (0 dB, 180 deg) and Vpos is +2 (6.02 dB)
    Nodalys::Circuit unloaded = BuildBench({.Params = params, .NegLoadOhms = 0.0, .PosLoadOhms = 0.0, .AcMag = 1.0});
    const auto ac =
        Nodalys::ComputeACSweep(unloaded, {.StartFrequency = 0.1, .StopFrequency = 10.0, .PointsPerDecade = 2});
    REQUIRE(ac.has_value());
    REQUIRE(!ac->Frequencies.empty());
    CHECK_THAT(ac->NodeMagnitudesDecibels[n.VoutNeg][0], WithinAbs(0.0, 1.0e-2));
    CHECK_THAT(std::abs(ac->NodePhasesDegrees[n.VoutNeg][0]), WithinAbs(180.0, 0.02));
    CHECK_THAT(ac->NodeMagnitudesDecibels[n.VoutPos][0], WithinAbs(20.0 * std::log10(2.0), 1.0e-2));
    CHECK_THAT(ac->NodePhasesDegrees[n.VoutPos][0], WithinAbs(0.0, 0.02));

    auto find_ac_current = [&](const std::string &name) {
        const auto mag_it = std::ranges::find(ac->CurrentMagnitudesDecibels, name, &Nodalys::ComponentTrace::Name);
        const auto phase_it = std::ranges::find(ac->CurrentPhasesDegrees, name, &Nodalys::ComponentTrace::Name);
        REQUIRE(mag_it != ac->CurrentMagnitudesDecibels.end());
        REQUIRE(phase_it != ac->CurrentPhasesDegrees.end());
        return std::polar(std::pow(10.0, mag_it->Values[0] / 20.0), phase_it->Values[0] * (PI / 180.0));
    };
    const std::complex<double> ac_sum = find_ac_current("Udr.VDD") + find_ac_current("Udr.GND")
                                      + find_ac_current("Udr.CAP_P") + find_ac_current("Udr.CAP_N")
                                      + find_ac_current("Udr.VOUT_NEG") + find_ac_current("Udr.VOUT_POS");
    CHECK_THAT(std::abs(ac_sum), WithinAbs(0.0, 1.0e-9));

    Nodalys::Circuit loaded = BuildBench({.Params = params, .NegLoadOhms = 1.8e3, .PosLoadOhms = 2.2e3});
    const auto pz_neg = Nodalys::ComputePoleZero(loaded, {.OutputNode = n.VoutNeg, .InputSource = "Vdd"});
    const auto pz_pos = Nodalys::ComputePoleZero(loaded, {.OutputNode = n.VoutPos, .InputSource = "Vdd"});
    const auto hb = Nodalys::ComputeHarmonicBalance(loaded, {.FundamentalFrequency = 1.0e3, .Harmonics = 3});
    CHECK(pz_neg.has_value());
    CHECK(pz_pos.has_value());
    CHECK(hb.has_value());
}

TEST_CASE("SWITCHED dual-rail charge pump refuses pole-zero and harmonic balance cleanly", "[charge_pump][dual_rail]") {
    const BenchNodes n{};
    const Nodalys::DualRailChargePumpParameters params{
        .SimulationMode = Nodalys::ChargePumpSimulationMode::SWITCHED,
        .SwitchingFrequencyHz = 25.0e3,
    };
    Nodalys::Circuit switched = BuildBench({.Params = params, .NegLoadOhms = 1.8e3, .PosLoadOhms = 2.2e3});

    const auto pz = Nodalys::ComputePoleZero(switched, {.OutputNode = n.VoutNeg, .InputSource = "Vdd"});
    REQUIRE_FALSE(pz.has_value());
    CHECK_THAT(pz.error(), ContainsSubstring("switched charge pumps"));

    const auto hb = Nodalys::ComputeHarmonicBalance(switched, {.FundamentalFrequency = 25.0e3, .Harmonics = 3});
    REQUIRE_FALSE(hb.has_value());
    CHECK_THAT(hb.error(), ContainsSubstring("switched charge pumps"));
}

TEST_CASE("SWITCHED dual-rail charge pump ramps from startup and satisfies KCL and power balance across loads",
          "[charge_pump][dual_rail]") {
    const BenchNodes n{};
    const Nodalys::DualRailChargePumpParameters sw_params{
        .SimulationMode = Nodalys::ChargePumpSimulationMode::SWITCHED,
        .SwitchingFrequencyHz = 25.0e3,
        .OutputResistance = 15.0,
        .SwitchResistance = 4.0,
        .DiodeDrop = 0.45,
        .QuiescentCurrent = 2.5e-3,
        .MaxOutputCurrent = 0.10,
        .BoostCapacitance = CAP_FARADS,
        .CrossCouplingFactor = 0.5,
    };

    struct LoadCase {
        const char *Label;
        double NegOhms;
        double PosOhms;
        double StopSeconds;
        double TailStartSeconds;
    };

    const std::vector<LoadCase> cases = {
        {"light_100k_100k", LIGHT_LOAD_OHMS, LIGHT_LOAD_OHMS, LIGHT_STOP_SECONDS, LIGHT_TAIL_START_SECONDS},
        {"neg_only_1k", 1.0e3, LIGHT_LOAD_OHMS, STOP_SECONDS, TAIL_START_SECONDS},
        {"pos_only_2k", LIGHT_LOAD_OHMS, 2.0e3, STOP_SECONDS, TAIL_START_SECONDS},
        {"asym_1k8_2k2", 1.8e3, 2.2e3, STOP_SECONDS, TAIL_START_SECONDS},
    };

    for (const LoadCase &load : cases) {
        const BenchConfig cfg{.Params = sw_params, .NegLoadOhms = load.NegOhms, .PosLoadOhms = load.PosOhms};
        Nodalys::Circuit circuit = BuildBench(cfg);

        const auto op = Nodalys::ComputeOperatingPoint(circuit);
        REQUIRE(op.has_value());
        CHECK_THAT(op->NodeVoltages[n.VoutNeg], WithinAbs(0.0, 0.1));
        CHECK(op->NodeVoltages[n.VoutPos] < VDD_VOLTS);
        CHECK_THAT(SumOpCurrents(*op, "Udr"), WithinAbs(0.0, EXACT_KCL_TOL_AMPS));

        const auto tr = Nodalys::ComputeTransient(
            circuit,
            {.StopTime = load.StopSeconds, .TimeStep = COARSE_STEP_SECONDS, .MaxStep = COARSE_STEP_SECONDS});
        REQUIRE(tr.has_value());
        CHECK_THAT(tr->NodeVoltages[n.VoutNeg].front(), WithinAbs(0.0, 0.1));
        CHECK(tr->NodeVoltages[n.VoutPos].front() < VDD_VOLTS);

        const BenchMetrics m = MeasureMetrics(*tr, cfg, load.TailStartSeconds, load.StopSeconds);
        INFO("SW " << load.Label << ": Vneg=" << m.NegRail.Average << " (" << m.NegRail.RippleVpp
                   << " Vpp), Vpos=" << m.PosRail.Average << " (" << m.PosRail.RippleVpp
                   << " Vpp), Iin=" << m.AvgInputCurrent << " A, Pin=" << m.AvgInputPower
                   << " W, Pneg=" << m.AvgNegLoadPower << " W, Ppos=" << m.AvgPosLoadPower
                   << " W, Pcap=" << m.AvgExtCapPower << " W, maxKCL=" << m.MaxAbsKcl);
        CHECK(m.NegRail.Average < -7.5);
        CHECK(m.NegRail.Average > -9.05);
        CHECK(m.PosRail.Average > 15.0);
        CHECK(m.PosRail.Average < 17.5);
        CHECK(m.NegRail.RippleVpp > (load.NegOhms >= LIGHT_LOAD_OHMS ? 1.0e-4 : 5.0e-3));
        CHECK(m.PosRail.RippleVpp > (load.PosOhms >= LIGHT_LOAD_OHMS ? 1.0e-4 : 5.0e-3));
        CHECK_THAT(m.MaxAbsKcl, WithinAbs(0.0, DENSE_OUTPUT_KCL_COARSE_TOL_AMPS));
        CHECK(m.AvgInputPower > m.AvgNegLoadPower + m.AvgPosLoadPower + m.AvgExtCapPower);

        if (std::string(load.Label) == "light_100k_100k") {
            CHECK(m.AvgInputCurrent > sw_params.QuiescentCurrent);
            CHECK(m.AvgInputCurrent < 3.5e-3);
        }
    }
}

TEST_CASE("SWITCHED dual-rail charge pump characterizes intrinsic and supply-mediated cross-rail coupling",
          "[charge_pump][dual_rail]") {
    constexpr double STEP_DELAY = 15.0e-3;
    constexpr double STEP_STOP = 30.0e-3;
    constexpr double PRE_START = 12.0e-3;
    constexpr double PRE_END = 14.9e-3;
    constexpr double POST_START = 25.0e-3;
    constexpr double POST_END = 29.9e-3;

    const Nodalys::DualRailChargePumpParameters sw_params{
        .SimulationMode = Nodalys::ChargePumpSimulationMode::SWITCHED,
        .SwitchingFrequencyHz = 25.0e3,
        .SwitchResistance = 4.0,
        .DiodeDrop = 0.45,
        .QuiescentCurrent = 2.5e-3,
        .BoostCapacitance = CAP_FARADS,
    };

    struct StepCase {
        const char *Label;
        bool StepNeg;
        double SourceOhms;
    };

    const std::vector<StepCase> cases = {
        {"neg_step_ideal_vdd", true, 0.0},
        {"neg_step_10ohm_vdd", true, SOURCE_RESISTANCE_OHMS},
        {"pos_step_ideal_vdd", false, 0.0},
        {"pos_step_10ohm_vdd", false, SOURCE_RESISTANCE_OHMS},
    };

    for (const StepCase &sc : cases) {
        const BenchConfig cfg{
            .Params = sw_params,
            .SourceResistance = sc.SourceOhms,
            .NegLoadOhms = 10.0e3,
            .PosLoadOhms = 10.0e3,
            .HasNegLoadStep = sc.StepNeg,
            .HasPosLoadStep = !sc.StepNeg,
            .StepLoadOhms = 1.5e3,
            .StepDelaySeconds = STEP_DELAY,
            .StepWidthSeconds = 20.0e-3,
        };
        Nodalys::Circuit circuit = BuildBench(cfg);
        const auto tr = Nodalys::ComputeTransient(
            circuit,
            {.StopTime = STEP_STOP, .TimeStep = COARSE_STEP_SECONDS, .MaxStep = COARSE_STEP_SECONDS});
        REQUIRE(tr.has_value());

        const BenchMetrics pre = MeasureMetrics(*tr, cfg, PRE_START, PRE_END);
        const BenchMetrics post = MeasureMetrics(*tr, cfg, POST_START, POST_END);
        const double dv_neg = post.NegRail.Average - pre.NegRail.Average;
        const double dv_pos = post.PosRail.Average - pre.PosRail.Average;
        const double dv_vdd = post.VddRail.Average - pre.VddRail.Average;

        INFO("STEP " << sc.Label << ": dVneg=" << dv_neg << " V, dVpos=" << dv_pos << " V, dVdd=" << dv_vdd
                     << " V, maxKCL=" << post.MaxAbsKcl);
        CHECK_THAT(post.MaxAbsKcl, WithinAbs(0.0, DENSE_OUTPUT_KCL_COARSE_TOL_AMPS));
        if (sc.StepNeg) {
            CHECK(dv_neg > 0.1);
            CHECK(dv_pos < -0.05);
        } else {
            CHECK(dv_pos < -0.2);
            CHECK(dv_neg > 0.05);
        }
        if (sc.SourceOhms > 0.0) {
            CHECK(dv_vdd < -0.05);
        } else {
            CHECK_THAT(dv_vdd, WithinAbs(0.0, 1.0e-9));
        }
    }
}

TEST_CASE("SWITCHED dual-rail charge pump converges under smaller MaxStep and matches FAST_AVERAGED",
          "[charge_pump][dual_rail]") {
    const Nodalys::DualRailChargePumpParameters sw_params{
        .SimulationMode = Nodalys::ChargePumpSimulationMode::SWITCHED,
        .SwitchingFrequencyHz = 25.0e3,
        .OutputResistance = 15.0,
        .SwitchResistance = 4.0,
        .DiodeDrop = 0.45,
        .QuiescentCurrent = 2.5e-3,
        .MaxOutputCurrent = 0.10,
        .BoostCapacitance = CAP_FARADS,
        .CrossCouplingFactor = 0.5,
    };
    const BenchConfig sw_cfg{.Params = sw_params, .NegLoadOhms = 1.8e3, .PosLoadOhms = 2.2e3};
    Nodalys::Circuit sw_circuit = BuildBench(sw_cfg);

    const auto tr_coarse = Nodalys::ComputeTransient(
        sw_circuit,
        {.StopTime = STOP_SECONDS, .TimeStep = COARSE_STEP_SECONDS, .MaxStep = COARSE_STEP_SECONDS});
    const auto tr_fine = Nodalys::ComputeTransient(
        sw_circuit,
        {.StopTime = STOP_SECONDS, .TimeStep = FINE_STEP_SECONDS, .MaxStep = FINE_STEP_SECONDS});
    REQUIRE(tr_coarse.has_value());
    REQUIRE(tr_fine.has_value());

    const BenchMetrics coarse = MeasureMetrics(*tr_coarse, sw_cfg, TAIL_START_SECONDS, STOP_SECONDS);
    const BenchMetrics fine = MeasureMetrics(*tr_fine, sw_cfg, TAIL_START_SECONDS, STOP_SECONDS);

    INFO("Coarse(5us): Vneg=" << coarse.NegRail.Average << " (" << coarse.NegRail.RippleVpp
                              << " Vpp), Vpos=" << coarse.PosRail.Average << " (" << coarse.PosRail.RippleVpp
                              << " Vpp), Iin=" << coarse.AvgInputCurrent << " A");
    INFO("Fine(1us):   Vneg=" << fine.NegRail.Average << " (" << fine.NegRail.RippleVpp
                              << " Vpp), Vpos=" << fine.PosRail.Average << " (" << fine.PosRail.RippleVpp
                              << " Vpp), Iin=" << fine.AvgInputCurrent << " A, maxKCL=" << fine.MaxAbsKcl);

    CHECK_THAT(coarse.NegRail.Average, WithinAbs(fine.NegRail.Average, 0.05));
    CHECK_THAT(coarse.PosRail.Average, WithinAbs(fine.PosRail.Average, 0.05));
    CHECK_THAT(coarse.AvgInputCurrent, WithinRel(fine.AvgInputCurrent, 0.02));
    CHECK_THAT(fine.MaxAbsKcl, WithinAbs(0.0, DENSE_OUTPUT_KCL_FINE_TOL_AMPS));

    // Compare settled period-averaged SWITCHED rails with FAST_AVERAGED under matching parameters
    Nodalys::DualRailChargePumpParameters fast_params = sw_params;
    fast_params.SimulationMode = Nodalys::ChargePumpSimulationMode::FAST_AVERAGED;
    const BenchConfig fast_cfg{.Params = fast_params, .NegLoadOhms = 1.8e3, .PosLoadOhms = 2.2e3};
    Nodalys::Circuit fast_circuit = BuildBench(fast_cfg);
    const auto op_fast = Nodalys::ComputeOperatingPoint(fast_circuit);
    REQUIRE(op_fast.has_value());

    const BenchNodes n{};
    const double vneg_fast = op_fast->NodeVoltages[n.VoutNeg];
    const double vpos_fast = op_fast->NodeVoltages[n.VoutPos];
    const double iin_fast = -FindCurrent(*op_fast, "Vdd");

    INFO("FAST_AVERAGED: Vneg=" << vneg_fast << " V, Vpos=" << vpos_fast << " V, Iin=" << iin_fast << " A");
    CHECK_THAT(fine.NegRail.Average, WithinAbs(vneg_fast, 0.25));
    CHECK_THAT(fine.PosRail.Average, WithinAbs(vpos_fast, 0.50));
    CHECK_THAT(fine.AvgInputCurrent, WithinRel(iin_fast, 0.15));
}
