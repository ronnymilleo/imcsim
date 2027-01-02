/**
 * @file    pedal_examples_tests.cpp
 * @brief   Validates the MXR Phase 90 phaser, Boss GE-7 graphic EQ, and Ross/Dyna Comp OTA compressor pedal examples
 *          on Nodalys: loading, DC bias, notches, EQ response, 9 V vs 18 V headroom, closed-loop compression,
 *          dynamic envelope, Blend control, and WAV export.
 */

#include "circuit/circuit.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/net_label.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/switch.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "results/point_window.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "simulation/simulator.h"
#include "simulation/structural_diagnostics.h"
#include "simulation/wav_export.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

constexpr std::string_view PHASER_FILE = "guitar_phaser_pedal.imcsim";
constexpr std::string_view EQ_FILE = "guitar_graphic_eq_pedal.imcsim";
constexpr std::string_view COMPRESSOR_FILE = "guitar_ota_compressor_pedal.imcsim";
constexpr double EXPECTED_PHASER_VREF_VOLTS = 4.5;
constexpr double EXPECTED_PHASER_VZENER_VOLTS = 5.0;
constexpr double BIAS_TOLERANCE_VOLTS = 0.25;
constexpr double MIN_NOTCH_PROMINENCE_DB = 8.0;
constexpr double FLAT_TOLERANCE_DB = 1.5;
constexpr std::array EQ_BANDS_HZ{100.0, 200.0, 400.0, 800.0, 1600.0, 3200.0, 6400.0};
// Preferred component values put the gyrator peaks up to 7.4% away from the nominal centers
constexpr double BAND_CENTER_TOLERANCE = 0.10;
constexpr double MIN_PEAK_CHANGE_DB = 12.0;
constexpr double MIN_SHELF_CHANGE_DB = 7.0;
constexpr double COMPRESSOR_WEAK_AMP_VOLTS = 0.05;
constexpr double COMPRESSOR_STRONG_AMP_VOLTS = 0.40;
constexpr double MIN_COMPRESSION_RATIO = 2.0;

/**
 * @struct  Notch
 * @brief   Frequency and magnitude of one local minimum in an AC sweep response.
 */
struct Notch {
    double FrequencyHz = 0.0; ///< Frequency of the notch minimum in hertz.
    double MagnitudeDb = 0.0; ///< Magnitude at the notch minimum in decibels.
    double DepthDb = 0.0;     ///< Drop below the surrounding peak magnitude in decibels.
};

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
    CHECK(schematic.SaveMeasurements() == loaded->Measurements);
    const std::vector<Core::StructuralDiagnostic> diagnostics = Core::DiagnoseCircuitStructure(schematic.GetCircuit());
    INFO((diagnostics.empty() ? std::string{} : diagnostics.front().Message));
    CHECK(diagnostics.empty());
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

Core::Component &FindComponent(GUI::Schematic &schematic, const std::string_view name) {
    for (const auto &element : schematic.GetElements()) {
        Core::Component &component = element->GetComponent();
        if (component.GetName() == name) {
            return component;
        }
    }
    FAIL(std::string("Component not found: ") + std::string(name));
    return schematic.GetElements().front()->GetComponent();
}

void SetPotWiper(GUI::Schematic &schematic, const std::string_view name, const double wiper) {
    static_cast<Core::Potentiometer &>(FindComponent(schematic, name)).SetWiper(wiper);
}

void SetSwitchClosed(GUI::Schematic &schematic, const std::string_view name, const bool is_closed) {
    static_cast<Core::Switch &>(FindComponent(schematic, name)).SetClosed(is_closed);
}

void SetSwitchThrowB(GUI::Schematic &schematic, const std::string_view name, const bool is_throw_b) {
    static_cast<Core::ChangeoverSwitch &>(FindComponent(schematic, name)).SetThrowB(is_throw_b);
}

void SetSourceAmplitude(GUI::Schematic &schematic, const std::string_view name, const double amplitude) {
    auto &source = static_cast<Core::VoltageSource &>(FindComponent(schematic, name));
    Core::ACParameters ac = source.GetAC();
    ac.Amplitude = amplitude;
    source.SetAC(ac);
}

