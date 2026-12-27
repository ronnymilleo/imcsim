/**
 * @file    bbd_device_tests.cpp
 * @brief   Tests for dual-output bucket-brigade delay line (BBD) devices across DC bias/clipping, static delay,
 *          CV Doppler modulation, CTE rolloff, LTE rollback safety, dual-output offset and bleed cancellation,
 *          external hysteretic clock mode, AC comb-filter notches, noise floor, and PZ/HB refusals.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <nodalys/nodalys.h>

#include "devices/bbd/bbd_device.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double TWO_PI = 2.0 * std::numbers::pi;

double SampleAt(const Nodalys::TransientResult &result, const int node, const double target_time) {
    const auto &times = result.Times;
    const auto &values = result.NodeVoltages[static_cast<std::size_t>(node)];
    const auto upper = std::lower_bound(times.begin(), times.end(), target_time);
    if (upper == times.begin()) {
        return values.front();
    }
    if (upper == times.end()) {
        return values.back();
    }
    const auto idx = static_cast<std::size_t>(upper - times.begin());
    const double t0 = times[idx - 1];
    const double t1 = times[idx];
    const double alpha = (t1 > t0) ? (target_time - t0) / (t1 - t0) : 0.0;
    return values[idx - 1] + alpha * (values[idx] - values[idx - 1]);
}

double FindCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

std::size_t FindClosestFreqIndex(const Nodalys::AcSweepResult &ac, const double target_hz) {
    std::size_t best_idx = 0;
    double best_err = std::fabs(ac.Frequencies[0] - target_hz);
    for (std::size_t i = 1; i < ac.Frequencies.size(); ++i) {
        const double err = std::fabs(ac.Frequencies[i] - target_hz);
        if (err < best_err) {
            best_err = err;
            best_idx = i;
        }
    }
    return best_idx;
}

double FindCrossingTime(const Nodalys::TransientResult &result,
                        const int node,
                        const double threshold,
                        const double t_min,
                        const double t_max) {
    const auto &times = result.Times;
    const auto &values = result.NodeVoltages[static_cast<std::size_t>(node)];
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i] < t_min || times[i - 1] > t_max) {
            continue;
        }
        if (values[i - 1] < threshold && values[i] >= threshold) {
            const double alpha = (threshold - values[i - 1]) / (values[i] - values[i - 1]);
            return times[i - 1] + alpha * (times[i] - times[i - 1]);
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

int CountRisingCrossings(const Nodalys::TransientResult &result,
                         const int node,
                         const double threshold,
                         const double t_start,
                         const double t_end) {
    const auto &times = result.Times;
    const auto &values = result.NodeVoltages[static_cast<std::size_t>(node)];
    int count = 0;
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i] < t_start || times[i] > t_end) {
            continue;
        }
        if (values[i - 1] < threshold && values[i] >= threshold) {
            ++count;
        }
    }
    return count;
}

double ComputeRmsAmplitude(const Nodalys::TransientResult &result,
                           const int node,
                           const double dc_offset,
                           const double t_start,
                           const double t_end) {
    double sum_sq = 0.0;
    int count = 0;
    constexpr int SAMPLES = 200;
    for (int k = 0; k < SAMPLES; ++k) {
        const double t = t_start + (t_end - t_start) * (static_cast<double>(k) / static_cast<double>(SAMPLES - 1));
        const double ac = SampleAt(result, node, t) - dc_offset;
        sum_sq += ac * ac;
        ++count;
    }
    return std::sqrt(sum_sq / static_cast<double>(count));
}

} // namespace

TEST_CASE("CircuitBuilder validates BBD parameters at Build time", "[nodalys][bbd][validation]") {
    SECTION("Non-positive stage count is rejected") {
        Nodalys::BbdParameters params;
        params.StageCount = 0;
        Nodalys::CircuitBuilder builder(6);
        builder.AddBbd("U1", 1, 2, 3, 0, 4, 5, params);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("stage count"));
    }

    SECTION("Inverted clock frequency range is rejected") {
        Nodalys::BbdParameters params;
        params.MinClockHz = 50e3;
        params.MaxClockHz = 20e3;
        Nodalys::CircuitBuilder builder(6);
        builder.AddBbd("U1", 1, 2, 3, 0, 4, 5, params);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("clock range"));
    }

    SECTION("Charge transfer loss outside [0, 1) is rejected") {
        Nodalys::BbdParameters params;
        params.ChargeTransferLoss = 1.0;
        Nodalys::CircuitBuilder builder(6);
        builder.AddBbd("U1", 1, 2, 3, 0, 4, 5, params);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("charge transfer loss"));
    }

    SECTION("Non-positive impedances are rejected") {
        Nodalys::BbdParameters params;
        params.OutputResistance = 0.0;
        Nodalys::CircuitBuilder builder(6);
        builder.AddBbd("U1", 1, 2, 3, 0, 4, 5, params);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("resistances"));
    }
}

TEST_CASE("BBD DC operating point sets bias, supply current, and rail-dependent soft-clipping headroom",
          "[nodalys][bbd]") {
    const Nodalys::BbdParameters params{
        .DcGain = 0.95,
        .BiasRatio = 0.45,
        .HeadroomRatio = 0.25,
        .InputResistance = 100e3,
        .OutputResistance = 2e3,
        .SupplyCurrent = 8e-3,
    };

    auto solve_dc = [&](const double vdd, const double v_in) {
        // Nodes: 1=in, 2=ctrl, 3=vdd, 4=out1, 5=out2
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vin", 1, 0, v_in)
            .AddVdc("Vctrl", 2, 0, 2.5)
            .AddVdc("Vdd", 3, 0, vdd)
            .AddBbd("U1", 1, 2, 3, 0, 4, 5, params);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        auto op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE(op.has_value());
        return *op;
    };

    // At Vdd = 9 V, V_bias = 4.05 V and outputs match V_bias when input sits at bias
    const auto op_9v_bias = solve_dc(9.0, 0.45 * 9.0);
    CHECK_THAT(op_9v_bias.NodeVoltages[4], WithinAbs(4.05, 1e-6));
    CHECK_THAT(op_9v_bias.NodeVoltages[5], WithinAbs(4.05, 1e-6));
    CHECK_THAT(FindCurrent(op_9v_bias, "U1.VDD"), WithinRel(8e-3, 1e-4));
    CHECK_THAT(FindCurrent(op_9v_bias, "U1.IN"), WithinRel(4.05 / 100e3, 1e-6));
    CHECK_THAT(FindCurrent(op_9v_bias, "U1.CTRL"), WithinAbs(0.0, 1e-12));

    // Overdrive positive input clips smoothly to (BiasRatio + HeadroomRatio) * Vdd
    const auto op_9v_hi = solve_dc(9.0, 30.0);
    const auto op_15v_hi = solve_dc(15.0, 30.0);
    CHECK_THAT(op_9v_hi.NodeVoltages[4], WithinAbs((0.45 + 0.25) * 9.0, 1e-3));
    CHECK_THAT(op_15v_hi.NodeVoltages[4], WithinAbs((0.45 + 0.25) * 15.0, 1e-3));
    CHECK(op_15v_hi.NodeVoltages[4] > op_9v_hi.NodeVoltages[4] + 3.0);

    // Overdrive negative input clips smoothly to (BiasRatio - HeadroomRatio) * Vdd
    const auto op_9v_lo = solve_dc(9.0, -20.0);
    CHECK_THAT(op_9v_lo.NodeVoltages[4], WithinAbs((0.45 - 0.25) * 9.0, 1e-3));

    // Zero VDD collapses outputs and supply current cleanly without NaN
    const auto op_0v = solve_dc(0.0, 1.0);
    CHECK_THAT(op_0v.NodeVoltages[4], WithinAbs(0.0, 1e-9));
    CHECK_THAT(op_0v.NodeVoltages[5], WithinAbs(0.0, 1e-9));
    CHECK_THAT(FindCurrent(op_0v, "U1.VDD"), WithinAbs(0.0, 1e-12));
}

TEST_CASE("BBD static delay matches Td = N / (2 * f_clk) in internal VCO mode", "[nodalys][bbd]") {
    const Nodalys::BbdParameters params{
        .StageCount = 256,
        .ClockMode = Nodalys::BbdClockMode::INTERNAL_VCO,
        .MinClockHz = 10e3,
        .MaxClockHz = 50e3,
        .ControlMinVoltage = 0.0,
        .ControlMaxVoltage = 4.0,
        .ChargeTransferLoss = 0.0,
        .DcGain = 1.0,
        .BiasRatio = 0.5,
        .HeadroomRatio = 0.4,
        .ClockFeedthroughVolts = 0.0,
        .NoiseDensityVPerSqrtHz = 0.0,
    };

    // At V_ctrl = 3.0 V -> f_clk = 10k + 0.75 * 40k = 40 kHz -> Td = 256 / (2 * 40e3) = 3.2 ms
    constexpr double EXPECTED_DELAY = 256.0 / (2.0 * 40e3);
    constexpr double BIAS = 4.5;

    Nodalys::CircuitBuilder builder(6);
    builder
        .AddVpulse("Vin",
                   1,
                   0,
                   {.Low = BIAS,
                    .High = BIAS + 1.0,
                    .Delay = 1.0e-3,
                    .RiseTime = 1e-5,
                    .FallTime = 1e-5,
                    .Width = 0.5e-3,
                    .Period = 20e-3})
        .AddVdc("Vctrl", 2, 0, 3.0)
        .AddVdc("Vdd", 3, 0, 9.0)
        .AddBbd("U1", 1, 2, 3, 0, 4, 5, params);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 7.0e-3, .TimeStep = 20e-6, .MaxStep = 20e-6});
    REQUIRE(tran.has_value());

    // Output stays at bias well before the delayed pulse arrives
    CHECK_THAT(SampleAt(*tran, 4, 2.0e-3), WithinAbs(BIAS, 1e-3));

    const double t_in_edge = FindCrossingTime(*tran, 1, BIAS + 0.5, 0.9e-3, 1.2e-3);
    const double t_out_edge = FindCrossingTime(*tran, 4, BIAS + 0.45, 3.5e-3, 5.0e-3);
    REQUIRE(std::isfinite(t_in_edge));
    REQUIRE(std::isfinite(t_out_edge));
    CHECK_THAT(t_out_edge - t_in_edge, WithinAbs(EXPECTED_DELAY, 60e-6));
}

TEST_CASE("BBD time-varying CV shifts clock frequency and produces Doppler pitch modulation", "[nodalys][bbd]") {
    const Nodalys::BbdParameters params{
        .StageCount = 64,
        .ClockMode = Nodalys::BbdClockMode::INTERNAL_VCO,
        .MinClockHz = 10e3,
        .MaxClockHz = 60e3,
        .ControlMinVoltage = 0.0,
        .ControlMaxVoltage = 5.0,
        .ChargeTransferLoss = 0.0,
        .DcGain = 1.0,
        .BiasRatio = 0.5,
        .HeadroomRatio = 0.4,
        .ClockFeedthroughVolts = 0.0,
        .NoiseDensityVPerSqrtHz = 0.0,
    };

    // Input is a steady 500 Hz sine; CV ramps up linearly so delay shrinks, compressing output cycles (pitch up)
    constexpr double BIAS = 5.0;
    Nodalys::CircuitBuilder builder(6);
    builder.AddVsine("Vin", 1, 0, {.Amplitude = 0.5, .Frequency = 500.0, .Offset = BIAS})
        .AddVpwl("Vctrl", 2, 0, {.Points = {{0.0, 0.5}, {15e-3, 4.5}}})
        .AddVdc("Vdd", 3, 0, 10.0)
        .AddBbd("U1", 1, 2, 3, 0, 4, 5, params);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 15e-3, .TimeStep = 20e-6, .MaxStep = 20e-6});
    REQUIRE(tran.has_value());

    // Compare rising crossings during the ramp against an unmodulated 500 Hz reference (5 cycles over 10 ms)
    const int ref_crossings = CountRisingCrossings(*tran, 1, BIAS, 3e-3, 13e-3);
    const int mod_crossings = CountRisingCrossings(*tran, 4, BIAS, 3e-3, 13e-3);
    CHECK(ref_crossings == 5);
    CHECK(mod_crossings >= ref_crossings + 1);
}

TEST_CASE("BBD charge transfer inefficiency rolls off high frequencies in AC and transient", "[nodalys][bbd]") {
    constexpr double BIAS = 4.5;
    auto run_ac_gain = [](const double cte_loss, const double freq_hz) {
        const Nodalys::BbdParameters params{
            .StageCount = 512,
            .MinClockHz = 40e3,
            .MaxClockHz = 40e3,
            .ChargeTransferLoss = cte_loss,
            .DcGain = 1.0,
            .BiasRatio = 0.5,
            .HeadroomRatio = 0.4,
        };
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vin", 1, 0, BIAS, 1.0)
            .AddVdc("Vctrl", 2, 0, 2.5)
            .AddVdc("Vdd", 3, 0, 9.0)
            .AddBbd("U1", 1, 2, 3, 0, 4, 5, params);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = freq_hz,
                                                 .StopFrequency = freq_hz * 2.0,
                                                 .PointsPerDecade = 2,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        return ac->NodeMagnitudesDecibels[4][0];
    };

    const double lossy_low_db = run_ac_gain(1e-3, 500.0);
    const double lossy_high_db = run_ac_gain(1e-3, 20e3);
    const double ideal_high_db = run_ac_gain(0.0, 20e3);

    CHECK(lossy_low_db > lossy_high_db + 3.0);
    CHECK(ideal_high_db > lossy_high_db + 3.0);

    // Transient verification: high-frequency sine suffers more attenuation with larger CTE loss
    auto run_tran_rms = [](const double cte_loss) {
        const Nodalys::BbdParameters params{
            .StageCount = 128,
            .MinClockHz = 20e3,
            .MaxClockHz = 20e3,
            .ChargeTransferLoss = cte_loss,
            .DcGain = 1.0,
            .BiasRatio = 0.5,
            .HeadroomRatio = 0.4,
            .ClockFeedthroughVolts = 0.0,
        };
        Nodalys::CircuitBuilder builder(6);
        builder.AddVsine("Vin", 1, 0, {.Amplitude = 0.5, .Frequency = 8e3, .Offset = BIAS})
            .AddVdc("Vctrl", 2, 0, 2.5)
            .AddVdc("Vdd", 3, 0, 9.0)
            .AddBbd("U1", 1, 2, 3, 0, 4, 5, params);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 6e-3, .TimeStep = 5e-6, .MaxStep = 5e-6});
        REQUIRE(tran.has_value());
        return ComputeRmsAmplitude(*tran, 4, BIAS, 4.5e-3, 5.5e-3);
    };

    // Transient verification: higher CTE loss produces stronger attenuation at 8 kHz (alpha = tanh(128 * 5e-3))
    CHECK(run_tran_rms(5e-3) < run_tran_rms(0.0) * 0.65);
}

TEST_CASE("BBD rollback on rejected transient steps never corrupts ring buffer or clock phase", "[nodalys][bbd]") {
    const Nodalys::BbdParameters params{
        .StageCount = 8,
        .ClockMode = Nodalys::BbdClockMode::INTERNAL_VCO,
        .MinClockHz = 10e3,
        .MaxClockHz = 10e3,
        .ChargeTransferLoss = 1e-3,
        .DcGain = 1.0,
        .BiasRatio = 0.5,
        .HeadroomRatio = 0.4,
        .ClockFeedthroughVolts = 0.0,
    };

    auto build_device = [&]() { return Nodalys::BbdDevice(0, 1, 2, -1, 3, 4, params); };

    Nodalys::BbdDevice clean = build_device();
    Nodalys::BbdDevice with_rejects = build_device();
    const std::vector<bool> is_node(5, true);
    Nodalys::MnaSystem sys(is_node);

    // Initialize at t = 0 with DC bias 4.5 V
    const std::vector<double> x0{4.5, 2.5, 9.0, 4.5, 4.5};
    const Nodalys::TimeContext dc_ctx{.IsTransientStart = true, .Time = 0.0};
    sys.Clear();
    clean.Stamp(sys, x0, dc_ctx);
    clean.AcceptStep(x0);
    sys.Clear();
    with_rejects.Stamp(sys, x0, dc_ctx);
    with_rejects.AcceptStep(x0);

    // Step forward identically on both, injecting repeated rejected steps with bogus inputs on `with_rejects`
    for (int step = 1; step <= 16; ++step) {
        const double t = static_cast<double>(step) * 50e-6;
        const double v_in = 4.5 + 0.8 * std::sin(TWO_PI * 1000.0 * t);
        const std::vector<double> x_good{v_in, 2.5, 9.0, 4.5, 4.5};
        const std::vector<double> x_bogus{v_in + 3.0, 2.5, 9.0, 4.5, 4.5};
        const Nodalys::TimeContext ctx{.IsTransient = true, .Time = t, .TimeStep = 50e-6};

        // Stamp a bogus trial step (and even a longer trial time) and reject it
        sys.Clear();
        with_rejects.Stamp(sys, x_bogus, {.IsTransient = true, .Time = t + 200e-6, .TimeStep = 250e-6});
        with_rejects.RejectStep();

        sys.Clear();
        clean.Stamp(sys, x_good, ctx);
        const double clean_i1 = clean.TerminalCurrent(4, x_good);
        const double clean_i2 = clean.TerminalCurrent(5, x_good);
        clean.AcceptStep(x_good);

        sys.Clear();
        with_rejects.Stamp(sys, x_good, ctx);
        const double rej_i1 = with_rejects.TerminalCurrent(4, x_good);
        const double rej_i2 = with_rejects.TerminalCurrent(5, x_good);
        with_rejects.AcceptStep(x_good);

        CHECK_THAT(rej_i1, WithinAbs(clean_i1, 1e-15));
        CHECK_THAT(rej_i2, WithinAbs(clean_i2, 1e-15));
    }
}

TEST_CASE("BBD dual outputs are offset by one half-clock and opposite-phase clock bleed cancels when summed",
          "[nodalys][bbd]") {
    constexpr double FEEDTHROUGH = 0.05;
    constexpr double BIAS = 4.5;
    const Nodalys::BbdParameters params{
        .StageCount = 64,
        .ClockMode = Nodalys::BbdClockMode::INTERNAL_VCO,
        .MinClockHz = 10e3,
        .MaxClockHz = 10e3,
        .ChargeTransferLoss = 0.0,
        .DcGain = 1.0,
        .BiasRatio = 0.5,
        .HeadroomRatio = 0.4,
        .ClockFeedthroughVolts = FEEDTHROUGH,
    };

    // Nodes: 1=in, 2=ctrl, 3=vdd, 4=out1, 5=out2, 6=sum = 0.5 * (out1 + out2)
    Nodalys::CircuitBuilder builder(7);
    builder.AddVdc("Vin", 1, 0, BIAS)
        .AddVdc("Vctrl", 2, 0, 2.5)
        .AddVdc("Vdd", 3, 0, 9.0)
        .AddBbd("U1", 1, 2, 3, 0, 4, 5, params)
        .AddResistor("Rsum1", 4, 6, 100e3)
        .AddResistor("Rsum2", 5, 6, 100e3);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    // Step at 1/4 clock period (25 us) so we observe both clock polarities
    const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 0.5e-3, .TimeStep = 25e-6, .MaxStep = 25e-6});
    REQUIRE(tran.has_value());

    bool saw_pos_bleed = false;
    bool saw_neg_bleed = false;
    for (std::size_t i = 1; i < tran->Times.size(); ++i) {
        const double v1 = tran->NodeVoltages[4][i];
        const double v2 = tran->NodeVoltages[5][i];
        const double vsum = tran->NodeVoltages[6][i];
        if (v1 > BIAS + 0.5 * FEEDTHROUGH) {
            saw_pos_bleed = true;
            CHECK(v2 < BIAS - 0.5 * FEEDTHROUGH);
        } else if (v1 < BIAS - 0.5 * FEEDTHROUGH) {
            saw_neg_bleed = true;
            CHECK(v2 > BIAS + 0.5 * FEEDTHROUGH);
        }
        // Opposite-phase feedthrough cancels identically at the midpoint sum node
        CHECK_THAT(vsum, WithinAbs(BIAS, 1e-6));
    }
    CHECK(saw_pos_bleed);
    CHECK(saw_neg_bleed);

    // Verify half-clock (50 us) offset between OUT1 and OUT2 with a moving ramp input
    Nodalys::BbdParameters no_bleed = params;
    no_bleed.StageCount = 16;
    no_bleed.ClockFeedthroughVolts = 0.0;
    Nodalys::CircuitBuilder offset_builder(6);
    offset_builder.AddVpwl("Vin", 1, 0, {.Points = {{0.0, BIAS}, {0.5e-3, BIAS}, {1.5e-3, BIAS + 1.0}}})
        .AddVdc("Vctrl", 2, 0, 2.5)
        .AddVdc("Vdd", 3, 0, 9.0)
        .AddBbd("U1", 1, 2, 3, 0, 4, 5, no_bleed);
    auto offset_circuit = offset_builder.Build();
    REQUIRE(offset_circuit.has_value());
    const auto offset_tran =
        Nodalys::ComputeTransient(*offset_circuit, {.StopTime = 2.5e-3, .TimeStep = 10e-6, .MaxStep = 10e-6});
    REQUIRE(offset_tran.has_value());

    const double t_out1 = FindCrossingTime(*offset_tran, 4, BIAS + 0.3, 1.0e-3, 2.4e-3);
    const double t_out2 = FindCrossingTime(*offset_tran, 5, BIAS + 0.3, 1.0e-3, 2.4e-3);
    REQUIRE(std::isfinite(t_out1));
    REQUIRE(std::isfinite(t_out2));
    // Half-clock period at 10 kHz is 50 us
    CHECK_THAT(std::fabs(t_out2 - t_out1), WithinAbs(50e-6, 15e-6));
}

TEST_CASE("BBD external clock mode steps buckets on hysteretic edges", "[nodalys][bbd]") {
    constexpr double BIAS = 4.5;
    const Nodalys::BbdParameters params{
        .StageCount = 4,
        .ClockMode = Nodalys::BbdClockMode::EXTERNAL_CLOCK,
        .ClockThresholdVoltage = 2.5,
        .ClockHysteresisVoltage = 0.4,
        .ChargeTransferLoss = 0.0,
        .DcGain = 1.0,
        .BiasRatio = 0.5,
        .HeadroomRatio = 0.4,
        .ClockFeedthroughVolts = 0.0,
    };

    // Clock period = 200 us => half-clock edge every 100 us => 4 stages delay step by 400 us
    Nodalys::CircuitBuilder builder(6);
    builder.AddVpwl("Vin", 1, 0, {.Points = {{0.0, BIAS}, {40e-6, BIAS}, {50e-6, BIAS + 1.0}, {2.0e-3, BIAS + 1.0}}})
        .AddVpulse("Clk",
                   2,
                   0,
                   {.Low = 0.0,
                    .High = 5.0,
                    .Delay = 95e-6,
                    .RiseTime = 5e-6,
                    .FallTime = 5e-6,
                    .Width = 95e-6,
                    .Period = 200e-6})
        .AddVdc("Vdd", 3, 0, 9.0)
        .AddBbd("U1", 1, 2, 3, 0, 4, 5, params);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 1.2e-3, .TimeStep = 5e-6, .MaxStep = 5e-6});
    REQUIRE(tran.has_value());

    // Expected soft-clipped step height at V_in = BIAS + 1.0 with V_hr = 0.4 * 9.0 = 3.6 V
    const double expected_high = BIAS + 3.6 * std::tanh(1.0 / 3.6);
    // Before the 4th edge finishes propagating, OUT1 stays at bias
    CHECK_THAT(SampleAt(*tran, 4, 0.35e-3), WithinAbs(BIAS, 1e-3));
    // After 5 clock edges (rising at 100, falling at 200, rising at 300, falling at 400, rising at 500 us) OUT1 steps
    CHECK_THAT(SampleAt(*tran, 4, 0.65e-3), WithinAbs(expected_high, 1e-3));
    // OUT2 updates on the next half-clock edge (falling at 600 us)
    CHECK_THAT(SampleAt(*tran, 5, 0.55e-3), WithinAbs(BIAS, 1e-3));
    CHECK_THAT(SampleAt(*tran, 5, 0.75e-3), WithinAbs(expected_high, 1e-3));
}

TEST_CASE("BBD AC sweep produces comb-filter notches in a dry+wet summing circuit", "[nodalys][bbd]") {
    const Nodalys::BbdParameters params{
        .StageCount = 256,
        .ClockMode = Nodalys::BbdClockMode::INTERNAL_VCO,
        .MinClockHz = 128e3,
        .MaxClockHz = 128e3,
        .ChargeTransferLoss = 0.0,
        .DcGain = 1.0,
        .BiasRatio = 0.5,
        .HeadroomRatio = 0.4,
        .OutputResistance = 100.0,
    };

    // Td0 = 256 / (2 * 128e3) = 1.0 ms => peaks at 1 kHz, 2 kHz; deep notches at 500 Hz, 1500 Hz
    Nodalys::CircuitBuilder builder(7);
    builder.AddVdc("Vin", 1, 0, 4.5, 1.0)
        .AddVdc("Vctrl", 2, 0, 2.5)
        .AddVdc("Vdd", 3, 0, 9.0)
        .AddBbd("U1", 1, 2, 3, 0, 4, 5, params)
        .AddResistor("Rdry", 1, 6, 100e3)
        .AddResistor("Rwet", 4, 6, 100e3);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto ac = Nodalys::ComputeACSweep(*circuit,
                                            {.StartFrequency = 100.0,
                                             .StopFrequency = 2100.0,
                                             .PointsPerDecade = 201,
                                             .SweepType = Nodalys::FrequencySweepType::LINEAR});
    REQUIRE(ac.has_value());

    const std::size_t idx_notch1 = FindClosestFreqIndex(*ac, 500.0);
    const std::size_t idx_peak1 = FindClosestFreqIndex(*ac, 1000.0);
    const std::size_t idx_notch2 = FindClosestFreqIndex(*ac, 1500.0);

    CHECK(ac->NodeMagnitudesDecibels[6][idx_peak1] > -0.2);
    CHECK(ac->NodeMagnitudesDecibels[6][idx_notch1] < -35.0);
    CHECK(ac->NodeMagnitudesDecibels[6][idx_notch2] < -30.0);
}

TEST_CASE("BBD noise analysis matches configured output noise voltage density", "[nodalys][bbd]") {
    constexpr double NOISE_DENSITY = 150e-9;
    const Nodalys::BbdParameters params{
        .NoiseDensityVPerSqrtHz = NOISE_DENSITY,
    };

    Nodalys::CircuitBuilder builder(6);
    builder.AddVdc("Vin", 1, 0, 4.05, 1.0)
        .AddVdc("Vctrl", 2, 0, 2.5)
        .AddVdc("Vdd", 3, 0, 9.0)
        .AddBbd("U1", 1, 2, 3, 0, 4, 5, params);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto noise = Nodalys::ComputeNoise(*circuit,
                                             {.OutputPositiveNode = 4,
                                              .InputSource = "Vin",
                                              .StartFrequency = 100.0,
                                              .StopFrequency = 10e3,
                                              .PointsPerDecade = 5,
                                              .SweepType = Nodalys::FrequencySweepType::DECADE});
    REQUIRE(noise.has_value());
    REQUIRE_FALSE(noise->OutputDensities.empty());
    for (const double density : noise->OutputDensities) {
        CHECK_THAT(density, WithinRel(NOISE_DENSITY, 1e-4));
    }
}

TEST_CASE("BBD refuses Pole-Zero and Harmonic Balance cleanly", "[nodalys][bbd]") {
    Nodalys::CircuitBuilder builder(6);
    builder.AddVdc("Vin", 1, 0, 4.05, 1.0)
        .AddVdc("Vctrl", 2, 0, 2.5)
        .AddVdc("Vdd", 3, 0, 9.0)
        .AddBbd("U1", 1, 2, 3, 0, 4, 5);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto pz = Nodalys::ComputePoleZero(*circuit, {.OutputNode = 4, .InputSource = "Vin"});
    REQUIRE_FALSE(pz.has_value());
    CHECK_THAT(pz.error(), ContainsSubstring("bucket-brigade"));

    const auto hb = Nodalys::ComputeHarmonicBalance(*circuit, {.FundamentalFrequency = 1e3, .Harmonics = 3});
    REQUIRE_FALSE(hb.has_value());
    CHECK_THAT(hb.error(), ContainsSubstring("bucket-brigade"));
}
