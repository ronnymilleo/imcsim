/**
 * @file    output_tabs_headless_tests.cpp
 * @brief   Headless ImGui/ImPlot tests for SpectrumTab, ComplexPlanePlot, HarmonicBalanceTab, TwoToneMeasuresPanel,
 *          PowerSweepTab, LoadPullTab, LoopStabilityTab and SParameterStability.
 */

#include "windows/output_tabs/audio_listen_control.h"
#include "windows/output_tabs/complex_plane_plot.h"
#include "windows/output_tabs/dc_sweep_tab.h"
#include "windows/output_tabs/harmonic_balance_tab.h"
#include "windows/output_tabs/load_pull_tab.h"
#include "windows/output_tabs/loop_stability_tab.h"
#include "windows/output_tabs/power_sweep_tab.h"
#include "windows/output_tabs/s_parameter_stability.h"
#include "windows/output_tabs/spectrum_tab.h"
#include "windows/output_tabs/two_tone_measures_panel.h"
#include "windows/output_tabs/wav_export_control.h"

#include "circuit/components/source.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "plots/ac_complex_view.h"
#include "plots/plot_exporter.h"
#include "results/result_store.h"
#include "schematic/audio_quality_presets.h"
#include "schematic/element_factory.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "simulation/simulation_results.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <format>
#include <numbers>
#include <string>
#include <vector>

namespace {

template <typename DrawFn>
void RunFrame(TestSupport::HeadlessImGui &gui, DrawFn &&draw) {
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({1100.0f, 750.0f}, ImGuiCond_Always);
    if (ImGui::Begin("OutputTabsTestWindow")) {
        draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}

void BuildMeasuredDividerSchematic(GUI::Schematic &schematic) {
    schematic.Clear();
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::RESISTOR, {6, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::GROUND, {0, 6}, GUI::Rotation::R0));
    schematic.AddWire({0, -2}, {4, 0});
    schematic.AddWire({0, 2}, {0, 6});
    schematic.AddWire({8, 0}, {8, 6});
    schematic.AddWire({0, 6}, {8, 6});
    schematic.SetVoltageMeasured(1, true);
    schematic.GetMeasurements().SetCurrentMeasured("R1", true);
}

Core::Transient MakeToneTransient(const std::size_t samples) {
    Core::Transient transient;
    transient.Times.resize(samples);
    transient.NodeVoltages.resize(2);
    transient.NodeVoltages[1].resize(samples);
    std::vector<double> current(samples);
    constexpr double SAMPLE_RATE = 32e3;
    for (std::size_t idx = 0; idx < samples; ++idx) {
        const double t = static_cast<double>(idx) / SAMPLE_RATE;
        const double phase = 2.0 * std::numbers::pi * 1000.0 * t;
        transient.Times[idx] = t;
        transient.NodeVoltages[1][idx] = 0.5 + std::sin(phase) + 0.1 * std::sin(3.0 * phase);
        current[idx] = transient.NodeVoltages[1][idx] / 1e3;
    }
    transient.Currents.push_back({.Name = "R1", .Values = std::move(current)});
    return transient;
}

Core::Transient MakeBroadbandTransient(const std::size_t samples) {
    Core::Transient transient;
    transient.Times.resize(samples);
    transient.NodeVoltages.resize(2);
    transient.NodeVoltages[1].resize(samples);
    unsigned int state = 0x12345678u;
    for (std::size_t idx = 0; idx < samples; ++idx) {
        state = state * 1'664'525u + 1'013'904'223u;
        const double unit = static_cast<double>(state & 0xffffu) / 32768.0 - 1.0;
        transient.Times[idx] = static_cast<double>(idx) * 1e-6;
        transient.NodeVoltages[1][idx] = 0.05 * unit;
    }
    return transient;
}

Core::HarmonicBalance MakeTwoToneHB() {
    Core::HarmonicBalance hb;
    hb.FundamentalFrequency = 1e6;
    hb.SecondToneFrequency = 1.1e6;
    hb.Frequencies = {0.0, 1e6, 1.1e6, 0.1e6, 2.1e6, 0.9e6, 1.2e6};
    hb.Products = {{0, 0}, {1, 0}, {0, 1}, {-1, 1}, {1, 1}, {2, -1}, {-1, 2}};
    hb.NodePhasors.resize(3);
    hb.NodePhasors[0].assign(hb.Frequencies.size(), {0.0, 0.0});
    hb.NodePhasors[1] = {{0.5, 0.0}, {1.0, 0.0}, {0.1, 0.0}, {0.05, 0.01}, {0.02, 0.0}, {0.01, 0.0}, {0.008, 0.0}};
    hb.NodePhasors[2] = {{0.0, 0.0}, {0.8, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}};
    hb.CurrentPhasors.push_back(
        {.Name = "R1",
         .Phasors = {{5e-4, 0.0}, {1e-3, 0.0}, {1e-4, 0.0}, {5e-5, 0.0}, {2e-5, 0.0}, {1e-5, 0.0}, {8e-6, 0.0}}});
    hb.Times = {0.0, 2.5e-6, 5e-6, 7.5e-6, 10e-6};
    hb.NodeWaveforms.resize(3);
    hb.NodeWaveforms[1] = {0.5, 1.5, 0.5, -0.5, 0.5};
    hb.NodeWaveforms[2] = {0.0, 0.8, 0.0, -0.8, 0.0};
    hb.CurrentWaveforms.push_back({.Name = "R1", .Values = {5e-4, 1.5e-3, 5e-4, -5e-4, 5e-4}});
    hb.Iterations = 4;
    hb.Strategy = "direct";
    hb.Warnings = {"Sample HB warning"};
    return hb;
}

} // namespace

