/**
 * @file    switches_tests.cpp
 * @brief   Theory checks for the Nodalys switch, relay and transformer: the hysteresis thresholds, the relay
 *          pull-in behavior and the transformer turns ratio.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "backends/nodalys/session_cache.h"
#include "canvas/schematic_canvas.h"
#include "circuit/circuit.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/ground.h"
#include "circuit/components/relay.h"
#include "circuit/components/resistor.h"
#include "circuit/components/switch.h"
#include "circuit/components/transformer.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_controlled_switch.h"
#include "circuit/components/voltage_source.h"
#include "headless_imgui.h"
#include "schematic/element_factory.h"
#include "schematic/live_input.h"
#include "schematic/schematic_file.h"
#include "simulation/live_change.h"
#include "ui_elements/ui_switch.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <format>
#include <numbers>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

double CurrentOf(const Core::OperatingPoint &point, const std::string &name) {
    const auto found = std::ranges::find(point.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != point.Currents.end());
    return found->Current;
}

} // namespace

TEST_CASE("A voltage-controlled switch opens and closes with its control voltage") {
    // A circuit keeps raw pointers to its parts (Circuit::Add), so the parts must outlive it; the bundle
    // lives on the heap, which keeps the pointers stable even when the builder lambda returns
    struct Bundle {
        Core::VCC Supply;
        Core::Resistor Load;
        Core::VoltageSource Control;
        Core::VoltageControlledSwitch SwitchPart;
        Core::Ground Ground;
        Core::Circuit Circuit;
    };

    auto build = [](const double control_voltage) {
        auto bundle = std::make_unique<Bundle>();
        bundle->Supply.SetName("V1");
        bundle->Supply.SetValue(10.0);
        bundle->Load.SetName("R1");
        bundle->Load.SetValue(1e3);
        bundle->Control.SetName("V2");
        bundle->Control.SetValue(control_voltage);
        bundle->SwitchPart.SetName("S1");
        Core::SwitchParameters parameters;
        parameters.Threshold = 2.5;
        parameters.Hysteresis = 0.1;
        parameters.OnResistance = 0.01;
        bundle->SwitchPart.SetParameters(parameters);
        // S1 sits between node 2 and ground, controlled from node 3
        bundle->Circuit.Add(bundle->Supply, {1});
        bundle->Circuit.Add(bundle->Load, {1, 2});
        bundle->Circuit.Add(bundle->SwitchPart, {2, 0, 3, 0});
        bundle->Circuit.Add(bundle->Control, {3, 0});
        bundle->Circuit.Add(bundle->Ground, {0});
        return bundle;
    };

    Core::NodalysBackend backend;
    const auto open_circuit = build(0.0);
    const Core::OperatingPointRun open = backend.RunOperatingPoint(open_circuit->Circuit, std::nullopt, false);
    REQUIRE(open.Result.has_value());
    REQUIRE_THAT(open.Result->NodeVoltages[2], WithinRel(10.0, 1e-5));
    // Open, the switch leaks the supply across its off resistance (giga-ohms): nano-amperes, not zero
    REQUIRE_THAT(CurrentOf(*open.Result, "S1"), WithinAbs(0.0, 1e-7));

    const auto closed_circuit = build(5.0);
    const Core::OperatingPointRun closed = backend.RunOperatingPoint(closed_circuit->Circuit, std::nullopt, false);
    REQUIRE(closed.Result.has_value());
    REQUIRE_THAT(closed.Result->NodeVoltages[2], WithinRel(10.0 * 0.01 / (1e3 + 0.01), 1e-3));
    REQUIRE_THAT(CurrentOf(*closed.Result, "S1"), WithinRel(10.0 / (1e3 + 0.01), 1e-4));
}

TEST_CASE("A relay closes its contact when the coil current pulls it in") {
    Core::VCC coil_supply;
    coil_supply.SetName("V1");
    coil_supply.SetValue(5.0);
    Core::VCC contact_supply;
    contact_supply.SetName("V2");
    contact_supply.SetValue(12.0);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Relay relay;
    relay.SetName("K1");
    Core::Ground ground;
    Core::Circuit circuit;
    // Contact 1→2 in series with the load on the 12 V supply; coil 3→0 on the 5 V supply (the second coil
    // terminal returns to ground, like the netlist the ngspice backend writes)
    circuit.Add(contact_supply, {1});
    circuit.Add(relay, {1, 2, 3, 0});
    circuit.Add(load, {2, 0});
    circuit.Add(coil_supply, {3});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    // The coil takes 5 V / 70 Ohm = 71 mA, well past the 3.5 V pull-in, so the contact is closed and the load
    // sees the full 12 V
    REQUIRE_THAT(run.Result->NodeVoltages[2], WithinRel(12.0, 1e-3));
    REQUIRE_THAT(CurrentOf(*run.Result, "K1.C"), WithinRel(5.0 / 70.0, 1e-4));
    REQUIRE_THAT(CurrentOf(*run.Result, "K1.S"), WithinRel(12e-3, 1e-3));
}

TEST_CASE("A transformer steps voltage by its turns ratio in a transient") {
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetSourceType(Core::VoltageSource::SourceType::AC);
    Core::ACParameters ac;
    ac.Amplitude = 10.0;
    ac.Frequency = 1e3;
    source.SetAC(ac);
    Core::Transformer transformer;
    transformer.SetName("T1");
    transformer.SetValue(1.0); // 1 H primary
    Core::TransformerParameters figures;
    figures.TurnsRatio = 2.0; // 2:1 steps down to half
    figures.Coupling = 0.999;
    figures.WindingResistance = 0.1;
    transformer.SetParameters(figures);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Ground ground;
    Core::Circuit circuit;
    // Primary on 1→0; secondary on 2→3, loaded to ground; the + terminals are 1 and 2
    circuit.Add(source, {1, 0});
    circuit.Add(transformer, {1, 0, 2, 0});
    circuit.Add(load, {2, 0});
    circuit.Add(ground, {0});

    Core::NodalysBackend backend;
    const Core::TransientRun run =
        backend.RunTransient(circuit, {.StopTime = 20e-3, .TimeStep = 10e-6}, std::nullopt, {});
    if (!run.Result) {
        for (const Core::SimulatorMessage &message : run.Messages) {
            INFO(std::format("message: {}", message.Text));
        }
        INFO(run.Result.error());
    }
    REQUIRE(run.Result.has_value());
    REQUIRE(run.Result->IsComplete);
    // In steady state an ideal 2:1 transformer gives v(2) = v(1)/2 in phase; the 0.1 Ohm windings and the
    // magnetizing current shift that by well under a percent at 1 kHz into 1k. Compare amplitudes and phase
    // by correlation over the settled last half of the run instead of pointwise samples, which are
    // meaningless at the zero crossings of the sine
    const std::size_t begin = run.Result->Times.size() / 2;
    std::size_t peak_index = begin;
    double expected_peak = 0.0;
    double secondary_peak = 0.0;
    double correlation = 0.0;
    double secondary_energy = 0.0;
    double expected_energy = 0.0;
    for (std::size_t index = begin; index < run.Result->Times.size(); ++index) {
        const double t = run.Result->Times[index];
        const double expected = 10.0 / 2.0 * std::sin(2.0 * std::numbers::pi * 1e3 * t);
        const double actual = run.Result->NodeVoltages[2][index];
        if (std::fabs(actual) > std::fabs(secondary_peak)) {
            secondary_peak = actual;
            peak_index = index;
        }
        expected_peak = std::max(expected_peak, std::fabs(expected));
        correlation += actual * expected;
        secondary_energy += actual * actual;
        expected_energy += expected * expected;
    }
    INFO(std::format("secondary peak {} V at index {}", secondary_peak, peak_index));
    REQUIRE_THAT(std::fabs(secondary_peak), WithinRel(expected_peak, 2e-2));
    // Normalized correlation cos(phi) between the secondary and the ideal sine stays near 1 in phase
    REQUIRE(correlation > 0.99 * std::sqrt(secondary_energy * expected_energy));
}

namespace {

/**
 * @struct  PushButtonLine
 * @brief   Endpoints of one line segment emitted by the push button symbol.
 */