void SetSourcePwlBurst(GUI::Schematic &schematic,
                       const std::string_view name,
                       const double frequency_hz,
                       const double sample_step_s,
                       const double duration_s) {
    std::vector<Core::PWLPoint> points;
    const std::size_t count = static_cast<std::size_t>(std::floor(duration_s / sample_step_s)) + 1;
    points.reserve(count);
    const double omega = 2.0 * std::numbers::pi * frequency_hz;
    for (std::size_t i = 0; i < count; ++i) {
        const double t = static_cast<double>(i) * sample_step_s;
        double amp = COMPRESSOR_WEAK_AMP_VOLTS;
        if (t >= 0.10 && t < 0.20) {
            amp = COMPRESSOR_STRONG_AMP_VOLTS;
        }
        points.push_back({.Time = t, .Value = amp * std::sin(omega * t)});
    }
    auto &source = static_cast<Core::VoltageSource &>(FindComponent(schematic, name));
    source.SetSourceType(Core::Source::SourceType::PWL);
    source.SetPWL({.Points = points});
}

double FindCurrentOrFail(const std::vector<Core::ComponentCurrent> &currents, const std::string_view name) {
    const auto found = std::ranges::find(currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != currents.end());
    return found->Current;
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

double ComputeWindowRmsAc(const std::vector<double> &times,
                          const std::vector<double> &values,
                          const double start_time,
                          const double end_time) {
    const double mean = ComputeWindowMean(times, values, start_time, end_time);
    double sum_sq = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_time && times[i] <= end_time) {
            const double centered = values[i] - mean;
            sum_sq += centered * centered;
            ++count;
        }
    }
    REQUIRE(count > 0);
    return std::sqrt(sum_sq / static_cast<double>(count));
}

void CheckNoSoaWarnings(const std::vector<std::string> &warnings) {
    for (const std::string &warning : warnings) {
        INFO(warning);
        CHECK_FALSE(warning.contains("exceeds its"));
    }
}

double ComputeBandPeakToPeak(const std::vector<double> &times,
                             const std::vector<double> &values,
                             const double start_time,
                             const double end_time) {
    double min_value = 1e9;
    double max_value = -1e9;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_time && times[i] <= end_time) {
            min_value = std::min(min_value, values[i]);
            max_value = std::max(max_value, values[i]);
            ++count;
        }
    }
    REQUIRE(count > 0);
    return max_value - min_value;
}

double ComputeFundamentalThdPercent(const std::vector<double> &times,
                                    const std::vector<double> &values,
                                    const double start_time,
                                    const double end_time,
                                    const double fundamental_hz) {
    const double end_window = start_time + std::floor((end_time - start_time) * fundamental_hz) / fundamental_hz;
    double mean = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_time && times[i] < end_window) {
            mean += values[i];
            ++count;
        }
    }
    REQUIRE(count > 0);
    mean /= static_cast<double>(count);

    double sin_sum = 0.0;
    double cos_sum = 0.0;
    double ac_energy = 0.0;
    const double omega = 2.0 * std::numbers::pi * fundamental_hz;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_time && times[i] < end_window) {
            const double sample = values[i] - mean;
            ac_energy += sample * sample;
            sin_sum += sample * std::sin(omega * times[i]);
            cos_sum += sample * std::cos(omega * times[i]);
        }
    }
    const double n = static_cast<double>(count);
    const double fund_amp = (2.0 / n) * std::hypot(sin_sum, cos_sum);
    const double fund_energy = 0.5 * fund_amp * fund_amp * n;
    const double residual_energy = std::max(0.0, ac_energy - fund_energy);
    REQUIRE(fund_energy > 0.0);
    return 100.0 * std::sqrt(residual_energy / fund_energy);
}

double MagnitudeAtFrequency(const Core::ACSweep &sweep, const std::size_t node, const double target_hz) {
    std::size_t best_index = 0;
    double best_error = 1e18;
    for (std::size_t i = 0; i < sweep.Frequencies.size(); ++i) {
        const double error = std::abs(sweep.Frequencies[i] - target_hz);
        if (error < best_error) {
            best_error = error;
            best_index = i;
        }
    }
    return sweep.NodeMagnitudesDecibels[node][best_index];
}

void CheckBandResponse(const Core::ACSweep &sweep,
                       const Core::ACSweep &flat,
                       const std::size_t out_node,
                       const std::size_t band,
                       const double position) {
    const double center_hz = EQ_BANDS_HZ[band];
    const double direction = position == 1.0 ? 1.0 : -1.0;
    const auto change_db = [&](const double hz) {
        return direction * (MagnitudeAtFrequency(sweep, out_node, hz) - MagnitudeAtFrequency(flat, out_node, hz));
    };
    if (band + 1 == EQ_BANDS_HZ.size()) {
        // The passive RC shelf keeps rising above its label, unlike the six gyrators
        CHECK(change_db(center_hz) > MIN_SHELF_CHANGE_DB);
        CHECK(change_db(2.0 * center_hz) > change_db(center_hz));
        return;
    }
    CHECK(change_db(center_hz) > MIN_PEAK_CHANGE_DB);
    const auto &response = sweep.NodeMagnitudesDecibels.at(out_node);
    const auto [low, high] = std::ranges::minmax_element(response);
    const auto extreme = position == 1.0 ? high : low;
    const auto bin = static_cast<std::size_t>(extreme - response.begin());
    CHECK_THAT(sweep.Frequencies.at(bin), Catch::Matchers::WithinRel(center_hz, BAND_CENTER_TOLERANCE));
}

