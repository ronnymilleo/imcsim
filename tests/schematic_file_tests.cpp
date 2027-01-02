/**
 * @file    schematic_file_tests.cpp
 * @brief   Tests for saving schematics to JSON and loading them back.
 */

#include "circuit/components/behavioral_source.h"
#include "circuit/components/bjt.h"
#include "circuit/components/bus_tap.h"
#include "circuit/components/clock.h"
#include "circuit/components/controlled_source.h"
#include "circuit/components/current_source.h"
#include "circuit/components/diode.h"
#include "circuit/components/igbt.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/net_label.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/relay.h"
#include "circuit/components/subcircuit_pin.h"
#include "circuit/components/switch.h"
#include "circuit/components/thyristor.h"
#include "circuit/components/transformer.h"
#include "circuit/components/voltage_controlled_switch.h"
#include "circuit/components/voltage_source.h"
#include "schematic/element_factory.h"
#include "schematic/schematic_file.h"

#include "schematic/audio_quality_presets.h"
#include "schematic_loading.h"
#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

std::string Document(const std::string &elements, const std::string &wires) {
    return R"({"format": "imcsim-schematic", "version": 1, "elements": [)" + elements + R"(], "wires": [)" + wires
         + "]}";
}

} // namespace

TEST_CASE("A saved schematic loads back unchanged", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::RESISTOR, {0, 0}, GUI::Rotation::R90));
    elements.back()->GetComponent().SetName("R1");
    elements.back()->GetComponent().SetValue(4.7e3);
    elements.push_back(GUI::CreateElement(Core::ComponentType::VCC, {0, -2}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("V1");
    elements.back()->GetComponent().SetValue(12.0);
    elements.push_back(GUI::CreateElement(Core::ComponentType::GROUND, {0, 2}, GUI::Rotation::R0));
    const std::vector<GUI::UIWire> wires{{{0, 2}, {4, 2}}, {{4, 2}, {4, -2}}};

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, wires, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == elements.size());
    for (std::size_t index = 0; index < elements.size(); ++index) {
        const GUI::UIElement &original = *elements[index];
        const GUI::UIElement &copy = *loaded.Elements[index];
        CHECK(copy.GetComponent().GetType() == original.GetComponent().GetType());
        CHECK(copy.GetComponent().GetName() == original.GetComponent().GetName());
        CHECK(copy.GetComponent().GetValue() == original.GetComponent().GetValue());
        CHECK(copy.GetPosition() == original.GetPosition());
        CHECK(copy.GetRotation() == original.GetRotation());
    }
    REQUIRE(loaded.Wires.size() == wires.size());
    for (std::size_t index = 0; index < wires.size(); ++index) {
        CHECK(loaded.Wires[index].GetStart() == wires[index].GetStart());
        CHECK(loaded.Wires[index].GetEnd() == wires[index].GetEnd());
    }
}

TEST_CASE("Saved files store ground without name or value", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::GROUND, {1, 2}, GUI::Rotation::R0));
    const std::string text = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(text.find("\"name\"") == std::string::npos);
    CHECK(text.find("\"value\"") == std::string::npos);
}

TEST_CASE("Files that are not schematics this version can read fail to load", "[schematic_file]") {
    CHECK_FALSE(GUI::LoadSchematic("not json"));
    CHECK_FALSE(GUI::LoadSchematic("[1, 2]"));
    CHECK_FALSE(GUI::LoadSchematic(R"({"format": "something-else", "version": 1})"));
    CHECK_FALSE(GUI::LoadSchematic(R"({"format": "imcsim-schematic"})"));
    CHECK_FALSE(GUI::LoadSchematic(R"({"format": "imcsim-schematic", "version": 2})"));
}

TEST_CASE("Invalid wires are skipped with a warning and the rest still loads", "[schematic_file]") {
    const GUI::LoadedSchematic loaded =
        LoadOrFail(Document(R"({"type": "Resistor", "name": "R1", "value": 1000, "x": 0, "y": 0, "rotation": 0})",
                            R"({"start": [0, 0], "end": [3, 2]}, {"start": [1, 1], "end": [1, 1]}, {"start": [0, 0]},
           {"start": [2, 0], "end": [2, 5]})"));

    CHECK(loaded.Elements.size() == 1);
    REQUIRE(loaded.Wires.size() == 1);
    CHECK(loaded.Wires[0].GetEnd() == GUI::GridPoint{2, 5});
    CAPTURE(loaded.Warnings);
    REQUIRE(loaded.Warnings.size() == 3);
    CHECK(loaded.Warnings[0].find("diagonal") != std::string::npos);
    CHECK(loaded.Warnings[1].find("zero length") != std::string::npos);
}

TEST_CASE("Invalid elements are skipped with a warning", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "Transistor", "x": 0, "y": 0, "rotation": 0},
           {"type": "Resistor", "name": "R1", "value": -5, "x": 0, "y": 0, "rotation": 0},
           {"type": "Resistor", "name": "R2", "value": 10, "x": 0, "y": 0, "rotation": 45},
           {"type": "Resistor", "name": "R3", "value": 10, "x": 1.5, "y": 0, "rotation": 0},
           {"type": "Capacitor", "name": "C1", "value": 1e-6, "x": 4, "y": 0, "rotation": 90})",
        ""));

    REQUIRE(loaded.Elements.size() == 1);
    CHECK(loaded.Elements[0]->GetComponent().GetName() == "C1");
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.size() == 4);
}

TEST_CASE("Missing and repeated names are replaced with the next free number", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "Resistor", "name": "R1", "value": 10, "x": 0, "y": 0, "rotation": 0},
           {"type": "Resistor", "name": "R1", "value": 10, "x": 4, "y": 0, "rotation": 0},
           {"type": "Resistor", "value": 10, "x": 8, "y": 0, "rotation": 0},
           {"type": "Resistor", "name": "C7", "value": 10, "x": 12, "y": 0, "rotation": 0},
           {"type": "Resistor", "name": "Rload", "value": 10, "x": 16, "y": 0, "rotation": 0})",
        ""));

    REQUIRE(loaded.Elements.size() == 5);
    CHECK(loaded.Elements[0]->GetComponent().GetName() == "R1");
    CHECK(loaded.Elements[1]->GetComponent().GetName() == "R2");
    CHECK(loaded.Elements[2]->GetComponent().GetName() == "R3");
    CHECK(loaded.Elements[3]->GetComponent().GetName() == "R4");
    CHECK(loaded.Elements[4]->GetComponent().GetName() == "Rload");
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.size() == 3);
}

TEST_CASE("A voltage source keeps its type and sine parameters", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R90));
    auto &source = static_cast<Core::VoltageSource &>(elements.back()->GetComponent());
    source.SetName("Vin1");
    source.SetSourceType(Core::VoltageSource::SourceType::AC);
    source.SetAC({.Amplitude = 2.5, .Frequency = 60.0, .Offset = -1.0});

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::VoltageSource &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetSourceType() == Core::VoltageSource::SourceType::AC);
    CHECK(copy.GetAC().Amplitude == 2.5);
    CHECK(copy.GetAC().Frequency == 60.0);
    CHECK(copy.GetAC().Offset == -1.0);
}

TEST_CASE("A voltage source without a type loads as DC, and an invalid one is skipped", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "VoltageSource", "name": "Vin1", "x": 0, "y": 0, "rotation": 0, "value": 3},)"
        R"({"type": "VoltageSource", "name": "Vin2", "x": 4, "y": 0, "rotation": 0, "value": 3, "source": "RF"},)"
        R"({"type": "VoltageSource", "name": "Vin3", "x": 8, "y": 0, "rotation": 0, "value": 3, "frequency": 0})",
        ""));
    REQUIRE(loaded.Elements.size() == 1);
    const auto &source = static_cast<const Core::VoltageSource &>(loaded.Elements[0]->GetComponent());
    CHECK(source.GetSourceType() == Core::VoltageSource::SourceType::DC);
    CHECK(source.GetValue() == 3.0);
    CHECK(loaded.Warnings.size() == 2);
}

TEST_CASE("A pulse source keeps its pulse, and an invalid pulse is skipped", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0));
    auto &source = static_cast<Core::VoltageSource &>(elements.back()->GetComponent());
    source.SetName("Vin1");
    source.SetSourceType(Core::VoltageSource::SourceType::PULSE);
    const Core::PulseParameters pulse{.Low = -2.0,
                                      .High = 3.3,
                                      .Delay = 1e-3,
                                      .RiseTime = 5e-9,
                                      .FallTime = 7e-9,
                                      .Width = 2e-3,
                                      .Period = 4e-3};
    source.SetPulse(pulse);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::VoltageSource &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetSourceType() == Core::VoltageSource::SourceType::PULSE);
    CHECK(copy.GetPulse().Low == pulse.Low);
    CHECK(copy.GetPulse().High == pulse.High);
    CHECK(copy.GetPulse().Delay == pulse.Delay);
    CHECK(copy.GetPulse().RiseTime == pulse.RiseTime);
    CHECK(copy.GetPulse().FallTime == pulse.FallTime);
    CHECK(copy.GetPulse().Width == pulse.Width);
    CHECK(copy.GetPulse().Period == pulse.Period);

    const GUI::LoadedSchematic invalid = LoadOrFail(Document(
        R"({"type": "VoltageSource", "name": "Vin1", "x": 0, "y": 0, "rotation": 0, "value": 3, "pulse": {"period": 0}})",
        ""));
    CHECK(invalid.Elements.empty());
    CHECK(invalid.Warnings.size() == 1);
}

TEST_CASE("A current source keeps its value, type and waveforms", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::CURRENT_SOURCE, {0, 0}, GUI::Rotation::R270));
    auto &source = static_cast<Core::CurrentSource &>(elements.back()->GetComponent());
    source.SetName("I1");
    source.SetValue(-2e-3);
    source.SetSourceType(Core::CurrentSource::SourceType::AC);
    source.SetAC({.Amplitude = 5e-3});

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::CurrentSource &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetType() == Core::ComponentType::CURRENT_SOURCE);
    CHECK(copy.GetName() == "I1");
    CHECK(copy.GetValue() == -2e-3);
    CHECK(copy.GetSourceType() == Core::CurrentSource::SourceType::AC);
    CHECK(copy.GetAC().Amplitude == 5e-3);
    CHECK(copy.GetPulse().High == 1e-3);
}