struct PushButtonLine {
    ImVec2 Start;
    ImVec2 End;
};

/**
 * @class   PushButtonCanvas
 * @brief   Test canvas recording line segments and text labels emitted by UISwitch.
 */
class PushButtonCanvas final : public GUI::SchematicCanvas {
public:
    std::vector<PushButtonLine> Lines;
    std::vector<std::string> Texts;

    void AddLine(ImVec2 from, ImVec2 to, ImU32, float) override { Lines.push_back({from, to}); }

    void AddPolyline(const ImVec2 *, int, ImU32, ImDrawFlags, float) override {}

    void AddTriangle(ImVec2, ImVec2, ImVec2, ImU32, float) override {}

    void AddTriangleFilled(ImVec2, ImVec2, ImVec2, ImU32) override {}

    void AddRectFilled(ImVec2, ImVec2, ImU32) override {}

    void AddCircle(ImVec2, float, ImU32, int, float) override {}

    void AddCircleFilled(ImVec2, float, ImU32) override {}

    void AddText(ImFont *, float, ImVec2, ImU32, const char *text) override { Texts.emplace_back(text); }

    void AddText(ImVec2, ImU32, const char *text) override { Texts.emplace_back(text); }
};

double VoltageAtTime(const Core::Transient &transient, const int node, const double time_seconds) {
    const auto &times = transient.Times;
    const auto &values = transient.NodeVoltages.at(node);
    std::size_t closest = 0;
    double best_delta = std::fabs(times[0] - time_seconds);
    for (std::size_t index = 1; index < times.size(); ++index) {
        const double delta = std::fabs(times[index] - time_seconds);
        if (delta < best_delta) {
            best_delta = delta;
            closest = index;
        }
    }
    return values[closest];
}