std::vector<Notch> FindNotches(const Core::ACSweep &sweep,
                               const std::size_t node,
                               const double min_hz,
                               const double max_hz,
                               const double min_depth_db) {
    const std::vector<double> &freqs = sweep.Frequencies;
    const std::vector<double> &mags = sweep.NodeMagnitudesDecibels[node];
    std::vector<Notch> notches;
    for (std::size_t i = 1; i + 1 < freqs.size(); ++i) {
        if (freqs[i] < min_hz || freqs[i] > max_hz) {
            continue;
        }
        if (mags[i] <= mags[i - 1] && mags[i] <= mags[i + 1]) {
            double left_peak = mags[i];
            for (std::size_t j = i; j > 0 && freqs[j] >= min_hz; --j) {
                left_peak = std::max(left_peak, mags[j - 1]);
            }
            double right_peak = mags[i];
            for (std::size_t j = i + 1; j < freqs.size() && freqs[j] <= max_hz; ++j) {
                right_peak = std::max(right_peak, mags[j]);
            }
            const double depth_db = std::min(left_peak, right_peak) - mags[i];
            if (depth_db >= min_depth_db) {
                notches.push_back({.FrequencyHz = freqs[i], .MagnitudeDb = mags[i], .DepthDb = depth_db});
            }
        }
    }
    return notches;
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

} // namespace

TEST_CASE("MXR Phase 90 phaser biases cleanly, swings LFO_GATE, and exports WAV audio", "[pedal_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(PHASER_FILE, schematic);

    const std::size_t vref_node = FindNetNode(schematic, "VREF");
    const std::size_t vzener_node = FindNetNode(schematic, "VZENER");
    const std::size_t lfo_node = FindNetNode(schematic, "LFO_GATE");
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(schematic.GetCircuit());
    INFO((op_run.Result ? std::string{} : op_run.Result.error()));
    REQUIRE(op_run.Result.has_value());
    CheckNoSoaWarnings(op_run.Result->Warnings);
    INFO("Phase 90 OP: VREF=" << op_run.Result->NodeVoltages[vref_node]
                              << " V, VZENER=" << op_run.Result->NodeVoltages[vzener_node]
                              << " V, LFO_GATE=" << op_run.Result->NodeVoltages[lfo_node] << " V");
    CHECK_THAT(op_run.Result->NodeVoltages[vref_node], WithinAbs(EXPECTED_PHASER_VREF_VOLTS, BIAS_TOLERANCE_VOLTS));
    CHECK_THAT(op_run.Result->NodeVoltages[vzener_node], WithinAbs(EXPECTED_PHASER_VZENER_VOLTS, BIAS_TOLERANCE_VOLTS));
    CHECK(op_run.Result->NodeVoltages[lfo_node] > 2.0);
    CHECK(op_run.Result->NodeVoltages[lfo_node] < 3.5);

    const Core::TransientSettings &tran_settings = schematic.GetSimulationSettings().Transient;
    const Core::TransientRun tran_run = Core::RunTransient(schematic.GetCircuit(), tran_settings);
    INFO((tran_run.Result ? std::string{} : tran_run.Result.error()));
    REQUIRE(tran_run.Result.has_value());
    CheckNoSoaWarnings(tran_run.Result->Warnings);
    CHECK(tran_run.Result->Times.size() <= static_cast<std::size_t>(GUI::DEFAULT_WINDOW_POINTS));

    const double lfo_swing = ComputeBandPeakToPeak(tran_run.Result->Times,
                                                   tran_run.Result->NodeVoltages[lfo_node],
                                                   0.02,
                                                   tran_settings.StopTime);
    const double out_mean = ComputeWindowMean(tran_run.Result->Times,
                                              tran_run.Result->NodeVoltages[out_node],
                                              0.10,
                                              tran_settings.StopTime);
    const double out_swing = ComputeBandPeakToPeak(tran_run.Result->Times,
                                                   tran_run.Result->NodeVoltages[out_node],
                                                   0.05,
                                                   tran_settings.StopTime);
    INFO("Phase 90 tran: LFO_GATE swing=" << lfo_swing << " Vpp, OUT mean (0.10-" << tran_settings.StopTime
                                          << "s)=" << out_mean << " V, OUT swing=" << out_swing << " Vpp");
    CHECK(lfo_swing > 0.3);
    CHECK(out_swing > 0.1);
    // Low-frequency bleed stays under 50 mV after output coupling cap C6 (1 uF, 100 kOhm) settles
    CHECK(std::abs(out_mean) < 0.05);
    VerifyWavExport(*tran_run.Result, out_node);
}