TEST_CASE("SpectrumTab renders empty state, tonal spectra with math traces, and broadband noise", "[output_tabs]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    BuildMeasuredDividerSchematic(schematic);
    GUI::ResultStore results;
    GUI::SpectrumTab tab(schematic, results);

    GUI::FrameResults empty_frame;
    CHECK_FALSE(tab.CanExport());
    RunFrame(gui, [&] { tab.Draw(empty_frame, {}); });

    Core::Transient tone = MakeToneTransient(512);
    const GUI::PlotSpan span{.From = 0.0, .To = tone.Times.back()};
    results.SetTransient(tone);

    GUI::FullMath full_math;
    full_math.DataVersion = results.GetTransientDataVersion();
    full_math.Signature = "M1";
    full_math.Traces.push_back(
        {.Label = "M1", .Values = tone.NodeVoltages[1], .Unit = "V", .Axis = ImAxis_Y1, .Color = 0xffffffffu});
    GUI::FrameResults frame;
    frame.TransientWindow = tone;
    frame.WholeRunMath = &full_math;
    frame.AnythingMeasured = true;

    RunFrame(gui, [&] { tab.Draw(frame, span); });
    RunFrame(gui, [&] { tab.Draw(frame, span); });
    CHECK(tab.CanExport());
    CHECK_FALSE(tab.BuildFigure().Panels.empty());

    Core::Transient broadband = MakeBroadbandTransient(256);
    results.SetTransient(broadband);
    GUI::FrameResults noise_frame;
    noise_frame.TransientWindow = broadband;
    noise_frame.AnythingMeasured = true;
    RunFrame(gui, [&] { tab.Draw(noise_frame, {.From = 0.0, .To = broadband.Times.back()}); });
}

TEST_CASE("ComplexPlanePlot draws empty, Polar, and Nyquist loci across multiple frames", "[output_tabs]") {
    TestSupport::HeadlessImGui gui;
    GUI::ComplexPlanePlot plot;
    bool is_fitting = true;
    const auto hover_fn = [](const std::size_t locus, const std::size_t sample) {
        return std::format("L{} #{}", locus, sample);
    };

    const std::vector<GUI::ComplexLocus> empty_loci;
    RunFrame(gui, [&] {
        plot.Draw("##empty_nyquist", GUI::ComplexPlaneKind::NYQUIST, empty_loci, false, false, is_fitting, hover_fn);
    });

    const std::vector<GUI::ComplexLocus> loci = {{
        .Name = "V(1)",
        .LegendLabel = "V(1)",
        .Unit = "V",
        .Color = 0xff50a0ffu,
        .Values = {{1.0, 0.0}, {0.5, -0.5}, {-0.2, -0.3}, {-0.05, 0.02}},
    }};

    is_fitting = true;
    RunFrame(gui, [&] { plot.Draw("##polar", GUI::ComplexPlaneKind::POLAR, loci, false, true, is_fitting, hover_fn); });
    CHECK_FALSE(is_fitting);

    is_fitting = true;
    RunFrame(gui,
             [&] { plot.Draw("##nyquist", GUI::ComplexPlaneKind::NYQUIST, loci, true, true, is_fitting, hover_fn); });
    RunFrame(gui,
             [&] { plot.Draw("##nyquist", GUI::ComplexPlaneKind::NYQUIST, loci, true, true, is_fitting, hover_fn); });
}