/**
 * @struct  TimedButtonFixture
 * @brief   Series 10 V supply, timed push button and 1k load to ground for transient parity checks.
 */
struct TimedButtonFixture {
    Core::VoltageSource Supply;
    Core::Switch Button{Core::ComponentType::PUSH_BUTTON};
    Core::Resistor Load;
    Core::Ground Ground;

    TimedButtonFixture(const bool normally_closed, const Core::PushButtonTiming timing) {
        Supply.SetName("V1");
        Supply.SetValue(10.0);
        Button.SetName("PB1");
        Button.SetNormallyClosed(normally_closed);
        Button.SetTimedWindow(timing);
        Load.SetName("R1");
        Load.SetValue(1e3);
    }

    Core::Circuit BuildCircuit() const {
        Core::Circuit circuit;
        circuit.Add(Supply, {1, 0});
        circuit.Add(Button, {1, 2});
        circuit.Add(Load, {2, 0});
        circuit.Add(Ground, {0});
        return circuit;
    }
};

} // namespace

TEST_CASE("Push button supports NO/NC polarity, cloning, live hold and timing validation",
          "[switches][live_input][live_change]") {
    Core::Switch no_button(Core::ComponentType::PUSH_BUTTON);
    no_button.SetName("PB1");
    CHECK_FALSE(no_button.IsNormallyClosed());
    CHECK_FALSE(no_button.IsConducting());
    CHECK(no_button.GetResistance() == Core::SWITCH_OPEN_RESISTANCE);
    CHECK(Core::GetElementNames(no_button) == std::vector<std::string>{"R-PB1"});

    CHECK(GUI::GetLiveAction(Core::ComponentType::PUSH_BUTTON) == GUI::LiveAction::HOLD);
    CHECK(GUI::GetLiveEditNote(Core::ComponentType::PUSH_BUTTON) == nullptr);
    GUI::SetPressed(no_button, true);
    CHECK(no_button.IsConducting());
    CHECK(no_button.GetResistance() == Core::SWITCH_CLOSED_RESISTANCE);
    const std::vector<Core::LiveChange> no_change = Core::DescribeLiveChange(no_button);
    REQUIRE(no_change.size() == 1);
    CHECK(no_change[0].Value == Core::SWITCH_CLOSED_RESISTANCE);
    GUI::SetPressed(no_button, false);
    CHECK_FALSE(no_button.IsConducting());

    Core::Switch nc_button(Core::ComponentType::PUSH_BUTTON);
    nc_button.SetName("PB2");
    nc_button.SetNormallyClosed(true);
    CHECK(nc_button.IsNormallyClosed());
    CHECK(nc_button.IsConducting());
    CHECK(nc_button.GetResistance() == Core::SWITCH_CLOSED_RESISTANCE);

    GUI::SetPressed(nc_button, true);
    CHECK_FALSE(nc_button.IsConducting());
    CHECK(nc_button.GetResistance() == Core::SWITCH_OPEN_RESISTANCE);
    const std::vector<Core::LiveChange> nc_change = Core::DescribeLiveChange(nc_button);
    REQUIRE(nc_change.size() == 1);
    CHECK(nc_change[0].Value == Core::SWITCH_OPEN_RESISTANCE);

    nc_button.SetTimedWindow({.PressTime = 0.2, .ReleaseTime = 0.1});
    CHECK_FALSE(nc_button.HasTimedWindow());
    nc_button.SetTimedWindow({.PressTime = 0.05, .ReleaseTime = 0.15});
    REQUIRE(nc_button.HasTimedWindow());
    CHECK(Core::GetElementNames(nc_button) == std::vector<std::string>{"S-PB2"});
    CHECK(Core::DescribeLiveChange(nc_button).empty());
    CHECK(nc_button.IsConductingAt(0.01));
    CHECK_FALSE(nc_button.IsConductingAt(0.10));
    CHECK(nc_button.IsConductingAt(0.20));

    const std::unique_ptr<Core::Component> cloned = nc_button.Clone();
    REQUIRE(cloned != nullptr);
    const auto &copy = static_cast<const Core::Switch &>(*cloned);
    CHECK(copy.IsNormallyClosed());
    CHECK(copy.IsClosed());
    REQUIRE(copy.HasTimedWindow());
    CHECK(*copy.GetTimedWindow() == Core::PushButtonTiming{.PressTime = 0.05, .ReleaseTime = 0.15});

    CHECK(Core::Switch::IsValidTiming({.PressTime = 0.0, .ReleaseTime = 0.05}));
    CHECK_FALSE(Core::Switch::IsValidTiming({.PressTime = -0.1, .ReleaseTime = 0.05}));
    CHECK_FALSE(Core::Switch::IsValidTiming({.PressTime = 0.1, .ReleaseTime = 0.1}));
}