TEST_CASE("The extra source waveforms keep their parameters through a file", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0));
    auto &source = static_cast<Core::VoltageSource &>(elements.back()->GetComponent());
    source.SetName("Vin1");
    const Core::EXPParameters exp{.InitialValue = -1.0,
                                  .PeakValue = 3.3,
                                  .RiseDelay = 1e-3,
                                  .RiseTimeConstant = 10e-6,
                                  .FallDelay = 5e-3,
                                  .FallTimeConstant = 20e-6};
    const Core::SFFMParameters sffm{.Offset = 0.5,
                                    .Amplitude = 2.0,
                                    .CarrierFrequency = 1e3,
                                    .ModulationIndex = 5.0,
                                    .SignalFrequency = 100.0};
    const Core::AMParameters am{.Amplitude = 2.0,
                                .Offset = 0.5,
                                .ModulatingFrequency = 200.0,
                                .CarrierFrequency = 10e3,
                                .Delay = 1e-3};
    const std::vector<Core::PWLPoint> points = {{0.0, 0.0}, {1e-3, 5.0}, {2e-3, 0.0}, {3e-3, -2.5}};
    source.SetEXP(exp);
    source.SetSFFM(sffm);
    source.SetAM(am);
    source.SetPWL({.Points = points});
    source.SetSourceType(Core::VoltageSource::SourceType::PWL);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::VoltageSource &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetSourceType() == Core::VoltageSource::SourceType::PWL);
    CHECK(copy.GetEXP().InitialValue == exp.InitialValue);
    CHECK(copy.GetEXP().PeakValue == exp.PeakValue);
    CHECK(copy.GetEXP().RiseDelay == exp.RiseDelay);
    CHECK(copy.GetEXP().RiseTimeConstant == exp.RiseTimeConstant);
    CHECK(copy.GetEXP().FallDelay == exp.FallDelay);
    CHECK(copy.GetEXP().FallTimeConstant == exp.FallTimeConstant);
    CHECK(copy.GetSFFM().Offset == sffm.Offset);
    CHECK(copy.GetSFFM().Amplitude == sffm.Amplitude);
    CHECK(copy.GetSFFM().CarrierFrequency == sffm.CarrierFrequency);
    CHECK(copy.GetSFFM().ModulationIndex == sffm.ModulationIndex);
    CHECK(copy.GetSFFM().SignalFrequency == sffm.SignalFrequency);
    CHECK(copy.GetAM().Amplitude == am.Amplitude);
    CHECK(copy.GetAM().Offset == am.Offset);
    CHECK(copy.GetAM().ModulatingFrequency == am.ModulatingFrequency);
    CHECK(copy.GetAM().CarrierFrequency == am.CarrierFrequency);
    CHECK(copy.GetAM().Delay == am.Delay);
    REQUIRE(copy.GetPWL().Points.size() == points.size());
    for (std::size_t index = 0; index < points.size(); ++index) {
        CHECK(copy.GetPWL().Points[index].Time == points[index].Time);
        CHECK(copy.GetPWL().Points[index].Value == points[index].Value);
    }
}

TEST_CASE("Piecewise linear points that do not increase are skipped", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "VoltageSource", "name": "Vin1", "x": 0, "y": 0, "rotation": 0, "value": 3, "source": "PWL",)"
        R"("pwl": [{"time": 0, "value": 0}, {"time": 0, "value": 1}]})",
        ""));
    CHECK(loaded.Elements.empty());
    CHECK(loaded.Warnings.size() == 1);
}

TEST_CASE("A diode part keeps its model", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::ZENER_DIODE, {2, 4}, GUI::Rotation::R90));
    auto &zener = static_cast<Core::Diode &>(elements.back()->GetComponent());
    zener.SetName("D1");
    zener.SetModel(*Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "12V"));

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find(R"("value")") == std::string::npos);
    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::Diode &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetType() == Core::ComponentType::ZENER_DIODE);
    CHECK(copy.GetName() == "D1");
    CHECK(std::string_view(copy.GetModelName()) == "12V");
}

TEST_CASE("A diode part without a model of its kind is skipped", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "Diode", "name": "D1", "x": 0, "y": 0, "rotation": 0},
           {"type": "LED", "name": "D2", "model": "1N4148", "x": 0, "y": 0, "rotation": 0},
           {"type": "LED", "name": "D3", "model": "Green", "x": 0, "y": 0, "rotation": 0})",
        ""));

    REQUIRE(loaded.Elements.size() == 1);
    CHECK(loaded.Elements[0]->GetComponent().GetName() == "D3");
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.size() == 2);
}

TEST_CASE("A custom diode keeps its parameters", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::LED, {0, 0}, GUI::Rotation::R0));
    auto &led = static_cast<Core::Diode &>(elements.back()->GetComponent());
    led.SetName("D1");
    led.SetCustom();
    Core::DiodeParameters parameters = led.GetParameters();
    parameters.SaturationCurrent = 1.5e-21;
    parameters.TransitTime = 5e-9;
    parameters.MaxForwardCurrent = 12e-3;
    parameters.MaxPower = 45e-3;
    led.SetCustomParameters(parameters);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::Diode &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.IsCustom());
    CHECK(copy.GetParameters().SaturationCurrent == 1.5e-21);
    CHECK(copy.GetParameters().TransitTime == 5e-9);
    CHECK(copy.GetParameters().MaxForwardCurrent == 12e-3);
    CHECK(copy.GetParameters().MaxPower == 45e-3);
    CHECK(copy.GetParameters().EmissionCoefficient == parameters.EmissionCoefficient);
}

TEST_CASE("Custom diode parameters fill in from the default model and are checked", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "ZenerDiode", "name": "D1", "model": "Custom", "parameters": {"bv": 9.1}, "x": 0, "y": 0,
            "rotation": 0},
           {"type": "Diode", "name": "D2", "model": "Custom", "parameters": {"is": -1}, "x": 0, "y": 0, "rotation": 0},
           {"type": "Diode", "name": "D3", "model": "Custom", "parameters": {"n": "two"}, "x": 0, "y": 0,
            "rotation": 0})",
        ""));

    REQUIRE(loaded.Elements.size() == 1);
    const auto &zener = static_cast<const Core::Diode &>(loaded.Elements[0]->GetComponent());
    CHECK(zener.IsCustom());
    CHECK(zener.GetParameters().BreakdownVoltage == 9.1);
    // The rest comes from 5V1, the default Zener
    CHECK(zener.GetParameters().BreakdownCurrent == 5e-3);
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.size() == 2);
}

TEST_CASE("A custom diode from an older file takes its ratings from the default model", "[schematic_file]") {
    // Files written before the ratings existed list the SPICE parameters only
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "Diode", "name": "D1", "model": "Custom", "parameters": {"is": 1e-12}, "x": 0, "y": 0,
            "rotation": 0})",
        ""));

    REQUIRE(loaded.Elements.size() == 1);
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.empty());
    const auto &diode = static_cast<const Core::Diode &>(loaded.Elements[0]->GetComponent());
    const Core::DiodeParameters &defaults = Core::GetDiodeModels(Core::ComponentType::DIODE).front().Parameters;
    CHECK(diode.GetParameters().MaxForwardCurrent == defaults.MaxForwardCurrent);
    CHECK(diode.GetParameters().MaxPower == defaults.MaxPower);
}

TEST_CASE("An IGBT keeps its model or its custom figures", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::IGBT, {0, 0}, GUI::Rotation::R0));
    auto &ready = static_cast<Core::IGBT &>(elements.back()->GetComponent());
    ready.SetName("Q1");
    ready.SetModel(*Core::FindIGBTModel(Core::ComponentType::IGBT, "1200V 40A"));
    elements.push_back(GUI::CreateElement(Core::ComponentType::IGBT, {6, 0}, GUI::Rotation::R0));
    auto &custom = static_cast<Core::IGBT &>(elements.back()->GetComponent());
    custom.SetName("Q2");
    Core::IGBTParameters figures = custom.GetParameters();
    figures.TailTimeConstant = 400e-9;
    figures.DiodeForwardVoltage = 0.0;
    custom.SetCustomParameters(figures);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    const auto &ready_copy = static_cast<const Core::IGBT &>(loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(ready_copy.GetModelName()) == "1200V 40A");
    const auto &custom_copy = static_cast<const Core::IGBT &>(loaded.Elements[1]->GetComponent());
    CHECK(custom_copy.IsCustom());
    CHECK(custom_copy.GetParameters().TailTimeConstant == 400e-9);
    CHECK(custom_copy.GetParameters().DiodeForwardVoltage == 0.0);
    CHECK(custom_copy.GetParameters().OnResistance == figures.OnResistance);
}

TEST_CASE("Transistors keep their model or custom parameters", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::PNP, {0, 0}, GUI::Rotation::R90));
    auto &pnp = static_cast<Core::BJT &>(elements.back()->GetComponent());
    pnp.SetName("Q1");
    pnp.SetModel(*Core::FindBJTModel(Core::ComponentType::PNP, "BC557B"));
    elements.push_back(GUI::CreateElement(Core::ComponentType::NMOS, {6, 0}, GUI::Rotation::R0));
    auto &nmos = static_cast<Core::MOSFET &>(elements.back()->GetComponent());
    nmos.SetName("M1");
    nmos.SetCustom();
    Core::MOSFETParameters parameters = nmos.GetParameters();
    parameters.ThresholdVoltage = 1.2;
    parameters.BodySeriesResistance = 0.02;
    parameters.BodyTransitTime = 80e-9;
    parameters.MaxPower = 1.5;
    nmos.SetCustomParameters(parameters);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    const auto &pnp_copy = static_cast<const Core::BJT &>(loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(pnp_copy.GetModelName()) == "BC557B");
    const auto &nmos_copy = static_cast<const Core::MOSFET &>(loaded.Elements[1]->GetComponent());
    CHECK(nmos_copy.IsCustom());
    CHECK(nmos_copy.GetParameters().ThresholdVoltage == 1.2);
    CHECK(nmos_copy.GetParameters().BodySeriesResistance == 0.02);
    CHECK(nmos_copy.GetParameters().BodyTransitTime == 80e-9);
    CHECK(nmos_copy.GetParameters().MaxPower == 1.5);
    CHECK(nmos_copy.GetParameters().Transconductance == parameters.Transconductance);
    CHECK_FALSE(nmos_copy.GetParameters().IsVdmos);

    // Ready VDMOS presets and custom VDMOS parameters survive save/reload
    std::vector<std::unique_ptr<GUI::UIElement>> vdmos_elements;
    vdmos_elements.push_back(GUI::CreateElement(Core::ComponentType::NMOS, {0, 0}, GUI::Rotation::R0));
    auto &irlz = static_cast<Core::MOSFET &>(vdmos_elements.back()->GetComponent());
    irlz.SetName("M1");
    irlz.SetModel(*Core::FindMOSFETModel(Core::ComponentType::NMOS, "IRLZ44N"));
    vdmos_elements.push_back(GUI::CreateElement(Core::ComponentType::PMOS, {6, 0}, GUI::Rotation::R0));
    auto &ao_p = static_cast<Core::MOSFET &>(vdmos_elements.back()->GetComponent());
    ao_p.SetName("M2");
    ao_p.SetModel(*Core::FindMOSFETModel(Core::ComponentType::PMOS, "AO3401"));
    vdmos_elements.push_back(GUI::CreateElement(Core::ComponentType::NMOS, {12, 0}, GUI::Rotation::R0));
    auto &custom_vdmos = static_cast<Core::MOSFET &>(vdmos_elements.back()->GetComponent());
    custom_vdmos.SetName("M3");
    custom_vdmos.SetModel(*Core::FindMOSFETModel(Core::ComponentType::NMOS, "2N7002"));
    custom_vdmos.SetCustom();
    Core::MOSFETParameters custom_params = custom_vdmos.GetParameters();
    custom_params.GateResistance = 15.0;
    custom_params.GateSourceCapacitance = 33e-12;
    custom_params.GateDrainMinCapacitance = 4e-12;
    custom_params.GateDrainMaxCapacitance = 40e-12;
    custom_params.MillerShapeA = 1.25;
    custom_vdmos.SetCustomParameters(custom_params);

    const GUI::LoadedSchematic vdmos_loaded = LoadOrFail(GUI::SaveSchematic(vdmos_elements, {}, {}, {}));
    CHECK(vdmos_loaded.Warnings.empty());
    REQUIRE(vdmos_loaded.Elements.size() == 3);
    const auto &irlz_copy = static_cast<const Core::MOSFET &>(vdmos_loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(irlz_copy.GetModelName()) == "IRLZ44N");
    CHECK(irlz_copy.GetParameters().IsVdmos);
    const auto &ao_copy = static_cast<const Core::MOSFET &>(vdmos_loaded.Elements[1]->GetComponent());
    CHECK(std::string_view(ao_copy.GetModelName()) == "AO3401");
    CHECK(ao_copy.GetParameters().IsVdmos);
    const auto &custom_copy = static_cast<const Core::MOSFET &>(vdmos_loaded.Elements[2]->GetComponent());
    CHECK(custom_copy.IsCustom());
    CHECK(custom_copy.GetParameters().IsVdmos);
    CHECK(custom_copy.GetParameters().GateResistance == 15.0);
    CHECK(custom_copy.GetParameters().GateSourceCapacitance == 33e-12);
    CHECK(custom_copy.GetParameters().GateDrainMinCapacitance == 4e-12);
    CHECK(custom_copy.GetParameters().GateDrainMaxCapacitance == 40e-12);
    CHECK(custom_copy.GetParameters().MillerShapeA == 1.25);
}

