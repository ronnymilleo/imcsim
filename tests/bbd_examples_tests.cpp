/**
 * @file    bbd_examples_tests.cpp
 * @brief   Validates the analog BBD chorus and delay pedal examples on Nodalys: loading, DC bias, AC comb-filter
 *          notches, LFO rate sweep, delayed echo repeats, and WAV audio export.
 */

#include "circuit/circuit.h"
#include "circuit/components/bbd.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/compander.h"
#include "circuit/components/ground.h"
#include "circuit/components/net_label.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "results/point_window.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "simulation/simulator.h"
#include "simulation/structural_diagnostics.h"
#include "simulation/wav_export.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <numbers>
#include <optional>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

constexpr std::string_view CHORUS_FILE = "guitar_chorus_pedal.imcsim";
constexpr std::string_view DELAY_FILE = "guitar_analog_delay_pedal.imcsim";
constexpr std::string_view FLANGER_FILE = "guitar_flanger_pedal.imcsim";
constexpr double EXPECTED_VREF_VOLTS = 4.5;
constexpr double VREF_TOLERANCE_VOLTS = 0.2;
constexpr double MIN_COMB_NOTCH_DB = 10.0;
constexpr double PWL_PEAK_VOLTS = 0.15;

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

double ComputeWindowAcRms(const std::vector<double> &times,
                          const std::vector<double> &values,
                          const double start_time,
                          const double end_time) {
    const double mean = ComputeWindowMean(times, values, start_time, end_time);
    double sum_squares = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_time && times[i] <= end_time) {
            const double ac = values[i] - mean;
            sum_squares += ac * ac;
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

void SetSwitchThrowB(GUI::Schematic &schematic, const std::string_view name, const bool throw_b) {
    for (const auto &element : schematic.GetElements()) {
        Core::Component &component = element->GetComponent();
        if (component.GetName() == name) {
            static_cast<Core::ChangeoverSwitch &>(component).SetThrowB(throw_b);
            return;
        }
    }
    FAIL(std::string("Changeover switch not found: ") + std::string(name));
}

std::size_t
FindDeepestNotchIndex(const Core::ACSweep &sweep, const std::size_t node, const double min_hz, const double max_hz) {
    std::size_t best_index = 0;
    double best_db = 1e9;
    bool found = false;
    for (std::size_t i = 0; i < sweep.Frequencies.size(); ++i) {
        const double f = sweep.Frequencies[i];
        if (f >= min_hz && f <= max_hz) {
            const double db = sweep.NodeMagnitudesDecibels[node][i];
            if (!found || db < best_db) {
                best_db = db;
                best_index = i;
                found = true;
            }
        }
    }
    REQUIRE(found);
    return best_index;
}

void CheckNoSoaWarnings(const std::vector<std::string> &warnings) {
    for (const std::string &warning : warnings) {
        INFO(warning);
        CHECK_FALSE(warning.contains("exceeds its"));
    }
}

int CountDirectionReversals(const std::vector<double> &times,
                            const std::vector<double> &values,
                            const double start_time,
                            const double min_delta_volts) {
    int reversals = 0;
    int direction = 0;
    double extreme = 0.0;
    bool has_start = false;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] < start_time) {
            continue;
        }
        const double v = values[i];
        if (!has_start) {
            extreme = v;
            has_start = true;
            continue;
        }
        if (direction == 0) {
            if (v - extreme >= min_delta_volts) {
                direction = 1;
                extreme = v;
            } else if (extreme - v >= min_delta_volts) {
                direction = -1;
                extreme = v;
            }
        } else if (direction == 1) {
            if (v > extreme) {
                extreme = v;
            } else if (extreme - v >= min_delta_volts) {
                direction = -1;
                extreme = v;
                ++reversals;
            }
        } else {
            if (v < extreme) {
                extreme = v;
            } else if (v - extreme >= min_delta_volts) {
                direction = 1;
                extreme = v;
                ++reversals;
            }
        }
    }
    return reversals;
}