TEST_CASE("Timed push button transient runs match across Nodalys and ngspice for NO, NC and PressTime 0",
          "[switches]") {
    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;
    const Core::TransientSettings settings{.StopTime = 0.2, .TimeStep = 1e-3};

    SECTION("Normally open button conducts only inside [0.05, 0.15)") {
        const TimedButtonFixture fixture(false, {.PressTime = 0.05, .ReleaseTime = 0.15});
        const Core::Circuit circuit = fixture.BuildCircuit();
        for (Core::SimulationBackend *backend :
             {static_cast<Core::SimulationBackend *>(&nodalys), static_cast<Core::SimulationBackend *>(&ngspice)}) {
            const Core::TransientRun run = backend->RunTransient(circuit, settings, std::nullopt, {}, false);
            REQUIRE(run.Result.has_value());
            CHECK_THAT(VoltageAtTime(*run.Result, 2, 0.02), WithinAbs(0.0, 0.05));
            CHECK_THAT(VoltageAtTime(*run.Result, 2, 0.10), WithinAbs(10.0, 0.05));
            CHECK_THAT(VoltageAtTime(*run.Result, 2, 0.18), WithinAbs(0.0, 0.05));
        }
    }

    SECTION("Normally closed button opens only inside [0.05, 0.15)") {
        const TimedButtonFixture fixture(true, {.PressTime = 0.05, .ReleaseTime = 0.15});
        const Core::Circuit circuit = fixture.BuildCircuit();
        for (Core::SimulationBackend *backend :
             {static_cast<Core::SimulationBackend *>(&nodalys), static_cast<Core::SimulationBackend *>(&ngspice)}) {
            const Core::TransientRun run = backend->RunTransient(circuit, settings, std::nullopt, {}, false);
            REQUIRE(run.Result.has_value());
            CHECK_THAT(VoltageAtTime(*run.Result, 2, 0.02), WithinAbs(10.0, 0.05));
            CHECK_THAT(VoltageAtTime(*run.Result, 2, 0.10), WithinAbs(0.0, 0.05));
            CHECK_THAT(VoltageAtTime(*run.Result, 2, 0.18), WithinAbs(10.0, 0.05));
        }
    }

    SECTION("PressTime 0 starts actuated and releases at ReleaseTime") {
        const TimedButtonFixture fixture(false, {.PressTime = 0.0, .ReleaseTime = 0.08});
        const Core::Circuit circuit = fixture.BuildCircuit();
        for (Core::SimulationBackend *backend :
             {static_cast<Core::SimulationBackend *>(&nodalys), static_cast<Core::SimulationBackend *>(&ngspice)}) {
            const Core::TransientRun run = backend->RunTransient(circuit, settings, std::nullopt, {}, false);
            REQUIRE(run.Result.has_value());
            CHECK_THAT(VoltageAtTime(*run.Result, 2, 0.02), WithinAbs(10.0, 0.05));
            CHECK_THAT(VoltageAtTime(*run.Result, 2, 0.14), WithinAbs(0.0, 0.05));
        }
    }

    SECTION("Editing a timed window triggers a session cache rebuild") {
        TimedButtonFixture fixture(false, {.PressTime = 0.05, .ReleaseTime = 0.15});
        Core::NodalysSessionCache cache;
        const auto first = cache.Acquire(fixture.BuildCircuit(), std::nullopt);
        REQUIRE(first.has_value());
        fixture.Button.SetTimedWindow({.PressTime = 0.02, .ReleaseTime = 0.10});
        const auto second = cache.Acquire(fixture.BuildCircuit(), std::nullopt);
        REQUIRE(second.has_value());
        CHECK(cache.GetRebuildCount() == 2);
        CHECK(cache.GetReuseCount() == 0);
    }
}