TEST_CASE("MXR Phase 90 switches between two notches and one notch, responds to feedback and bias",
          "[pedal_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(PHASER_FILE, schematic);
    const std::size_t out_node = FindNetNode(schematic, "OUT");
    const Core::ACSweepSettings &ac_settings = schematic.GetSimulationSettings().ACSweep;

    // Phase 90 mode (SW1 Throw A, SW2 closed = Block Logo): two distinct notches
    const Core::ACSweepRun p90_block = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    INFO((p90_block.Result ? std::string{} : p90_block.Result.error()));
    REQUIRE(p90_block.Result.has_value());
    const std::vector<Notch> block_notches =
        FindNotches(*p90_block.Result, out_node, 50.0, 15000.0, MIN_NOTCH_PROMINENCE_DB);
    INFO("Phase 90 Block notches count=" << block_notches.size());
    for (const Notch &n : block_notches) {
        INFO("  Block notch: " << n.FrequencyHz << " Hz, mag=" << n.MagnitudeDb << " dB, depth=" << n.DepthDb << " dB");
    }
    REQUIRE(block_notches.size() == 2);

    // Phase 45 mode (SW1 Throw B): one distinct notch
    SetSwitchThrowB(schematic, "SW1", true);
    const Core::ACSweepRun p45_run = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(p45_run.Result.has_value());
    const std::vector<Notch> p45_notches =
        FindNotches(*p45_run.Result, out_node, 50.0, 15000.0, MIN_NOTCH_PROMINENCE_DB);
    INFO("Phase 45 notches count=" << p45_notches.size());
    for (const Notch &n : p45_notches) {
        INFO("  Phase 45 notch: " << n.FrequencyHz << " Hz, mag=" << n.MagnitudeDb << " dB, depth=" << n.DepthDb
                                  << " dB");
    }
    REQUIRE(p45_notches.size() == 1);

    // Back to Phase 90, open SW2 (Script Logo): pure all-pass gives much deeper notches
    SetSwitchThrowB(schematic, "SW1", false);
    SetSwitchClosed(schematic, "SW2", false);
    const Core::ACSweepRun p90_script = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(p90_script.Result.has_value());
    const std::vector<Notch> script_notches =
        FindNotches(*p90_script.Result, out_node, 50.0, 15000.0, MIN_NOTCH_PROMINENCE_DB);
    INFO("Phase 90 Script notches count=" << script_notches.size());
    for (const Notch &n : script_notches) {
        INFO("  Script notch: " << n.FrequencyHz << " Hz, mag=" << n.MagnitudeDb << " dB, depth=" << n.DepthDb
                                << " dB");
    }
    REQUIRE(script_notches.size() == 2);
    // Four matched all-pass stages cancel the dry signal at phase shifts of pi and 3 pi
    constexpr double NOTCH_RATIO_TOLERANCE = 0.05;
    const double expected_ratio = std::tan(3.0 * std::numbers::pi / 8.0) / std::tan(std::numbers::pi / 8.0);
    CHECK_THAT(script_notches.back().FrequencyHz / script_notches.front().FrequencyHz,
               Catch::Matchers::WithinRel(expected_ratio, NOTCH_RATIO_TOLERANCE));
    CHECK(block_notches.front().FrequencyHz < p45_notches.front().FrequencyHz);
    CHECK(p45_notches.front().FrequencyHz < block_notches.back().FrequencyHz);
    CHECK(script_notches.front().DepthDb > block_notches.front().DepthDb + 10.0);

    // Shift RV2 bias trimpot toward GND (higher wiper on R90-oriented RV2 lowers LFO_GATE and notch frequencies)
    SetPotWiper(schematic, "RV2", 0.65);
    const Core::ACSweepRun p90_shifted = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(p90_shifted.Result.has_value());
    const std::vector<Notch> shifted_notches =
        FindNotches(*p90_shifted.Result, out_node, 50.0, 15000.0, MIN_NOTCH_PROMINENCE_DB);
    REQUIRE(shifted_notches.size() == 2);
    INFO("RV2 shift: notch 1 " << script_notches.front().FrequencyHz << " Hz -> " << shifted_notches.front().FrequencyHz
                               << " Hz");
    CHECK(shifted_notches.front().FrequencyHz < script_notches.front().FrequencyHz * 0.5);
}

