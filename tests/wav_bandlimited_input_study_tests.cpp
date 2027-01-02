/**
 * @file    wav_bandlimited_input_study_tests.cpp
 * @brief   Synthetic study comparing linear PWL reconstruction of 44.1 kHz WAV samples against 4x/8x windowed-sinc
 *          band-limited interpolation, native 192 kHz acquisition, and analytic excitation on a diode clipper and
 *          the 9 V Dyna Comp fixture.
 * @details The study is hidden from the default and CI runs; run it with imcsim-tests "[.study]".
 */

#include "circuit/circuit.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "circuit/wav_pwl.h"
#include "dyna_comp_fixture.h"
#include "nodalys_in_use.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <functional>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <span>
#include <string_view>
#include <vector>

namespace {

constexpr int BASE_RATE_HZ = 44'100;
constexpr int NATIVE_HIGH_RATE_HZ = 192'000;
constexpr double TWO_PI = 2.0 * std::numbers::pi;
constexpr double CLIPPER_DRIVE_V = 2.0;
constexpr double CLIPPER_SERIES_OHMS = 1'000.0;
constexpr double CLIPPER_LOAD_OHMS = 100'000.0;
constexpr double CLIPPER_STOP_S = 0.008;
constexpr double CLIPPER_STEP_S = 5.0e-6;
constexpr double CLIPPER_SETTLE_S = 0.002;
constexpr double GRID_STEP_S = 10.0e-6;
constexpr double DYNA_STOP_S = 0.015;
constexpr double DYNA_STEP_S = 20.0e-6;
constexpr double DYNA_START_S = 0.008;
constexpr double DYNA_END_S = 0.014;
constexpr double DYNA_TONE_HZ = 5'000.0;
constexpr double DYNA_AMP_V = 0.15;

/**
 * @struct  RunMetrics
 * @brief   Accuracy and resource cost measurements for one excitation method compared against analytic truth.
 */
struct RunMetrics {
    std::string_view Method;
    double RmsErrMv = 0.0;
    double GainErrDb = 0.0;
    std::size_t PwlPoints = 0;
    std::size_t Breakpoints = 0;
    std::size_t TransientPoints = 0;
    double PwlMemoryKb = 0.0;
    double WallMs = 0.0;
};

/**
 * @struct  ClipperCircuit
 * @brief   Owns the antiparallel 1N4148 diode clipper test circuit.
 */
struct ClipperCircuit {
    Core::Ground Gnd;
    Core::VoltageSource Vin;
    Core::Resistor RSeries;
    Core::Resistor RLoad;
    Core::Diode DPos;
    Core::Diode DNeg;
    Core::Circuit Circuit;

    explicit ClipperCircuit(const std::optional<Core::PWLParameters> &pwl, const double freq_hz, const double amp_v)
        : DPos(Core::ComponentType::DIODE), DNeg(Core::ComponentType::DIODE) {
        const Core::DiodeModel *d_model = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4148");
        REQUIRE(d_model != nullptr);

        Vin.SetName("Vin");
        if (pwl.has_value()) {
            Vin.SetSourceType(Core::Source::SourceType::PWL);
            Vin.SetPWL(*pwl);
        } else {
            Vin.SetSourceType(Core::Source::SourceType::AC);
            Vin.SetAC({.Amplitude = amp_v, .Frequency = freq_hz, .Offset = 0.0, .Magnitude = 1.0});
        }
        RSeries.SetName("Rs");
        RSeries.SetValue(CLIPPER_SERIES_OHMS);
        RLoad.SetName("Rl");
        RLoad.SetValue(CLIPPER_LOAD_OHMS);
        DPos.SetName("D1");
        DPos.SetModel(*d_model);
        DNeg.SetName("D2");
        DNeg.SetModel(*d_model);

        Circuit.Add(Gnd, {0});
        Circuit.Add(Vin, {1, 0});
        Circuit.Add(RSeries, {1, 2});
        Circuit.Add(RLoad, {2, 0});
        Circuit.Add(DPos, {2, 0});
        Circuit.Add(DNeg, {0, 2});
    }
};

std::vector<double> SampleAnalytic(const std::function<double(double)> &fn, const double stop_s, const int rate_hz) {
    const double dt = 1.0 / static_cast<double>(rate_hz);
    const std::size_t count = static_cast<std::size_t>(std::ceil(stop_s / dt)) + 1;
    std::vector<double> samples;
    samples.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        samples.push_back(fn(static_cast<double>(i) * dt));
    }
    return samples;
}

