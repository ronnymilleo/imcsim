/**
 * @file    pedal_examples_tests.cpp
 * @brief   Validates the MXR Phase 90 phaser and Boss GE-7 graphic EQ pedal examples on Nodalys: loading, DC bias,
 *          notches, feedback and bias sensitivity, flat and V-curve EQ response, 9 V vs 18 V headroom, and WAV export.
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
constexpr double EXPECTED_PHASER_VREF_VOLTS = 4.5;
constexpr double EXPECTED_PHASER_VZENER_VOLTS = 5.0;
constexpr double BIAS_TOLERANCE_VOLTS = 0.25;
constexpr double MIN_NOTCH_PROMINENCE_DB = 8.0;
constexpr double FLAT_TOLERANCE_DB = 1.5;
constexpr double MIN_BAND_RANGE_DB = 18.0;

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

void CheckNoSoaWarnings(const std::vector<std::string> &warnings) {
    for (const std::string &warning : warnings) {
        INFO(warning);
        CHECK_FALSE(warning.contains("exceeds its"));
    }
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
    const std::array<std::string_view, 7> faders = {"RV1", "RV2", "RV3", "RV4", "RV5", "RV6", "RV7"};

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

    // Representative bands sweep >18 dB boost-to-cut range
    const std::array<std::pair<std::string_view, double>, 3> probes = {{
        {"RV1", 100.0},
        {"RV4", 800.0},
        {"RV6", 3200.0},
    }};
    for (const auto &[fader, center_hz] : probes) {
        SetPotWiper(schematic, fader, 1.0);
        const Core::ACSweepRun boost_run = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
        REQUIRE(boost_run.Result.has_value());
        const double boost_db = MagnitudeAtFrequency(*boost_run.Result, out_node, center_hz);

        SetPotWiper(schematic, fader, 0.0);
        const Core::ACSweepRun cut_run = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
        REQUIRE(cut_run.Result.has_value());
        const double cut_db = MagnitudeAtFrequency(*cut_run.Result, out_node, center_hz);

        SetPotWiper(schematic, fader, 0.5);
        const double range_db = boost_db - cut_db;
        INFO("Band " << fader << " @ " << center_hz << " Hz: boost=" << boost_db << " dB, cut=" << cut_db
                     << " dB, range=" << range_db << " dB");
        CHECK(range_db > MIN_BAND_RANGE_DB);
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