TEST_CASE("Boss GE-7 graphic EQ biases in 18 V and 9 V modes and exports WAV audio", "[pedal_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(EQ_FILE, schematic);

    const std::size_t vdd_node = FindNetNode(schematic, "VDD");
    const std::size_t vref_node = FindNetNode(schematic, "VREF");
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    // Default Throw A: 18 V charge-pump mode
    const Core::OperatingPointRun op_18v = Core::RunOperatingPoint(schematic.GetCircuit());
    INFO((op_18v.Result ? std::string{} : op_18v.Result.error()));
    REQUIRE(op_18v.Result.has_value());
    CheckNoSoaWarnings(op_18v.Result->Warnings);
    const double vdd_18v = op_18v.Result->NodeVoltages[vdd_node];
    const double vref_18v = op_18v.Result->NodeVoltages[vref_node];
    INFO("GE-7 18V OP: VDD=" << vdd_18v << " V, VREF=" << vref_18v << " V");
    CHECK(vdd_18v > 14.5);
    CHECK(vdd_18v < 17.8);
    CHECK_THAT(vref_18v, WithinAbs(vdd_18v * 0.5, BIAS_TOLERANCE_VOLTS));

    // Throw B: 9 V mode
    SetSwitchThrowB(schematic, "SW1", true);
    const Core::OperatingPointRun op_9v = Core::RunOperatingPoint(schematic.GetCircuit());
    REQUIRE(op_9v.Result.has_value());
    CheckNoSoaWarnings(op_9v.Result->Warnings);
    const double vdd_9v = op_9v.Result->NodeVoltages[vdd_node];
    const double vref_9v = op_9v.Result->NodeVoltages[vref_node];
    INFO("GE-7 9V OP: VDD=" << vdd_9v << " V, VREF=" << vref_9v << " V");
    CHECK(vdd_9v > 8.2);
    CHECK(vdd_9v < 9.0);
    CHECK_THAT(vref_9v, WithinAbs(vdd_9v * 0.5, BIAS_TOLERANCE_VOLTS));

    // Return to 18 V and verify default transient + WAV export
    SetSwitchThrowB(schematic, "SW1", false);
    const Core::TransientSettings &tran_settings = schematic.GetSimulationSettings().Transient;
    const Core::TransientRun tran_run = Core::RunTransient(schematic.GetCircuit(), tran_settings);
    INFO((tran_run.Result ? std::string{} : tran_run.Result.error()));
    REQUIRE(tran_run.Result.has_value());
    CheckNoSoaWarnings(tran_run.Result->Warnings);
    CHECK(tran_run.Result->Times.size() <= static_cast<std::size_t>(GUI::DEFAULT_WINDOW_POINTS));
    const double out_mean =
        ComputeWindowMean(tran_run.Result->Times, tran_run.Result->NodeVoltages[out_node], 0.02, 0.1);
    INFO("GE-7 OUT DC mean=" << out_mean << " V");
    CHECK(std::abs(out_mean) < 0.02);
    VerifyWavExport(*tran_run.Result, out_node);
}

TEST_CASE("Boss GE-7 is flat at center, shapes a V curve, and achieves wide boost-to-cut range", "[pedal_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(EQ_FILE, schematic);
    const std::size_t out_node = FindNetNode(schematic, "OUT");
    const Core::ACSweepSettings &ac_settings = schematic.GetSimulationSettings().ACSweep;
    const std::array<std::string_view, EQ_BANDS_HZ.size()> faders = {"RV1", "RV2", "RV3", "RV4", "RV5", "RV6", "RV7"};

    // Default V curve boosts lows/highs above 800 Hz cut
    const Core::ACSweepRun v_run = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    INFO((v_run.Result ? std::string{} : v_run.Result.error()));
    REQUIRE(v_run.Result.has_value());
    const double v_100 = MagnitudeAtFrequency(*v_run.Result, out_node, 100.0);
    const double v_800 = MagnitudeAtFrequency(*v_run.Result, out_node, 800.0);
    const double v_6400 = MagnitudeAtFrequency(*v_run.Result, out_node, 6400.0);
    INFO("GE-7 V-curve: 100Hz=" << v_100 << " dB, 800Hz=" << v_800 << " dB, 6.4kHz=" << v_6400 << " dB");
    CHECK(v_100 > v_800 + 2.0);
    CHECK(v_6400 > v_800 + 2.0);

    // Flat curve: all faders centered at 0.50
    for (const std::string_view fader : faders) {
        SetPotWiper(schematic, fader, 0.5);
    }
    const Core::ACSweepRun flat_run = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(flat_run.Result.has_value());
    const double flat_mid = MagnitudeAtFrequency(*flat_run.Result, out_node, 1000.0);
    double max_deviation = 0.0;
    for (std::size_t i = 0; i < flat_run.Result->Frequencies.size(); ++i) {
        const double f = flat_run.Result->Frequencies[i];
        if (f >= 50.0 && f <= 16000.0) {
            max_deviation =
                std::max(max_deviation, std::abs(flat_run.Result->NodeMagnitudesDecibels[out_node][i] - flat_mid));
        }
    }
    INFO("GE-7 flat mid=" << flat_mid << " dB, max deviation (50 Hz - 16 kHz)=" << max_deviation << " dB");
    CHECK(max_deviation < FLAT_TOLERANCE_DB);

    for (std::size_t index = 0; index < faders.size(); ++index) {
        const auto fader = faders[index];
        const double center_hz = EQ_BANDS_HZ[index];
        CAPTURE(fader, center_hz);
        for (const double position : {0.0, 1.0}) {
            CAPTURE(position);
            SetPotWiper(schematic, fader, position);
            const Core::ACSweepRun run = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
            REQUIRE(run.Result.has_value());
            const auto &sweep = *run.Result;
            CheckBandResponse(sweep, *flat_run.Result, out_node, index, position);
        }
        SetPotWiper(schematic, fader, 0.5);
    }
}

