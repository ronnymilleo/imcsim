/**
 * @file    bbd_examples_tests.cpp
 * @brief   Validates the analog BBD chorus and delay pedal examples on Nodalys: loading, DC bias, AC comb-filter
 *          notches, LFO rate sweep, delayed echo repeats, and WAV audio export.
 */

#include "circuit/components/net_label.h"
#include "circuit/components/potentiometer.h"
#include "nodalys_in_use.h"
#include "results/point_window.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "simulation/simulator.h"
#include "simulation/wav_export.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <optional>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

constexpr std::string_view CHORUS_FILE = "guitar_chorus_pedal.imcsim";
constexpr std::string_view DELAY_FILE = "guitar_analog_delay_pedal.imcsim";
constexpr double EXPECTED_VREF_VOLTS = 4.5;
constexpr double VREF_TOLERANCE_VOLTS = 0.2;
constexpr double MIN_COMB_NOTCH_DB = 10.0;

void OpenExampleOrFail(const std::string_view file_name, GUI::Schematic &schematic) {
    const auto found = std::ranges::find(GUI::GetExamples(), file_name, &GUI::Example::FileName);
    REQUIRE(found != GUI::GetExamples().end());
    CHECK(std::string_view(found->Group) == "Audio");
    auto loaded = GUI::LoadExample(*found);
    if (!loaded) {
        FAIL(loaded.error());
    }
    CHECK(loaded->Warnings.empty());
    schematic.Replace(std::move(loaded->Elements),
                      std::move(loaded->Wires),
                      std::move(loaded->Settings),
                      std::move(loaded->Subcircuits),
                      std::move(loaded->Models));
    schematic.RestoreMeasurements(loaded->Measurements);
}

std::size_t FindNetNode(GUI::Schematic &schematic, const std::string_view net_name) {
    const GUI::Connectivity &connectivity = schematic.GetConnectivity();
    for (const auto &element : schematic.GetElements()) {
        const Core::Component &component = element->GetComponent();
        if (component.GetType() != Core::ComponentType::NET_LABEL) {
            continue;
        }
        if (static_cast<const Core::NetLabel &>(component).GetNet() == net_name) {
            const std::optional<int> node = connectivity.GetNode(element->GetPosition());
            REQUIRE(node.has_value());
            return static_cast<std::size_t>(*node);
        }
    }
    FAIL(std::string("Net not found: ") + std::string(net_name));
    return 0;
}

double ComputeWindowMean(const std::vector<double> &times,
                         const std::vector<double> &values,
                         const double start_time,
                         const double end_time) {
    double sum = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_time && times[i] <= end_time) {
            sum += values[i];
            ++count;
        }
    }
    REQUIRE(count > 0);
    return sum / static_cast<double>(count);
}

double ComputeWindowRms(const std::vector<double> &times,
                        const std::vector<double> &values,
                        const double start_time,
                        const double end_time) {
    double sum_squares = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_time && times[i] <= end_time) {
            sum_squares += values[i] * values[i];
            ++count;
        }
    }
    REQUIRE(count > 0);
    return std::sqrt(sum_squares / static_cast<double>(count));
}

double ComputePeak(const std::vector<double> &values, const double start_time, const std::vector<double> &times) {
    double peak = 0.0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_time) {
            peak = std::max(peak, std::abs(values[i]));
        }
    }
    return peak;
}

double
ComputeCombDepthDb(const Core::ACSweep &sweep, const std::size_t node, const double min_hz, const double max_hz) {
    double max_db = -1e9;
    double min_db = 1e9;
    for (std::size_t i = 0; i < sweep.Frequencies.size(); ++i) {
        const double f = sweep.Frequencies[i];
        if (f >= min_hz && f <= max_hz) {
            const double db = sweep.NodeMagnitudesDecibels[node][i];
            max_db = std::max(max_db, db);
            min_db = std::min(min_db, db);
        }
    }
    return max_db - min_db;
}

void VerifyWavExport(const Core::Transient &transient, const std::size_t out_node) {
    const std::vector<double> &values = transient.NodeVoltages[out_node];
    REQUIRE(std::ranges::all_of(values, [](const double v) { return std::isfinite(v); }));
    const Core::WavExportOptions options{.SampleRateHz = 44'100, .BitDepth = Core::WavBitDepth::PCM_16};
    const auto audio = Core::ResampleTraceToAudio(transient.Times, values, 0.0, transient.Times.back(), options);
    REQUIRE(audio.has_value());
    CHECK_FALSE(audio->Samples.empty());
    CHECK(audio->ScaleFactor > 0.0);
    const auto wav = Core::EncodeWav(*audio, Core::WavBitDepth::PCM_16);
    REQUIRE(wav.has_value());
    CHECK(wav->size() > 44);
}

void SetPotWiper(GUI::Schematic &schematic, const std::string_view name, const double wiper) {
    for (const auto &element : schematic.GetElements()) {
        Core::Component &component = element->GetComponent();
        if (component.GetName() == name) {
            static_cast<Core::Potentiometer &>(component).SetWiper(wiper);
            return;
        }
    }
    FAIL(std::string("Potentiometer not found: ") + std::string(name));
}

} // namespace