TEST_CASE("Transistors with an unknown model or bad parameters are skipped", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "NPN", "name": "Q1", "model": "2N3906", "x": 0, "y": 0, "rotation": 0},
           {"type": "NMOS", "name": "M1", "model": "Custom", "parameters": {"kp": 0}, "x": 0, "y": 0, "rotation": 0},
           {"type": "PMOS", "name": "M2", "model": "IRF9540N", "x": 0, "y": 0, "rotation": 0})",
        ""));

    REQUIRE(loaded.Elements.size() == 1);
    CHECK(loaded.Elements[0]->GetComponent().GetName() == "M2");
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.size() == 2);
}

TEST_CASE("Mirrored elements keep their mirroring, and only they carry the key", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::PNP, {0, 0}, GUI::Rotation::R180));
    elements.back()->GetComponent().SetName("Q1");
    elements.back()->SetMirrored(true);
    elements.push_back(GUI::CreateElement(Core::ComponentType::RESISTOR, {6, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("R1");

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find(R"("mirrored": true)") != std::string::npos);
    CHECK(saved.find(R"("mirrored": false)") == std::string::npos);
    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    CHECK(loaded.Elements[0]->IsMirrored());
    CHECK(loaded.Elements[0]->GetRotation() == GUI::Rotation::R180);
    CHECK_FALSE(loaded.Elements[1]->IsMirrored());
}

TEST_CASE("A mirrored flag that is not a boolean skips the element", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "Resistor", "name": "R1", "value": 10, "x": 0, "y": 0, "rotation": 0, "mirrored": "yes"},
           {"type": "Resistor", "name": "R2", "value": 10, "x": 0, "y": 4, "rotation": 0, "mirrored": false})",
        ""));
    REQUIRE(loaded.Elements.size() == 1);
    CHECK(loaded.Elements[0]->GetComponent().GetName() == "R2");
    CHECK(loaded.Warnings.size() == 1);
}

TEST_CASE("Simulation settings load back unchanged", "[schematic_file]") {
    GUI::SimulationSettings settings;
    settings.Selected = GUI::Analysis::DC_SWEEP;
    settings.Transient = {.StopTime = 50e-3, .TimeStep = 20e-6, .Seed = 42};
    settings.LiveSeconds = 25.0;
    settings.ACSweep = {.StartFrequency = 10.0, .StopFrequency = 100e3, .PointsPerDecade = 50};
    settings.SweptRange = {.Source = "V1", .Start = 5.0, .Stop = 0.0, .Step = -0.05};
    settings.SteppedRange = {.Source = "I1", .Start = 10e-6, .Stop = 50e-6, .Step = 10e-6};
    settings.StepSource = true;
    settings.NoiseRange = {.StartFrequency = 1.0, .StopFrequency = 20e3, .PointsPerDecade = 10};
    settings.NoiseSource = "Vin1";
    settings.NoiseOutput = GUI::GridPoint{12, -4};
    settings.TransferFunctionSource = "V2";
    settings.TransferFunctionOutput = GUI::GridPoint{6, 3};
    settings.SensitivityOutput = GUI::GridPoint{10, 14};
    settings.SensitivityType = GUI::SensitivityKind::AC;
    settings.ACSensitivitySource = "Vin1";
    settings.ACSensitivityRange = {.StartFrequency = 5.0, .StopFrequency = 2e6, .PointsPerDecade = 33};
    settings.PoleZeroSource = "Vin1";
    settings.PoleZeroOutput = GUI::GridPoint{8, 2};
    settings.TruthTableInputs = {"V1", "V3"};
    settings.ParameterStep =
        {.Enabled = true, .Part = "R2", .UsesList = true, .Start = 1e3, .Stop = 4e3, .Step = 1e3, .List = "1k, 2.2k"};
    settings.ParameterStep2 =
        {.Enabled = true, .Part = "R3", .UsesList = false, .Start = 100.0, .Stop = 300.0, .Step = 100.0, .List = ""};
    settings.MonteCarlo = {.Enabled = true,
                           .Runs = 250,
                           .Distribution = Core::ToleranceDistribution::UNIFORM,
                           .Sampling = Core::MonteCarloSampling::LATIN_HYPERCUBE,
                           .Seed = 4'000'000'000U};
    settings.Yield = {.Enabled = true, .Column = 2, .Min = 4.5, .Max = 5.5};
    settings.Solver = {.RelativeTolerance = 1e-4,
                       .CurrentToleranceAmperes = 1e-13,
                       .VoltageToleranceVolts = 1e-7,
                       .Method = Core::IntegrationMethod::GEAR,
                       .NominalTemperatureCelsius = 50.0};

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic({}, {}, settings, {}));
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings == settings);

    // Without an output point the key is left out and loads as none
    settings.NoiseOutput.reset();
    settings.TransferFunctionOutput.reset();
    settings.SensitivityOutput.reset();
    settings.PoleZeroOutput.reset();
    settings.Selected = GUI::Analysis::POLE_ZERO;
    const GUI::LoadedSchematic without_output = LoadOrFail(GUI::SaveSchematic({}, {}, settings, {}));
    CHECK(without_output.Settings == settings);
    CHECK(without_output.Settings.Selected == GUI::Analysis::POLE_ZERO);
}

TEST_CASE("Invalid noise settings fall back to their defaults with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("noise": {"start": 10.0, "stop": 1e3, "source": "V1", "output": [1.5, 2]}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Settings.NoiseSource.empty());
    CHECK_FALSE(loaded.Settings.NoiseOutput);
    CHECK(loaded.Settings.NoiseRange == GUI::SimulationSettings{}.NoiseRange);
}

TEST_CASE("Invalid transfer function settings fall back to their defaults with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("transfer_function": {"source": "V1", "output": "not a point"}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Settings.TransferFunctionSource.empty());
    CHECK_FALSE(loaded.Settings.TransferFunctionOutput);
}

TEST_CASE("Invalid sensitivity settings fall back to their defaults with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("sensitivity": {"output": [1.5, 2]}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK_FALSE(loaded.Settings.SensitivityOutput);
}

TEST_CASE("Invalid AC sensitivity settings fall back to their defaults with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("sensitivity": {"kind": "ac", "ac": {"start": -1.0, "stop": 1e3, "source": "V1"}}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Settings.SensitivityType == GUI::SensitivityKind::DC);
    CHECK(loaded.Settings.ACSensitivitySource.empty());
    CHECK(loaded.Settings.ACSensitivityRange == GUI::SimulationSettings{}.ACSensitivityRange);
}

TEST_CASE("An unknown sensitivity kind falls back to the DC one with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("sensitivity": {"kind": "sideways"}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Settings.SensitivityType == GUI::SensitivityKind::DC);
}

TEST_CASE("A file saved before the AC sensitivity loads the sensitivity as the DC one", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("analysis": "sensitivity", "sensitivity": {"output": [3, 4]}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings.SensitivityType == GUI::SensitivityKind::DC);
    CHECK(loaded.Settings.ACSensitivityRange == GUI::SimulationSettings{}.ACSensitivityRange);
}

TEST_CASE("Invalid pole-zero settings fall back to their defaults with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("pole_zero": {"source": 3, "output": [1, 2]}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Settings.PoleZeroSource.empty());
    CHECK_FALSE(loaded.Settings.PoleZeroOutput);
}

TEST_CASE("A file saved before the pole-zero analysis loads it as its defaults", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("analysis": "sensitivity", "sensitivity": {}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings.Selected == GUI::Analysis::SENSITIVITY);
    CHECK(loaded.Settings.PoleZeroSource.empty());
    CHECK_FALSE(loaded.Settings.PoleZeroOutput);
}

TEST_CASE("A file saved before the sensitivity analysis loads it as its defaults", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("analysis": "transfer_function", "transfer_function": {"source": "V1"}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings.Selected == GUI::Analysis::TRANSFER_FUNCTION);
    CHECK_FALSE(loaded.Settings.SensitivityOutput);
}

TEST_CASE("Invalid truth table settings fall back to their defaults with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("truth_table": {"inputs": ["V1", 3]}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Settings.TruthTableInputs.empty());
}

TEST_CASE("A file saved before the truth table analysis loads it with every logic input", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("analysis": "noise", "noise": {"source": "V1"}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    // No stored inputs means every logic input of the circuit
    CHECK(loaded.Settings.TruthTableInputs.empty());
}

TEST_CASE("Files saved before settings were stored load with the default settings", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document("", ""));
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings == GUI::SimulationSettings{});
}

TEST_CASE("A file saved before the transfer function analysis loads it as its defaults", "[schematic_file]") {
    // A file from before this analysis has no transfer_function key; its settings stay at the defaults
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("analysis": "noise", "noise": {"source": "V1"}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings.NoiseSource == "V1");
    CHECK(loaded.Settings.TransferFunctionSource.empty());
    CHECK_FALSE(loaded.Settings.TransferFunctionOutput);
}

TEST_CASE("Invalid settings of one analysis fall back to its defaults with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("transient": {"stop": -1.0, "step": 1e-6},)"
                             R"("ac_sweep": {"start": 10.0, "stop": 1e3, "points_per_decade": 5},)"
                             R"("dc_sweep": {"swept": {"source": "V1", "step": 0.0}}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 2);
    CHECK(loaded.Settings.Transient == Core::TransientSettings{});
    CHECK(loaded.Settings.ACSweep
          == Core::ACSweepSettings{.StartFrequency = 10.0, .StopFrequency = 1e3, .PointsPerDecade = 5});
    CHECK(loaded.Settings.SweptRange == Core::SweepRange{});
}

TEST_CASE("A live duration out of its range resets the transient settings with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("transient": {"stop": 1e-3, "step": 1e-6, "live_seconds": 600.0}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Settings.LiveSeconds == GUI::DEFAULT_LIVE_SECONDS);
    CHECK(loaded.Settings.Transient == Core::TransientSettings{});
}

TEST_CASE("An unknown selected analysis falls back to the transient with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("analysis": "bode_plotter", "ac_sweep": {"start": 10.0, "stop": 1e3}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Settings.Selected == GUI::Analysis::TRANSIENT);
    CHECK(loaded.Settings.ACSweep.StopFrequency == 1e3);
}