TEST_CASE("Boss GE-7 stays cleaner on 18 V rail than 9 V rail under high-level input", "[pedal_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(EQ_FILE, schematic);
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    // Set flat EQ, full Master Level (RV8 = 1.0), and hot 4.0 V peak input so 9 V rail clips while 18 V stays clean
    for (const std::string_view fader : {"RV1", "RV2", "RV3", "RV4", "RV5", "RV6", "RV7"}) {
        SetPotWiper(schematic, fader, 0.5);
    }
    SetPotWiper(schematic, "RV8", 1.0);
    SetSourceAmplitude(schematic, "Vin1", 4.0);
    const Core::TransientSettings settings{.StopTime = 0.05, .TimeStep = 50e-6};

    SetSwitchThrowB(schematic, "SW1", false);
    const Core::TransientRun run_18v = Core::RunTransient(schematic.GetCircuit(), settings);
    INFO((run_18v.Result ? std::string{} : run_18v.Result.error()));
    REQUIRE(run_18v.Result.has_value());

    SetSwitchThrowB(schematic, "SW1", true);
    const Core::TransientRun run_9v = Core::RunTransient(schematic.GetCircuit(), settings);
    INFO((run_9v.Result ? std::string{} : run_9v.Result.error()));
    REQUIRE(run_9v.Result.has_value());

    const double thd_18v =
        ComputeFundamentalThdPercent(run_18v.Result->Times, run_18v.Result->NodeVoltages[out_node], 0.02, 0.05, 440.0);
    const double thd_9v =
        ComputeFundamentalThdPercent(run_9v.Result->Times, run_9v.Result->NodeVoltages[out_node], 0.02, 0.05, 440.0);
    const double pp_18v =
        ComputeBandPeakToPeak(run_18v.Result->Times, run_18v.Result->NodeVoltages[out_node], 0.02, 0.05);
    const double pp_9v = ComputeBandPeakToPeak(run_9v.Result->Times, run_9v.Result->NodeVoltages[out_node], 0.02, 0.05);
    INFO("GE-7 headroom @ 4.0 Vpk: 18V THD=" << thd_18v << "% (" << pp_18v << " Vpp) | 9V THD=" << thd_9v << "% ("
                                             << pp_9v << " Vpp)");
    CHECK(thd_18v < 5.0);
    CHECK(thd_9v > thd_18v * 3.0);
    CHECK(pp_18v > pp_9v + 1.5);
}

