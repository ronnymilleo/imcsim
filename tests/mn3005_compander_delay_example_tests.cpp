/**
 * @file    mn3005_compander_delay_example_tests.cpp
 * @brief   Validates the compander-equipped MN3005 + SA571 analog delay pedal example on Nodalys: discovery,
 *          save/reload round-trip, supply/bias, finite startup, repeat timing vs N/(2 f_clk), decay and stability
 *          at default and extreme controls, and matched-output weak/strong burst comparison against a direct MN3005
 *          path.
 */

#include "circuit/circuit.h"
#include "circuit/components/bbd.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/net_label.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "results/point_window.h"
#include "schematic/easy_control.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "simulation/simulator.h"
#include "simulation/structural_diagnostics.h"
#include "simulation/wav_export.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

constexpr std::string_view COMPANDER_DELAY_FILE = "guitar_mn3005_compander_delay_pedal.imcsim";
constexpr double EXPECTED_VDD_VOLTS = 9.0;
constexpr double EXPECTED_VREF_VOLTS = 4.5;
constexpr double BIAS_TOLERANCE_VOLTS = 0.15;
constexpr double BURST_FREQ_HZ = 440.0;
constexpr double TWO_PI = 2.0 * std::numbers::pi;

void OpenCompanderDelayOrFail(GUI::Schematic &schematic) {
    const auto found = std::ranges::find(GUI::GetExamples(), COMPANDER_DELAY_FILE, &GUI::Example::FileName);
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
    schematic.SetEasyControl(loaded->EasyControl);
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

std::vector<Core::PWLPoint>
BuildSineBurstPwl(const double amplitude_volts, const double start_s, const int cycles, const double stop_s) {
    constexpr int SAMPLES_PER_CYCLE = 16;
    std::vector<Core::PWLPoint> points;
    const int total_samples = cycles * SAMPLES_PER_CYCLE;
    points.reserve(static_cast<std::size_t>(total_samples) + 3);
    points.push_back({.Time = 0.0, .Value = 0.0});
    points.push_back({.Time = start_s, .Value = 0.0});
    const double dt = 1.0 / (BURST_FREQ_HZ * static_cast<double>(SAMPLES_PER_CYCLE));
    for (int k = 1; k <= total_samples; ++k) {
        const double t = start_s + static_cast<double>(k) * dt;
        const double value =
            (k == total_samples)
                ? 0.0
                : amplitude_volts * std::sin(TWO_PI * static_cast<double>(k) / static_cast<double>(SAMPLES_PER_CYCLE));
        points.push_back({.Time = t, .Value = value});
    }
    points.push_back({.Time = stop_s, .Value = 0.0});
    return points;
}

void SetSourceSineBurst(GUI::Schematic &schematic,
                        const std::string_view name,
                        const double amplitude_volts,
                        const double start_s,
                        const int cycles,
                        const double stop_s) {
    auto &source = static_cast<Core::VoltageSource &>(FindComponent(schematic, name));
    source.SetSourceType(Core::Source::SourceType::PWL);
    source.SetPWL({.Points = BuildSineBurstPwl(amplitude_volts, start_s, cycles, stop_s)});
}

void CheckAllNodesFinite(const Core::Transient &transient) {
    REQUIRE_FALSE(transient.Times.empty());
    REQUIRE(std::ranges::all_of(transient.Times, [](const double t) { return std::isfinite(t); }));
    for (std::size_t node = 0; node < transient.NodeVoltages.size(); ++node) {
        INFO("Node " << node);
        REQUIRE(std::ranges::all_of(transient.NodeVoltages[node], [](const double v) { return std::isfinite(v); }));
    }
}

void CheckNoSoaWarnings(const std::vector<std::string> &warnings) {
    for (const std::string &warning : warnings) {
        INFO(warning);
        CHECK_FALSE(warning.contains("exceeds its"));
    }
}

double ComputeWindowMean(const std::vector<double> &times,
                         const std::vector<double> &values,
                         const double start_s,
                         const double end_s) {
    double sum = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_s && times[i] <= end_s) {
            sum += values[i];
            ++count;
        }
    }
    REQUIRE(count > 0);
    return sum / static_cast<double>(count);
}

double ComputeWindowAcRms(const std::vector<double> &times,
                          const std::vector<double> &values,
                          const double start_s,
                          const double end_s) {
    const double mean = ComputeWindowMean(times, values, start_s, end_s);
    double sum_sq = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_s && times[i] <= end_s) {
            const double centered = values[i] - mean;
            sum_sq += centered * centered;
            ++count;
        }
    }
    REQUIRE(count > 0);
    return std::sqrt(sum_sq / static_cast<double>(count));
}

double ComputeWindowAcPeak(const std::vector<double> &times,
                           const std::vector<double> &values,
                           const double start_s,
                           const double end_s) {
    const double mean = ComputeWindowMean(times, values, start_s, end_s);
    double peak = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= start_s && times[i] <= end_s) {
            peak = std::max(peak, std::abs(values[i] - mean));
            ++count;
        }
    }
    REQUIRE(count > 0);
    return peak;
}