TEST_CASE("Controlled sources keep their gain and the current they follow", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::CCVS, {0, 0}, GUI::Rotation::R90));
    auto &ccvs = static_cast<Core::ControlledSource &>(elements.back()->GetComponent());
    ccvs.SetName("H1");
    ccvs.SetValue(-2.2e3);
    ccvs.SetControllingCurrent("Q1.C");
    elements.push_back(GUI::CreateElement(Core::ComponentType::VCCS, {6, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("G1");
    elements.push_back(GUI::CreateElement(Core::ComponentType::OP_AMP, {12, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);
    const auto &copy = static_cast<const Core::ControlledSource &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetType() == Core::ComponentType::CCVS);
    CHECK(copy.GetValue() == -2.2e3);
    CHECK(copy.GetControllingCurrent() == "Q1.C");
    CHECK(loaded.Elements[1]->GetComponent().GetType() == Core::ComponentType::VCCS);
    CHECK(loaded.Elements[2]->GetComponent().GetName() == "U1");
}

TEST_CASE("Op-amps keep their model, the bandwidth of an ideal one and custom specifications", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    for (int index = 0; index < 3; ++index) {
        elements.push_back(GUI::CreateElement(Core::ComponentType::OP_AMP, {index * 8, 0}, GUI::Rotation::R0));
        elements.back()->GetComponent().SetName(std::format("U{}", index + 1));
    }
    auto &ideal = static_cast<Core::OpAmp &>(elements[0]->GetComponent());
    ideal.SetIdealBandwidth(10e6);
    auto &ready = static_cast<Core::OpAmp &>(elements[1]->GetComponent());
    ready.SetModel(*Core::FindOpAmpModel(Core::ComponentType::OP_AMP, "uA741"));
    auto &custom = static_cast<Core::OpAmp &>(elements[2]->GetComponent());
    Core::OpAmpParameters parameters;
    parameters.SlewRate = 13.0;
    parameters.PositiveHeadroom = 0.05;
    parameters.InputStage = Core::OpAmpInputStage::JFET;
    parameters.InputOffsetVoltage = -2e-3;
    custom.SetCustomParameters(parameters);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);
    const auto &ideal_copy = static_cast<const Core::OpAmp &>(loaded.Elements[0]->GetComponent());
    CHECK(ideal_copy.IsIdeal());
    CHECK(ideal_copy.GetIdealBandwidth() == 10e6);
    CHECK(std::string_view(static_cast<const Core::OpAmp &>(loaded.Elements[1]->GetComponent()).GetModelName())
          == "uA741");
    const auto &custom_copy = static_cast<const Core::OpAmp &>(loaded.Elements[2]->GetComponent());
    CHECK(custom_copy.IsCustom());
    CHECK(custom_copy.GetParameters().SlewRate == 13.0);
    CHECK(custom_copy.GetParameters().PositiveHeadroom == 0.05);
    CHECK(custom_copy.GetParameters().InputStage == Core::OpAmpInputStage::JFET);
    CHECK(custom_copy.GetParameters().InputOffsetVoltage == -2e-3);
}

TEST_CASE("A custom op-amp saved before it had an input stage keeps the NPN pair, and an unknown one is refused",
          "[schematic_file]") {
    const auto load_with = [](const std::string_view parameters) {
        return LoadOrFail(std::format(R"({{"format": "imcsim-schematic", "version": 1, "wires": [],
            "elements": [{{"type": "OpAmp", "name": "U1", "x": 0, "y": 0, "rotation": 0, "model": "Custom",
            "parameters": {}}}]}})",
                                      parameters));
    };
    const GUI::LoadedSchematic old = load_with(R"({"slew_v_per_us": 2})");
    CHECK(old.Warnings.empty());
    REQUIRE(old.Elements.size() == 1);
    const auto &old_op_amp = static_cast<const Core::OpAmp &>(old.Elements[0]->GetComponent());
    CHECK(old_op_amp.GetParameters().InputStage == Core::OpAmpInputStage::NPN);
    CHECK(old_op_amp.GetParameters().InputOffsetVoltage == 0.0);

    const GUI::LoadedSchematic unknown = load_with(R"({"input": "CMOS"})");
    REQUIRE_FALSE(unknown.Warnings.empty());
    CHECK(unknown.Warnings.front().contains("input stage"));
}

TEST_CASE("Op-amps saved before they had models load as ideal", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(R"({"format": "imcsim-schematic", "version": 1, "wires": [],
        "elements": [{"type": "OpAmp", "name": "U1", "x": 0, "y": 0, "rotation": 0}]})");
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    CHECK(static_cast<const Core::OpAmp &>(loaded.Elements[0]->GetComponent()).IsIdeal());
}

TEST_CASE("The AC magnitude is saved apart from the amplitude, and older files take the amplitude",
          "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0));
    auto &source = static_cast<Core::VoltageSource &>(elements.back()->GetComponent());
    source.SetName("Vin1");
    source.SetSourceType(Core::VoltageSource::SourceType::AC);
    source.SetAC({.Amplitude = 10e-3, .Magnitude = 1.0});
    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::VoltageSource &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetAC().Amplitude == 10e-3);
    CHECK(copy.GetAC().Magnitude == 1.0);

    // Before the magnitude was apart, the AC sweep used the amplitude, so the results stay the same
    const GUI::LoadedSchematic older = LoadOrFail(R"({"format": "imcsim-schematic", "version": 1, "wires": [],
        "elements": [{"type": "VoltageSource", "name": "Vin1", "x": 0, "y": 0, "rotation": 0, "value": 0,
                      "source": "AC", "amplitude": 0.5, "frequency": 1000, "offset": 0}]})");
    REQUIRE(older.Elements.size() == 1);
    CHECK(static_cast<const Core::VoltageSource &>(older.Elements[0]->GetComponent()).GetAC().Magnitude == 0.5);
}

TEST_CASE("A net label keeps its name when saved and loaded", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::NET_LABEL, {6, 2}, GUI::Rotation::R90));
    static_cast<Core::NetLabel &>(elements.back()->GetComponent()).SetNet("Vout");
    elements.push_back(GUI::CreateElement(Core::ComponentType::NET_LABEL, {12, 2}, GUI::Rotation::R0));

    const std::string text = GUI::SaveSchematic(elements, {}, {}, {});
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    REQUIRE(loaded.Elements.size() == 2);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Elements[0]->GetComponent().GetType() == Core::ComponentType::NET_LABEL);
    CHECK(static_cast<const Core::NetLabel &>(loaded.Elements[0]->GetComponent()).GetNet() == "Vout");
    CHECK(loaded.Elements[0]->GetRotation() == GUI::Rotation::R90);
    // A label with no name yet is saved without the key and loads unnamed
    CHECK(static_cast<const Core::NetLabel &>(loaded.Elements[1]->GetComponent()).GetNet().empty());
    CHECK(text.find("\"name\"") == std::string::npos);
}

TEST_CASE("Two labels with one name both load, and an invalid net name skips the label", "[schematic_file]") {
    const std::string elements = R"({"type": "NetLabel", "x": 0, "y": 0, "rotation": 0, "net": "OUT"},)"
                                 R"({"type": "NetLabel", "x": 8, "y": 0, "rotation": 0, "net": "OUT"},)"
                                 R"({"type": "NetLabel", "x": 16, "y": 0, "rotation": 0, "net": "no good"})";
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(elements, ""));
    REQUIRE(loaded.Elements.size() == 2);
    CHECK(static_cast<const Core::NetLabel &>(loaded.Elements[1]->GetComponent()).GetNet() == "OUT");
    REQUIRE(loaded.Warnings.size() == 1);
    CHECK(loaded.Warnings[0].find("net name") != std::string::npos);
}

TEST_CASE("Subcircuit pin markers round-trip and reject invalid identifiers", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    for (const auto &[point, rotation, name] : {std::tuple{GUI::GridPoint{0, 0}, GUI::Rotation::R0, "IN"},
                                                std::tuple{GUI::GridPoint{8, 0}, GUI::Rotation::R180, "OUT"}}) {
        elements.push_back(GUI::CreateElement(Core::ComponentType::PIN, point, rotation));
        static_cast<Core::NetLabel &>(elements.back()->GetComponent()).SetNet(name);
    }
    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    REQUIRE(loaded.Elements.size() == 2);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Elements[0]->GetComponent().GetType() == Core::ComponentType::PIN);
    CHECK(loaded.Elements[1]->GetComponent().GetType() == Core::ComponentType::PIN);
    // The rotation is what decides the edge of the block, so it has to come back
    CHECK(loaded.Elements[1]->GetRotation() == GUI::Rotation::R180);
    CHECK(static_cast<const Core::NetLabel &>(loaded.Elements[1]->GetComponent()).GetNet() == "OUT");

    const GUI::LoadedSchematic invalid =
        LoadOrFail(Document(R"({"type":"Pin","x":0,"y":0,"rotation":0,"net":"not-valid"})", ""));
    CHECK(invalid.Elements.empty());
    REQUIRE(invalid.Warnings.size() == 1);
    CHECK(invalid.Warnings[0].contains("pin name"));
}

TEST_CASE("Physical bus wires, vector net labels, and bus taps round-trip through schematic JSON", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::NET_LABEL, {0, 0}, GUI::Rotation::R0));
    static_cast<Core::NetLabel &>(elements.back()->GetComponent()).SetNet("Q[0..7]");
    elements.push_back(GUI::CreateElement(Core::ComponentType::NET_LABEL, {2, 2}, GUI::Rotation::R0));
    static_cast<Core::NetLabel &>(elements.back()->GetComponent()).SetNet("Q[0]");
    elements.push_back(GUI::CreateElement(Core::ComponentType::BUS_TAP, {4, 0}, GUI::Rotation::R0));
    static_cast<Core::BusTap &>(elements.back()->GetComponent()).SetMember("3");
    elements.push_back(GUI::CreateElement(Core::ComponentType::BUS_TAP, {8, 0}, GUI::Rotation::R90));
    static_cast<Core::BusTap &>(elements.back()->GetComponent()).SetMember("Q[0..3]");

    const std::vector<GUI::UIWire> wires = {
        GUI::UIWire({0, 0}, {12, 0}, GUI::WireKind::BUS),
        GUI::UIWire({1, 2}, {2, 2}, GUI::WireKind::SIGNAL),
    };
    const std::string text = GUI::SaveSchematic(elements, wires, {}, {});
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Wires.size() == 2);
    CHECK(loaded.Wires[0].IsBus());
    CHECK_FALSE(loaded.Wires[1].IsBus());
    REQUIRE(loaded.Elements.size() == 4);
    CHECK(static_cast<const Core::NetLabel &>(loaded.Elements[0]->GetComponent()).GetNet() == "Q[0..7]");
    CHECK(static_cast<const Core::NetLabel &>(loaded.Elements[1]->GetComponent()).GetNet() == "Q[0]");
    CHECK(static_cast<const Core::BusTap &>(loaded.Elements[2]->GetComponent()).GetMember() == "3");
    CHECK(static_cast<const Core::BusTap &>(loaded.Elements[3]->GetComponent()).GetMember() == "Q[0..3]");
    CHECK(loaded.Elements[3]->GetRotation() == GUI::Rotation::R90);
}

TEST_CASE("A potentiometer keeps its value and wiper", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::POTENTIOMETER, {4, 6}, GUI::Rotation::R90));
    auto &pot = static_cast<Core::Potentiometer &>(elements.back()->GetComponent());
    pot.SetName("RV1");
    pot.SetValue(47e3);
    pot.SetWiper(0.3);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    CHECK(loaded.Elements[0]->GetRotation() == GUI::Rotation::R90);
    const auto &copy = static_cast<const Core::Potentiometer &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetName() == "RV1");
    CHECK(copy.GetValue() == 47e3);
    CHECK(copy.GetWiper() == 0.3);
}