TEST_CASE("HarmonicBalanceTab and TwoToneMeasuresPanel render single-tone and two-tone results", "[output_tabs]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    BuildMeasuredDividerSchematic(schematic);
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {14, 0}, GUI::Rotation::R0));
    auto &rf_source = static_cast<Core::Source &>(schematic.GetElement(3).GetComponent());
    rf_source.SetSourceType(Core::Source::SourceType::AC);
    rf_source.SetAC({.Amplitude = 0.1, .Frequency = 1.1e6, .Offset = 0.0, .Magnitude = 0.1});
    auto &lo_source = static_cast<Core::Source &>(schematic.GetElement(0).GetComponent());
    lo_source.SetSourceType(Core::Source::SourceType::AC);
    lo_source.SetAC({.Amplitude = 1.0, .Frequency = 1e6, .Offset = 0.0, .Magnitude = 1.0});

    GUI::ResultStore results;
    GUI::Preferences preferences;
    GUI::HarmonicBalanceTab hb_tab(schematic, results, preferences);
    GUI::TwoToneMeasuresPanel two_tone_panel;
    GUI::PlotExporter exporter;

    CHECK_FALSE(hb_tab.CanExport());
    RunFrame(gui, [&] { hb_tab.Draw(exporter); });

    Core::HarmonicBalance two_tone = MakeTwoToneHB();
    results.SetHarmonicBalance(two_tone);
    RunFrame(gui, [&] {
        hb_tab.Draw(exporter);
        two_tone_panel.Draw(results.GetHarmonicBalanceVersion(), two_tone, schematic);
    });
    RunFrame(gui, [&] { hb_tab.Draw(exporter); });
    CHECK(hb_tab.CanExport());
    CHECK_FALSE(hb_tab.BuildFigure().Panels.empty());

    // Clear SecondToneFrequency for one-tone layout
    two_tone.SecondToneFrequency.reset();
    two_tone.Products.clear();
    results.SetHarmonicBalance(two_tone);
    RunFrame(gui, [&] { hb_tab.Draw(exporter); });
    CHECK(hb_tab.CanExport());
}

