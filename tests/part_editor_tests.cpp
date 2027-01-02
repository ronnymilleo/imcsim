/**
 * @file    part_editor_tests.cpp
 * @brief   Headless UI tests for PartEditor and all component property editors (sources, models, blocks, logic,
 *          electromechanical switches and Touchstone blocks).
 */

#include "windows/part_editor.h"

#include "circuit/components/bjt.h"
#include "circuit/components/diode.h"
#include "circuit/components/igbt.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/source.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/subcircuit_pin.h"
#include "circuit/library_model.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "schematic/element_factory.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "windows/part_editor_sources.h"
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>

namespace {

template <typename DrawFn>
void RunFrame(TestSupport::HeadlessImGui &gui, DrawFn &&draw) {
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({600.0f, 800.0f}, ImGuiCond_Always);
    if (ImGui::Begin("PartEditorTestWindow")) {
        draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}

} // namespace

TEST_CASE("PartEditor summarizes empty selection, single wire, bus wire, and multi-selection", "[part_editor]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);

    RunFrame(gui, [&] { editor.Draw(); });
    CHECK_FALSE(editor.CanTypeValue());

    schematic.AddWire({0, 0}, {4, 0}, GUI::WireKind::SIGNAL);
    schematic.SelectWire(0);
    RunFrame(gui, [&] { editor.Draw(); });

    schematic.AddWire({0, 2}, {4, 2}, GUI::WireKind::BUS);
    schematic.SelectWire(1);
    RunFrame(gui, [&] { editor.Draw(); });

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::RESISTOR, {0, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::CAPACITOR, {6, 0}, GUI::Rotation::R0));
    schematic.SetSelection({.Elements = {0, 1}, .Wires = {}});
    RunFrame(gui, [&] { editor.Draw(); });
    CHECK_FALSE(editor.CanTypeValue());
}

TEST_CASE("PartEditor renders properties for every component type and source waveform", "[part_editor]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);

    constexpr int LAST_INDEX = static_cast<int>(Core::LAST_COMPONENT_TYPE);
    for (int index = 0; index <= LAST_INDEX; ++index) {
        const auto type = static_cast<Core::ComponentType>(index);
        schematic.Clear();
        schematic.AddElement(GUI::CreateElement(type, {0, 0}, GUI::Rotation::R0));
        schematic.SelectElement(0);
        RunFrame(gui, [&] { editor.Draw(); });
    }

    // Exercise every independent source waveform on VoltageSource and CurrentSource
    for (const Core::ComponentType src_type :
         {Core::ComponentType::VOLTAGE_SOURCE, Core::ComponentType::CURRENT_SOURCE}) {
        schematic.Clear();
        schematic.AddElement(GUI::CreateElement(src_type, {0, 0}, GUI::Rotation::R0));
        schematic.SelectElement(0);
        auto &source = static_cast<Core::Source &>(schematic.GetElement(0).GetComponent());
        for (const Core::Source::SourceType waveform : {Core::Source::SourceType::DC,
                                                        Core::Source::SourceType::AC,
                                                        Core::Source::SourceType::PULSE,
                                                        Core::Source::SourceType::EXP,
                                                        Core::Source::SourceType::SFFM,
                                                        Core::Source::SourceType::AM,
                                                        Core::Source::SourceType::PWL,
                                                        Core::Source::SourceType::NOISE,
                                                        Core::Source::SourceType::RANDOM}) {
            source.SetSourceType(waveform);
            schematic.SetSelection({.Elements = {0}, .Wires = {}});
            RunFrame(gui, [&] { editor.Draw(); });
        }

        // Exercise each random distribution label path
        source.SetSourceType(Core::Source::SourceType::RANDOM);
        Core::RandomParameters random = source.GetRandom();
        for (const Core::RandomDistribution dist : {Core::RandomDistribution::UNIFORM,
                                                    Core::RandomDistribution::GAUSSIAN,
                                                    Core::RandomDistribution::EXPONENTIAL,
                                                    Core::RandomDistribution::POISSON}) {
            random.Distribution = dist;
            source.SetRandom(random);
            schematic.SetSelection({.Elements = {0}, .Wires = {}});
            RunFrame(gui, [&] { editor.Draw(); });
        }
    }
}

TEST_CASE("The PWL editor defaults to linear WAV reconstruction and keeps existing points when the mode changes",
          "[part_editor][pwl_import]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0));
    auto &source = static_cast<Core::Source &>(schematic.GetElement(0).GetComponent());
    source.SetSourceType(Core::Source::SourceType::PWL);
    schematic.MarkSaved({});

    GUI::SourceFields fields;
    GUI::ValueField main_value;
    GUI::LoadSourceFields(fields, source);
    REQUIRE_FALSE(schematic.GetSimulationSettings().AudioQuality.IsInputBandLimited);
    const std::string original_points = fields.PWLText;
    RunFrame(gui, [&] { GUI::DrawSource(source, fields, main_value, schematic); });
    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    settings.AudioQuality.IsInputBandLimited = true;
    schematic.SetSimulationSettings(settings);
    RunFrame(gui, [&] { GUI::DrawSource(source, fields, main_value, schematic); });
    CHECK(schematic.GetSimulationSettings().AudioQuality.IsInputBandLimited);
    CHECK(Core::FormatPWLPoints(source.GetPWL().Points) == original_points);
    CHECK_FALSE(source.GetPWL().Provenance.has_value());
    CHECK(schematic.IsModified());
}