TEST_CASE("A potentiometer saved without a wiper has it in the middle, and a wiper off the track is skipped",
          "[schematic_file]") {
    const std::string without_wiper =
        R"({"type": "Potentiometer", "x": 1, "y": 1, "rotation": 0, "name": "RV1", "value": 1000.0})";
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(without_wiper, ""));
    REQUIRE(loaded.Elements.size() == 1);
    CHECK(static_cast<const Core::Potentiometer &>(loaded.Elements[0]->GetComponent()).GetWiper() == 0.5);

    const std::string off_track =
        R"({"type": "Potentiometer", "x": 1, "y": 1, "rotation": 0, "name": "RV1", "value": 1000.0, "wiper": 1.5})";
    const GUI::LoadedSchematic skipped = LoadOrFail(Document(off_track, ""));
    CHECK(skipped.Elements.empty());
    CHECK(skipped.Warnings.size() == 1);
}

TEST_CASE("A switch and a push button keep their state, and load open when the file does not say", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::SWITCH, {2, 2}, GUI::Rotation::R0));
    static_cast<Core::Switch &>(elements.back()->GetComponent()).SetName("SW1");
    static_cast<Core::Switch &>(elements.back()->GetComponent()).SetClosed(true);
    elements.push_back(GUI::CreateElement(Core::ComponentType::PUSH_BUTTON, {8, 2}, GUI::Rotation::R90));
    static_cast<Core::Switch &>(elements.back()->GetComponent()).SetName("PB1");

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    CHECK(static_cast<const Core::Switch &>(loaded.Elements[0]->GetComponent()).IsClosed());
    CHECK_FALSE(static_cast<const Core::Switch &>(loaded.Elements[1]->GetComponent()).IsClosed());
    CHECK(loaded.Elements[1]->GetComponent().GetType() == Core::ComponentType::PUSH_BUTTON);

    const std::string without_state = R"({"type": "Switch", "x": 1, "y": 1, "rotation": 0, "name": "SW1"})";
    const GUI::LoadedSchematic plain = LoadOrFail(Document(without_state, ""));
    REQUIRE(plain.Elements.size() == 1);
    CHECK_FALSE(static_cast<const Core::Switch &>(plain.Elements[0]->GetComponent()).IsClosed());

    const std::string bad_state = R"({"type": "Switch", "x": 1, "y": 1, "rotation": 0, "name": "SW1", "closed": 3})";
    const GUI::LoadedSchematic skipped = LoadOrFail(Document(bad_state, ""));
    CHECK(skipped.Elements.empty());
    CHECK(skipped.Warnings.size() == 1);
}

TEST_CASE("A capacitor and an inductor keep their initial condition, and load without one", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::CAPACITOR, {2, 4}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("C1");
    elements.back()->GetComponent().SetInitialCondition(5.0);
    elements.push_back(GUI::CreateElement(Core::ComponentType::INDUCTOR, {6, 4}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("L1");
    elements.back()->GetComponent().SetInitialCondition(2e-3);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    CHECK(loaded.Elements[0]->GetComponent().GetInitialCondition() == 5.0);
    CHECK(loaded.Elements[1]->GetComponent().GetInitialCondition() == 2e-3);

    // A file saved before initial conditions had no key, so the part has none
    const std::string old_file = R"({"type": "Capacitor", "x": 1, "y": 1, "rotation": 0, "name": "C1", "value": 1e-6})";
    const GUI::LoadedSchematic plain = LoadOrFail(Document(old_file, ""));
    REQUIRE(plain.Elements.size() == 1);
    CHECK_FALSE(plain.Elements[0]->GetComponent().HasInitialCondition());

    const std::string bad_ic =
        R"({"type": "Capacitor", "x": 1, "y": 1, "rotation": 0, "name": "C1", "value": 1e-6, "ic": "high"})";
    const GUI::LoadedSchematic skipped = LoadOrFail(Document(bad_ic, ""));
    CHECK(skipped.Elements.empty());
    CHECK(skipped.Warnings.size() == 1);
}

TEST_CASE("A part keeps its tolerance, and loads without one", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::RESISTOR, {2, 4}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("R1");
    elements.back()->GetComponent().SetTolerance(5.0);
    elements.back()->GetComponent().SetMatchGroup("lot");
    elements.push_back(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {6, 4}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("Vin1");
    elements.back()->GetComponent().SetTolerance(2.5);
    elements.push_back(GUI::CreateElement(Core::ComponentType::CAPACITOR, {9, 4}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("C1");

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    const std::string first_warning = loaded.Warnings.empty() ? std::string() : loaded.Warnings.front();
    INFO(first_warning);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);
    CHECK(loaded.Elements[0]->GetComponent().GetTolerance() == 5.0);
    CHECK(loaded.Elements[0]->GetComponent().GetMatchGroup() == "lot");
    CHECK(loaded.Elements[1]->GetComponent().GetTolerance() == 2.5);
    CHECK(loaded.Elements[1]->GetComponent().GetMatchGroup().empty());
    CHECK_FALSE(loaded.Elements[2]->GetComponent().HasTolerance());
    // A part without one writes no key, so files of circuits without tolerances stay as they were
    CHECK(saved.find("\"tolerance\"") != std::string::npos);
    CHECK(GUI::SaveSchematic({}, {}, {}, {}).find("tolerance") == std::string::npos);

    const std::string bad_tolerance =
        R"({"type": "Resistor", "x": 1, "y": 1, "rotation": 0, "name": "R1", "value": 1e3, "tolerance": 0})";
    CHECK(LoadOrFail(Document(bad_tolerance, "")).Elements.empty());
    const std::string too_large =
        R"({"type": "Resistor", "x": 1, "y": 1, "rotation": 0, "name": "R1", "value": 1e3, "tolerance": 100})";
    CHECK(LoadOrFail(Document(too_large, "")).Warnings.size() == 1);
}

TEST_CASE("A match group that is not text is reset with a warning", "[schematic_file]") {
    const std::string bad_group =
        R"({"type": "Resistor", "x": 1, "y": 1, "rotation": 0, "name": "R1", "value": 1e3, "match_group": 7})";
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(bad_group, ""));
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Elements.empty());
}

TEST_CASE("Invalid Monte Carlo settings fall back to their defaults with a warning", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("monte_carlo": {"enabled": true, "runs": 5000, "seed": 7}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Settings.MonteCarlo == Core::MonteCarloSettings{});

    const std::string unknown = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                                R"("monte_carlo": {"distribution": "triangular"}}})";
    CHECK(LoadOrFail(unknown).Warnings.size() == 1);

    // A file saved before Monte Carlo has no key and keeps it off
    const std::string old_file = R"({"format": "imcsim-schematic", "version": 1, "simulation": {}})";
    CHECK_FALSE(LoadOrFail(old_file).Settings.MonteCarlo.Enabled);
}

TEST_CASE("A voltage-controlled switch keeps its parameters, and loads with the defaults when it has none",
          "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::V_SWITCH, {3, 3}, GUI::Rotation::R270));
    auto &controlled = static_cast<Core::VoltageControlledSwitch &>(elements.back()->GetComponent());
    controlled.SetName("S1");
    controlled.SetParameters({.Threshold = 1.8, .Hysteresis = 0.3, .OnResistance = 2.0, .OffResistance = 1e7});

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::VoltageControlledSwitch &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetParameters().Threshold == 1.8);
    CHECK(copy.GetParameters().Hysteresis == 0.3);
    CHECK(copy.GetParameters().OnResistance == 2.0);
    CHECK(copy.GetParameters().OffResistance == 1e7);

    const std::string plain = R"({"type": "VSwitch", "x": 1, "y": 1, "rotation": 0, "name": "S1"})";
    const GUI::LoadedSchematic defaults = LoadOrFail(Document(plain, ""));
    REQUIRE(defaults.Elements.size() == 1);
    CHECK(static_cast<const Core::VoltageControlledSwitch &>(defaults.Elements[0]->GetComponent())
              .GetParameters()
              .Threshold
          == 2.5);

    const std::string backwards =
        R"({"type": "VSwitch", "x": 1, "y": 1, "rotation": 0, "name": "S1", "parameters": {"on_resistance": 5.0, "off_resistance": 1.0}})";
    const GUI::LoadedSchematic skipped = LoadOrFail(Document(backwards, ""));
    CHECK(skipped.Elements.empty());
    CHECK(skipped.Warnings.size() == 1);
}

TEST_CASE("A relay keeps its coil and contact figures", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::RELAY, {6, 6}, GUI::Rotation::R0));
    auto &relay = static_cast<Core::Relay &>(elements.back()->GetComponent());
    relay.SetName("K1");
    relay.SetParameters({.CoilResistance = 400.0,
                         .CoilInductance = 0.2,
                         .PullInVoltage = 9.0,
                         .DropOutVoltage = 1.5,
                         .ContactResistance = 0.1});

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::Relay &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetName() == "K1");
    CHECK(copy.GetParameters().CoilResistance == 400.0);
    CHECK(copy.GetParameters().CoilInductance == 0.2);
    CHECK(copy.GetParameters().PullInVoltage == 9.0);
    CHECK(copy.GetParameters().DropOutVoltage == 1.5);
    CHECK(copy.GetParameters().ContactResistance == 0.1);

    // A pull-in voltage that is not above the drop-out one cannot be a relay
    const std::string inverted =
        R"({"type": "Relay", "x": 1, "y": 1, "rotation": 0, "name": "K1", "parameters": {"pull_in": 1.0, "drop_out": 2.0}})";
    const GUI::LoadedSchematic skipped = LoadOrFail(Document(inverted, ""));
    CHECK(skipped.Elements.empty());
    CHECK(skipped.Warnings.size() == 1);
}

TEST_CASE("A TRIAC keeps its ratings, and a file without them leaves them unchecked", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::TRIAC, {6, 6}, GUI::Rotation::R0));
    auto &triac = static_cast<Core::Thyristor &>(elements.back()->GetComponent());
    triac.SetName("TR1");
    triac.SetParameters(
        {.MaxRepetitivePeakVoltage = 600.0, .MaxOnStateCurrent = 8.0, .MaxSurgeCurrent = 80.0, .MaxI2t = 32.0});

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::Thyristor &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetParameters() == triac.GetParameters());

    // Files written before the ratings existed load with none set
    const GUI::LoadedSchematic older = LoadOrFail(Document(
        R"({"type": "Triac", "x": 1, "y": 1, "rotation": 0, "name": "TR1", "parameters": {"holding_current": 0.01}})",
        ""));
    REQUIRE(older.Elements.size() == 1);
    const auto &old_part = static_cast<const Core::Thyristor &>(older.Elements[0]->GetComponent());
    CHECK(old_part.GetParameters().HoldingCurrent == 0.01);
    CHECK(old_part.GetParameters().MaxRepetitivePeakVoltage == 0.0);
    CHECK(old_part.GetParameters().MaxI2t == 0.0);
}

TEST_CASE("A thyristor keeps the temperature coefficient of its holding current, and a file without one has none",
          "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::THYRISTOR, {6, 6}, GUI::Rotation::R0));
    auto &scr = static_cast<Core::Thyristor &>(elements.back()->GetComponent());
    scr.SetName("SCR1");
    scr.SetParameters({.HoldingCurrentTemperatureCoefficient = -7e-3});

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::Thyristor &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetParameters().HoldingCurrentTemperatureCoefficient == -7e-3);

    // Files written before the coefficient existed load with a holding current that ignores the temperature
    const GUI::LoadedSchematic older = LoadOrFail(Document(
        R"({"type": "Thyristor", "x": 1, "y": 1, "rotation": 0, "name": "SCR1", "parameters": {"holding_current": 0.01}})",
        ""));
    REQUIRE(older.Elements.size() == 1);
    CHECK(static_cast<const Core::Thyristor &>(older.Elements[0]->GetComponent())
              .GetParameters()
              .HoldingCurrentTemperatureCoefficient
          == 0.0);
}