TEST_CASE("Guitar BBD chorus pedal loads, biases near 4.5 V, shows comb-filter notches, and exports WAV audio",
          "[bbd_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(CHORUS_FILE, schematic);

    const std::size_t vref_node = FindNetNode(schematic, "VREF");
    const std::size_t cv_node = FindNetNode(schematic, "CV");
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    // Operating point settles near Vref = 4.5 V and keeps CV inside the VCO control band
    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(schematic.GetCircuit());
    INFO((op_run.Result ? std::string{} : op_run.Result.error()));
    REQUIRE(op_run.Result.has_value());
    CHECK_THAT(op_run.Result->NodeVoltages[vref_node], WithinAbs(EXPECTED_VREF_VOLTS, VREF_TOLERANCE_VOLTS));
    CHECK(op_run.Result->NodeVoltages[cv_node] > 1.5);
    CHECK(op_run.Result->NodeVoltages[cv_node] < 4.5);

    // AC sweep reveals clear comb-filter notches where wet and dry cancel
    const Core::ACSweepRun ac_run = Core::RunACSweep(schematic.GetCircuit(), schematic.GetSimulationSettings().ACSweep);
    REQUIRE(ac_run.Result.has_value());
    const double depth_db = ComputeCombDepthDb(*ac_run.Result, out_node, 50.0, 2000.0);
    INFO("Chorus comb-filter peak-to-notch depth (dB): " << depth_db);
    CHECK(depth_db > MIN_COMB_NOTCH_DB);

    // Transient fits the default window, modulates CV, and produces non-silent WAV audio
    const Core::TransientSettings &tran_settings = schematic.GetSimulationSettings().Transient;
    const Core::TransientRun tran_run = Core::RunTransient(schematic.GetCircuit(), tran_settings);
    REQUIRE(tran_run.Result.has_value());
    CHECK(tran_run.Result->Times.size() <= static_cast<std::size_t>(GUI::DEFAULT_WINDOW_POINTS));
    const std::vector<double> &cv = tran_run.Result->NodeVoltages[cv_node];
    const auto [cv_min, cv_max] = std::ranges::minmax(cv);
    INFO("Chorus CV swing: " << cv_min << " V to " << cv_max << " V");
    CHECK(cv_max - cv_min > 0.5);
    CHECK(ComputePeak(tran_run.Result->NodeVoltages[out_node], 0.02, tran_run.Result->Times) > 0.05);
    const double out_mean =
        ComputeWindowMean(tran_run.Result->Times, tran_run.Result->NodeVoltages[out_node], 0.05, 0.35);
    INFO("Chorus OUT mean (LFO bleed check): " << out_mean << " V");
    CHECK(std::abs(out_mean) < 0.005);
    VerifyWavExport(*tran_run.Result, out_node);
}

TEST_CASE("Chorus Rate potentiometer meaningfully changes the LFO modulation speed", "[bbd_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(CHORUS_FILE, schematic);
    const std::size_t cv_node = FindNetNode(schematic, "CV");

    // Compare CV total variation over a 0.25 s window at fast (0%) vs slow (80%) Rate settings
    const Core::TransientSettings probe_settings{.StopTime = 0.25, .TimeStep = 100e-6};
    const auto measure_cv_variation = [&](const double rate_wiper) {
        SetPotWiper(schematic, "RV1", rate_wiper);
        const Core::TransientRun run = Core::RunTransient(schematic.GetCircuit(), probe_settings);
        INFO((run.Result ? std::string{} : run.Result.error()));
        REQUIRE(run.Result.has_value());
        const std::vector<double> &cv = run.Result->NodeVoltages[cv_node];
        double total_variation = 0.0;
        for (std::size_t i = 1; i < cv.size(); ++i) {
            total_variation += std::abs(cv[i] - cv[i - 1]);
        }
        return total_variation;
    };

    const double fast_variation = measure_cv_variation(0.0);
    const double slow_variation = measure_cv_variation(0.8);
    INFO("CV variation: fast=" << fast_variation << " V, slow=" << slow_variation << " V");
    CHECK(fast_variation > 2.0 * slow_variation);
}

TEST_CASE("Guitar BBD analog delay pedal produces delayed echo repeats and exports WAV audio", "[bbd_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(DELAY_FILE, schematic);

    const std::size_t vref_node = FindNetNode(schematic, "VREF");
    const std::size_t cv_node = FindNetNode(schematic, "CV");
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    // Operating point settles near Vref = 4.5 V
    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(schematic.GetCircuit());
    REQUIRE(op_run.Result.has_value());
    CHECK_THAT(op_run.Result->NodeVoltages[vref_node], WithinAbs(EXPECTED_VREF_VOLTS, VREF_TOLERANCE_VOLTS));
    CHECK(op_run.Result->NodeVoltages[cv_node] > 0.5);
    CHECK(op_run.Result->NodeVoltages[cv_node] < 4.9);

    // Transient fits the default window and shows echo energy after the dry pulse ends (t > 20 ms)
    const Core::TransientRun tran_run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(tran_run.Result.has_value());
    CHECK(tran_run.Result->Times.size() <= static_cast<std::size_t>(GUI::DEFAULT_WINDOW_POINTS));

    const std::vector<double> &times = tran_run.Result->Times;
    const std::vector<double> &out = tran_run.Result->NodeVoltages[out_node];
    const double dry_rms = ComputeWindowRms(times, out, 0.005, 0.015);
    const double gap_rms = ComputeWindowRms(times, out, 0.025, 0.038);
    const double echo1_rms = ComputeWindowRms(times, out, 0.045, 0.065);
    const double echo2_rms = ComputeWindowRms(times, out, 0.090, 0.115);
    INFO("Delay RMS: dry=" << dry_rms << ", gap=" << gap_rms << ", echo1=" << echo1_rms << ", echo2=" << echo2_rms);
    CHECK(dry_rms > 0.03);
    CHECK(echo1_rms > 3.0 * gap_rms);
    CHECK(echo2_rms > 1.5 * gap_rms);
    CHECK(echo1_rms > echo2_rms);

    VerifyWavExport(*tran_run.Result, out_node);
}