TEST_CASE("Ross/Dyna Comp OTA compressor biases cleanly, has clean passband, and exports WAV audio",
          "[pedal_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(COMPRESSOR_FILE, schematic);

    const std::size_t vref_node = FindNetNode(schematic, "VREF");
    const std::size_t iabc_node = FindNetNode(schematic, "I_ABC");
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(schematic.GetCircuit());
    INFO((op_run.Result ? std::string{} : op_run.Result.error()));
    REQUIRE(op_run.Result.has_value());
    CheckNoSoaWarnings(op_run.Result->Warnings);
    const double vref = op_run.Result->NodeVoltages[vref_node];
    const double v_iabc = op_run.Result->NodeVoltages[iabc_node];
    const double i_iabc = FindCurrentOrFail(op_run.Result->Currents, "U1.IABC");
    INFO("OTA Comp OP: VREF=" << vref << " V, V(I_ABC)=" << v_iabc << " V, I(U1.IABC)=" << i_iabc * 1e6 << " uA");
    CHECK_THAT(vref, WithinAbs(EXPECTED_PHASER_VREF_VOLTS, BIAS_TOLERANCE_VOLTS));
    CHECK(v_iabc > 1.0);
    CHECK(i_iabc > 100e-6);

    const Core::ACSweepSettings &ac_settings = schematic.GetSimulationSettings().ACSweep;
    const Core::ACSweepRun ac_run = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    INFO((ac_run.Result ? std::string{} : ac_run.Result.error()));
    REQUIRE(ac_run.Result.has_value());
    const double gain_440 = MagnitudeAtFrequency(*ac_run.Result, out_node, 440.0);
    const double gain_100 = MagnitudeAtFrequency(*ac_run.Result, out_node, 100.0);
    const double gain_4k = MagnitudeAtFrequency(*ac_run.Result, out_node, 4000.0);
    const double gain_20k = MagnitudeAtFrequency(*ac_run.Result, out_node, 20000.0);
    INFO("OTA Comp AC: 100Hz=" << gain_100 << " dB, 440Hz=" << gain_440 << " dB, 4kHz=" << gain_4k
                               << " dB, 20kHz=" << gain_20k << " dB");
    CHECK(gain_440 > 12.0);
    CHECK(std::abs(gain_100 - gain_440) < 3.0);
    CHECK(std::abs(gain_4k - gain_440) < 3.0);
    CHECK(gain_20k < gain_440);

    const Core::TransientSettings &tran_settings = schematic.GetSimulationSettings().Transient;
    const Core::TransientRun tran_run = Core::RunTransient(schematic.GetCircuit(), tran_settings);
    INFO((tran_run.Result ? std::string{} : tran_run.Result.error()));
    REQUIRE(tran_run.Result.has_value());
    CheckNoSoaWarnings(tran_run.Result->Warnings);
    CHECK(tran_run.Result->Times.size() <= static_cast<std::size_t>(GUI::DEFAULT_WINDOW_POINTS));
    const double out_mean =
        ComputeWindowMean(tran_run.Result->Times, tran_run.Result->NodeVoltages[out_node], 0.20, 0.35);
    const double out_pp =
        ComputeBandPeakToPeak(tran_run.Result->Times, tran_run.Result->NodeVoltages[out_node], 0.20, 0.35);
    INFO("OTA Comp default tran: OUT mean=" << out_mean << " V, OUT swing=" << out_pp << " Vpp");
    CHECK(std::abs(out_mean) < 0.05);
    CHECK(out_pp > 0.5);
    VerifyWavExport(*tran_run.Result, out_node);
}