TEST_CASE("A GTO keeps its type and its gate turn-off current, and an SCR saved without one has none",
          "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::GTO, {6, 6}, GUI::Rotation::R0));
    auto &gto = static_cast<Core::Thyristor &>(elements.back()->GetComponent());
    gto.SetName("GTO1");
    gto.SetParameters({.GateResistance = 2.0, .GateTurnOffCurrent = 4.5});
    elements.push_back(GUI::CreateElement(Core::ComponentType::THYRISTOR, {12, 6}, GUI::Rotation::R0));
    static_cast<Core::Thyristor &>(elements.back()->GetComponent()).SetName("SCR1");

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    const auto &copy = static_cast<const Core::Thyristor &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetType() == Core::ComponentType::GTO);
    CHECK(copy.GetName() == "GTO1");
    CHECK(copy.GetParameters() == gto.GetParameters());
    CHECK(copy.GetParameters().GateTurnOffCurrent == 4.5);
    const auto &scr = static_cast<const Core::Thyristor &>(loaded.Elements[1]->GetComponent());
    CHECK(scr.GetType() == Core::ComponentType::THYRISTOR);
    CHECK(scr.GetParameters().GateTurnOffCurrent == 0.0);

    // A file that gives an SCR a turn-off current is read, and the part keeps none
    const GUI::LoadedSchematic stray = LoadOrFail(Document(
        R"({"type": "Thyristor", "x": 1, "y": 1, "rotation": 0, "name": "SCR1", "parameters": {"gate_turn_off_current": 2.0}})",
        ""));
    REQUIRE(stray.Elements.size() == 1);
    CHECK(static_cast<const Core::Thyristor &>(stray.Elements[0]->GetComponent()).GetParameters().GateTurnOffCurrent
          == 0.0);
}

TEST_CASE("A transformer keeps its primary inductance and its figures", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::TRANSFORMER, {5, 5}, GUI::Rotation::R180));
    auto &transformer = static_cast<Core::Transformer &>(elements.back()->GetComponent());
    transformer.SetName("T1");
    transformer.SetValue(0.5);
    transformer.SetParameters({.TurnsRatio = 4.0, .Coupling = 0.95, .WindingResistance = 2.0});

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    const auto &copy = static_cast<const Core::Transformer &>(loaded.Elements[0]->GetComponent());
    CHECK(copy.GetValue() == 0.5);
    CHECK(copy.GetParameters().TurnsRatio == 4.0);
    CHECK(copy.GetParameters().Coupling == 0.95);
    CHECK(copy.GetParameters().WindingResistance == 2.0);

    // A coupling of 1 is not allowed
    const std::string perfect =
        R"({"type": "Transformer", "x": 1, "y": 1, "rotation": 0, "name": "T1", "value": 0.1, "parameters": {"coupling": 1.0}})";
    const GUI::LoadedSchematic skipped = LoadOrFail(Document(perfect, ""));
    CHECK(skipped.Elements.empty());
    CHECK(skipped.Warnings.size() == 1);
}

TEST_CASE("Gates and flip-flops keep their logic family", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::NAND, {4, 4}, GUI::Rotation::R90));
    auto &gate = static_cast<Core::LogicPart &>(elements.back()->GetComponent());
    gate.SetName("U1");
    gate.SetParameters({.LogicLevel = 3.3, .PropagationDelay = 2e-9});
    elements.push_back(GUI::CreateElement(Core::ComponentType::JK_FLIP_FLOP, {12, 4}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U2");
    elements.push_back(GUI::CreateElement(Core::ComponentType::TRI_STATE_BUFFER, {20, 4}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U3");

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);
    const auto &nand = static_cast<const Core::LogicPart &>(loaded.Elements[0]->GetComponent());
    CHECK(nand.GetType() == Core::ComponentType::NAND);
    CHECK(nand.GetName() == "U1");
    CHECK(nand.GetParameters().LogicLevel == 3.3);
    CHECK(nand.GetParameters().PropagationDelay == 2e-9);
    CHECK(nand.GetParameters().OutputMode == Core::LogicOutputMode::PUSH_PULL);
    const auto &flip_flop = static_cast<const Core::LogicPart &>(loaded.Elements[1]->GetComponent());
    CHECK(flip_flop.GetType() == Core::ComponentType::JK_FLIP_FLOP);
    // Left out of the file, the figures are those a new part starts with
    CHECK(flip_flop.GetParameters().LogicLevel == 5.0);
    const auto &tristate = static_cast<const Core::LogicPart &>(loaded.Elements[2]->GetComponent());
    CHECK(tristate.GetType() == Core::ComponentType::TRI_STATE_BUFFER);
    CHECK(tristate.GetName() == "U3");

    const std::string no_level =
        R"({"type": "And", "x": 1, "y": 1, "rotation": 0, "name": "U1", "parameters": {"logic_level": 0.0}})";
    const GUI::LoadedSchematic skipped = LoadOrFail(Document(no_level, ""));
    CHECK(skipped.Elements.empty());
    CHECK(skipped.Warnings.size() == 1);
}

TEST_CASE("Logic parts keep an open-drain output mode and omit the push-pull default", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::NOT, {4, 4}, GUI::Rotation::R0));
    auto &gate = static_cast<Core::LogicPart &>(elements.back()->GetComponent());
    gate.SetName("U1");
    gate.SetParameters({.LogicLevel = 5.0, .PropagationDelay = 10e-9, .OutputMode = Core::LogicOutputMode::OPEN_DRAIN});

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.contains("\"output_mode\": \"open_drain\""));
    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    REQUIRE(loaded.Elements.size() == 1);
    const auto &reloaded = static_cast<const Core::LogicPart &>(loaded.Elements[0]->GetComponent());
    CHECK(reloaded.GetParameters().OutputMode == Core::LogicOutputMode::OPEN_DRAIN);

    for (const char *bad : {"123", "\"totem_pole\""}) {
        const std::string element =
            std::string(R"({"type": "Not", "x": 1, "y": 1, "rotation": 0, "name": "U1", "output_mode": )") + bad + "}";
        const GUI::LoadedSchematic invalid = LoadOrFail(Document(element, ""));
        CHECK(invalid.Elements.empty());
        CHECK(invalid.Warnings.size() == 1);
    }
}

TEST_CASE("A gate keeps its number of inputs, and a file without one has two", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::XOR, {4, 4}, GUI::Rotation::R0));
    static_cast<Core::LogicPart &>(elements.back()->GetComponent()).SetInputCount(5);
    elements.back()->GetComponent().SetName("U1");
    elements.push_back(GUI::CreateElement(Core::ComponentType::NOT, {12, 4}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U2");

    const std::string text = GUI::SaveSchematic(elements, {}, {}, {});
    // Only a gate that takes several inputs writes the count, so the inverter's single input is not written
    CHECK(text.contains("\"inputs\": 5"));
    CHECK_FALSE(text.contains("\"inputs\": 1"));
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    const auto &xor_gate = static_cast<const Core::LogicPart &>(loaded.Elements[0]->GetComponent());
    CHECK(xor_gate.GetInputCount() == 5);
    CHECK(loaded.Elements[0]->GetTerminals().size() == 6);
    CHECK(static_cast<const Core::LogicPart &>(loaded.Elements[1]->GetComponent()).GetInputCount() == 1);

    const std::string without_count = R"({"type": "And", "x": 1, "y": 1, "rotation": 0, "name": "U1"})";
    const GUI::LoadedSchematic old_file = LoadOrFail(Document(without_count, ""));
    REQUIRE(old_file.Elements.size() == 1);
    CHECK(static_cast<const Core::LogicPart &>(old_file.Elements[0]->GetComponent()).GetInputCount() == 2);

    for (const char *bad : {"1", "9", "2.5", "\"three\""}) {
        const std::string element =
            std::string(R"({"type": "And", "x": 1, "y": 1, "rotation": 0, "name": "U1", "inputs": )") + bad + "}";
        const GUI::LoadedSchematic skipped = LoadOrFail(Document(element, ""));
        INFO(bad);
        CHECK(skipped.Elements.empty());
        CHECK(skipped.Warnings.size() == 1);
    }
}

TEST_CASE("A clock keeps its figures and a logic input its state", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::CLOCK, {4, 4}, GUI::Rotation::R90));
    auto &clock = static_cast<Core::Clock &>(elements.back()->GetComponent());
    clock.SetName("V1");
    clock.SetParameters({.Frequency = 2e3, .DutyCycle = 0.25, .LogicLevel = 3.3, .StartDelay = 1e-3});
    elements.push_back(GUI::CreateElement(Core::ComponentType::LOGIC_INPUT, {12, 4}, GUI::Rotation::R0));
    auto &input = static_cast<Core::LogicInput &>(elements.back()->GetComponent());
    input.SetName("V2");
    input.SetParameters({.LogicLevel = 3.3});
    input.SetHigh(true);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    const auto &clock_copy = static_cast<const Core::Clock &>(loaded.Elements[0]->GetComponent());
    CHECK(clock_copy.GetType() == Core::ComponentType::CLOCK);
    CHECK(clock_copy.GetName() == "V1");
    CHECK(clock_copy.GetParameters().Frequency == 2e3);
    CHECK(clock_copy.GetParameters().DutyCycle == 0.25);
    CHECK(clock_copy.GetParameters().LogicLevel == 3.3);
    CHECK(clock_copy.GetParameters().StartDelay == 1e-3);
    const auto &input_copy = static_cast<const Core::LogicInput &>(loaded.Elements[1]->GetComponent());
    CHECK(input_copy.GetType() == Core::ComponentType::LOGIC_INPUT);
    CHECK(input_copy.GetParameters().LogicLevel == 3.3);
    CHECK(input_copy.IsHigh());
}

TEST_CASE("A clock and a logic input load with their defaults when the file leaves them out", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "Clock", "name": "V1", "x": 0, "y": 0, "rotation": 0},
           {"type": "Clock", "name": "V2", "x": 4, "y": 0, "rotation": 0, "parameters": {"frequency": 0}},
           {"type": "LogicInput", "name": "V3", "x": 8, "y": 0, "rotation": 0})",
        ""));
    REQUIRE(loaded.Elements.size() == 2);
    const auto &clock = static_cast<const Core::Clock &>(loaded.Elements[0]->GetComponent());
    CHECK(clock.GetParameters().Frequency == 1e3);
    CHECK(clock.GetParameters().DutyCycle == 0.5);
    CHECK(clock.GetParameters().LogicLevel == 5.0);
    CHECK(clock.GetParameters().StartDelay == 0.0);
    // A logic input saved without a state stays low
    CHECK_FALSE(static_cast<const Core::LogicInput &>(loaded.Elements[1]->GetComponent()).IsHigh());
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.size() == 1);
    // A file from before these parts existed still loads, with no warnings
    const GUI::LoadedSchematic old =
        LoadOrFail(Document(R"({"type": "Resistor", "name": "R1", "value": 10, "x": 0, "y": 0, "rotation": 0})", ""));
    CHECK(old.Warnings.empty());
    CHECK(old.Elements.size() == 1);
}