TEST_CASE("PartEditor handles custom semiconductor models, library models, subcircuits, ports, and block parameters",
          "[part_editor]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);

    // Custom model parameters for Diode, NPN, NMOS, IGBT, OpAmp
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::DIODE, {0, 0}, GUI::Rotation::R0));
    static_cast<Core::Diode &>(schematic.GetElement(0).GetComponent()).SetCustom();

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::NPN, {6, 0}, GUI::Rotation::R0));
    static_cast<Core::BJT &>(schematic.GetElement(1).GetComponent()).SetCustom();

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::NMOS, {12, 0}, GUI::Rotation::R0));
    static_cast<Core::MOSFET &>(schematic.GetElement(2).GetComponent()).SetCustom();

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::IGBT, {18, 0}, GUI::Rotation::R0));
    static_cast<Core::IGBT &>(schematic.GetElement(3).GetComponent()).SetCustom();

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::OP_AMP, {24, 0}, GUI::Rotation::R0));
    static_cast<Core::OpAmp &>(schematic.GetElement(4).GetComponent()).SetCustom();

    // Library VDMOS model attached to MOSFET
    const auto parsed_vdmos = Core::ReadLibraryModel(".MODEL IRFZ44N VDMOS(Rg=3 Vto=4 Rd=10m Rs=5m Kp=20)");
    REQUIRE(parsed_vdmos.has_value());
    schematic.MergeLibraryModels({*parsed_vdmos});
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::NMOS, {30, 0}, GUI::Rotation::R0));
    schematic.GetElement(5).GetComponent().SetLibraryModel("IRFZ44N");

    // Port marker and subcircuit instance with parameters
    auto port_pin = GUI::CreateElement(Core::ComponentType::PIN, {36, 0}, GUI::Rotation::R0);
    static_cast<Core::SubcircuitPinMarker &>(port_pin->GetComponent())
        .SetPort({.IsPort = true, .Number = 1, .ReferenceOhms = 50.0});
    schematic.AddElement(std::move(port_pin));

    GUI::SavedSubcircuit block_def;
    block_def.Name = "GAIN_STAGE";
    block_def.Pins = {{.Name = "IN", .Side = Core::PinSide::LEFT}, {.Name = "OUT", .Side = Core::PinSide::RIGHT}};
    block_def.Parameters = {{.Name = "Gain", .DefaultValue = 10.0}};
    std::vector<GUI::SavedSubcircuit> defs;
    defs.push_back(std::move(block_def));
    schematic.MergeSubcircuits(std::move(defs));
    auto block_inst = GUI::CreateElement(Core::ComponentType::SUBCIRCUIT, {42, 0}, GUI::Rotation::R0);
    auto &subckt = static_cast<Core::SubcircuitInstance &>(block_inst->GetComponent());
    subckt.SetDefinitionName("GAIN_STAGE");
    subckt.SetPins({"IN", "OUT"});
    subckt.SetPinSides({{"IN", Core::PinSide::LEFT}, {"OUT", Core::PinSide::RIGHT}});
    schematic.AddElement(std::move(block_inst));

    // Select each of these special elements and draw
    for (std::size_t idx = 0; idx < schematic.GetElements().size(); ++idx) {
        schematic.SelectElement(idx);
        RunFrame(gui, [&] { editor.Draw(); });
    }

    // Exercise block parameter value mode, typing into a valued part, FocusNetName, and SetSchematic
    GUI::Schematic block_schematic;
    block_schematic.AddElement(GUI::CreateElement(Core::ComponentType::RESISTOR, {0, 0}, GUI::Rotation::R0));
    block_schematic.AddElement(GUI::CreateElement(Core::ComponentType::NET_LABEL, {4, 0}, GUI::Rotation::R0));

    editor.SetSchematic(block_schematic);
    editor.SetBlockParameters({"Rval", "Scale"});
    block_schematic.SelectElement(0);
    CHECK(editor.CanTypeValue());
    editor.StartTypingValue('4');
    RunFrame(gui, [&] { editor.Draw(); });

    block_schematic.SelectElement(1);
    editor.FocusNetName();
    RunFrame(gui, [&] { editor.Draw(); });
}

TEST_CASE("PartEditor renders Fidelity controls for Ideal Diode, BJT, MOSFET, and Real OpAmp",
          "[part_editor][fidelity]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::DIODE, {0, 0}, GUI::Rotation::R0));
    schematic.GetElement(0).GetComponent().SetFidelity(Core::ComponentFidelity::IDEAL);
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::ZENER_DIODE, {4, 0}, GUI::Rotation::R0));
    schematic.GetElement(1).GetComponent().SetFidelity(Core::ComponentFidelity::IDEAL);
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::NPN, {8, 0}, GUI::Rotation::R0));
    schematic.GetElement(2).GetComponent().SetFidelity(Core::ComponentFidelity::IDEAL);
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::NMOS, {12, 0}, GUI::Rotation::R0));
    schematic.GetElement(3).GetComponent().SetFidelity(Core::ComponentFidelity::IDEAL);
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::OP_AMP, {16, 0}, GUI::Rotation::R0));
    schematic.GetElement(4).GetComponent().SetFidelity(Core::ComponentFidelity::REAL);

    for (std::size_t idx = 0; idx < schematic.GetElements().size(); ++idx) {
        schematic.SelectElement(idx);
        RunFrame(gui, [&] { editor.Draw(); });
    }
}