TEST_CASE("PowerSweepTab, LoadPullTab, LoopStabilityTab, and SParameterStability render populated data",
          "[output_tabs]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::ResultStore results;
    GUI::PlotExporter exporter;

    // PowerSweepTab
    GUI::PowerSweepTab power_tab(schematic, results);
    CHECK_FALSE(power_tab.CanExport());
    RunFrame(gui, [&] { power_tab.Draw(exporter); });

    Core::PowerSweep power_sweep;
    power_sweep.FundamentalFrequency = 1e6;
    power_sweep.SecondToneFrequency = 1.1e6;
    power_sweep.InputReferenceOhms = 50.0;
    power_sweep.OutputReferenceOhms = 50.0;
    for (int idx = 0; idx < 6; ++idx) {
        const double pin = -20.0 + static_cast<double>(idx) * 5.0;
        const double gain = 12.0 - static_cast<double>(idx) * 0.3;
        power_sweep.Points.push_back({.InputPowerDbm = pin,
                                      .OutputPowerDbm = pin + gain,
                                      .GainDecibels = gain,
                                      .TransmissionS21 = std::polar(4.0, -0.05 * static_cast<double>(idx)),
                                      .PhaseDegrees = -2.8 * static_cast<double>(idx),
                                      .SupplyPowerWatts = 0.5,
                                      .PowerAddedEfficiencyPercent = 20.0 + static_cast<double>(idx) * 5.0,
                                      .TwoTone = Core::TwoTonePowerMetrics{.Tone1OutputPowerDbm = pin + gain,
                                                                           .Tone2OutputPowerDbm = pin + gain,
                                                                           .Im3LowOutputPowerDbm = pin + gain - 30.0,
                                                                           .Im3HighOutputPowerDbm = pin + gain - 30.0,
                                                                           .Im3LowDbc = -30.0,
                                                                           .Im3HighDbc = -30.0,
                                                                           .InputInterceptDbm = 10.0,
                                                                           .OutputInterceptDbm = 22.0}});
    }
    power_sweep.OneDecibelCompression = Core::CompressionPoint{.InputPowerDbm = 2.0, .OutputPowerDbm = 13.0};
    power_sweep.ThirdOrderIntercept = Core::InterceptPoint{.InputPowerDbm = 10.0, .OutputPowerDbm = 22.0};
    power_sweep.Warnings = {"Sample compression warning"};
    results.SetPowerSweep(power_sweep);
    RunFrame(gui, [&] { power_tab.Draw(exporter); });
    CHECK(power_tab.CanExport());
    CHECK_FALSE(power_tab.BuildFigure().Panels.empty());

    // LoadPullTab
    GUI::LoadPullTab load_pull_tab(results);
    CHECK_FALSE(load_pull_tab.CanExport());
    RunFrame(gui, [&] { load_pull_tab.Draw(); });

    Core::LoadPull load_pull;
    load_pull.FundamentalFrequency = 1e6;
    load_pull.InputPowerDbm = 0.0;
    load_pull.InputReferenceOhms = 50.0;
    load_pull.OutputReferenceOhms = 50.0;
    load_pull.GridCenter = {0.0, 0.0};
    load_pull.GridRadius = 0.6;
    load_pull.PointsPerSide = 5;
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < 5; ++col) {
            const double re = -0.5 + static_cast<double>(col) * 0.25;
            const double im = -0.5 + static_cast<double>(row) * 0.25;
            const double r2 = re * re + im * im;
            if (r2 <= 0.36) {
                ++load_pull.LoadCount;
                load_pull.Points.push_back({.Row = row,
                                            .Column = col,
                                            .LoadReflection = {re, im},
                                            .LoadImpedance = {50.0, 0.0},
                                            .OutputPowerDbm = 15.0 - 10.0 * r2,
                                            .GainDecibels = 15.0 - 10.0 * r2,
                                            .SupplyPowerWatts = 0.4,
                                            .PowerAddedEfficiencyPercent = 45.0 - 20.0 * r2});
            }
        }
    }
    results.SetLoadPull(load_pull);
    RunFrame(gui, [&] { load_pull_tab.Draw(); });
    CHECK(load_pull_tab.CanExport());
    CHECK(load_pull_tab.BuildFigure().Smith.has_value());

    // LoopStabilityTab
    GUI::LoopStabilityTab loop_tab(results);
    CHECK_FALSE(loop_tab.CanExport());
    RunFrame(gui, [&] { loop_tab.Draw(); });

    Core::LoopStability stb;
    stb.Probe = "Vprobe1";
    for (int idx = 0; idx < 16; ++idx) {
        const double f = 10.0 * std::pow(10.0, static_cast<double>(idx) * 0.4);
        const std::complex<double> gain = 100.0 / std::complex<double>{1.0, f / 1000.0};
        stb.Frequencies.push_back(f);
        stb.LoopGain.push_back(gain);
        stb.MagnitudesDecibels.push_back(20.0 * std::log10(std::abs(gain)));
        stb.PhasesDegrees.push_back(std::arg(gain) * 180.0 / std::numbers::pi);
    }
    stb.UnityGainFrequency = 100e3;
    stb.PhaseMarginDegrees = 52.0;
    stb.PhaseCrossoverFrequency = 1e6;
    stb.GainMarginDecibels = 12.0;
    results.SetLoopStability(stb);
    RunFrame(gui, [&] { loop_tab.Draw(); });
    CHECK(loop_tab.CanExport());
    CHECK_FALSE(loop_tab.BuildFigure(false).Panels.empty());
    CHECK_FALSE(loop_tab.BuildFigure(true).Panels.empty());

    // SParameterStability
    GUI::SParameterStability sp_stability;
    Core::SParameters one_port;
    one_port.Frequencies = {1e6};
    one_port.ReferenceOhms = {50.0};
    one_port.Values = {{0.2, -0.1}};
    sp_stability.StartResult(one_port);
    CHECK(sp_stability.GetSummary().empty());

    Core::SParameters two_port;
    two_port.ReferenceOhms = {50.0, 50.0};
    for (int idx = 0; idx < 6; ++idx) {
        two_port.Frequencies.push_back(1e6 * static_cast<double>(idx + 1));
        const double s21 = idx < 2 ? 4.0 : 1.2;
        two_port.Values.emplace_back(0.2, -0.1);
        two_port.Values.emplace_back(0.15, 0.05);
        two_port.Values.emplace_back(s21, -0.4);
        two_port.Values.emplace_back(0.3, -0.2);
        two_port.NoiseParameters.push_back(Core::TwoPortNoise{.MinimumNoiseFigureDecibels = 1.2,
                                                              .NoiseResistanceOhms = 20.0,
                                                              .OptimumReflection = {0.2, 0.1}});
    }
    sp_stability.StartResult(two_port);
    CHECK_FALSE(sp_stability.GetSummary().empty());
    CHECK_FALSE(sp_stability.GetCircleFrequencyLabel().empty());
    CHECK(sp_stability.GetCircleFrequency() < two_port.Frequencies.size());
    static_cast<void>(sp_stability.DescribeStabilityCircles(two_port));

    GUI::PlotSpan sp_view{.From = 1e6, .To = 6e6};
    RunFrame(gui, [&] {
        sp_stability.DrawCirclePicker(two_port);
        sp_stability.Draw(sp_view, true);
    });

    // Passive network whose stability circles stay completely outside the Smith chart produces an explanatory note
    Core::SParameters passive_two_port;
    passive_two_port.Frequencies = {1e6, 2e6};
    passive_two_port.ReferenceOhms = {50.0, 50.0};
    for (int idx = 0; idx < 2; ++idx) {
        passive_two_port.Values.emplace_back(0.1, 0.0);
        passive_two_port.Values.emplace_back(0.2, 0.0);
        passive_two_port.Values.emplace_back(0.2, 0.0);
        passive_two_port.Values.emplace_back(0.1, 0.0);
    }
    sp_stability.StartResult(passive_two_port);
    CHECK_FALSE(sp_stability.DescribeStabilityCircles(passive_two_port).empty());
}