TEST_CASE("Ross/Dyna Comp compresses steady-state level, drops I_ABC, tracks dynamic bursts, and blends dry/wet",
          "[pedal_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(COMPRESSOR_FILE, schematic);
    const std::size_t out_node = FindNetNode(schematic, "OUT");
    const std::size_t iabc_node = FindNetNode(schematic, "I_ABC");
    const Core::TransientSettings steady_settings{.StopTime = 0.20, .TimeStep = 50e-6};
    const double input_step_db = 20.0 * std::log10(COMPRESSOR_STRONG_AMP_VOLTS / COMPRESSOR_WEAK_AMP_VOLTS);

    const auto measure_steady = [&](const double amp_volts) {
        SetSourceAmplitude(schematic, "Vin1", amp_volts);
        const Core::TransientRun run = Core::RunTransient(schematic.GetCircuit(), steady_settings);
        INFO((run.Result ? std::string{} : run.Result.error()));
        REQUIRE(run.Result.has_value());
        CheckNoSoaWarnings(run.Result->Warnings);
        const double out_rms = ComputeWindowRmsAc(run.Result->Times, run.Result->NodeVoltages[out_node], 0.14, 0.20);
        const double iabc_v_mean =
            ComputeWindowMean(run.Result->Times, run.Result->NodeVoltages[iabc_node], 0.14, 0.20);
        const auto iabc_trace = std::ranges::find(run.Result->Currents, "U1.IABC", &Core::ComponentTrace::Name);
        REQUIRE(iabc_trace != run.Result->Currents.end());
        const double iabc_i_mean = ComputeWindowMean(run.Result->Times, iabc_trace->Values, 0.14, 0.20);
        return std::tuple{out_rms, iabc_v_mean, iabc_i_mean};
    };

    // Wet (RV4 = 1.0): strong closed-loop compression and clear I_ABC drop
    SetPotWiper(schematic, "RV4", 1.0);
    const auto [wet_weak_rms, wet_weak_v, wet_weak_i] = measure_steady(COMPRESSOR_WEAK_AMP_VOLTS);
    const auto [wet_strong_rms, wet_strong_v, wet_strong_i] = measure_steady(COMPRESSOR_STRONG_AMP_VOLTS);
    const double wet_delta_db = 20.0 * std::log10(wet_strong_rms / wet_weak_rms);
    const double wet_ratio = input_step_db / wet_delta_db;
    INFO("OTA Comp wet: weak=" << wet_weak_rms << " Vrms (Iabc=" << wet_weak_i * 1e6 << " uA, V=" << wet_weak_v
                               << " V) | strong=" << wet_strong_rms << " Vrms (Iabc=" << wet_strong_i * 1e6
                               << " uA, V=" << wet_strong_v << " V) | dIn=" << input_step_db
                               << " dB, dOut=" << wet_delta_db << " dB, ratio=" << wet_ratio << ":1");
    CHECK(wet_strong_i < wet_weak_i * 0.65);
    CHECK(wet_strong_v > 1.0);
    CHECK(wet_strong_i > 10e-6);
    CHECK(wet_delta_db < input_step_db / MIN_COMPRESSION_RATIO);
    CHECK(wet_ratio >= MIN_COMPRESSION_RATIO);

    // Dry (RV4 = 0.0): passes uncompressed ~+18 dB step
    SetPotWiper(schematic, "RV4", 0.0);
    const Core::ACSweepRun dry_ac = Core::RunACSweep(schematic.GetCircuit(), schematic.GetSimulationSettings().ACSweep);
    REQUIRE(dry_ac.Result.has_value());
    const double dry_ac_440 = MagnitudeAtFrequency(*dry_ac.Result, out_node, 440.0);
    const auto [dry_weak_rms, dry_weak_v, dry_weak_i] = measure_steady(COMPRESSOR_WEAK_AMP_VOLTS);
    const auto [dry_strong_rms, dry_strong_v, dry_strong_i] = measure_steady(COMPRESSOR_STRONG_AMP_VOLTS);
    const double dry_delta_db = 20.0 * std::log10(dry_strong_rms / dry_weak_rms);
    INFO("OTA Comp dry: AC@440=" << dry_ac_440 << " dB | weak=" << dry_weak_rms << " Vrms | strong=" << dry_strong_rms
                                 << " Vrms | dOut=" << dry_delta_db << " dB");
    CHECK_THAT(dry_delta_db, WithinAbs(input_step_db, 1.0));

    // Dynamic transient burst (weak -> strong -> weak): attack drops I_ABC and release recovers it
    SetPotWiper(schematic, "RV4", 1.0);
    SetSourcePwlBurst(schematic, "Vin1", 440.0, 200e-6, 0.35);
    const Core::TransientRun burst_run =
        Core::RunTransient(schematic.GetCircuit(), {.StopTime = 0.35, .TimeStep = 50e-6});
    INFO((burst_run.Result ? std::string{} : burst_run.Result.error()));
    REQUIRE(burst_run.Result.has_value());
    CheckNoSoaWarnings(burst_run.Result->Warnings);
    const auto burst_iabc = std::ranges::find(burst_run.Result->Currents, "U1.IABC", &Core::ComponentTrace::Name);
    REQUIRE(burst_iabc != burst_run.Result->Currents.end());
    const double i_pre = ComputeWindowMean(burst_run.Result->Times, burst_iabc->Values, 0.06, 0.095);
    const double i_attack = ComputeWindowMean(burst_run.Result->Times, burst_iabc->Values, 0.14, 0.195);
    const double i_recover = ComputeWindowMean(burst_run.Result->Times, burst_iabc->Values, 0.28, 0.34);
    const double out_pre =
        ComputeWindowRmsAc(burst_run.Result->Times, burst_run.Result->NodeVoltages[out_node], 0.06, 0.095);
    const double out_sustain =
        ComputeWindowRmsAc(burst_run.Result->Times, burst_run.Result->NodeVoltages[out_node], 0.14, 0.195);
    const double burst_dc =
        ComputeWindowMean(burst_run.Result->Times, burst_run.Result->NodeVoltages[out_node], 0.25, 0.35);
    const double burst_delta_db = 20.0 * std::log10(out_sustain / out_pre);
    INFO("OTA Comp burst: Iabc pre=" << i_pre * 1e6 << " uA, attack=" << i_attack * 1e6
                                     << " uA, recover=" << i_recover * 1e6 << " uA | out pre=" << out_pre
                                     << " Vrms, sustain=" << out_sustain << " Vrms, dOut=" << burst_delta_db
                                     << " dB, DC=" << burst_dc << " V");
    CHECK(i_attack < i_pre * 0.65);
    CHECK(i_recover > i_attack * 1.25);
    CHECK(burst_delta_db < input_step_db / MIN_COMPRESSION_RATIO);
    CHECK(std::abs(burst_dc) < 0.05);
}