TEST_CASE("Push button JSON persistence round-trips optional polarity and timing and rejects bad fields",
          "[switches]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::PUSH_BUTTON, {0, 0}, GUI::Rotation::R0));
    auto &button = static_cast<Core::Switch &>(elements.back()->GetComponent());
    button.SetName("PB1");
    button.SetNormallyClosed(true);
    button.SetTimedWindow({.PressTime = 0.02, .ReleaseTime = 0.12});

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    const auto loaded = GUI::LoadSchematic(saved);
    REQUIRE(loaded.has_value());
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 1);
    const auto &restored = static_cast<const Core::Switch &>(loaded->Elements[0]->GetComponent());
    CHECK(restored.IsNormallyClosed());
    REQUIRE(restored.HasTimedWindow());
    CHECK_THAT(restored.GetTimedWindow()->PressTime, WithinAbs(0.02, 1e-12));
    CHECK_THAT(restored.GetTimedWindow()->ReleaseTime, WithinAbs(0.12, 1e-12));

    // Partial timing (missing release_time) skips the element with a warning
    std::string partial = saved;
    const std::size_t rel_pos = partial.find("\"release_time\"");
    REQUIRE(rel_pos != std::string::npos);
    const std::size_t comma_pos = partial.rfind(',', rel_pos);
    const std::size_t rel_end = partial.find('\n', rel_pos);
    REQUIRE(comma_pos != std::string::npos);
    const bool has_trailing_comma = (rel_end != std::string::npos && rel_end > 0 && partial[rel_end - 1] == ',');
    partial.erase(has_trailing_comma ? rel_pos : comma_pos,
                  has_trailing_comma ? (rel_end - rel_pos + 1) : (rel_end - comma_pos));
    const auto partial_loaded = GUI::LoadSchematic(partial);
    REQUIRE(partial_loaded.has_value());
    CHECK(partial_loaded->Elements.empty());
    REQUIRE(partial_loaded->Warnings.size() == 1);
    CHECK(partial_loaded->Warnings[0].find("press_time or release_time") != std::string::npos);

    // Invalid timing (release_time <= press_time) skips the element with a warning
    std::string invalid = saved;
    const std::size_t val_pos = invalid.find("0.12");
    REQUIRE(val_pos != std::string::npos);
    invalid.replace(val_pos, 4, "0.01");
    const auto invalid_loaded = GUI::LoadSchematic(invalid);
    REQUIRE(invalid_loaded.has_value());
    CHECK(invalid_loaded->Elements.empty());
    REQUIRE(invalid_loaded->Warnings.size() == 1);
    CHECK(invalid_loaded->Warnings[0].find("invalid push button timed window") != std::string::npos);

    // Default NO untimed button omits optional keys
    std::vector<std::unique_ptr<GUI::UIElement>> plain_elements;
    plain_elements.push_back(GUI::CreateElement(Core::ComponentType::PUSH_BUTTON, {0, 0}, GUI::Rotation::R0));
    plain_elements.back()->GetComponent().SetName("PB1");
    const std::string plain_saved = GUI::SaveSchematic(plain_elements, {}, {}, {});
    CHECK(plain_saved.find("normally_closed") == std::string::npos);
    CHECK(plain_saved.find("press_time") == std::string::npos);
    CHECK(plain_saved.find("release_time") == std::string::npos);
}