TEST_CASE("The DC tab draws a stopped sweep whose last curve is partial", "[output_tabs]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    BuildMeasuredDividerSchematic(schematic);
    GUI::ResultStore results;

    // A stepped sweep stopped mid-run: the first curve is whole, the second has only the points made before the stop
    Core::DCSweep sweep;
    sweep.SweptSource = "V1";
    sweep.SweptUnit = "V";
    sweep.SweptValues = {0.0, 1.0, 2.0, 3.0, 4.0};
    sweep.SteppedSource = "V2";
    sweep.SteppedUnit = "V";
    sweep.IsComplete = false;
    Core::DCSweepCurve whole;
    whole.StepValue = 0.0;
    whole.NodeVoltages.resize(2);
    whole.NodeVoltages[1] = {0.0, 0.5, 1.0, 1.5, 2.0};
    whole.Currents.push_back({"R1", {0.0, 0.5e-3, 1e-3, 1.5e-3, 2e-3}});
    Core::DCSweepCurve partial;
    partial.StepValue = 1.0;
    partial.NodeVoltages.resize(2);
    partial.NodeVoltages[1] = {0.0, 0.4};
    partial.Currents.push_back({"R1", {0.0, 0.4e-3}});
    sweep.Curves = {whole, partial};
    results.SetDCSweep(sweep);

    GUI::DCSweepTab tab(schematic, results);
    GUI::FrameResults frame;
    frame.AnythingMeasured = true;
    // Two frames: the first fits the axes, the second draws with the fits and labels the curves
    RunFrame(gui, [&] { tab.Draw(frame); });
    RunFrame(gui, [&] { tab.Draw(frame); });
    CHECK(tab.CanExport(frame));
    const GUI::ExportFigure figure = tab.BuildFigure(frame);
    CHECK_FALSE(figure.Panels.empty());
}

