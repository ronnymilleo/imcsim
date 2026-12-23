/**
 * @file    reference_traces_tests.cpp
 * @brief   Tests for capturing, persisting, clearing and rendering pinned reference trace snapshots.
 */

#include "plots/reference_traces.h"

#include "analysis/analysis_controls.h"
#include "base/node_colors.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "results/playback.h"
#include "results/result_store.h"
#include "schematic/element_factory.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include "windows/output_tabs/ac_sweep_tab.h"
#include "windows/output_tabs/dc_sweep_tab.h"
#include "windows/output_tabs/transient_tab.h"
#include "windows/output_window.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace {

template <typename DrawFn>
void RunFrame(TestSupport::HeadlessImGui &gui, DrawFn &&draw) {
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({1100.0f, 750.0f}, ImGuiCond_Always);
    if (ImGui::Begin("ReferenceTracesTestWindow")) {
        draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}

void BuildMeasuredCircuit(GUI::Schematic &schematic) {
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

Core::Transient MakeTransient(const double scale) {
    Core::Transient transient;
    transient.Times = {0.0, 1e-3, 2e-3};
    transient.NodeVoltages = {{0.0, 0.0, 0.0}, {0.0, 1.0 * scale, 2.0 * scale}, {0.0, 0.5 * scale, 1.0 * scale}};
    transient.Currents = {{.Name = "R1", .Values = {0.0, 1e-3 * scale, 2e-3 * scale}}};
    return transient;
}

Core::ACSweep MakeACSweep() {
    Core::ACSweep sweep;
    sweep.Frequencies = {10.0, 100.0, 1000.0};
    sweep.NodeMagnitudesDecibels = {{0.0, 0.0, 0.0}, {0.0, -3.0, -20.0}};
    sweep.NodePhasesDegrees = {{0.0, 0.0, 0.0}, {0.0, -45.0, -84.0}};
    sweep.CurrentMagnitudesDecibels = {{.Name = "R1", .Values = {-60.0, -63.0, -80.0}}};
    sweep.CurrentPhasesDegrees = {{.Name = "R1", .Values = {0.0, -45.0, -84.0}}};
    return sweep;
}

Core::DCSweep MakeDCSweep(const bool stepped) {
    Core::DCSweep sweep;
    sweep.SweptSource = "V1";
    sweep.SweptUnit = "V";
    sweep.SweptValues = {0.0, 1.0, 2.0};
    sweep.Curves.push_back({.StepValue = 0.0,
                            .NodeVoltages = {{0.0, 0.0, 0.0}, {0.0, 0.5, 1.0}},
                            .Currents = {{.Name = "R1", .Values = {0.0, 0.5e-3, 1.0e-3}}}});
    if (stepped) {
        sweep.SteppedSource = "V2";
        sweep.SteppedUnit = "V";
        // Simulate a partial second curve to verify clipping
        sweep.Curves.push_back({.StepValue = 1.0,
                                .NodeVoltages = {{0.0, 0.0}, {0.2, 0.7}},
                                .Currents = {{.Name = "R1", .Values = {0.2e-3, 0.7e-3}}}});
    }
    return sweep;
}

} // namespace

TEST_CASE("CaptureTransientReference copies measured voltage, current and math traces with metadata",
          "[reference_traces]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    BuildMeasuredCircuit(schematic);

    const Core::Transient empty;
    CHECK_FALSE(GUI::CaptureTransientReference(empty, {}, schematic).has_value());

    Core::Transient transient = MakeTransient(1.0);
    const std::vector<GUI::MathTrace> math = {{.Label = "M1",
                                               .Values = {0.0, 1e-3, 4e-3},
                                               .Unit = "W",
                                               .Axis = ImAxis_Y3,
                                               .Color = IM_COL32(255, 0, 0, 255)}};
    const std::optional<GUI::SinglePlotReference> ref = GUI::CaptureTransientReference(transient, math, schematic, {2});
    REQUIRE(ref.has_value());
    REQUIRE(ref->Xs == std::vector<double>({0.0, 1e-3, 2e-3}));
    REQUIRE(ref->Series.size() == 3);
    CHECK(ref->ThirdAxisUnit == "W");

    CHECK(ref->Series[0].Axis == ImAxis_Y1);
    CHECK(ref->Series[0].Unit == "V");
    CHECK(ref->Series[0].Color == GUI::GetNodeColor(1));
    CHECK(GUI::FormatReferenceLabel(ref->Series[0].Label) == ref->Series[0].Label + " (ref)");
    CHECK(ref->Series[1].Label == "I(R1)");
    CHECK(ref->Series[1].Axis == ImAxis_Y2);
    CHECK(ref->Series[1].Unit == "A");
    CHECK(ref->Series[1].Color == GUI::GetCurrentColor(0));
    CHECK(ref->Series[2].Label == "M1");
    CHECK(ref->Series[2].Axis == ImAxis_Y3);
    CHECK(ref->Series[2].Unit == "W");

    CHECK(GUI::HasReferenceOnAxis(ref->Series, ImAxis_Y1));
    CHECK(GUI::HasReferenceOnAxis(ref->Series, ImAxis_Y2));
    CHECK(GUI::HasReferenceOnAxis(ref->Series, ImAxis_Y3));

    // Snapshot owns its samples independently of subsequent edits to the source result
    transient.NodeVoltages[1][1] = 999.0;
    CHECK_THAT(ref->Series[0].Values[1], Catch::Matchers::WithinAbs(1.0, 1e-12));

    schematic.SetVoltageMeasured(1, false);
    schematic.GetMeasurements().SetCurrentMeasured("R1", false);
    CHECK_FALSE(GUI::CaptureTransientReference(transient, {}, schematic).has_value());
}

TEST_CASE("CaptureACSweepReference extracts Bode magnitude and phase series with units and axes",
          "[reference_traces]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    BuildMeasuredCircuit(schematic);
    const Core::ACSweep sweep = MakeACSweep();
    GUI::ACMathTraces math;
    math.Magnitudes.push_back(
        {.Label = "Zin", .Values = {60.0, 57.0, 40.0}, .Unit = "Ohm", .Axis = ImAxis_Y3, .Color = 0xff00ff00u});
    math.Phases.push_back(
        {.Label = "Zin", .Values = {0.0, 45.0, 84.0}, .Unit = "Ohm", .Axis = ImAxis_Y3, .Color = 0xff00ff00u});

    const std::optional<GUI::BodeReference> ref = GUI::CaptureACSweepReference(sweep, math, schematic);
    REQUIRE(ref.has_value());
    REQUIRE(ref->Frequencies == sweep.Frequencies);
    REQUIRE(ref->Magnitudes.size() == 3);
    REQUIRE(ref->Phases.size() == 3);
    CHECK(ref->ThirdAxisUnit == "Ohm");

    CHECK(ref->Magnitudes[0].Unit == " dB");
    CHECK(ref->Magnitudes[1].Axis == ImAxis_Y2);
    CHECK(ref->Magnitudes[2].Axis == ImAxis_Y3);
    CHECK(ref->Phases[0].Unit == " deg");
    CHECK(ref->Phases[1].Axis == ImAxis_Y2);
    CHECK(ref->Phases[2].Axis == ImAxis_Y3);
}

TEST_CASE("CaptureDCSweepReference labels stepped curves and clips partial sample counts", "[reference_traces]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    BuildMeasuredCircuit(schematic);
    const Core::DCSweep sweep = MakeDCSweep(true);

    const std::optional<GUI::SinglePlotReference> ref = GUI::CaptureDCSweepReference(sweep, {}, schematic);
    REQUIRE(ref.has_value());
    REQUIRE(ref->Xs == sweep.SweptValues);
    REQUIRE(ref->Series.size() == 4);
    CHECK(ref->Series[0].Values.size() == 3);
    CHECK(ref->Series[1].Label.starts_with("I(R1) at "));
    CHECK(ref->Series[2].Values.size() == 2);
    CHECK(ref->Series[3].Values.size() == 2);
}

TEST_CASE("Pinned references persist across circuit changes and re-runs and clear cleanly", "[reference_traces]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::ResultStore results;
    schematic.SetListener(&results);
    BuildMeasuredCircuit(schematic);

    GUI::PinnedReferenceTraces refs;
    results.SetTransient(MakeTransient(1.0));
    results.SetACSweep(MakeACSweep());
    results.SetDCSweep(MakeDCSweep(false));
    refs.Transient = GUI::CaptureTransientReference(*results.GetTransient(), {}, schematic);
    refs.ACSweep = GUI::CaptureACSweepReference(*results.GetACSweep(), {}, schematic);
    refs.DCSweep = GUI::CaptureDCSweepReference(*results.GetDCSweep(), {}, schematic);
    REQUIRE(refs.Transient.has_value());
    REQUIRE(refs.ACSweep.has_value());
    REQUIRE(refs.DCSweep.has_value());

    // Editing the circuit clears live results while leaving pinned references intact
    results.OnCircuitChanged();
    CHECK_FALSE(results.GetTransient().has_value());
    CHECK_FALSE(results.GetACSweep().has_value());
    CHECK_FALSE(results.GetDCSweep().has_value());
    CHECK(refs.Transient.has_value());
    CHECK(refs.ACSweep.has_value());
    CHECK(refs.DCSweep.has_value());

    // Re-running keeps the pinned snapshot values untouched
    results.SetTransient(MakeTransient(2.5));
    CHECK_THAT(refs.Transient->Series[0].Values[1], Catch::Matchers::WithinAbs(1.0, 1e-12));
    CHECK_THAT(results.GetTransient()->NodeVoltages[1][1], Catch::Matchers::WithinAbs(2.5, 1e-12));

    GUI::ClearTransientReference(refs);
    CHECK_FALSE(refs.Transient.has_value());
    CHECK(refs.ACSweep.has_value());
    GUI::ClearACSweepReference(refs);
    CHECK_FALSE(refs.ACSweep.has_value());
    CHECK(refs.DCSweep.has_value());
    GUI::ClearDCSweepReference(refs);
    CHECK_FALSE(refs.DCSweep.has_value());

    refs.Transient = GUI::CaptureTransientReference(*results.GetTransient(), {}, schematic);
    refs.ACSweep = GUI::CaptureACSweepReference(MakeACSweep(), {}, schematic);
    refs.DCSweep = GUI::CaptureDCSweepReference(MakeDCSweep(false), {}, schematic);
    GUI::ClearAllReferences(refs);
    CHECK_FALSE(refs.Transient.has_value());
    CHECK_FALSE(refs.ACSweep.has_value());
    CHECK_FALSE(refs.DCSweep.has_value());
}

TEST_CASE("Output tabs render pinned reference traces across empty and rerun states", "[reference_traces]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::ResultStore results;
    GUI::AnalysisControls controls(schematic, results);
    GUI::TransientPlayback playback;
    BuildMeasuredCircuit(schematic);

    GUI::TransientTab transient_tab(schematic, results, controls, playback);
    GUI::ACSweepTab ac_tab(schematic, results);
    GUI::DCSweepTab dc_tab(schematic, results);

    const Core::Transient tr1 = MakeTransient(1.0);
    const Core::ACSweep ac1 = MakeACSweep();
    const Core::DCSweep dc1 = MakeDCSweep(false);
    std::optional<GUI::SinglePlotReference> tr_ref = GUI::CaptureTransientReference(tr1, {}, schematic);
    std::optional<GUI::BodeReference> ac_ref = GUI::CaptureACSweepReference(ac1, {}, schematic);
    std::optional<GUI::SinglePlotReference> dc_ref = GUI::CaptureDCSweepReference(dc1, {}, schematic);

    // Draw with missing live results after a circuit edit
    GUI::FrameResults empty_frame;
    RunFrame(gui, [&] { transient_tab.Draw(empty_frame, nullptr, &tr_ref); });
    RunFrame(gui, [&] { ac_tab.Draw(empty_frame, nullptr, &ac_ref); });
    RunFrame(gui, [&] { dc_tab.Draw(empty_frame, &dc_ref); });
    CHECK(tr_ref.has_value());
    CHECK(ac_ref.has_value());
    CHECK(dc_ref.has_value());

    // Draw with live re-run results overlaid on top of pinned references
    results.SetTransient(MakeTransient(1.5));
    results.SetACSweep(ac1);
    results.SetDCSweep(dc1);
    GUI::FrameResults frame;
    frame.TransientWindow = *results.GetTransient();
    frame.AnythingMeasured = true;
    RunFrame(gui, [&] { transient_tab.Draw(frame, nullptr, &tr_ref); });
    RunFrame(gui, [&] { ac_tab.Draw(frame, nullptr, &ac_ref); });
    RunFrame(gui, [&] { dc_tab.Draw(frame, &dc_ref); });
    CHECK(tr_ref.has_value());
    CHECK(ac_ref.has_value());
    CHECK(dc_ref.has_value());
}

TEST_CASE("Output tabs render pinned Y3 math references even without live math traces", "[reference_traces]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::ResultStore results;
    GUI::AnalysisControls controls(schematic, results);
    GUI::TransientPlayback playback;
    BuildMeasuredCircuit(schematic);

    GUI::TransientTab transient_tab(schematic, results, controls, playback);
    GUI::ACSweepTab ac_tab(schematic, results);
    GUI::DCSweepTab dc_tab(schematic, results);

    const Core::Transient tr = MakeTransient(1.0);
    const std::vector<GUI::MathTrace> tr_math = {
        {.Label = "M1", .Values = {0.0, 1e-3, 4e-3}, .Unit = "W", .Axis = ImAxis_Y3, .Color = 0xff0000ffu}};
    std::optional<GUI::SinglePlotReference> tr_ref = GUI::CaptureTransientReference(tr, tr_math, schematic);

    const Core::ACSweep ac = MakeACSweep();
    GUI::ACMathTraces ac_math;
    ac_math.Magnitudes.push_back(
        {.Label = "Zin", .Values = {60.0, 57.0, 40.0}, .Unit = "Ohm", .Axis = ImAxis_Y3, .Color = 0xff00ff00u});
    ac_math.Phases.push_back(
        {.Label = "Zin", .Values = {0.0, 45.0, 84.0}, .Unit = "Ohm", .Axis = ImAxis_Y3, .Color = 0xff00ff00u});
    std::optional<GUI::BodeReference> ac_ref = GUI::CaptureACSweepReference(ac, ac_math, schematic);

    const Core::DCSweep dc = MakeDCSweep(false);
    const std::vector<std::vector<GUI::MathTrace>> dc_math = {
        {{.Label = "M1", .Values = {0.0, 2.5e-4, 1e-3}, .Unit = "W", .Axis = ImAxis_Y3, .Color = 0xff0000ffu}}};
    std::optional<GUI::SinglePlotReference> dc_ref = GUI::CaptureDCSweepReference(dc, dc_math, schematic);

    results.SetTransient(MakeTransient(2.0));
    results.SetACSweep(ac);
    results.SetDCSweep(dc);
    GUI::FrameResults frame;
    frame.TransientWindow = *results.GetTransient();
    frame.AnythingMeasured = true;

    RunFrame(gui, [&] { transient_tab.Draw(frame, nullptr, &tr_ref); });
    RunFrame(gui, [&] { ac_tab.Draw(frame, nullptr, &ac_ref); });
    RunFrame(gui, [&] { dc_tab.Draw(frame, &dc_ref); });
    CHECK(tr_ref.has_value());
    CHECK(ac_ref.has_value());
    CHECK(dc_ref.has_value());
}

TEST_CASE("OutputWindow clears pinned references when a new document replaces the schematic", "[reference_traces]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::ResultStore results;
    GUI::AnalysisControls controls(schematic, results);
    GUI::TransientPlayback playback;
    GUI::Preferences preferences;
    schematic.SetListener(&results);
    BuildMeasuredCircuit(schematic);
    GUI::OutputWindow output_window(schematic, results, controls, playback, preferences);

    results.SetTransient(MakeTransient(1.0));
    playback.Window.Update(&*results.GetTransient(), results.GetTransientVersion(), false);
    output_window.ShowTab(GUI::PlotTab::TRANSIENT);
    ImGui::NewFrame();
    output_window.Render();
    ImGui::Render();
    gui.FinishFrame();

    // Replacing the schematic increments DocumentVersion, so SyncReferenceDocument resets references on ShowTab
    const std::size_t before_replace = schematic.GetDocumentVersion();
    schematic.Replace({}, {}, schematic.GetSimulationSettings(), {}, {});
    REQUIRE(schematic.GetDocumentVersion() != before_replace);
    output_window.ShowTab(GUI::PlotTab::TRANSIENT);
    CHECK_FALSE(output_window.GetReferences().Transient.has_value());
    CHECK_FALSE(output_window.GetReferences().ACSweep.has_value());
    CHECK_FALSE(output_window.GetReferences().DCSweep.has_value());
}