Core::PWLParameters SamplesToPwl(const std::vector<double> &samples, const int rate_hz, const int factor = 1) {
    const Core::DecodedWav decoded{.SampleRateHz = rate_hz, .Samples = samples};
    auto points = Core::BuildWavPWLPoints(decoded, 1.0, factor);
    REQUIRE(points.has_value());
    return {.Points = std::move(*points)};
}

std::vector<double> BuildUniformGrid(const double start_s, const double stop_s, const double step_s) {
    std::vector<double> grid;
    const auto count = static_cast<std::size_t>(std::floor((stop_s - start_s + 1.0e-12) / step_s)) + 1U;
    grid.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        grid.push_back(start_s + static_cast<double>(index) * step_s);
    }
    return grid;
}

std::vector<double>
ResampleLinear(const std::vector<double> &times, const std::vector<double> &values, const std::vector<double> &grid) {
    std::vector<double> out;
    out.reserve(grid.size());
    std::size_t seg = 0;
    for (const double t : grid) {
        while (seg + 2 < times.size() && times[seg + 1] < t) {
            ++seg;
        }
        const double t0 = times[seg];
        const double t1 = times[seg + 1];
        const double alpha = (t1 > t0) ? std::clamp((t - t0) / (t1 - t0), 0.0, 1.0) : 0.0;
        out.push_back(values[seg] + alpha * (values[seg + 1] - values[seg]));
    }
    return out;
}

double ComputeRms(const std::span<const double> v) {
    double sum_sq = 0.0;
    for (const double x : v) {
        sum_sq += x * x;
    }
    return std::sqrt(sum_sq / static_cast<double>(v.size()));
}

double ComputeRmsError(const std::span<const double> a, const std::span<const double> b) {
    REQUIRE(a.size() == b.size());
    double sum_sq = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double d = a[i] - b[i];
        sum_sq += d * d;
    }
    return std::sqrt(sum_sq / static_cast<double>(a.size()));
}

double ComputePwlMemoryKb(const std::optional<Core::PWLParameters> &pwl) {
    if (!pwl.has_value()) {
        return 0.0;
    }
    return static_cast<double>(pwl->Points.size() * sizeof(Core::PWLPoint)) / 1024.0;
}

std::size_t CountBreakpoints(const std::optional<Core::PWLParameters> &pwl, const double stop_s) {
    if (!pwl) {
        return 0;
    }
    const auto last = std::ranges::upper_bound(pwl->Points, stop_s, {}, &Core::PWLPoint::Time);
    return static_cast<std::size_t>(last - pwl->Points.begin()) - 1;
}

void PrintTable(const char *title, const std::vector<RunMetrics> &rows) {
    std::cout << "\n=== " << title << " ===\n"
              << std::left << std::setw(18) << "Method" << std::right << std::setw(12) << "Err_mVrms" << std::setw(11)
              << "GainErr_dB" << std::setw(10) << "PWL_Pts" << std::setw(10) << "Corners" << std::setw(11) << "Tran_Pts"
              << std::setw(10) << "Mem_KiB" << std::setw(10) << "Wall_ms"
              << "\n";
    for (const RunMetrics &r : rows) {
        std::cout << std::left << std::setw(18) << r.Method << std::right << std::fixed << std::setprecision(3)
                  << std::setw(12) << r.RmsErrMv << std::setw(11) << r.GainErrDb << std::setw(10) << r.PwlPoints
                  << std::setw(10) << r.Breakpoints << std::setw(11) << r.TransientPoints << std::setprecision(2)
                  << std::setw(10) << r.PwlMemoryKb << std::setw(10) << r.WallMs << "\n";
    }
}