void SetSilentStartPwl(GUI::Schematic &schematic,
                       const std::string_view name,
                       const double stop_time,
                       const double peak_volts = PWL_PEAK_VOLTS) {
    for (const auto &element : schematic.GetElements()) {
        Core::Component &component = element->GetComponent();
        if (component.GetName() != name) {
            continue;
        }
        std::vector<Core::PWLPoint> points;
        constexpr double SAMPLE_STEP = 1e-3;
        constexpr double SILENCE_END = 0.05;
        constexpr double FREQ_HZ = 220.0;
        const std::size_t count = static_cast<std::size_t>(std::floor(stop_time / SAMPLE_STEP)) + 1;
        points.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const double t = static_cast<double>(i) * SAMPLE_STEP;
            const double v = (t < SILENCE_END) ? 0.0 : (peak_volts * std::sin(2.0 * std::numbers::pi * FREQ_HZ * t));
            points.push_back({.Time = t, .Value = v});
        }
        auto &source = static_cast<Core::VoltageSource &>(component);
        source.SetSourceType(Core::Source::SourceType::PWL);
        source.SetPWL({.Points = points});
        return;
    }
    FAIL(std::string("Source not found: ") + std::string(name));
}

} // namespace

TEST_CASE("Packaged BBD pedals preserve their probes and controls when saved and reopened", "[bbd_examples]") {
    for (const std::string_view file_name : {CHORUS_FILE, DELAY_FILE, FLANGER_FILE}) {
        CAPTURE(file_name);
        const auto &examples = GUI::GetExamples();
        const auto example = std::ranges::find(examples, file_name, &GUI::Example::FileName);
        REQUIRE(example != examples.end());
        const auto loaded = GUI::LoadExample(*example);
        REQUIRE(loaded.has_value());

        const auto saved = GUI::SaveSchematic(loaded->Elements,
                                              loaded->Wires,
                                              loaded->Settings,
                                              loaded->Measurements,
                                              loaded->Subcircuits,
                                              loaded->Models,
                                              loaded->Annotations,
                                              loaded->EasyControl);
        auto reopened = GUI::LoadSchematic(saved);
        REQUIRE(reopened.has_value());
        CHECK(reopened->Warnings.empty());
        CHECK(reopened->Measurements == loaded->Measurements);
        CHECK(reopened->EasyControl == loaded->EasyControl);
        CHECK(reopened->Wires == loaded->Wires);
        REQUIRE(reopened->Elements.size() == loaded->Elements.size());
        for (std::size_t index = 0; index < loaded->Elements.size(); ++index) {
            CHECK(reopened->Elements[index]->GetPosition() == loaded->Elements[index]->GetPosition());
            CHECK(reopened->Elements[index]->GetRotation() == loaded->Elements[index]->GetRotation());
        }

        GUI::Schematic schematic;
        schematic.Replace(std::move(reopened->Elements),
                          std::move(reopened->Wires),
                          std::move(reopened->Settings),
                          std::move(reopened->Subcircuits),
                          std::move(reopened->Models));
        const GUI::Connectivity &connectivity = schematic.GetConnectivity();
        const std::vector<GUI::GridPoint> &probes = reopened->Measurements.Voltages;
        const std::vector<std::string_view> expected_nets = {"IN", "VREF", "CV", "OUT"};
        REQUIRE(probes.size() == expected_nets.size());
        for (std::size_t index = 0; index < expected_nets.size(); ++index) {
            CHECK(connectivity.GetNode(probes[index]) == FindNetNode(schematic, expected_nets[index]));
        }
    }
}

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