TEST_CASE("A noise and a random source load back with every parameter", "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0));
    auto &noisy = static_cast<Core::VoltageSource &>(elements.back()->GetComponent());
    noisy.SetName("Vin1");
    noisy.SetNoise({.Offset = 1.5,
                    .WhiteAmplitude = 2e-3,
                    .TimeStep = 5e-6,
                    .FlickerExponent = 1.2,
                    .FlickerAmplitude = 3e-3,
                    .TelegraphAmplitude = 4e-3,
                    .CaptureTime = 2e-3,
                    .EmissionTime = 6e-3});
    noisy.SetSourceType(Core::VoltageSource::SourceType::NOISE);
    elements.push_back(GUI::CreateElement(Core::ComponentType::CURRENT_SOURCE, {6, 0}, GUI::Rotation::R0));
    auto &random = static_cast<Core::CurrentSource &>(elements.back()->GetComponent());
    random.SetName("Iin1");
    random.SetRandom({.Distribution = Core::RandomDistribution::POISSON,
                      .TimeStep = 20e-6,
                      .Delay = 1e-3,
                      .First = 4.0,
                      .Second = 0.5});
    random.SetSourceType(Core::CurrentSource::SourceType::RANDOM);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    const auto &noisy_copy = static_cast<const Core::VoltageSource &>(loaded.Elements[0]->GetComponent());
    CHECK(noisy_copy.GetSourceType() == Core::Source::SourceType::NOISE);
    CHECK(noisy_copy.GetNoise().Offset == 1.5);
    CHECK(noisy_copy.GetNoise().WhiteAmplitude == 2e-3);
    CHECK(noisy_copy.GetNoise().TimeStep == 5e-6);
    CHECK(noisy_copy.GetNoise().FlickerExponent == 1.2);
    CHECK(noisy_copy.GetNoise().FlickerAmplitude == 3e-3);
    CHECK(noisy_copy.GetNoise().TelegraphAmplitude == 4e-3);
    CHECK(noisy_copy.GetNoise().CaptureTime == 2e-3);
    CHECK(noisy_copy.GetNoise().EmissionTime == 6e-3);
    const auto &random_copy = static_cast<const Core::CurrentSource &>(loaded.Elements[1]->GetComponent());
    CHECK(random_copy.GetSourceType() == Core::Source::SourceType::RANDOM);
    CHECK(random_copy.GetRandom().Distribution == Core::RandomDistribution::POISSON);
    CHECK(random_copy.GetRandom().TimeStep == 20e-6);
    CHECK(random_copy.GetRandom().Delay == 1e-3);
    CHECK(random_copy.GetRandom().First == 4.0);
    CHECK(random_copy.GetRandom().Second == 0.5);
}

TEST_CASE("A source from an older file keeps the default noise and random values", "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "VoltageSource", "name": "Vin1", "x": 0, "y": 0, "rotation": 0, "value": 3, "source": "AC"})",
        ""));
    REQUIRE(loaded.Elements.size() == 1);
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.empty());
    const auto &source = static_cast<const Core::VoltageSource &>(loaded.Elements[0]->GetComponent());
    CHECK(source.GetNoise().WhiteAmplitude == Core::VoltageSource().GetNoise().WhiteAmplitude);
    CHECK(source.GetRandom().Distribution == Core::RandomDistribution::GAUSSIAN);
}

TEST_CASE("A noise with a negative step or a random source with an unknown distribution is skipped",
          "[schematic_file]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "VoltageSource", "name": "Vin1", "x": 0, "y": 0, "rotation": 0, "value": 1, "source": "Noise",
            "noise": {"white": 1e-3, "step": -1e-5}},
           {"type": "VoltageSource", "name": "Vin2", "x": 0, "y": 0, "rotation": 0, "value": 1, "source": "Random",
            "random": {"distribution": "Laplace"}},
           {"type": "VoltageSource", "name": "Vin3", "x": 0, "y": 0, "rotation": 0, "value": 1, "source": "Random",
            "random": {"distribution": "Exponential", "step": 1e-5, "first": 2}})",
        ""));
    REQUIRE(loaded.Elements.size() == 1);
    CHECK(loaded.Elements[0]->GetComponent().GetName() == "Vin3");
    CAPTURE(loaded.Warnings);
    CHECK(loaded.Warnings.size() == 2);
}

TEST_CASE("The seed is optional in a file and never negative", "[schematic_file]") {
    // Files saved before the seed existed have none, which means random each run
    const GUI::LoadedSchematic without_seed =
        LoadOrFail(R"({"format": "imcsim-schematic", "version": 1, "elements": [], "wires": [],
                       "simulation": {"transient": {"stop": 0.01, "step": 1e-5}}})");
    CHECK(without_seed.Warnings.empty());
    CHECK(without_seed.Settings.Transient.Seed == 0);

    const GUI::LoadedSchematic negative =
        LoadOrFail(R"({"format": "imcsim-schematic", "version": 1, "elements": [], "wires": [],
                       "simulation": {"transient": {"stop": 0.01, "step": 1e-5, "seed": -3}}})");
    CHECK(negative.Warnings.size() == 1);
    CHECK(negative.Settings.Transient.Seed == 0);
}

TEST_CASE("A pin marker that is an S-parameter port saves its number and reference, and one that is not saves nothing",
          "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::PIN, {0, 0}, GUI::Rotation::R0));
    elements.push_back(GUI::CreateElement(Core::ComponentType::PIN, {8, 0}, GUI::Rotation::R180));
    static_cast<Core::SubcircuitPinMarker &>(elements[0]->GetComponent())
        .SetPort({.IsPort = true, .Number = 2, .ReferenceOhms = 75.0});

    const std::string text = GUI::SaveSchematic(elements, {}, {}, {});
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    const Core::PortSettings &port =
        static_cast<const Core::SubcircuitPinMarker &>(loaded.Elements[0]->GetComponent()).GetPort();
    CHECK(port == Core::PortSettings{.IsPort = true, .Number = 2, .ReferenceOhms = 75.0});
    CHECK_FALSE(static_cast<const Core::SubcircuitPinMarker &>(loaded.Elements[1]->GetComponent()).GetPort().IsPort);
    // Only the port has the key, so the files of markers that are not ports stay as they were
    CHECK(text.find("\"port\"") == text.rfind("\"port\""));
}

TEST_CASE("A port without a positive number and a positive impedance leaves the marker out, with a warning",
          "[schematic_file]") {
    for (const char *port : {R"("port": {"number": 0, "z0": 50})",
                             R"("port": {"number": 1, "z0": 0})",
                             R"("port": {"number": 1})",
                             R"("port": 3)"}) {
        const GUI::LoadedSchematic loaded =
            LoadOrFail(Document(std::string(R"({"type":"Pin","x":0,"y":0,"rotation":0,"net":"IN",)") + port + "}", ""));
        CHECK(loaded.Elements.empty());
        REQUIRE(loaded.Warnings.size() == 1);
        CHECK(loaded.Warnings[0].contains("S-parameter port"));
    }
}

TEST_CASE("The S-parameter settings load back unchanged", "[schematic_file]") {
    GUI::SimulationSettings settings;
    settings.SParameters = {.StartFrequency = 2e6,
                            .StopFrequency = 3e9,
                            .IsLogarithmic = false,
                            .PointsPerDecade = 7,
                            .LinearPoints = 55};
    settings.Selected = GUI::Analysis::S_PARAMETERS;
    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic({}, {}, settings, {}));
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings == settings);
    CHECK(loaded.Settings.Selected == GUI::Analysis::S_PARAMETERS);
}

TEST_CASE("Invalid S-parameter settings fall back to their defaults with a warning", "[schematic_file]") {
    for (const char *settings : {R"({"start": -1, "stop": 1e9})",
                                 R"({"points_per_decade": 0})",
                                 R"({"linear_points": 1})",
                                 R"({"logarithmic": "yes"})"}) {
        const std::string text = std::string(R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                                             R"("s_parameters": )")
                               + settings + "}}";
        const GUI::LoadedSchematic loaded = LoadOrFail(text);
        CHECK(loaded.Warnings.size() == 1);
        CHECK(loaded.Settings.SParameters == Core::SParameterSettings{});
    }
}

TEST_CASE("A linear S-parameter sweep of two points loads, as Nodalys runs it and ngspice says it cannot",
          "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("s_parameters": {"logarithmic": false, "linear_points": 2}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings.SParameters.LinearPoints == 2);
    CHECK_FALSE(loaded.Settings.SParameters.IsLogarithmic);
}

TEST_CASE("A file saved before the S-parameter analysis loads it as its defaults", "[schematic_file]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("analysis": "pole_zero", "pole_zero": {}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings.Selected == GUI::Analysis::POLE_ZERO);
    CHECK(loaded.Settings.SParameters == Core::SParameterSettings{});
    CHECK(loaded.Settings.HarmonicBalance == Core::HarmonicBalanceSettings{});
}

TEST_CASE("The harmonic balance settings load back unchanged", "[schematic_file]") {
    GUI::SimulationSettings settings;
    settings.HarmonicBalance = {.FundamentalFrequency = 50.0, .Harmonics = 15, .Samples = 64};
    settings.Selected = GUI::Analysis::HARMONIC_BALANCE;
    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic({}, {}, settings, {}));
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings == settings);
    CHECK(loaded.Settings.Selected == GUI::Analysis::HARMONIC_BALANCE);
}

TEST_CASE("The second tone of a harmonic balance loads back unchanged and excludes sweeps", "[schematic_file][hb]") {
    for (const Core::MixingTruncation truncation : {Core::MixingTruncation::DIAMOND, Core::MixingTruncation::BOX}) {
        GUI::SimulationSettings settings;
        settings.HarmonicBalance = {
            .FundamentalFrequency = 1e6,
            .Harmonics = 7,
            .Samples = 128,
            .SecondTone = {.IsEnabled = true, .Frequency = 1.1e6, .Harmonics = 3, .Truncation = truncation}};
        settings.Selected = GUI::Analysis::HARMONIC_BALANCE;
        const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic({}, {}, settings, {}));
        CHECK(loaded.Warnings.empty());
        CHECK(loaded.Settings.HarmonicBalance.SecondTone == settings.HarmonicBalance.SecondTone);
        CHECK(loaded.Settings == settings);
    }

    GUI::SimulationSettings two_tone_sweep;
    two_tone_sweep.HarmonicBalance = {
        .FundamentalFrequency = 1e6,
        .Harmonics = 3,
        .Samples = 0,
        .SecondTone = {.IsEnabled = true, .Frequency = 1.05e6},
        .PowerSweep = {.IsEnabled = true, .StartPowerDbm = -30.0, .StopPowerDbm = 0.0, .StepPowerDbm = 5.0}};
    two_tone_sweep.Selected = GUI::Analysis::HARMONIC_BALANCE;
    const GUI::LoadedSchematic loaded_sweep = LoadOrFail(GUI::SaveSchematic({}, {}, two_tone_sweep, {}));
    CHECK(loaded_sweep.Warnings.empty());
    CHECK(loaded_sweep.Settings.HarmonicBalance.SecondTone.IsEnabled);
    CHECK(loaded_sweep.Settings.HarmonicBalance.PowerSweep.IsEnabled);

    for (const char *bad_hb : {R"({"fundamental": 1000, "second_tone": {"enabled": true, "frequency": 1000}})",
                               R"({"fundamental": 1000, "second_tone": {"enabled": true, "truncation": "triangle"}})",
                               R"({"fundamental": 1000, "harmonics": 3, "samples": 16, )"
                               R"("second_tone": {"enabled": true, "frequency": 1100}})",
                               R"({"fundamental": 1000, "second_tone": {"enabled": true, "frequency": 1100}, )"
                               R"("load_pull": {"enabled": true}})"}) {
        const std::string text = std::string(R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                                             R"("harmonic_balance": )")
                               + bad_hb + "}}";
        const GUI::LoadedSchematic loaded = LoadOrFail(text);
        REQUIRE(loaded.Warnings.size() == 1);
        CHECK(loaded.Warnings.front().starts_with("The harmonic balance settings"));
        CHECK(loaded.Settings.HarmonicBalance == Core::HarmonicBalanceSettings{});
    }
}