double ComputeThdPercent(const std::vector<double> &times,
                         const std::vector<double> &values,
                         const double start_s,
                         const double end_s) {
    const double duration = std::floor((end_s - start_s) * BURST_FREQ_HZ) / BURST_FREQ_HZ;
    const double aligned_end = start_s + duration;
    const double mean = ComputeWindowMean(times, values, start_s, aligned_end);

    auto harmonic_mag = [&](const int harmonic) {
        double re = 0.0;
        double im = 0.0;
        std::size_t count = 0;
        for (std::size_t i = 0; i < times.size(); ++i) {
            if (times[i] >= start_s && times[i] < aligned_end) {
                const double ac = values[i] - mean;
                const double phase = TWO_PI * static_cast<double>(harmonic) * BURST_FREQ_HZ * (times[i] - start_s);
                re += ac * std::cos(phase);
                im += ac * std::sin(phase);
                ++count;
            }
        }
        REQUIRE(count > 0);
        return (2.0 / static_cast<double>(count)) * std::hypot(re, im);
    };

    const double h1 = harmonic_mag(1);
    REQUIRE(h1 > 1.0e-6);
    double harm_sq = 0.0;
    for (int h = 2; h <= 5; ++h) {
        const double mag = harmonic_mag(h);
        harm_sq += mag * mag;
    }
    return 100.0 * std::sqrt(harm_sq) / h1;
}

double SampleAt(const std::vector<double> &times, const std::vector<double> &values, const double query_t) {
    if (query_t <= times.front()) {
        return values.front();
    }
    if (query_t >= times.back()) {
        return values.back();
    }
    const auto it = std::ranges::lower_bound(times, query_t);
    const auto idx = static_cast<std::size_t>(it - times.begin());
    if (idx == 0) {
        return values.front();
    }
    const double t0 = times[idx - 1];
    const double t1 = times[idx];
    const double alpha = (t1 > t0) ? ((query_t - t0) / (t1 - t0)) : 0.0;
    return values[idx - 1] + alpha * (values[idx] - values[idx - 1]);
}

double MeasureEchoDelaySeconds(const std::vector<double> &times,
                               const std::vector<double> &dry,
                               const std::vector<double> &wet,
                               const double burst_start_s,
                               const double burst_len_s,
                               const double min_lag_s,
                               const double max_lag_s) {
    constexpr double GRID_STEP_S = 50.0e-6;
    const auto sample_count = static_cast<std::size_t>(std::floor(burst_len_s / GRID_STEP_S));
    std::vector<double> dry_seg(sample_count);
    for (std::size_t i = 0; i < sample_count; ++i) {
        dry_seg[i] = SampleAt(times, dry, burst_start_s + static_cast<double>(i) * GRID_STEP_S);
    }

    double best_lag_s = min_lag_s;
    double best_corr = -1.0e30;
    const auto lag_steps = static_cast<std::size_t>(std::floor((max_lag_s - min_lag_s) / GRID_STEP_S));
    for (std::size_t step = 0; step <= lag_steps; ++step) {
        const double lag = min_lag_s + static_cast<double>(step) * GRID_STEP_S;
        double corr = 0.0;
        for (std::size_t i = 0; i < sample_count; ++i) {
            const double w = SampleAt(times, wet, burst_start_s + lag + static_cast<double>(i) * GRID_STEP_S);
            corr += dry_seg[i] * w;
        }
        if (corr > best_corr) {
            best_corr = corr;
            best_lag_s = lag;
        }
    }
    return best_lag_s;
}

double ComputeTheoreticalBbdDelaySeconds(const Core::BbdParameters &params, const double cv_volts) {
    const double span = params.ControlMaxVoltage - params.ControlMinVoltage;
    const double frac = std::clamp((cv_volts - params.ControlMinVoltage) / span, 0.0, 1.0);
    const double f_clk = params.MinClockHz + frac * (params.MaxClockHz - params.MinClockHz);
    return static_cast<double>(params.StageCount) / (2.0 * f_clk);
}