RunMetrics RunClipperCase(const std::string_view method,
                          const std::optional<Core::PWLParameters> &pwl,
                          const double freq_hz,
                          const std::vector<double> &grid,
                          const std::vector<double> &ref_grid) {
    const ClipperCircuit fixture(pwl, freq_hz, CLIPPER_DRIVE_V);
    const auto t0 = std::chrono::steady_clock::now();
    const Core::TransientRun tran =
        Core::RunTransient(fixture.Circuit, {.StopTime = CLIPPER_STOP_S, .TimeStep = CLIPPER_STEP_S});
    const double wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    REQUIRE(tran.Result.has_value());
    const std::vector<double> sampled = ResampleLinear(tran.Result->Times, tran.Result->NodeVoltages[2], grid);
    const double ref_rms = ComputeRms(ref_grid);
    const double got_rms = ComputeRms(sampled);
    return {
        .Method = method,
        .RmsErrMv = ComputeRmsError(sampled, ref_grid) * 1.0e3,
        .GainErrDb = (ref_rms > 0.0 && got_rms > 0.0) ? 20.0 * std::log10(got_rms / ref_rms) : 0.0,
        .PwlPoints = pwl.has_value() ? pwl->Points.size() : 0,
        .Breakpoints = CountBreakpoints(pwl, CLIPPER_STOP_S),
        .TransientPoints = tran.Result->Times.size(),
        .PwlMemoryKb = ComputePwlMemoryKb(pwl),
        .WallMs = wall_ms,
    };
}

} // namespace