TEST_CASE("Guitar BBD delay Repeats keeps the input summer at its midrail bias", "[bbd_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(DELAY_FILE, schematic);
    const std::size_t vref_node = FindNetNode(schematic, "VREF");
    const std::size_t feedback_node = FindNetNode(schematic, "FDBK");
    const Core::Circuit &circuit = schematic.GetCircuit();
    const auto &entries = circuit.GetEntries();
    const auto input_summer =
        std::ranges::find_if(entries, [](const Core::CircuitEntry &entry) { return entry.Part->GetName() == "U1"; });
    REQUIRE(input_summer != entries.end());
    REQUIRE_FALSE(input_summer->Nodes.empty());
    const auto summer_output = static_cast<std::size_t>(input_summer->Nodes.front());

    for (const double repeats : {0.0, 0.72, 1.0}) {
        CAPTURE(repeats);
        SetPotWiper(schematic, "RV2", repeats);
        const Core::OperatingPointRun run = Core::RunOperatingPoint(schematic.GetCircuit());
        REQUIRE(run.Result.has_value());
        const std::vector<double> &voltages = run.Result->NodeVoltages;
        // C7 blocks the wet DC, so both the feedback wiper and the summer should sit at VREF
        constexpr double BIAS_TOLERANCE_VOLTS = 0.01;
        CHECK_THAT(voltages[feedback_node], WithinAbs(voltages[vref_node], BIAS_TOLERANCE_VOLTS));
        CHECK_THAT(voltages[summer_output], WithinAbs(voltages[vref_node], BIAS_TOLERANCE_VOLTS));
    }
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

TEST_CASE("Guitar BBD flanger pedal loads, shows positive and negative comb notches, modulates CV, and exports WAV",
          "[bbd_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(FLANGER_FILE, schematic);

    const std::size_t vref_node = FindNetNode(schematic, "VREF");
    const std::size_t cv_node = FindNetNode(schematic, "CV");
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    // Operating point biases VREF near 4.5 V and keeps CV inside the active MN3007 VCO band
    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(schematic.GetCircuit());
    INFO((op_run.Result ? std::string{} : op_run.Result.error()));
    REQUIRE(op_run.Result.has_value());
    CHECK_THAT(op_run.Result->NodeVoltages[vref_node], WithinAbs(EXPECTED_VREF_VOLTS, VREF_TOLERANCE_VOLTS));
    CHECK(op_run.Result->NodeVoltages[cv_node] > 2.5);
    CHECK(op_run.Result->NodeVoltages[cv_node] < 4.9);
    CheckNoSoaWarnings(op_run.Result->Warnings);

    // Freeze CV via SW1 (Filter Matrix, Throw B) to compare Positive (SW2 A) vs Negative (SW2 B) flanging cleanly
    SetSwitchThrowB(schematic, "SW1", true);
    const Core::ACSweepSettings &ac_settings = schematic.GetSimulationSettings().ACSweep;
    SetSwitchThrowB(schematic, "SW2", false);
    const Core::ACSweepRun ac_pos = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(ac_pos.Result.has_value());
    SetSwitchThrowB(schematic, "SW2", true);
    const Core::ACSweepRun ac_neg = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(ac_neg.Result.has_value());

    const double pos_depth_db = ComputeCombDepthDb(*ac_pos.Result, out_node, 50.0, 4000.0);
    const double neg_depth_db = ComputeCombDepthDb(*ac_neg.Result, out_node, 50.0, 4000.0);
    const std::size_t pos_notch_idx = FindDeepestNotchIndex(*ac_pos.Result, out_node, 100.0, 4000.0);
    const std::size_t neg_notch_idx = FindDeepestNotchIndex(*ac_neg.Result, out_node, 100.0, 4000.0);
    const double delta_at_pos_notch = ac_neg.Result->NodeMagnitudesDecibels[out_node][pos_notch_idx]
                                    - ac_pos.Result->NodeMagnitudesDecibels[out_node][pos_notch_idx];
    const double delta_at_neg_notch = ac_pos.Result->NodeMagnitudesDecibels[out_node][neg_notch_idx]
                                    - ac_neg.Result->NodeMagnitudesDecibels[out_node][neg_notch_idx];
    INFO("Flanger depths: pos=" << pos_depth_db << " dB, neg=" << neg_depth_db << " dB, "
                                << "pos_notch=" << ac_pos.Result->Frequencies[pos_notch_idx] << " Hz (delta="
                                << delta_at_pos_notch << " dB), neg_notch=" << ac_neg.Result->Frequencies[neg_notch_idx]
                                << " Hz (delta=" << delta_at_neg_notch << " dB)");
    // Verify polarity physically: positive flanging is constructive near DC (higher than negative at 20 Hz)
    CHECK(ac_pos.Result->NodeMagnitudesDecibels[out_node].front()
          > ac_neg.Result->NodeMagnitudesDecibels[out_node].front() + 6.0);
    CHECK(pos_depth_db > MIN_COMB_NOTCH_DB);
    CHECK(neg_depth_db > MIN_COMB_NOTCH_DB);
    CHECK(delta_at_pos_notch > 8.0);
    CHECK(delta_at_neg_notch > 8.0);

    // Transient with SW1 Throw A modulates CV, keeps OUT DC bleed low, and exports valid WAV audio
    SetSwitchThrowB(schematic, "SW1", false);
    SetSwitchThrowB(schematic, "SW2", false);
    const Core::TransientSettings &tran_settings = schematic.GetSimulationSettings().Transient;
    const Core::TransientRun tran_mod = Core::RunTransient(schematic.GetCircuit(), tran_settings);
    REQUIRE(tran_mod.Result.has_value());
    CHECK(tran_mod.Result->Times.size() <= static_cast<std::size_t>(GUI::DEFAULT_WINDOW_POINTS));
    CheckNoSoaWarnings(tran_mod.Result->Warnings);
    const auto [mod_cv_min, mod_cv_max] = std::ranges::minmax(tran_mod.Result->NodeVoltages[cv_node]);
    INFO("Flanger Throw A CV swing: " << mod_cv_min << " V to " << mod_cv_max << " V");
    CHECK(mod_cv_max - mod_cv_min > 0.3);
    CHECK(ComputePeak(tran_mod.Result->NodeVoltages[out_node], 0.02, tran_mod.Result->Times) > 0.05);
    const double out_mean =
        ComputeWindowMean(tran_mod.Result->Times, tran_mod.Result->NodeVoltages[out_node], 0.05, 0.35);
    INFO("Flanger OUT mean (LFO bleed check): " << out_mean << " V");
    // The active 1.2 Hz LFO spans under half a cycle in 0.30 s, leaving slight VREF bleed; steady DC stays < 1 mV
    CHECK(std::abs(out_mean) < 0.015);
    VerifyWavExport(*tran_mod.Result, out_node);

    // Transient with SW1 Throw B (Filter Matrix) freezes CV at MANUAL_CV
    SetSwitchThrowB(schematic, "SW1", true);
    const Core::TransientRun tran_frozen = Core::RunTransient(schematic.GetCircuit(), tran_settings);
    REQUIRE(tran_frozen.Result.has_value());
    const auto [frz_cv_min, frz_cv_max] = std::ranges::minmax(tran_frozen.Result->NodeVoltages[cv_node]);
    INFO("Flanger Throw B (Filter Matrix) CV swing: " << frz_cv_min << " V to " << frz_cv_max << " V");
    CHECK(frz_cv_max - frz_cv_min < 0.05);
}

TEST_CASE("Flanger resonance does not feed the LFO into the audio output", "[bbd_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(FLANGER_FILE, schematic);
    constexpr double STOP_TIME = 0.30;
    constexpr double MAX_STEP = 100e-6;
    constexpr double QUIET_LIMIT_VOLTS = 0.005;
    SetSilentStartPwl(schematic, "Vin1", STOP_TIME, 0.0);
    SetPotWiper(schematic, "RV1", 0.0);
    const std::size_t out_node = FindNetNode(schematic, "OUT");
    const std::size_t cv_node = FindNetNode(schematic, "CV");

    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), {.StopTime = STOP_TIME, .TimeStep = MAX_STEP});
    REQUIRE(run.Result.has_value());
    REQUIRE_FALSE(run.Result->NodeVoltages.at(cv_node).empty());
    const auto [min_cv, max_cv] = std::ranges::minmax(run.Result->NodeVoltages[cv_node]);
    CHECK(max_cv - min_cv > 0.5);
    CHECK(ComputePeak(run.Result->NodeVoltages[out_node], 0.02, run.Result->Times) < QUIET_LIMIT_VOLTS);
}