double
ComputeCombDepthDb(const Core::ACSweep &sweep, const std::size_t node, const double min_hz, const double max_hz) {
    double max_db = -1.0e9;
    double min_db = 1.0e9;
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

double MagnitudeAtFrequency(const Core::ACSweep &sweep, const std::size_t node, const double target_hz) {
    std::size_t best_index = 0;
    double best_error = 1.0e18;
    for (std::size_t i = 0; i < sweep.Frequencies.size(); ++i) {
        const double error = std::abs(sweep.Frequencies[i] - target_hz);
        if (error < best_error) {
            best_error = error;
            best_index = i;
        }
    }
    return sweep.NodeMagnitudesDecibels[node][best_index];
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

/**
 * @struct  DirectMn3005Rig
 * @brief   Uncompanded MN3005 delay chain matching the example's supply, JRC4558 filters, 4.05 V bias, clock trim,
 *          and output load so weak and strong bursts can be compared at matched output levels.
 */
struct DirectMn3005Rig {
    Core::Ground Gnd;
    Core::VoltageSource Vdd;
    Core::VoltageSource Vref;
    Core::VoltageSource Vcv;
    Core::VoltageSource Vin;
    Core::Capacitor CIn;
    Core::Resistor RPreIn;
    Core::OpAmp UPre;
    Core::Resistor RPreFb;
    Core::Capacitor CPreFb;
    Core::Capacitor CBbdIn;
    Core::Resistor RBias;
    Core::Bbd Bbd;
    Core::Potentiometer ClockTrim;
    Core::Capacitor CRecIn;
    Core::Resistor RRecIn;
    Core::OpAmp URec;
    Core::Resistor RRecFb;
    Core::Capacitor CRecFb;
    Core::Capacitor COut;
    Core::Resistor RLoad;
    Core::Circuit Circuit;

    int BbdInNode = 7;
    int OutNode = 14;

    DirectMn3005Rig(const double amplitude_volts,
                    const double cv_volts,
                    const double burst_start_s,
                    const int cycles,
                    const double stop_s) {
        const Core::OpAmpModel *jrc4558 = Core::FindOpAmpModel(Core::ComponentType::OP_AMP, "JRC4558");
        REQUIRE(jrc4558 != nullptr);
        const Core::BbdModel *mn3005 = Core::FindBbdModel(Core::ComponentType::BBD, "MN3005");
        REQUIRE(mn3005 != nullptr);

        // Nodes: 1=VDD, 2=VREF, 3=CV, 4=IN, 5=PRE_SUM, 6=PRE_OUT, 7=BBD_IN, 8=OUT1, 9=OUT2, 10=TRIM_WIPER,
        //        11=REC_SUM, 12=REC_OUT, 13=PRE_AC, 14=OUT, 15=REC_AC.
        Circuit.Add(Gnd, {0});
        Vdd.SetName("Vdd");
        Vdd.SetValue(EXPECTED_VDD_VOLTS);
        Circuit.Add(Vdd, {1, 0});
        Vref.SetName("Vref");
        Vref.SetValue(EXPECTED_VREF_VOLTS);
        Circuit.Add(Vref, {2, 0});
        Vcv.SetName("Vcv");
        Vcv.SetValue(cv_volts);
        Circuit.Add(Vcv, {3, 0});

        Vin.SetName("Vin");
        Vin.SetSourceType(Core::Source::SourceType::PWL);
        Vin.SetPWL({.Points = BuildSineBurstPwl(amplitude_volts, burst_start_s, cycles, stop_s)});
        Circuit.Add(Vin, {4, 0});

        CIn.SetName("Cin");
        CIn.SetValue(4.7e-6);
        Circuit.Add(CIn, {4, 13});
        RPreIn.SetName("R4");
        RPreIn.SetValue(10.0e3);
        Circuit.Add(RPreIn, {13, 5});
        UPre.SetName("U2");
        UPre.SetModel(*jrc4558);
        Circuit.Add(UPre, {6, 2, 5, 1, 0});
        RPreFb.SetName("R6");
        RPreFb.SetValue(10.0e3);
        Circuit.Add(RPreFb, {5, 6});
        CPreFb.SetName("C5");
        CPreFb.SetValue(4.7e-9);
        Circuit.Add(CPreFb, {5, 6});

        CBbdIn.SetName("C6");
        CBbdIn.SetValue(4.7e-6);
        Circuit.Add(CBbdIn, {6, BbdInNode});
        RBias.SetName("R7");
        RBias.SetValue(11.0e3);
        Circuit.Add(RBias, {2, BbdInNode});

        Bbd.SetName("U3");
        Bbd.SetModel(*mn3005);
        Circuit.Add(Bbd, {BbdInNode, 3, 1, 0, 8, 9});

        ClockTrim.SetName("RV4");
        ClockTrim.SetValue(10.0e3);
        ClockTrim.SetWiper(0.5);
        Circuit.Add(ClockTrim, {8, 9, 10});

        CRecIn.SetName("C7");
        CRecIn.SetValue(4.7e-6);
        Circuit.Add(CRecIn, {10, 15});
        RRecIn.SetName("R8");
        RRecIn.SetValue(11.0e3);
        Circuit.Add(RRecIn, {15, 11});
        URec.SetName("U4");
        URec.SetModel(*jrc4558);
        Circuit.Add(URec, {12, 2, 11, 1, 0});
        RRecFb.SetName("R9");
        RRecFb.SetValue(15.0e3);
        Circuit.Add(RRecFb, {11, 12});
        CRecFb.SetName("C9");
        CRecFb.SetValue(3.3e-9);
        Circuit.Add(CRecFb, {11, 12});

        COut.SetName("C12");
        COut.SetValue(4.7e-6);
        Circuit.Add(COut, {12, OutNode});
        RLoad.SetName("R12");
        RLoad.SetValue(100.0e3);
        Circuit.Add(RLoad, {OutNode, 0});
    }
};

} // namespace

TEST_CASE("Companded MN3005 delay example discovers, round-trips, biases cleanly, and starts finite",
          "[bbd_examples][compander]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenCompanderDelayOrFail(schematic);

    // Easy Control exposes Time, Repeats and Mix knobs while hiding internal Clock Trim
    const std::vector<GUI::EasyControlItem> visible =
        GUI::BuildEasyControlItems(schematic.GetElements(), schematic.GetEasyControl());
    REQUIRE(visible.size() == 3);
    CHECK(visible[0].ComponentName == "RV1");
    CHECK(visible[0].DisplayLabel == "Time");
    CHECK(visible[1].ComponentName == "RV2");
    CHECK(visible[1].DisplayLabel == "Repeats");
    CHECK(visible[2].ComponentName == "RV3");
    CHECK(visible[2].DisplayLabel == "Mix");
    const std::vector<GUI::EasyControlItem> all_controls =
        GUI::BuildEasyControlItems(schematic.GetElements(), schematic.GetEasyControl(), true);
    REQUIRE(all_controls.size() == 4);
    CHECK(all_controls[3].ComponentName == "RV4");
    CHECK(all_controls[3].IsHidden);

    // Save and reopen round-trip preserves topology, probes, settings, and Easy Controls without warnings
    const std::string saved_json = GUI::SaveSchematic(schematic.GetElements(),
                                                      schematic.GetWires(),
                                                      schematic.GetSimulationSettings(),
                                                      schematic.SaveMeasurements(),
                                                      schematic.GetSubcircuits(),
                                                      schematic.GetLibraryModels(),
                                                      schematic.GetAnnotations(),
                                                      schematic.GetEasyControl());
    const auto reloaded = GUI::LoadSchematic(saved_json);
    REQUIRE(reloaded.has_value());
    CHECK(reloaded->Warnings.empty());
    CHECK(reloaded->Elements.size() == schematic.GetElements().size());
    CHECK(reloaded->Wires.size() == schematic.GetWires().size());
    CHECK(reloaded->Measurements == schematic.SaveMeasurements());
    CHECK(reloaded->EasyControl == schematic.GetEasyControl());
    CHECK(reloaded->Settings.Transient.StopTime == schematic.GetSimulationSettings().Transient.StopTime);
    CHECK(reloaded->Settings.Transient.TimeStep == schematic.GetSimulationSettings().Transient.TimeStep);

    // Saved voltage probes cover DRY, BBD_IN, WET, and OUT
    const GUI::SavedMeasurements measurements = schematic.SaveMeasurements();
    REQUIRE(measurements.Voltages.size() == 4);

    // DC operating point verifies supply, mid-rail reference, MN3005 0.45*VDD bias, CV, and AC-coupled outputs
    const std::size_t vdd_node = FindNetNode(schematic, "VDD");
    const std::size_t vref_node = FindNetNode(schematic, "VREF");
    const std::size_t comp_out_node = FindNetNode(schematic, "COMP_OUT");
    const std::size_t bbd_in_node = FindNetNode(schematic, "BBD_IN");
    const std::size_t bbd_filt_node = FindNetNode(schematic, "BBD_FILT");
    const std::size_t cv_node = FindNetNode(schematic, "CV");
    const std::size_t dry_node = FindNetNode(schematic, "DRY");
    const std::size_t wet_node = FindNetNode(schematic, "WET");
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(schematic.GetCircuit());
    INFO((op_run.Result ? std::string{} : op_run.Result.error()));
    REQUIRE(op_run.Result.has_value());
    CheckNoSoaWarnings(op_run.Result->Warnings);

    const auto &bbd = static_cast<const Core::Bbd &>(FindComponent(schematic, "U3"));
    const double expected_bbd_bias = bbd.GetParameters().BiasRatio * EXPECTED_VDD_VOLTS;
    const double expected_cv = EXPECTED_VDD_VOLTS * (12.0e3 / 22.0e3) * (1.0 - 0.6);
    INFO("OP: VDD=" << op_run.Result->NodeVoltages[vdd_node] << " V, VREF=" << op_run.Result->NodeVoltages[vref_node]
                    << " V, BBD_IN=" << op_run.Result->NodeVoltages[bbd_in_node] << " V (target " << expected_bbd_bias
                    << " V), CV=" << op_run.Result->NodeVoltages[cv_node]
                    << " V, WET=" << op_run.Result->NodeVoltages[wet_node]
                    << " V, OUT=" << op_run.Result->NodeVoltages[out_node] << " V");
    CHECK_THAT(op_run.Result->NodeVoltages[vdd_node], WithinAbs(EXPECTED_VDD_VOLTS, 0.05));
    CHECK_THAT(op_run.Result->NodeVoltages[vref_node], WithinAbs(EXPECTED_VREF_VOLTS, BIAS_TOLERANCE_VOLTS));
    CHECK_THAT(op_run.Result->NodeVoltages[comp_out_node], WithinAbs(EXPECTED_VREF_VOLTS, BIAS_TOLERANCE_VOLTS));
    CHECK_THAT(op_run.Result->NodeVoltages[bbd_filt_node], WithinAbs(EXPECTED_VREF_VOLTS, BIAS_TOLERANCE_VOLTS));
    CHECK_THAT(op_run.Result->NodeVoltages[bbd_in_node], WithinAbs(expected_bbd_bias, BIAS_TOLERANCE_VOLTS));
    CHECK_THAT(op_run.Result->NodeVoltages[cv_node], WithinAbs(expected_cv, 0.05));
    CHECK_THAT(op_run.Result->NodeVoltages[dry_node], WithinAbs(0.0, 0.01));
    CHECK_THAT(op_run.Result->NodeVoltages[wet_node], WithinAbs(0.0, 0.01));
    CHECK_THAT(op_run.Result->NodeVoltages[out_node], WithinAbs(0.0, 0.01));

    // Default transient runs cleanly, stays finite from t=0, fits the plot window, and exports WAV audio
    const Core::TransientRun tran_run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    INFO((tran_run.Result ? std::string{} : tran_run.Result.error()));
    REQUIRE(tran_run.Result.has_value());
    CheckNoSoaWarnings(tran_run.Result->Warnings);
    CheckAllNodesFinite(*tran_run.Result);
    CHECK(tran_run.Result->Times.size() <= static_cast<std::size_t>(GUI::DEFAULT_WINDOW_POINTS));

    const double startup_wet_rms =
        ComputeWindowAcRms(tran_run.Result->Times, tran_run.Result->NodeVoltages[wet_node], 0.0, 0.009);
    const double startup_out_rms =
        ComputeWindowAcRms(tran_run.Result->Times, tran_run.Result->NodeVoltages[out_node], 0.0, 0.009);
    INFO("Startup pre-roll (0-9 ms): WET=" << startup_wet_rms * 1.0e3 << " mVrms, OUT=" << startup_out_rms * 1.0e3
                                           << " mVrms");
    CHECK(startup_wet_rms < 1.0e-3);
    CHECK(startup_out_rms < 1.0e-3);
    VerifyWavExport(*tran_run.Result, out_node);

    // Switching Vin1 to AC lets AC sweep verify comb-filter notches on OUT and ~3.3 kHz low-pass roll-off on WET
    static_cast<Core::VoltageSource &>(FindComponent(schematic, "Vin1")).SetSourceType(Core::Source::SourceType::AC);
    const Core::ACSweepRun ac_run = Core::RunACSweep(schematic.GetCircuit(), schematic.GetSimulationSettings().ACSweep);
    INFO((ac_run.Result ? std::string{} : ac_run.Result.error()));
    REQUIRE(ac_run.Result.has_value());
    const double comb_depth_db = ComputeCombDepthDb(*ac_run.Result, out_node, 50.0, 1500.0);
    const double wet_440_db = MagnitudeAtFrequency(*ac_run.Result, wet_node, 440.0);
    const double wet_10k_db = MagnitudeAtFrequency(*ac_run.Result, wet_node, 10000.0);
    INFO("AC sweep: comb depth=" << comb_depth_db << " dB, WET@440Hz=" << wet_440_db << " dB, WET@10kHz=" << wet_10k_db
                                 << " dB");
    CHECK(comb_depth_db > 10.0);
    CHECK(wet_440_db - wet_10k_db > 12.0);
}

TEST_CASE("Companded MN3005 delay first echo timing matches N / (2 f_clock) across Time settings",
          "[bbd_examples][compander]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenCompanderDelayOrFail(schematic);

    const std::size_t dry_node = FindNetNode(schematic, "DRY");
    const std::size_t wet_node = FindNetNode(schematic, "WET");
    const std::size_t cv_node = FindNetNode(schematic, "CV");
    const auto &bbd = static_cast<const Core::Bbd &>(FindComponent(schematic, "U3"));

    const auto check_delay_at_wiper = [&](const double time_wiper) {
        SetPotWiper(schematic, "RV1", time_wiper);
        const Core::OperatingPointRun op_run = Core::RunOperatingPoint(schematic.GetCircuit());
        REQUIRE(op_run.Result.has_value());
        const double cv_volts = op_run.Result->NodeVoltages[cv_node];
        const double expected_td_s = ComputeTheoreticalBbdDelaySeconds(bbd.GetParameters(), cv_volts);

        const Core::TransientRun tran_run =
            Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
        REQUIRE(tran_run.Result.has_value());
        CheckAllNodesFinite(*tran_run.Result);

        const double measured_td_s = MeasureEchoDelaySeconds(tran_run.Result->Times,
                                                             tran_run.Result->NodeVoltages[dry_node],
                                                             tran_run.Result->NodeVoltages[wet_node],
                                                             0.010,
                                                             0.0205,
                                                             std::max(0.015, expected_td_s - 0.008),
                                                             expected_td_s + 0.008);
        INFO("RV1=" << time_wiper << ": CV=" << cv_volts << " V, theoretical N/(2 f_clk)=" << expected_td_s * 1.0e3
                    << " ms, measured=" << measured_td_s * 1.0e3 << " ms");
        CHECK_THAT(measured_td_s, WithinAbs(expected_td_s, 0.0015));
        return measured_td_s;
    };

    const double default_delay_s = check_delay_at_wiper(0.60);
    const double fast_delay_s = check_delay_at_wiper(0.20);
    CHECK(default_delay_s > fast_delay_s + 0.015);
}

TEST_CASE("Companded MN3005 delay decays cleanly and stays stable across default and extreme controls",
          "[bbd_examples][compander]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenCompanderDelayOrFail(schematic);

    const std::size_t dry_node = FindNetNode(schematic, "DRY");
    const std::size_t bbd_in_node = FindNetNode(schematic, "BBD_IN");
    const std::size_t wet_node = FindNetNode(schematic, "WET");
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    // Default setting (Time=60%, Repeats=80%, Mix=50%): clearly separated decaying echoes
    {
        const Core::TransientRun run =
            Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
        REQUIRE(run.Result.has_value());
        CheckAllNodesFinite(*run.Result);
        const auto &t = run.Result->Times;
        const auto &wet = run.Result->NodeVoltages[wet_node];
        const auto &out = run.Result->NodeVoltages[out_node];
        const double dry_burst = ComputeWindowAcRms(t, out, 0.012, 0.028);
        const double gap_wet = ComputeWindowAcRms(t, wet, 0.034, 0.050);
        const double e1_wet = ComputeWindowAcRms(t, wet, 0.057, 0.073);
        const double e2_wet = ComputeWindowAcRms(t, wet, 0.102, 0.118);
        const double e3_wet = ComputeWindowAcRms(t, wet, 0.147, 0.163);
        const double bbd_burst = ComputeWindowAcRms(t, run.Result->NodeVoltages[bbd_in_node], 0.012, 0.028);
        INFO("Default (RV1=0.60, RV2=0.80, RV3=0.50): OUT_dry="
             << dry_burst * 1.0e3 << " mVrms, BBD_IN=" << bbd_burst * 1.0e3 << " mVrms, WET gap=" << gap_wet * 1.0e3
             << " mVrms, E1=" << e1_wet * 1.0e3 << " mVrms, E2=" << e2_wet * 1.0e3 << " mVrms, E3=" << e3_wet * 1.0e3
             << " mVrms, E2/E1=" << (e2_wet / e1_wet));
        CHECK(dry_burst > 0.08);
        CHECK(e1_wet > 10.0 * gap_wet);
        CHECK(e2_wet > 3.0 * gap_wet);
        CHECK(e3_wet > gap_wet);
        CHECK(e1_wet > e2_wet);
        CHECK(e2_wet > e3_wet);
    }

    // Repeats minimum (RV2=0%): single echo with suppressed second repeat
    {
        SetPotWiper(schematic, "RV2", 0.0);
        const Core::TransientRun run =
            Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
        REQUIRE(run.Result.has_value());
        CheckAllNodesFinite(*run.Result);
        const auto &t = run.Result->Times;
        const auto &wet = run.Result->NodeVoltages[wet_node];
        const double e1 = ComputeWindowAcRms(t, wet, 0.057, 0.073);
        const double e2 = ComputeWindowAcRms(t, wet, 0.102, 0.118);
        INFO("Repeats min (RV2=0.0): E1=" << e1 * 1.0e3 << " mVrms, E2=" << e2 * 1.0e3 << " mVrms");
        CHECK(e1 > 0.10);
        CHECK(e2 < 0.05 * e1);
    }

    // Repeats maximum (RV2=100%): extended decay stays strictly bounded and stable with no runaway oscillation
    {
        SetPotWiper(schematic, "RV2", 1.0);
        const Core::TransientRun run =
            Core::RunTransient(schematic.GetCircuit(), {.StopTime = 0.50, .TimeStep = 50.0e-6});
        REQUIRE(run.Result.has_value());
        CheckNoSoaWarnings(run.Result->Warnings);
        CheckAllNodesFinite(*run.Result);
        const auto &t = run.Result->Times;
        const auto &wet = run.Result->NodeVoltages[wet_node];
        const double e1 = ComputeWindowAcRms(t, wet, 0.057, 0.073);
        const double e2 = ComputeWindowAcRms(t, wet, 0.102, 0.118);
        const double e3 = ComputeWindowAcRms(t, wet, 0.147, 0.163);
        const double e4 = ComputeWindowAcRms(t, wet, 0.192, 0.208);
        const double tail = ComputeWindowAcRms(t, wet, 0.440, 0.495);
        const double wet_peak = ComputeWindowAcPeak(t, wet, 0.0, 0.50);
        INFO("Repeats max (RV2=1.0): E1=" << e1 * 1.0e3 << " mVrms, E2=" << e2 * 1.0e3 << " mVrms, E3=" << e3 * 1.0e3
                                          << " mVrms, E4=" << e4 * 1.0e3 << " mVrms, tail(440-495ms)=" << tail * 1.0e3
                                          << " mVrms, peak=" << wet_peak << " V");
        CHECK(e1 > e2);
        CHECK(e2 > e3);
        CHECK(e3 > e4);
        CHECK(tail < 0.25 * e1);
        CHECK(wet_peak < 2.0);
    }

    // Time extremes (RV1=0% shortest ~20.8 ms and RV1=100% longest ~204.8 ms) at max Repeats stay finite and stable
    {
        SetPotWiper(schematic, "RV2", 1.0);
        SetPotWiper(schematic, "RV1", 0.0);
        const Core::TransientRun min_time =
            Core::RunTransient(schematic.GetCircuit(), {.StopTime = 0.20, .TimeStep = 50.0e-6});
        REQUIRE(min_time.Result.has_value());
        CheckNoSoaWarnings(min_time.Result->Warnings);
        CheckAllNodesFinite(*min_time.Result);
        const double min_e1 =
            ComputeWindowAcRms(min_time.Result->Times, min_time.Result->NodeVoltages[wet_node], 0.032, 0.048);
        const double min_tail =
            ComputeWindowAcRms(min_time.Result->Times, min_time.Result->NodeVoltages[wet_node], 0.160, 0.195);
        INFO("Time min (RV1=0.0, RV2=1.0): E1=" << min_e1 * 1.0e3 << " mVrms, tail=" << min_tail * 1.0e3 << " mVrms");
        CHECK(min_e1 > 0.10);
        CHECK(min_tail < 0.35 * min_e1);

        SetPotWiper(schematic, "RV1", 1.0);
        const Core::TransientRun max_time =
            Core::RunTransient(schematic.GetCircuit(), {.StopTime = 0.30, .TimeStep = 50.0e-6});
        REQUIRE(max_time.Result.has_value());
        CheckNoSoaWarnings(max_time.Result->Warnings);
        CheckAllNodesFinite(*max_time.Result);
        const double pre_echo =
            ComputeWindowAcRms(max_time.Result->Times, max_time.Result->NodeVoltages[wet_node], 0.060, 0.180);
        const double long_e1 =
            ComputeWindowAcRms(max_time.Result->Times, max_time.Result->NodeVoltages[wet_node], 0.217, 0.233);
        INFO("Time max (RV1=1.0, RV2=1.0): pre-echo=" << pre_echo * 1.0e3 << " mVrms, E1@215ms=" << long_e1 * 1.0e3
                                                      << " mVrms");
        CHECK(pre_echo < 2.0e-3);
        CHECK(long_e1 > 0.10);
    }

    // Mix extremes (RV3=0% 100% Dry vs RV3=100% 100% Wet)
    {
        SetPotWiper(schematic, "RV1", 0.60);
        SetPotWiper(schematic, "RV2", 0.80);

        SetPotWiper(schematic, "RV3", 0.0);
        const Core::TransientRun dry_only =
            Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
        REQUIRE(dry_only.Result.has_value());
        const double dry_ref =
            ComputeWindowAcRms(dry_only.Result->Times, dry_only.Result->NodeVoltages[dry_node], 0.012, 0.028);
        const double out_dry_burst =
            ComputeWindowAcRms(dry_only.Result->Times, dry_only.Result->NodeVoltages[out_node], 0.012, 0.028);
        const double out_dry_echo =
            ComputeWindowAcRms(dry_only.Result->Times, dry_only.Result->NodeVoltages[out_node], 0.057, 0.073);
        CHECK_THAT(out_dry_burst, WithinAbs(dry_ref, 0.02));
        CHECK(out_dry_echo < 0.05 * dry_ref);

        SetPotWiper(schematic, "RV3", 1.0);
        const Core::TransientRun wet_only =
            Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
        REQUIRE(wet_only.Result.has_value());
        const double wet_ref =
            ComputeWindowAcRms(wet_only.Result->Times, wet_only.Result->NodeVoltages[wet_node], 0.057, 0.073);
        const double out_wet_dry_burst =
            ComputeWindowAcRms(wet_only.Result->Times, wet_only.Result->NodeVoltages[out_node], 0.012, 0.028);
        const double out_wet_echo =
            ComputeWindowAcRms(wet_only.Result->Times, wet_only.Result->NodeVoltages[out_node], 0.057, 0.073);
        CHECK(out_wet_dry_burst < 0.05 * wet_ref);
        CHECK_THAT(out_wet_echo, WithinAbs(wet_ref, 0.02));
    }
}

TEST_CASE("Companded MN3005 delay lifts weak bursts and protects loud bursts at matched output vs direct path",
          "[bbd_examples][compander]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    OpenCompanderDelayOrFail(schematic);

    // Isolate the single-echo wet delay channel (Repeats=0%, Mix=100% Wet)
    SetPotWiper(schematic, "RV1", 0.60);
    SetPotWiper(schematic, "RV2", 0.0);
    SetPotWiper(schematic, "RV3", 1.0);

    const std::size_t bbd_in_node = FindNetNode(schematic, "BBD_IN");
    const std::size_t cv_node = FindNetNode(schematic, "CV");
    const std::size_t out_node = FindNetNode(schematic, "OUT");

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(schematic.GetCircuit());
    REQUIRE(op_run.Result.has_value());
    const double cv_volts = op_run.Result->NodeVoltages[cv_node];

    // 26 cycles (~59.1 ms) of 440 Hz starting at 10 ms lets the 10 ms SA571 rectifier settle well before measurement
    constexpr double BURST_START_S = 0.010;
    constexpr int BURST_CYCLES = 26;
    constexpr double STOP_S = 0.130;
    constexpr double BBD_MEAS_START_S = 0.042;
    constexpr double BBD_MEAS_END_S = 0.067;
    constexpr double OUT_MEAS_START_S = 0.087;
    constexpr double OUT_MEAS_END_S = 0.112;
    const Core::TransientSettings settings{.StopTime = STOP_S, .TimeStep = 50.0e-6};

    struct BurstMeasurement {
        double BbdInRms = 0.0;
        double BbdInPeak = 0.0;
        double OutRms = 0.0;
        double OutThdPercent = 0.0;
    };

    const auto run_companded = [&](const double input_peak_volts) {
        SetSourceSineBurst(schematic, "Vin1", input_peak_volts, BURST_START_S, BURST_CYCLES, STOP_S);
        const Core::TransientRun run = Core::RunTransient(schematic.GetCircuit(), settings);
        REQUIRE(run.Result.has_value());
        CheckAllNodesFinite(*run.Result);
        return BurstMeasurement{
            .BbdInRms = ComputeWindowAcRms(run.Result->Times,
                                           run.Result->NodeVoltages[bbd_in_node],
                                           BBD_MEAS_START_S,
                                           BBD_MEAS_END_S),
            .BbdInPeak = ComputeWindowAcPeak(run.Result->Times,
                                             run.Result->NodeVoltages[bbd_in_node],
                                             BBD_MEAS_START_S,
                                             BBD_MEAS_END_S),
            .OutRms = ComputeWindowAcRms(run.Result->Times,
                                         run.Result->NodeVoltages[out_node],
                                         OUT_MEAS_START_S,
                                         OUT_MEAS_END_S),
            .OutThdPercent = ComputeThdPercent(run.Result->Times,
                                               run.Result->NodeVoltages[out_node],
                                               OUT_MEAS_START_S,
                                               OUT_MEAS_END_S),
        };
    };

    const auto run_direct_matched = [&](const double initial_peak_volts, const double target_out_rms) {
        double amp = initial_peak_volts;
        BurstMeasurement measured;
        for (int iter = 0; iter < 3; ++iter) {
            const DirectMn3005Rig rig(amp, cv_volts, BURST_START_S, BURST_CYCLES, STOP_S);
            const Core::TransientRun run = Core::RunTransient(rig.Circuit, settings);
            REQUIRE(run.Result.has_value());
            CheckAllNodesFinite(*run.Result);
            measured = {
                .BbdInRms = ComputeWindowAcRms(run.Result->Times,
                                               run.Result->NodeVoltages[rig.BbdInNode],
                                               BBD_MEAS_START_S,
                                               BBD_MEAS_END_S),
                .BbdInPeak = ComputeWindowAcPeak(run.Result->Times,
                                                 run.Result->NodeVoltages[rig.BbdInNode],
                                                 BBD_MEAS_START_S,
                                                 BBD_MEAS_END_S),
                .OutRms = ComputeWindowAcRms(run.Result->Times,
                                             run.Result->NodeVoltages[rig.OutNode],
                                             OUT_MEAS_START_S,
                                             OUT_MEAS_END_S),
                .OutThdPercent = ComputeThdPercent(run.Result->Times,
                                                   run.Result->NodeVoltages[rig.OutNode],
                                                   OUT_MEAS_START_S,
                                                   OUT_MEAS_END_S),
            };
            if (std::abs(measured.OutRms - target_out_rms) / target_out_rms < 0.01) {
                break;
            }
            amp *= target_out_rms / measured.OutRms;
        }
        return measured;
    };

    // Weak burst (50 mVpk): matched output level, but compressor lifts BBD_IN by > +10 dB above the direct path
    const BurstMeasurement weak_comp = run_companded(0.050);
    const BurstMeasurement weak_direct = run_direct_matched(0.050, weak_comp.OutRms);
    const double weak_bbd_boost_db = 20.0 * std::log10(weak_comp.BbdInRms / weak_direct.BbdInRms);
    INFO("Weak burst (50 mVpk): Comp OUT=" << weak_comp.OutRms * 1.0e3
                                           << " mVrms, Direct OUT=" << weak_direct.OutRms * 1.0e3
                                           << " mVrms | Comp BBD_IN=" << weak_comp.BbdInRms * 1.0e3
                                           << " mVrms vs Direct BBD_IN=" << weak_direct.BbdInRms * 1.0e3
                                           << " mVrms (boost=" << weak_bbd_boost_db << " dB)");
    CHECK_THAT(weak_direct.OutRms, Catch::Matchers::WithinRel(weak_comp.OutRms, 0.03));
    CHECK(weak_bbd_boost_db > 10.0);

    // Strong burst (2.00 Vpk): matched output level, but compressor reduces BBD_IN swing and lowers output THD
    const BurstMeasurement strong_comp = run_companded(2.00);
    const BurstMeasurement strong_direct = run_direct_matched(2.00, strong_comp.OutRms);
    INFO("Strong burst (2.00 Vpk): Comp OUT="
         << strong_comp.OutRms * 1.0e3 << " mVrms (THD=" << strong_comp.OutThdPercent
         << "%), Direct OUT=" << strong_direct.OutRms * 1.0e3 << " mVrms (THD=" << strong_direct.OutThdPercent
         << "%) | Comp BBD_IN=" << strong_comp.BbdInPeak << " Vpk vs Direct BBD_IN=" << strong_direct.BbdInPeak
         << " Vpk");
    CHECK_THAT(strong_direct.OutRms, Catch::Matchers::WithinRel(strong_comp.OutRms, 0.03));
    CHECK(strong_comp.BbdInPeak < strong_direct.BbdInPeak * 0.85);
    CHECK(strong_comp.OutThdPercent < strong_direct.OutThdPercent);
}