TEST_CASE("The power sweep of a harmonic balance loads back unchanged", "[schematic_file][power_sweep]") {
    GUI::SimulationSettings settings;
    settings.HarmonicBalance = {
        .FundamentalFrequency = 1e6,
        .Harmonics = 7,
        .Samples = 0,
        .PowerSweep = {.IsEnabled = true, .StartPowerDbm = -25.5, .StopPowerDbm = 12.0, .StepPowerDbm = 0.5}};
    settings.Selected = GUI::Analysis::HARMONIC_BALANCE;
    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic({}, {}, settings, {}));
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings.HarmonicBalance.PowerSweep == settings.HarmonicBalance.PowerSweep);
    CHECK(loaded.Settings == settings);
}

TEST_CASE("A power sweep with a step that is not positive falls back to the defaults with a warning",
          "[schematic_file][power_sweep]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("analysis": "harmonic_balance", "harmonic_balance": {"harmonics": 8, )"
                             R"("power_sweep": {"enabled": true, "start_dbm": 0, "stop_dbm": 10, "step_dbm": 0}}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    REQUIRE(loaded.Warnings.size() == 1);
    CHECK(loaded.Warnings.front().starts_with("The harmonic balance settings"));
    CHECK(loaded.Settings.HarmonicBalance == Core::HarmonicBalanceSettings{});
}

TEST_CASE("The load-pull of a harmonic balance loads back unchanged", "[schematic_file][load_pull]") {
    GUI::SimulationSettings settings;
    settings.HarmonicBalance = {.FundamentalFrequency = 2e9,
                                .Harmonics = 5,
                                .Samples = 0,
                                .PowerSweep = {},
                                .LoadPull = {.IsEnabled = true,
                                             .InputPowerDbm = -2.5,
                                             .CenterReal = 0.3,
                                             .CenterImaginary = -0.25,
                                             .GridRadius = 0.5,
                                             .PointsPerSide = 21}};
    settings.Selected = GUI::Analysis::HARMONIC_BALANCE;
    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic({}, {}, settings, {}));
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Settings.HarmonicBalance.LoadPull == settings.HarmonicBalance.LoadPull);
    CHECK(loaded.Settings == settings);
}

TEST_CASE("A load-pull grid that leaves the Smith chart falls back to the defaults with a warning",
          "[schematic_file][load_pull]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                             R"("analysis": "harmonic_balance", "harmonic_balance": {"harmonics": 8, )"
                             R"("load_pull": {"enabled": true, "center_real": 0.5, "radius": 0.8}}}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    REQUIRE(loaded.Warnings.size() == 1);
    CHECK(loaded.Warnings.front().starts_with("The harmonic balance settings"));
    CHECK(loaded.Settings.HarmonicBalance == Core::HarmonicBalanceSettings{});
}

TEST_CASE("Invalid harmonic balance settings fall back to their defaults with a warning", "[schematic_file]") {
    for (const char *hb : {R"({"fundamental": 0})",
                           R"({"fundamental": "1k"})",
                           R"({"harmonics": 0})",
                           R"({"harmonics": 65})",
                           R"({"harmonics": 8, "samples": 16})",
                           R"({"harmonics": 8, "samples": 30})",
                           R"({"harmonics": 8, "samples": 131072})"}) {
        const std::string text = std::string(R"({"format": "imcsim-schematic", "version": 1, "simulation": {)"
                                             R"("harmonic_balance": )")
                               + hb + "}}";
        const GUI::LoadedSchematic loaded = LoadOrFail(text);
        REQUIRE(loaded.Warnings.size() == 1);
        CHECK(loaded.Warnings.front().starts_with("The harmonic balance settings"));
        CHECK(loaded.Settings.HarmonicBalance == Core::HarmonicBalanceSettings{});
    }
}

TEST_CASE("A behavioral source keeps its expression as written, and loads with the default when it has none",
          "[schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::BEHAVIORAL_CURRENT, {3, 3}, GUI::Rotation::R90));
    auto &source = static_cast<Core::BehavioralSource &>(elements.back()->GetComponent());
    source.SetName("B1");
    source.SetExpression("1m*tanh(V(IN, REF)/26m)");

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 1);
    CHECK(loaded.Elements[0]->GetComponent().GetType() == Core::ComponentType::BEHAVIORAL_CURRENT);
    CHECK(static_cast<const Core::BehavioralSource &>(loaded.Elements[0]->GetComponent()).GetExpression()
          == "1m*tanh(V(IN, REF)/26m)");

    const std::string plain = R"({"type": "BehavioralVoltage", "x": 1, "y": 1, "rotation": 0, "name": "B1"})";
    const GUI::LoadedSchematic defaults = LoadOrFail(Document(plain, ""));
    REQUIRE(defaults.Elements.size() == 1);
    CHECK(static_cast<const Core::BehavioralSource &>(defaults.Elements[0]->GetComponent()).GetExpression() == "1");
}

TEST_CASE("Diodes, BJTs, and MOSFETs save and restore Ideal fidelity while keeping their underlying models",
          "[schematic_file][fidelity]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::ZENER_DIODE, {0, 0}, GUI::Rotation::R0));
    auto &zener = static_cast<Core::Diode &>(elements.back()->GetComponent());
    zener.SetName("D1");
    zener.SetModel(*Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "12V"));
    zener.SetFidelity(Core::ComponentFidelity::IDEAL);

    elements.push_back(GUI::CreateElement(Core::ComponentType::NPN, {6, 0}, GUI::Rotation::R0));
    auto &bjt = static_cast<Core::BJT &>(elements.back()->GetComponent());
    bjt.SetName("Q1");
    bjt.SetCustom();
    Core::BJTParameters bjt_params = bjt.GetParameters();
    bjt_params.ForwardBeta = 333.0;
    bjt.SetCustomParameters(bjt_params);
    bjt.SetFidelity(Core::ComponentFidelity::IDEAL);

    elements.push_back(GUI::CreateElement(Core::ComponentType::NMOS, {12, 0}, GUI::Rotation::R0));
    auto &mos = static_cast<Core::MOSFET &>(elements.back()->GetComponent());
    mos.SetName("M1");
    mos.SetLibraryModel("LIB_MOS");
    mos.SetFidelity(Core::ComponentFidelity::IDEAL);

    elements.push_back(GUI::CreateElement(Core::ComponentType::DIODE, {18, 0}, GUI::Rotation::R0));
    auto &real_diode = static_cast<Core::Diode &>(elements.back()->GetComponent());
    real_diode.SetName("D2");

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.contains(R"("fidelity": "ideal")"));
    CHECK_FALSE(saved.contains(R"("fidelity": "real")"));

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 4);

    auto &zener_copy = static_cast<Core::Diode &>(loaded.Elements[0]->GetComponent());
    CHECK(zener_copy.GetFidelity() == Core::ComponentFidelity::IDEAL);
    CHECK(std::string_view(zener_copy.GetModelName()) == "12V");
    zener_copy.SetFidelity(Core::ComponentFidelity::REAL);
    CHECK(std::string_view(zener_copy.GetModelName()) == "12V");

    const auto &bjt_copy = static_cast<const Core::BJT &>(loaded.Elements[1]->GetComponent());
    CHECK(bjt_copy.GetFidelity() == Core::ComponentFidelity::IDEAL);
    CHECK(bjt_copy.IsCustom());
    CHECK(bjt_copy.GetParameters().ForwardBeta == 333.0);

    const auto &mos_copy = static_cast<const Core::MOSFET &>(loaded.Elements[2]->GetComponent());
    CHECK(mos_copy.GetFidelity() == Core::ComponentFidelity::IDEAL);
    CHECK(mos_copy.HasLibraryModel());
    CHECK(mos_copy.GetLibraryModel() == "LIB_MOS");

    CHECK(loaded.Elements[3]->GetComponent().GetFidelity() == Core::ComponentFidelity::REAL);
}

TEST_CASE("Invalid fidelity values in a file skip the element with a warning", "[schematic_file][fidelity]") {
    const GUI::LoadedSchematic loaded = LoadOrFail(Document(
        R"({"type": "Diode", "name": "D1", "model": "1N4148", "fidelity": "bogus", "x": 0, "y": 0, "rotation": 0},
           {"type": "Diode", "name": "D2", "model": "1N4148", "fidelity": 1, "x": 4, "y": 0, "rotation": 0},
           {"type": "Diode", "name": "D3", "model": "1N4148", "x": 8, "y": 0, "rotation": 0})",
        ""));
    REQUIRE(loaded.Elements.size() == 1);
    CHECK(loaded.Elements[0]->GetComponent().GetName() == "D3");
    CHECK(loaded.Elements[0]->GetComponent().GetFidelity() == Core::ComponentFidelity::REAL);
    CHECK(loaded.Warnings.size() == 2);
}

TEST_CASE("Changing the audio quality preset preserves all embedded high-rate PWL samples", "[schematic_file][audio]") {
    const std::vector<Core::PWLPoint> points = {{0.0, 0.0}, {1.0 / 192'000.0, 0.125}, {2.0 / 192'000.0, -0.375}};
    auto element = GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0);
    auto &source = static_cast<Core::Source &>(element->GetComponent());
    source.SetName("Vin1");
    source.SetSourceType(Core::Source::SourceType::PWL);
    source.SetPWL({.Points = points});
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(std::move(element));

    GUI::SimulationSettings settings;
    settings.Transient = {.StopTime = 0.25, .TimeStep = 3e-6, .Seed = 27};
    const GUI::LoadedSchematic legacy = LoadOrFail(GUI::SaveSchematic(elements, {}, settings, {}));
    CHECK(legacy.Warnings.empty());
    CHECK(legacy.Settings == settings);
    CHECK(GUI::FindAudioQualityPreset(legacy.Settings) == nullptr);

    for (const GUI::AudioQualityPreset &preset : GUI::GetAudioQualityPresets()) {
        GUI::ApplyAudioQualityPreset(settings, preset);
        CHECK(settings.Transient.StopTime == 0.25);
        CHECK(settings.Transient.Seed == 27);
        CHECK(settings.Solver == legacy.Settings.Solver);
        CHECK(settings.ACSweep == legacy.Settings.ACSweep);
        const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, settings, {}));
        CHECK(loaded.Warnings.empty());
        REQUIRE(loaded.Elements.size() == 1);
        const auto &reopened = static_cast<const Core::Source &>(loaded.Elements.front()->GetComponent());
        const std::vector<Core::PWLPoint> &reopened_points = reopened.GetPWL().Points;
        REQUIRE(reopened_points.size() == points.size());
        for (std::size_t index = 0; index < points.size(); ++index) {
            CHECK(reopened_points[index].Time == points[index].Time);
            CHECK(reopened_points[index].Value == points[index].Value);
        }
        CHECK(loaded.Settings == settings);
        CHECK(GUI::FindAudioQualityPreset(loaded.Settings) == &preset);
    }
}