TEST_CASE("Diode clipper compares linear 44.1 kHz PWL against 4x/8x sinc and native 192 kHz", "[wav][pwl][.study]") {
    const TestSupport::NodalysInUse guard;
    const std::vector<double> grid = BuildUniformGrid(CLIPPER_SETTLE_S, CLIPPER_STOP_S, GRID_STEP_S);

    for (const double freq_hz : {1'000.0, 7'000.0, 12'000.0}) {
        const auto fn = [freq_hz](const double t) { return CLIPPER_DRIVE_V * std::sin(TWO_PI * freq_hz * t); };
        const std::vector<double> s_44k = SampleAnalytic(fn, CLIPPER_STOP_S, BASE_RATE_HZ);
        const std::vector<double> s_192k = SampleAnalytic(fn, CLIPPER_STOP_S, NATIVE_HIGH_RATE_HZ);
        const Core::PWLParameters pwl_lin = SamplesToPwl(s_44k, BASE_RATE_HZ);
        const Core::PWLParameters pwl_4x = SamplesToPwl(s_44k, BASE_RATE_HZ, Core::WAV_BAND_LIMITED_FACTOR);
        const Core::PWLParameters pwl_8x = SamplesToPwl(s_44k, BASE_RATE_HZ, 8);
        const Core::PWLParameters pwl_192k = SamplesToPwl(s_192k, NATIVE_HIGH_RATE_HZ);

        const ClipperCircuit ref_fixture(std::nullopt, freq_hz, CLIPPER_DRIVE_V);
        const Core::TransientRun ref_run =
            Core::RunTransient(ref_fixture.Circuit, {.StopTime = CLIPPER_STOP_S, .TimeStep = CLIPPER_STEP_S});
        REQUIRE(ref_run.Result.has_value());
        const std::vector<double> ref_grid =
            ResampleLinear(ref_run.Result->Times, ref_run.Result->NodeVoltages[2], grid);

        const std::vector<RunMetrics> rows = {
            RunClipperCase("Linear_44.1k", pwl_lin, freq_hz, grid, ref_grid),
            RunClipperCase("Sinc_4x_176.4k", pwl_4x, freq_hz, grid, ref_grid),
            RunClipperCase("Sinc_8x_352.8k", pwl_8x, freq_hz, grid, ref_grid),
            RunClipperCase("Native_192k", pwl_192k, freq_hz, grid, ref_grid),
        };
        const std::string title = "Diode Clipper Reconstruction (" + std::to_string(static_cast<int>(freq_hz)) + " Hz)";
        PrintTable(title.c_str(), rows);

        // At 7 kHz and 12 kHz, band-limited sinc interpolation beats linear 44.1 kHz PWL significantly.
        if (freq_hz >= 7'000.0) {
            CHECK(rows[1].RmsErrMv < rows[0].RmsErrMv * 0.5);
            CHECK(rows[2].RmsErrMv < rows[0].RmsErrMv * 0.5);
        }
    }
}

TEST_CASE("Diode clipper compares multitone and Hann burst reconstruction accuracy", "[wav][pwl][.study]") {
    const TestSupport::NodalysInUse guard;
    const std::vector<double> grid = BuildUniformGrid(0.0, CLIPPER_STOP_S, GRID_STEP_S);

    const auto multitone = [](const double t) {
        return 1.2 * std::sin(TWO_PI * 1'000.0 * t) + 1.0 * std::sin(TWO_PI * 7'000.0 * t);
    };
    const auto burst = [](const double t) {
        if (t > 0.006) {
            return 0.0;
        }
        const double win = 0.5 * (1.0 - std::cos(TWO_PI * t / 0.006));
        return 2.0 * win * std::sin(TWO_PI * 5'000.0 * t);
    };

    const std::array<std::pair<const char *, std::function<double(double)>>, 2> signals = {{
        {"Multitone (1 kHz + 7 kHz)", multitone},
        {"Hann Burst (5 kHz)", burst},
    }};

    for (const auto &[label, fn] : signals) {
        const std::vector<double> s_44k = SampleAnalytic(fn, CLIPPER_STOP_S, BASE_RATE_HZ);
        const std::vector<double> s_192k = SampleAnalytic(fn, CLIPPER_STOP_S, NATIVE_HIGH_RATE_HZ);
        // Ultra-fine reference sampled at 705.6 kHz (16x 44.1 kHz).
        const std::vector<double> s_ref = SampleAnalytic(fn, CLIPPER_STOP_S, BASE_RATE_HZ * 16);
        const ClipperCircuit ref_fixture(SamplesToPwl(s_ref, BASE_RATE_HZ * 16), 1000.0, CLIPPER_DRIVE_V);
        const Core::TransientRun ref_run =
            Core::RunTransient(ref_fixture.Circuit, {.StopTime = CLIPPER_STOP_S, .TimeStep = CLIPPER_STEP_S});
        REQUIRE(ref_run.Result.has_value());
        const std::vector<double> ref_grid =
            ResampleLinear(ref_run.Result->Times, ref_run.Result->NodeVoltages[2], grid);

        const std::vector<RunMetrics> rows = {
            RunClipperCase("Linear_44.1k", SamplesToPwl(s_44k, BASE_RATE_HZ), 1000.0, grid, ref_grid),
            RunClipperCase("Sinc_4x_176.4k",
                           SamplesToPwl(s_44k, BASE_RATE_HZ, Core::WAV_BAND_LIMITED_FACTOR),
                           1000.0,
                           grid,
                           ref_grid),
            RunClipperCase("Sinc_8x_352.8k", SamplesToPwl(s_44k, BASE_RATE_HZ, 8), 1000.0, grid, ref_grid),
            RunClipperCase("Native_192k", SamplesToPwl(s_192k, NATIVE_HIGH_RATE_HZ), 1000.0, grid, ref_grid),
        };
        PrintTable(label, rows);
        CHECK(rows[1].RmsErrMv < rows[0].RmsErrMv * 0.5);
    }
}

TEST_CASE("Dyna Comp fixture quantifies 44.1 kHz linear PWL vs sinc upsampling and native 192 kHz",
          "[wav][pwl][.study]") {
    const TestSupport::NodalysInUse guard;
    const std::vector<double> grid = BuildUniformGrid(DYNA_START_S, DYNA_END_S, DYNA_STEP_S);
    const auto fn = [](const double t) { return DYNA_AMP_V * std::sin(TWO_PI * DYNA_TONE_HZ * t); };
    const std::vector<double> s_44k = SampleAnalytic(fn, DYNA_STOP_S, BASE_RATE_HZ);
    const std::vector<double> s_192k = SampleAnalytic(fn, DYNA_STOP_S, NATIVE_HIGH_RATE_HZ);

    auto run_dyna = [&](const std::string_view label,
                        const std::optional<Core::PWLParameters> &pwl,
                        const std::vector<double> &ref_grid) -> RunMetrics {
        TestSupport::DynaCompFixtureConfig cfg{};
        cfg.OtaModel = "CA3080";
        cfg.InputFrequencyHz = DYNA_TONE_HZ;
        cfg.InputAmplitudeVolts = DYNA_AMP_V;
        cfg.InputPwl = pwl;
        cfg.StopTime = DYNA_STOP_S;
        cfg.TimeStep = DYNA_STEP_S;
        const TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(cfg);
        const auto t0 = std::chrono::steady_clock::now();
        const Core::TransientRun tran =
            Core::RunTransient(fixture.Circuit, {.StopTime = DYNA_STOP_S, .TimeStep = DYNA_STEP_S});
        const double wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        REQUIRE(tran.Result.has_value());
        const std::vector<double> sampled =
            ResampleLinear(tran.Result->Times, tran.Result->NodeVoltages[TestSupport::DynaCompNodes::FX_OUT], grid);
        const double ref_rms = ComputeRms(ref_grid);
        const double got_rms = ComputeRms(sampled);
        return {
            .Method = label,
            .RmsErrMv = ComputeRmsError(sampled, ref_grid) * 1.0e3,
            .GainErrDb = (ref_rms > 0.0 && got_rms > 0.0) ? 20.0 * std::log10(got_rms / ref_rms) : 0.0,
            .PwlPoints = pwl.has_value() ? pwl->Points.size() : 0,
            .Breakpoints = CountBreakpoints(pwl, DYNA_STOP_S),
            .TransientPoints = tran.Result->Times.size(),
            .PwlMemoryKb = ComputePwlMemoryKb(pwl),
            .WallMs = wall_ms,
        };
    };

    TestSupport::DynaCompFixtureConfig ref_cfg{};
    ref_cfg.OtaModel = "CA3080";
    ref_cfg.InputFrequencyHz = DYNA_TONE_HZ;
    ref_cfg.InputAmplitudeVolts = DYNA_AMP_V;
    ref_cfg.StopTime = DYNA_STOP_S;
    ref_cfg.TimeStep = DYNA_STEP_S;
    const TestSupport::DynaCompFixtureCircuit ref_fixture = TestSupport::BuildDynaCompFixture(ref_cfg);
    const Core::TransientRun ref_run =
        Core::RunTransient(ref_fixture.Circuit, {.StopTime = DYNA_STOP_S, .TimeStep = DYNA_STEP_S});
    REQUIRE(ref_run.Result.has_value());
    const std::vector<double> ref_grid =
        ResampleLinear(ref_run.Result->Times, ref_run.Result->NodeVoltages[TestSupport::DynaCompNodes::FX_OUT], grid);

    const std::vector<RunMetrics> rows = {
        run_dyna("Linear_44.1k", SamplesToPwl(s_44k, BASE_RATE_HZ), ref_grid),
        run_dyna("Sinc_4x_176.4k", SamplesToPwl(s_44k, BASE_RATE_HZ, Core::WAV_BAND_LIMITED_FACTOR), ref_grid),
        run_dyna("Sinc_8x_352.8k", SamplesToPwl(s_44k, BASE_RATE_HZ, 8), ref_grid),
        run_dyna("Native_192k", SamplesToPwl(s_192k, NATIVE_HIGH_RATE_HZ), ref_grid),
    };
    PrintTable("Dyna Comp 9 V Reconstruction (5 kHz)", rows);
    CHECK(rows[1].RmsErrMv < rows[0].RmsErrMv * 0.5);
}