TEST_CASE("AudioListenControl and WavExportControl render cabinet IR controls across all IR states",
          "[output_tabs][ir][audio][headless]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    BuildMeasuredDividerSchematic(schematic);
    const Core::Transient tone = MakeToneTransient(512);
    const GUI::PlotSpan span{.From = 0.0, .To = tone.Times.back()};
    const std::vector<GUI::MathTrace> no_math;

    GUI::AudioListenControl audio;
    GUI::TransientPlayback playback;
    REQUIRE(audio.GetCabinetIr().HasIr());
    CHECK(audio.GetCabinetIr().IsBuiltIn());
    CHECK_FALSE(audio.GetCabinetIr().IsEnabled());
    CHECK_FALSE(
        GUI::BuildListenOptions(schematic.GetSimulationSettings().AudioQuality.IsOutputAntiAliased).AntiAliasFilter);

    // Default IR bypassed
    RunFrame(gui, [&] { audio.Draw(tone, 1, 1, no_math, span, false, schematic, playback); });

    // Default IR enabled, also verify resampled buffer plays cleanly on the SDL dummy driver
    audio.GetCabinetIr().SetEnabled(true);
    RunFrame(gui, [&] { audio.Draw(tone, 1, 1, no_math, span, false, schematic, playback); });
    const Core::WavExportOptions audio_options{
        .SampleRateHz = 44'100,
        .BitDepth = Core::WavBitDepth::FLOAT_32,
        .Interpolation = Core::WavInterpolation::LINEAR,
        .RemoveDcOffset = true,
        .AntiAliasFilter = true,
        .ScalingMode = Core::WavScalingMode::PEAK_NORMALIZE,
        .TargetHeadroomDb = -1.0,
    };
    auto wet_buffer = Core::ResampleTraceToAudio(tone.Times,
                                                 tone.NodeVoltages[1],
                                                 span.From,
                                                 span.To,
                                                 audio_options,
                                                 audio.GetCabinetIr().GetActiveIr());
    REQUIRE(wet_buffer.has_value());
    GUI::AudioPlayer player;
    REQUIRE(player.Start(std::move(*wet_buffer), span.From, span.To, false, 0.8f).has_value());
    CHECK(player.IsPlaying());
    player.Update();
    player.Stop();

    // Export modal with IR loaded and enabled, including optional render context
    GUI::PlotExporter exporter;
    GUI::WavExportControl wav_export;
    const GUI::WavRenderContext render_context{
        .CircuitPathOrName = "/tmp/example_pedal.imcsim",
        .BackendName = "nodalys",
        .Transient = Core::TransientSettings{.StopTime = tone.Times.back(), .TimeStep = 10e-6, .Seed = 7},
    };
    wav_export.OpenPopup(audio.GetCabinetIr().IsEnabled());
    RunFrame(gui, [&] {
        wav_export.DrawPopup(tone,
                             1,
                             no_math,
                             span,
                             schematic,
                             exporter,
                             std::nullopt,
                             audio.GetCabinetIr(),
                             &render_context);
    });
    RunFrame(gui, [&] {
        wav_export.DrawPopup(tone,
                             1,
                             no_math,
                             span,
                             schematic,
                             exporter,
                             std::nullopt,
                             audio.GetCabinetIr(),
                             &render_context);
    });

    // Cleared IR state in both controls
    audio.GetCabinetIr().Clear();
    RunFrame(gui, [&] {
        audio.Draw(tone, 1, 1, no_math, span, false, schematic, playback);
        wav_export.DrawPopup(tone, 1, no_math, span, schematic, exporter, std::nullopt, audio.GetCabinetIr());
    });
    audio.Stop();
}

TEST_CASE("Listen and export initialize from reopened transient audio settings", "[output_tabs][audio][headless]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    BuildMeasuredDividerSchematic(schematic);
    const Core::Transient tone = MakeToneTransient(512);
    const GUI::PlotSpan span{.From = 0.0, .To = tone.Times.back()};
    const std::vector<GUI::MathTrace> no_math;
    const GUI::CabinetIrState cabinet_ir;
    GUI::PlotExporter exporter;
    GUI::WavExportControl wav_export;

    for (const bool is_custom : {false, true}) {
        GUI::SimulationSettings settings;
        GUI::ApplyAudioQualityPreset(settings, GUI::GetAudioQualityPresets().back());
        if (is_custom) {
            settings.Transient.TimeStep = 0.5e-6;
            settings.AudioQuality.IsOutputAntiAliased = false;
        }
        const auto loaded = GUI::LoadSchematic(GUI::SaveSchematic({}, {}, settings, {}));
        REQUIRE(loaded.has_value());
        REQUIRE(loaded->Warnings.empty());
        CHECK(loaded->Settings == settings);
        if (is_custom) {
            CHECK(GUI::FindAudioQualityPreset(loaded->Settings) == nullptr);
        } else {
            REQUIRE(GUI::FindAudioQualityPreset(loaded->Settings) == &GUI::GetAudioQualityPresets().back());
        }

        schematic.SetSimulationSettings(loaded->Settings);
        const Core::WavExportOptions listen =
            GUI::BuildListenOptions(schematic.GetSimulationSettings().AudioQuality.IsOutputAntiAliased);
        CHECK(listen.SampleRateHz == 44'100);
        CHECK(listen.AntiAliasFilter == !is_custom);
        wav_export.OpenPopup();
        RunFrame(gui,
                 [&] { wav_export.DrawPopup(tone, 1, no_math, span, schematic, exporter, std::nullopt, cabinet_ir); });
        CHECK(wav_export.GetOptions().AntiAliasFilter == listen.AntiAliasFilter);
    }
}