TEST_CASE("Flanger Manual and Resonance potentiometers shift notch frequency and comb depth", "[bbd_examples]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenExampleOrFail(FLANGER_FILE, schematic);
    const std::size_t out_node = FindNetNode(schematic, "OUT");
    const Core::ACSweepSettings &ac_settings = schematic.GetSimulationSettings().ACSweep;

    // Freeze CV at MANUAL_CV for deterministic AC sweep comparisons
    SetSwitchThrowB(schematic, "SW1", true);
    SetSwitchThrowB(schematic, "SW2", false);

    // Manual (RV3) shifts notch frequency upward when CV increases (shorter BBD delay)
    SetPotWiper(schematic, "RV4", 0.0);
    SetPotWiper(schematic, "RV3", 0.30);
    const Core::ACSweepRun ac_low_man = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(ac_low_man.Result.has_value());
    SetPotWiper(schematic, "RV3", 0.90);
    const Core::ACSweepRun ac_high_man = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(ac_high_man.Result.has_value());
    // Compare the first comb notch (deepest minimum in each delay's fundamental band for the 40-400 kHz Boss BF-2 BBD)
    const double low_notch_hz =
        ac_low_man.Result->Frequencies[FindDeepestNotchIndex(*ac_low_man.Result, out_node, 80.0, 280.0)];
    const double high_notch_hz =
        ac_high_man.Result->Frequencies[FindDeepestNotchIndex(*ac_high_man.Result, out_node, 150.0, 500.0)];
    INFO("Manual shift: RV3=0.30 notch=" << low_notch_hz << " Hz, RV3=0.90 notch=" << high_notch_hz << " Hz");
    CHECK(high_notch_hz > low_notch_hz + 50.0);

    // Resonance (RV4) changes the comb-filter peak-to-notch depth
    SetPotWiper(schematic, "RV3", 0.75);
    SetPotWiper(schematic, "RV4", 0.0);
    const Core::ACSweepRun ac_no_res = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(ac_no_res.Result.has_value());
    SetPotWiper(schematic, "RV4", 0.9);
    const Core::ACSweepRun ac_hi_res = Core::RunACSweep(schematic.GetCircuit(), ac_settings);
    REQUIRE(ac_hi_res.Result.has_value());
    const double depth_no_res = ComputeCombDepthDb(*ac_no_res.Result, out_node, 50.0, 3000.0);
    const double depth_hi_res = ComputeCombDepthDb(*ac_hi_res.Result, out_node, 50.0, 3000.0);
    INFO("Resonance depth: RV4=0.0=" << depth_no_res << " dB, RV4=0.9=" << depth_hi_res << " dB");
    CHECK(std::abs(depth_no_res - depth_hi_res) > 3.0);
}