TEST_CASE("UISwitch draws distinct NO and NC push button bars and labels", "[switches]") {
    TestSupport::HeadlessImGui gui;
    const GUI::ViewTransform view({0.0f, 0.0f}, {100.0f, 100.0f}, 20.0f);
    ImGui::NewFrame();

    GUI::UISwitch ui_button(Core::ComponentType::PUSH_BUTTON, {0, 0}, GUI::Rotation::R0);
    auto &button = static_cast<Core::Switch &>(ui_button.GetComponent());
    button.SetName("PB1");

    PushButtonCanvas no_rest;
    ui_button.Draw(no_rest, view, 0xFFFFFFFF, GUI::SymbolStyle::ANSI);
    PushButtonCanvas no_pressed;
    button.SetClosed(true);
    ui_button.Draw(no_pressed, view, 0xFFFFFFFF, GUI::SymbolStyle::ANSI);
    CHECK(std::ranges::contains(no_pressed.Texts, "pressed"));
    // Unpressed NO bar sits above contact centerline (screen y < 100)
    REQUIRE(no_rest.Lines.size() >= 3);
    CHECK(no_rest.Lines[2].Start.y < 100.0f);

    button.SetClosed(false);
    button.SetNormallyClosed(true);
    PushButtonCanvas nc_rest;
    ui_button.Draw(nc_rest, view, 0xFFFFFFFF, GUI::SymbolStyle::ANSI);
    button.SetClosed(true);
    PushButtonCanvas nc_pressed;
    ui_button.Draw(nc_pressed, view, 0xFFFFFFFF, GUI::SymbolStyle::ANSI);

    CHECK(std::ranges::contains(nc_rest.Texts, "NC"));
    CHECK(std::ranges::contains(nc_pressed.Texts, "NC pressed"));
    REQUIRE(nc_rest.Lines.size() >= 3);
    REQUIRE(nc_pressed.Lines.size() >= 3);
    // NC bar touches from below at rest (y > 100) and pushes farther down when pressed
    CHECK(nc_rest.Lines[2].Start.y > 100.0f);
    CHECK(nc_pressed.Lines[2].Start.y > nc_rest.Lines[2].Start.y);

    gui.FinishFrame();
}