TEST_CASE("Compander-equipped MN3205 BBD delay restores strong signals and suppresses channel noise floor",
          "[bbd_examples]") {
    const TestSupport::NodalysInUse guard;

    // Build NE570 2:1 Compressor -> MN3205 BBD + injected channel noise -> NE570 1:2 Expander on 9 V
    struct CompanderDelayRig {
        Core::Ground Gnd;
        Core::VoltageSource Vdd;
        Core::VoltageSource Vcv;
        Core::VoltageSource Vin;
        Core::Capacitor CIn;
        Core::Compander Comp;
        Core::Capacitor CRect1;
        Core::Capacitor CPre;
        Core::Resistor RBias;
        Core::Bbd Bbd;
        Core::Resistor ROut1;
        Core::Resistor ROut2;
        Core::Capacitor CMid;
        Core::VoltageSource VNoise;
        Core::Compander Exp;
        Core::Capacitor CRect2;
        Core::Capacitor COut;
        Core::Resistor RLoad;
        Core::Circuit Circuit;

        CompanderDelayRig(const double input_amp_volts, const double noise_amp_volts) {
            Circuit.Add(Gnd, {0});

            Vdd.SetName("V1");
            Vdd.SetValue(15.0);
            Circuit.Add(Vdd, {1, 0}); // node 1 = VDD (15 V keeps MN3205 linear at 0.775 V rms)

            Vcv.SetName("Vcv");
            Vcv.SetValue(4.0);
            Circuit.Add(Vcv, {2, 0}); // node 2 = CV (f_clk = 82 kHz, T_d ≈ 25 ms for MN3205)

            Vin.SetName("Vin");
            Vin.SetSourceType(Core::Source::SourceType::AC);
            Vin.SetAC({.Amplitude = input_amp_volts, .Frequency = 440.0, .Offset = 0.0, .Magnitude = 1.0});
            Circuit.Add(Vin, {3, 0}); // node 3 = IN

            CIn.SetName("Cin");
            CIn.SetValue(4.7e-6);
            Circuit.Add(CIn, {3, 4}); // node 4 = COMP_IN

            Comp.SetName("U1");
            Comp.SetMode(Core::CompanderMode::COMPRESSOR);
            Circuit.Add(Comp, {4, 5, 1, 0, 6, 7}); // CRECT=5, VDD=1, GND=0, OUT=6, VREF=7

            CRect1.SetName("Crect1");
            CRect1.SetValue(1e-6);
            Circuit.Add(CRect1, {5, 0});

            // AC-couple and re-bias into MN3205's 0.42 * VDD = 3.78 V sweet spot (18k to 4.5 V vs 100k Rin -> 3.81 V)
            CPre.SetName("Cpre");
            CPre.SetValue(4.7e-6);
            Circuit.Add(CPre, {6, 17}); // node 17 = BBD_IN
            RBias.SetName("Rbias");
            RBias.SetValue(18e3);
            Circuit.Add(RBias, {7, 17});

            Bbd.SetName("U2");
            const Core::BbdModel *mn3205 = Core::FindBbdModel(Core::ComponentType::BBD, "MN3205");
            REQUIRE(mn3205 != nullptr);
            Bbd.SetModel(*mn3205);
            Circuit.Add(Bbd, {17, 2, 1, 0, 8, 9}); // OUT1=8, OUT2=9

            ROut1.SetName("Rout1");
            ROut1.SetValue(1e3);
            Circuit.Add(ROut1, {8, 10}); // node 10 = BBD_SUM

            ROut2.SetName("Rout2");
            ROut2.SetValue(1e3);
            Circuit.Add(ROut2, {9, 10});

            // Inject synthetic BBD channel noise between the BBD output and the expander input
            CMid.SetName("Cmid");
            CMid.SetValue(4.7e-6);
            Circuit.Add(CMid, {10, 11}); // node 11 = EXP_NOISE_BOT

            VNoise.SetName("Vnoise");
            VNoise.SetSourceType(Core::Source::SourceType::AC);
            VNoise.SetAC({.Amplitude = noise_amp_volts, .Frequency = 2000.0, .Offset = 0.0, .Magnitude = 1.0});
            Circuit.Add(VNoise, {12, 11}); // node 12 = EXP_IN

            Exp.SetName("U3");
            Exp.SetMode(Core::CompanderMode::EXPANDER);
            Circuit.Add(Exp, {12, 13, 1, 0, 14, 15}); // CRECT=13, OUT=14, VREF=15

            CRect2.SetName("Crect2");
            CRect2.SetValue(1e-6);
            Circuit.Add(CRect2, {13, 0});

            COut.SetName("Cout");
            COut.SetValue(4.7e-6);
            Circuit.Add(COut, {14, 16}); // node 16 = OUT

            RLoad.SetName("Rload");
            RLoad.SetValue(100e3);
            Circuit.Add(RLoad, {16, 0});
        }
    };

    const Core::TransientSettings tran_settings{.StopTime = 0.14, .TimeStep = 50e-6};

    // Strong signal (0.775 V rms, 0 dB compander reference) checks OP and near-unity restoration
    const CompanderDelayRig loud_rig(0.775 * std::sqrt(2.0), 0.0);
    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(loud_rig.Circuit);
    INFO((op_run.Result ? std::string{} : op_run.Result.error()));
    REQUIRE(op_run.Result.has_value());
    CHECK_THAT(op_run.Result->NodeVoltages[7], WithinAbs(7.5, 0.1));
    CHECK_THAT(op_run.Result->NodeVoltages[15], WithinAbs(7.5, 0.1));

    const Core::TransientRun loud_run = Core::RunTransient(loud_rig.Circuit, tran_settings);
    INFO((loud_run.Result ? std::string{} : loud_run.Result.error()));
    REQUIRE(loud_run.Result.has_value());
    const double in_rms = ComputeWindowRms(loud_run.Result->Times, loud_run.Result->NodeVoltages[3], 0.08, 0.13);
    const double out_rms = ComputeWindowRms(loud_run.Result->Times, loud_run.Result->NodeVoltages[16], 0.08, 0.13);
    const double restoration_db = 20.0 * std::log10(out_rms / in_rms);
    INFO("Strong signal: in_rms=" << in_rms << " V, out_rms=" << out_rms << " V, diff=" << restoration_db << " dB");
    CHECK(std::abs(restoration_db) < 3.0);
    VerifyWavExport(*loud_run.Result, 16);

    // Compression ratio check: a quiet input (-20 dB below Vref) is boosted significantly by the 2:1 compressor
    const CompanderDelayRig quiet_comp_rig(0.0775 * std::sqrt(2.0), 0.0);
    const Core::TransientRun quiet_comp_run = Core::RunTransient(quiet_comp_rig.Circuit, tran_settings);
    REQUIRE(quiet_comp_run.Result.has_value());
    const double quiet_in_rms =
        ComputeWindowAcRms(quiet_comp_run.Result->Times, quiet_comp_run.Result->NodeVoltages[3], 0.08, 0.13);
    const double quiet_comp_rms =
        ComputeWindowAcRms(quiet_comp_run.Result->Times, quiet_comp_run.Result->NodeVoltages[6], 0.08, 0.13);
    const double comp_gain_db = 20.0 * std::log10(quiet_comp_rms / quiet_in_rms);
    INFO("Compressor boost at -20 dB: " << comp_gain_db << " dB (ideal 2:1 = +10 dB)");
    CHECK(comp_gain_db > 6.0);
    CHECK(comp_gain_db < 13.0);

    // Noise-only segment (no audio input, 20 mV peak BBD noise): expander attenuates noise floor by >15 dB
    constexpr double NOISE_PEAK = 0.02;
    const CompanderDelayRig noise_rig(0.0, NOISE_PEAK);
    const Core::TransientRun noise_run = Core::RunTransient(noise_rig.Circuit, tran_settings);
    REQUIRE(noise_run.Result.has_value());
    const double noise_in_rms = NOISE_PEAK / std::sqrt(2.0);
    const double noise_out_rms =
        ComputeWindowRms(noise_run.Result->Times, noise_run.Result->NodeVoltages[16], 0.08, 0.13);
    const double noise_reduction_db = 20.0 * std::log10(noise_in_rms / noise_out_rms);
    INFO("Compander noise reduction: in=" << noise_in_rms << " V, out=" << noise_out_rms
                                          << " V, reduction=" << noise_reduction_db << " dB");
    CHECK(noise_reduction_db > 15.0);
}

TEST_CASE("Chorus and Flanger LFOs oscillate across multiple cycles under silent-start PWL input", "[bbd_examples]") {
    const TestSupport::NodalysInUse guard;
    constexpr double STOP_TIME_S = 2.0;
    const Core::TransientSettings pwl_settings{.StopTime = STOP_TIME_S, .TimeStep = 200e-6};

    for (const std::string_view file_name : {CHORUS_FILE, FLANGER_FILE}) {
        GUI::Schematic schematic;
        OpenExampleOrFail(file_name, schematic);
        SetSilentStartPwl(schematic, "Vin1", STOP_TIME_S);
        const std::size_t cv_node = FindNetNode(schematic, "CV");
        const Core::TransientRun run = Core::RunTransient(schematic.GetCircuit(), pwl_settings);
        INFO(file_name << ": " << (run.Result ? std::string{} : run.Result.error()));
        REQUIRE(run.Result.has_value());
        const std::vector<double> &cv = run.Result->NodeVoltages[cv_node];
        const auto [cv_min, cv_max] = std::ranges::minmax(cv);
        const int reversals = CountDirectionReversals(run.Result->Times, cv, 0.05, 0.3);
        INFO(file_name << " silent-start PWL CV: min=" << cv_min << " V, max=" << cv_max
                       << " V, reversals=" << reversals);
        CHECK(cv_max - cv_min > 1.0);
        CHECK(reversals >= 2);
    }
}
