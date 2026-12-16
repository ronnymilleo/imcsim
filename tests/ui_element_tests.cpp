/**
 * @file    ui_element_tests.cpp
 * @brief   Tests for terminal positions and picking of schematic elements.
 */

#include "base/svg_writer.h"
#include "canvas/schematic_canvas.h"
#include "circuit/components/logic_part.h"
#include "headless_imgui.h"
#include "schematic/element_factory.h"
#include "test_printers.h"
#include "ui_elements/ui_behavioral_source.h"
#include "ui_elements/ui_bjt.h"
#include "ui_elements/ui_controlled_source.h"
#include "ui_elements/ui_controlled_switch.h"
#include "ui_elements/ui_diode.h"
#include "ui_elements/ui_flip_flop.h"
#include "ui_elements/ui_gate.h"
#include "ui_elements/ui_ground.h"
#include "ui_elements/ui_mosfet.h"
#include "ui_elements/ui_net_label.h"
#include "ui_elements/ui_op_amp.h"
#include "ui_elements/ui_potentiometer.h"
#include "ui_elements/ui_resistor.h"
#include "ui_elements/ui_subcircuit_pin.h"
#include "ui_elements/ui_switch.h"
#include "ui_elements/ui_transformer.h"
#include "ui_elements/ui_vcc.h"
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>
#include <vector>

TEST_CASE("Two-terminal elements have terminals two units each side, after rotation", "[ui_element]") {
    GUI::UIResistor resistor({5, 5}, GUI::Rotation::R0);
    CHECK(resistor.GetTerminals() == std::vector<GUI::GridPoint>{{3, 5}, {7, 5}});

    resistor.SetRotation(GUI::Rotation::R90);
    CHECK(resistor.GetTerminals() == std::vector<GUI::GridPoint>{{5, 3}, {5, 7}});

    resistor.SetPosition({0, 0});
    CHECK(resistor.GetTerminals() == std::vector<GUI::GridPoint>{{0, -2}, {0, 2}});
}

TEST_CASE("A point of a symbol is mirrored, then rotated, then moved to the element, and back", "[ui_element]") {
    GUI::UIResistor resistor({10, 20}, GUI::Rotation::R0);
    CHECK(resistor.LocalToWorld(GUI::GridPoint{1, 2}) == GUI::GridPoint{11, 22});

    // Mirroring flips x, and a quarter turn clockwise takes (-1, 2) to (-2, -1)
    resistor.SetMirrored(true);
    resistor.SetRotation(GUI::Rotation::R90);
    CHECK(resistor.LocalToWorld(GUI::GridPoint{1, 2}) == GUI::GridPoint{8, 19});
    const ImVec2 world = resistor.LocalToWorld(ImVec2{1.0f, 2.0f});
    CHECK(world.x == 8.0f);
    CHECK(world.y == 19.0f);

    for (const GUI::Rotation rotation :
         {GUI::Rotation::R0, GUI::Rotation::R90, GUI::Rotation::R180, GUI::Rotation::R270}) {
        for (const bool is_mirrored : {false, true}) {
            resistor.SetRotation(rotation);
            resistor.SetMirrored(is_mirrored);
            const ImVec2 local = resistor.WorldToLocal(resistor.LocalToWorld(ImVec2{1.5f, -0.5f}));
            CHECK(local.x == 1.5f);
            CHECK(local.y == -0.5f);
            // The grid and the float forms agree
            const ImVec2 corner = resistor.LocalToWorld(ImVec2{1.0f, 2.0f});
            const GUI::GridPoint grid_corner = resistor.LocalToWorld(GUI::GridPoint{1, 2});
            CHECK(corner.x == static_cast<float>(grid_corner.X));
            CHECK(corner.y == static_cast<float>(grid_corner.Y));
        }
    }
}

TEST_CASE("Ground and VCC have a single terminal at their position", "[ui_element]") {
    const GUI::UIGround ground({2, 3}, GUI::Rotation::R180);
    CHECK(ground.GetTerminals() == std::vector<GUI::GridPoint>{{2, 3}});

    const GUI::UIVCC supply({-1, 4}, GUI::Rotation::R90);
    CHECK(supply.GetTerminals() == std::vector<GUI::GridPoint>{{-1, 4}});
}

TEST_CASE("A single-terminal symbol leads into its body along its lead, whichever way it is turned", "[ui_element]") {
    GUI::UIGround ground({0, 0}, GUI::Rotation::R0);
    CHECK(ground.GetTerminalInward(0) == GUI::GridPoint{0, 1});
    ground.SetRotation(GUI::Rotation::R90);
    CHECK(ground.GetTerminalInward(0) == GUI::GridPoint{-1, 0});
    const GUI::UIVCC supply({0, 0}, GUI::Rotation::R180);
    CHECK(supply.GetTerminalInward(0) == GUI::GridPoint{0, 1});
    CHECK(supply.GetTerminals() == std::vector<GUI::GridPoint>{{0, 0}});
}

TEST_CASE("A net label has a single terminal at its position and leads upward before rotating", "[ui_element]") {
    const GUI::UINetLabel label({5, 5}, GUI::Rotation::R0);
    CHECK(label.GetComponent().GetType() == Core::ComponentType::NET_LABEL);
    CHECK(label.GetTerminals() == std::vector<GUI::GridPoint>{{5, 5}});
    CHECK(label.GetTerminalInward(0) == GUI::GridPoint{0, -1});
    // The circle is above the terminal: picking it works there and not below
    CHECK(label.Contains({5.0f, 4.2f}));
    CHECK_FALSE(label.Contains({5.0f, 6.0f}));

    const GUI::UINetLabel turned({5, 5}, GUI::Rotation::R90);
    CHECK(turned.GetTerminals() == std::vector<GUI::GridPoint>{{5, 5}});
    CHECK(turned.Contains({5.8f, 5.0f}));
}

TEST_CASE("A pin marker has one terminal at the tip of its arrow and the square behind it", "[ui_element]") {
    const GUI::UISubcircuitPin marker({5, 5}, GUI::Rotation::R0);
    CHECK(marker.GetComponent().GetType() == Core::ComponentType::PIN);
    CHECK(marker.GetTerminals() == std::vector<GUI::GridPoint>{{5, 5}});
    // Unturned, the arrow points right, so the square lies to the left of the terminal
    CHECK(marker.GetTerminalInward(0) == GUI::GridPoint{-1, 0});
    CHECK(marker.Contains({4.0f, 5.0f}));
    CHECK_FALSE(marker.Contains({6.0f, 5.0f}));

    const GUI::UISubcircuitPin turned({5, 5}, GUI::Rotation::R90);
    CHECK(turned.GetTerminalInward(0) == GUI::GridPoint{0, -1});
    CHECK(turned.Contains({5.0f, 4.0f}));
}

TEST_CASE("Elements own a component of their type", "[ui_element]") {
    const GUI::UIResistor resistor({0, 0}, GUI::Rotation::R0);
    CHECK(resistor.GetComponent().GetType() == Core::ComponentType::RESISTOR);

    const GUI::UIGround ground({0, 0}, GUI::Rotation::R0);
    CHECK(ground.GetComponent().GetType() == Core::ComponentType::GROUND);
}

TEST_CASE("Contains follows the element rotation", "[ui_element]") {
    GUI::UIResistor resistor({0, 0}, GUI::Rotation::R0);
    CHECK(resistor.Contains({0.0f, 0.0f}));
    CHECK(resistor.Contains({1.9f, 0.5f}));
    CHECK_FALSE(resistor.Contains({0.0f, 1.5f}));

    resistor.SetRotation(GUI::Rotation::R90);
    CHECK(resistor.Contains({0.5f, 1.9f}));
    CHECK_FALSE(resistor.Contains({1.9f, 0.0f}));
}

TEST_CASE("Ground is picked below its terminal", "[ui_element]") {
    const GUI::UIGround ground({0, 0}, GUI::Rotation::R0);
    CHECK(ground.Contains({0.0f, 1.2f}));
    CHECK_FALSE(ground.Contains({0.0f, -0.5f}));
}

TEST_CASE("Diode parts run from the anode at x = -2 to the cathode at x = +2", "[ui_element]") {
    for (const Core::ComponentType type :
         {Core::ComponentType::DIODE, Core::ComponentType::ZENER_DIODE, Core::ComponentType::LED}) {
        const GUI::UIDiode diode(type, {1, 1}, GUI::Rotation::R180);
        CHECK(diode.GetComponent().GetType() == type);
        CHECK(diode.GetTerminals() == std::vector<GUI::GridPoint>{{3, 1}, {-1, 1}});
    }
}

TEST_CASE("An LED is also picked on its arrows", "[ui_element]") {
    const GUI::UIDiode diode(Core::ComponentType::DIODE, {0, 0}, GUI::Rotation::R0);
    const GUI::UIDiode led(Core::ComponentType::LED, {0, 0}, GUI::Rotation::R0);
    CHECK_FALSE(diode.Contains({0.3f, -1.0f}));
    CHECK(led.Contains({0.3f, -1.0f}));
}

TEST_CASE("Transistors have collector or drain, base or gate, and emitter or source terminals", "[ui_element]") {
    GUI::UIBJT bjt(Core::ComponentType::NPN, {0, 0}, GUI::Rotation::R0);
    CHECK(bjt.GetTerminals() == std::vector<GUI::GridPoint>{{1, -2}, {-2, 0}, {1, 2}});
    bjt.SetRotation(GUI::Rotation::R90);
    for (const GUI::GridPoint terminal : bjt.GetTerminals()) {
        // A quarter turn keeps every terminal on the grid, two units from the body at most
        CHECK(std::abs(terminal.X) <= 2);
        CHECK(std::abs(terminal.Y) <= 2);
    }

    const GUI::UIMOSFET mosfet(Core::ComponentType::PMOS, {3, 3}, GUI::Rotation::R180);
    CHECK(mosfet.GetComponent().GetType() == Core::ComponentType::PMOS);
    CHECK(mosfet.GetTerminals() == std::vector<GUI::GridPoint>{{2, 5}, {5, 3}, {2, 1}});
}

TEST_CASE("Transistors are picked inside their body but not beyond the terminals", "[ui_element]") {
    const GUI::UIMOSFET mosfet(Core::ComponentType::NMOS, {0, 0}, GUI::Rotation::R0);
    CHECK(mosfet.Contains({0.0f, 0.0f}));
    CHECK(mosfet.Contains({1.0f, -1.9f}));
    CHECK_FALSE(mosfet.Contains({2.0f, 0.0f}));
    CHECK_FALSE(mosfet.Contains({0.0f, 2.5f}));
}

TEST_CASE("Mirroring flips an element across its local vertical axis before rotating it", "[ui_element]") {
    GUI::UIBJT transistor(Core::ComponentType::PNP, {0, 0}, GUI::Rotation::R0);
    transistor.SetMirrored(true);
    CHECK(transistor.IsMirrored());
    // Collector, base and emitter: the base moves to the right
    CHECK(transistor.GetTerminals() == std::vector<GUI::GridPoint>{{-1, -2}, {2, 0}, {-1, 2}});
    // Mirrored and turned half a turn, the emitter ends on top, as a high-side PNP is drawn
    transistor.SetRotation(GUI::Rotation::R180);
    CHECK(transistor.GetTerminals() == std::vector<GUI::GridPoint>{{1, 2}, {-2, 0}, {1, -2}});

    GUI::UIResistor resistor({5, 5}, GUI::Rotation::R0);
    resistor.SetMirrored(true);
    CHECK(resistor.GetTerminals() == std::vector<GUI::GridPoint>{{7, 5}, {3, 5}});
}

TEST_CASE("Picking follows the mirrored outline", "[ui_element]") {
    GUI::UIMOSFET mosfet(Core::ComponentType::NMOS, {0, 0}, GUI::Rotation::R0);
    // The gate side reaches x = -2 and the drain and source side only x = 1.2
    CHECK(mosfet.Contains({-1.5f, 0.0f}));
    CHECK_FALSE(mosfet.Contains({1.5f, 0.0f}));
    mosfet.SetMirrored(true);
    CHECK(mosfet.Contains({1.5f, 0.0f}));
    CHECK_FALSE(mosfet.Contains({-1.5f, 0.0f}));
}

TEST_CASE("The inward direction of a terminal follows its lead into the part", "[ui_element]") {
    GUI::UIResistor resistor({0, 0}, GUI::Rotation::R0);
    CHECK(resistor.GetTerminalInward(0) == GUI::GridPoint{1, 0});
    CHECK(resistor.GetTerminalInward(1) == GUI::GridPoint{-1, 0});
    // A quarter turn puts the first terminal at the top, so its lead goes down into the part
    resistor.SetRotation(GUI::Rotation::R90);
    CHECK(resistor.GetTerminalInward(0) == GUI::GridPoint{0, 1});
    resistor.SetMirrored(true);
    CHECK(resistor.GetTerminalInward(0) == GUI::GridPoint{0, -1});

    // Collector and emitter leads are vertical even though their terminals sit right of the middle
    const GUI::UIBJT bjt(Core::ComponentType::NPN, {0, 0}, GUI::Rotation::R0);
    CHECK(bjt.GetTerminalInward(0) == GUI::GridPoint{0, 1});
    CHECK(bjt.GetTerminalInward(1) == GUI::GridPoint{1, 0});
    CHECK(bjt.GetTerminalInward(2) == GUI::GridPoint{0, -1});

    // The supply terminal is at its middle, and its lead goes up to the bar
    const GUI::UIVCC supply({0, 0}, GUI::Rotation::R180);
    CHECK(supply.GetTerminalInward(0) == GUI::GridPoint{0, 1});
}

TEST_CASE("Controlled sources have their output vertical and their control pins on the left", "[ui_element]") {
    const GUI::UIControlledSource vcvs(Core::ComponentType::VCVS, {0, 0}, GUI::Rotation::R0);
    CHECK(vcvs.GetTerminals() == std::vector<GUI::GridPoint>{{0, -2}, {0, 2}, {-2, -1}, {-2, 1}});
    CHECK(vcvs.GetTerminalInward(2) == GUI::GridPoint{1, 0});
    // A current-controlled source follows a current elsewhere, so it only has its output
    const GUI::UIControlledSource cccs(Core::ComponentType::CCCS, {0, 0}, GUI::Rotation::R0);
    CHECK(cccs.GetTerminals() == std::vector<GUI::GridPoint>{{0, -2}, {0, 2}});
    CHECK(cccs.Contains({0.0f, 0.0f}));
    CHECK_FALSE(cccs.Contains({-1.5f, 0.0f}));
}

TEST_CASE("A behavioral source has its + on top and its - below, and labels what it drives", "[ui_element]") {
    GUI::UIBehavioralSource source(Core::ComponentType::BEHAVIORAL_VOLTAGE, {0, 0}, GUI::Rotation::R0);
    CHECK(source.GetTerminals() == std::vector<GUI::GridPoint>{{0, -2}, {0, 2}});
    CHECK(source.Contains({0.0f, 0.0f}));
    auto &component = static_cast<Core::BehavioralSource &>(source.GetComponent());
    CHECK(GUI::FormatBehavioralLabel(component) == "V=1");
    // A long expression is cut after 24 characters, which the part editor shows whole
    component.SetExpression("V(IN)*V(LO)*0.5 + 1m*tanh(V(IN))");
    CHECK(GUI::FormatBehavioralLabel(component) == "V=V(IN)*V(LO)*0.5 + 1m*tan\xE2\x80\xA6");
    const GUI::UIBehavioralSource current(Core::ComponentType::BEHAVIORAL_CURRENT, {0, 0}, GUI::Rotation::R0);
    CHECK(GUI::FormatBehavioralLabel(static_cast<const Core::BehavioralSource &>(current.GetComponent())) == "I=1m");
}

TEST_CASE("A potentiometer has its two ends on the sides and its wiper above, turning with it", "[ui_element]") {
    GUI::UIPotentiometer pot({5, 5}, GUI::Rotation::R0);
    CHECK(pot.GetComponent().GetType() == Core::ComponentType::POTENTIOMETER);
    CHECK(pot.GetTerminals() == std::vector<GUI::GridPoint>{{3, 5}, {7, 5}, {5, 3}});
    CHECK(pot.GetTerminalInward(0) == GUI::GridPoint{1, 0});
    CHECK(pot.GetTerminalInward(2) == GUI::GridPoint{0, 1});
    // The wiper lead is part of what is picked, and the space below the body is not
    CHECK(pot.Contains({5.0f, 3.5f}));
    CHECK_FALSE(pot.Contains({5.0f, 7.0f}));
    pot.SetRotation(GUI::Rotation::R90);
    CHECK(pot.GetTerminals() == std::vector<GUI::GridPoint>{{5, 3}, {5, 7}, {7, 5}});
}

TEST_CASE("A switch has two terminals like a resistor, and a push button is picked up to its button", "[ui_element]") {
    GUI::UISwitch toggle(Core::ComponentType::SWITCH, {5, 5}, GUI::Rotation::R0);
    CHECK(toggle.GetComponent().GetType() == Core::ComponentType::SWITCH);
    CHECK(toggle.GetTerminals() == std::vector<GUI::GridPoint>{{3, 5}, {7, 5}});
    CHECK(toggle.Contains({5.0f, 4.3f}));
    CHECK_FALSE(toggle.Contains({5.0f, 3.5f}));

    const GUI::UISwitch button(Core::ComponentType::PUSH_BUTTON, {5, 5}, GUI::Rotation::R0);
    CHECK(button.GetComponent().GetType() == Core::ComponentType::PUSH_BUTTON);
    CHECK(button.GetTerminals() == std::vector<GUI::GridPoint>{{3, 5}, {7, 5}});
    CHECK(button.Contains({5.0f, 3.8f}));
    CHECK_FALSE(button.Contains({5.0f, 3.0f}));
}

TEST_CASE("A voltage-controlled switch and a relay have the contact vertical and the control on the left",
          "[ui_element]") {
    for (const Core::ComponentType type : {Core::ComponentType::V_SWITCH, Core::ComponentType::RELAY}) {
        const GUI::UIControlledSwitch part(type, {0, 0}, GUI::Rotation::R0);
        CHECK(part.GetComponent().GetType() == type);
        CHECK(part.GetTerminals() == std::vector<GUI::GridPoint>{{0, -2}, {0, 2}, {-2, -1}, {-2, 1}});
        CHECK(part.GetTerminalInward(0) == GUI::GridPoint{0, 1});
        CHECK(part.GetTerminalInward(2) == GUI::GridPoint{1, 0});
        CHECK(part.Contains({-1.0f, 0.0f}));
        CHECK_FALSE(part.Contains({1.5f, 0.0f}));
    }
}

TEST_CASE("A transformer has the primary on the left and the secondary on the right", "[ui_element]") {
    GUI::UITransformer transformer({5, 5}, GUI::Rotation::R0);
    CHECK(transformer.GetComponent().GetType() == Core::ComponentType::TRANSFORMER);
    CHECK(transformer.GetTerminals() == std::vector<GUI::GridPoint>{{3, 4}, {3, 6}, {7, 4}, {7, 6}});
    CHECK(transformer.GetTerminalInward(0) == GUI::GridPoint{1, 0});
    CHECK(transformer.GetTerminalInward(2) == GUI::GridPoint{-1, 0});
    // Mirroring swaps the sides, and the dots stay with their windings
    transformer.SetMirrored(true);
    CHECK(transformer.GetTerminals() == std::vector<GUI::GridPoint>{{7, 4}, {7, 6}, {3, 4}, {3, 6}});
}

TEST_CASE("Op-amps list the output, the inputs and the supply pins", "[ui_element]") {
    GUI::UIOpAmp op_amp({0, 0}, GUI::Rotation::R0);
    CHECK(op_amp.GetTerminals() == std::vector<GUI::GridPoint>{{3, 0}, {-3, 1}, {-3, -1}, {0, -2}, {0, 2}});
    CHECK(op_amp.GetTerminalInward(0) == GUI::GridPoint{-1, 0});
    CHECK(op_amp.GetTerminalInward(3) == GUI::GridPoint{0, 1});
    // Mirroring left to right puts the inputs on the right
    op_amp.SetMirrored(true);
    CHECK(op_amp.GetTerminals()[1] == GUI::GridPoint{3, 1});
}

TEST_CASE("A gate has its inputs on the left and its output on the right", "[ui_element]") {
    const GUI::UIGate gate(Core::ComponentType::AND, {10, 10}, GUI::Rotation::R0);
    CHECK(gate.GetComponent().GetType() == Core::ComponentType::AND);
    CHECK(gate.GetTerminals() == std::vector<GUI::GridPoint>{{7, 9}, {7, 11}, {13, 10}});
    CHECK(gate.GetTerminalInward(0) == GUI::GridPoint{1, 0});
    CHECK(gate.GetTerminalInward(2) == GUI::GridPoint{-1, 0});
    CHECK(gate.Contains({10.0f, 10.0f}));
    CHECK_FALSE(gate.Contains({10.0f, 12.0f}));

    const GUI::UIGate inverter(Core::ComponentType::NOT, {0, 0}, GUI::Rotation::R0);
    CHECK(inverter.GetTerminals() == std::vector<GUI::GridPoint>{{-3, 0}, {3, 0}});
}

TEST_CASE("A gate with more inputs keeps A and B in place, adds the others below and centers the output",
          "[ui_element]") {
    GUI::UIGate gate(Core::ComponentType::NAND, {0, 0}, GUI::Rotation::R0);
    auto &part = static_cast<Core::LogicPart &>(gate.GetComponent());
    part.SetInputCount(3);
    // The body runs from y = -1.5 to 3.5, so its middle, where the output is, is at y = 1
    CHECK(gate.GetTerminals() == std::vector<GUI::GridPoint>{{-3, -1}, {-3, 1}, {-3, 3}, {3, 1}});
    part.SetInputCount(4);
    CHECK(gate.GetTerminals() == std::vector<GUI::GridPoint>{{-3, -1}, {-3, 1}, {-3, 3}, {-3, 5}, {3, 2}});
    part.SetInputCount(8);
    const std::vector<GUI::GridPoint> terminals = gate.GetTerminals();
    REQUIRE(terminals.size() == 9);
    CHECK(terminals[7] == GUI::GridPoint{-3, 13});
    CHECK(terminals[8] == GUI::GridPoint{3, 6});
    // Every input leads in along x, however far from the middle, and the output leads back
    for (std::size_t input = 0; input < 8; ++input) {
        CHECK(gate.GetTerminalInward(input) == GUI::GridPoint{1, 0});
    }
    CHECK(gate.GetTerminalInward(8) == GUI::GridPoint{-1, 0});
    // The body reaches the last input, so a click on it picks the gate, and nothing above the first one does
    CHECK(gate.Contains({0.0f, 13.0f}));
    CHECK_FALSE(gate.Contains({0.0f, 15.0f}));
    CHECK_FALSE(gate.Contains({0.0f, -2.5f}));
}

TEST_CASE("A flip-flop has its data and clock on the left, SET and RESET above and below, and Q and QN on the right",
          "[ui_element]") {
    const GUI::UIFlipFlop d_type(Core::ComponentType::D_FLIP_FLOP, {0, 0}, GUI::Rotation::R0);
    CHECK(d_type.GetTerminals() == std::vector<GUI::GridPoint>{{-3, -1}, {-3, 1}, {0, -3}, {0, 3}, {3, -1}, {3, 1}});
    CHECK(d_type.GetTerminalInward(2) == GUI::GridPoint{0, 1});
    CHECK(d_type.GetTerminalInward(3) == GUI::GridPoint{0, -1});

    const GUI::UIFlipFlop jk(Core::ComponentType::JK_FLIP_FLOP, {0, 0}, GUI::Rotation::R0);
    CHECK(jk.GetTerminals()
          == std::vector<GUI::GridPoint>{{-3, -2}, {-3, 2}, {-3, 0}, {0, -4}, {0, 4}, {3, -2}, {3, 2}});
}

TEST_CASE("Every gate and flip-flop has one terminal for each input and each output", "[ui_element]") {
    for (const Core::ComponentType type : {Core::ComponentType::AND,
                                           Core::ComponentType::OR,
                                           Core::ComponentType::NOT,
                                           Core::ComponentType::NAND,
                                           Core::ComponentType::NOR,
                                           Core::ComponentType::XOR,
                                           Core::ComponentType::XNOR,
                                           Core::ComponentType::BUFFER,
                                           Core::ComponentType::TRI_STATE_BUFFER,
                                           Core::ComponentType::D_FLIP_FLOP,
                                           Core::ComponentType::JK_FLIP_FLOP,
                                           Core::ComponentType::T_FLIP_FLOP,
                                           Core::ComponentType::SR_FLIP_FLOP}) {
        const std::unique_ptr<GUI::UIElement> part = GUI::CreateElement(type, {0, 0}, GUI::Rotation::R0);
        REQUIRE(part != nullptr);
        INFO(part->GetComponent().GetTypeName());
        CHECK(part->GetTerminals().size()
              == Core::GetLogicInputLabels(type).size() + Core::GetLogicOutputLabels(type).size());
    }
}

TEST_CASE("A part inside a block that follows a parameter shows the parameter as its value", "[ui_element]") {
    GUI::UIResistor resistor({0, 0}, GUI::Rotation::R0);
    Core::Component &component = resistor.GetComponent();
    component.SetValue(4700.0);
    CHECK(GUI::GetValueLabel(component) == "4.7k");
    component.SetValueExpression("{RTOP}");
    CHECK(GUI::GetValueLabel(component) == "{RTOP}");
}

TEST_CASE("A part that Monte Carlo varies shows its tolerance beside its value", "[ui_element]") {
    GUI::UIResistor resistor({0, 0}, GUI::Rotation::R0);
    Core::Component &component = resistor.GetComponent();
    component.SetValue(1000.0);
    CHECK(GUI::GetValueLabel(component) == "1k");
    component.SetTolerance(5.0);
    CHECK(GUI::GetValueLabel(component) == "1k ±5%");
    component.SetTolerance(2.5);
    CHECK(GUI::GetValueLabel(component) == "1k ±2.5%");
    // Inside a block the part follows a parameter and is not varied
    component.SetValueExpression("{RTOP}");
    CHECK(GUI::GetValueLabel(component) == "{RTOP}");
}

TEST_CASE("Ideal diodes, BJTs, and MOSFETs append an ideal tag to their schematic model label",
          "[ui_element][fidelity]") {
    TestSupport::HeadlessImGui gui;
    ImGui::NewFrame();
    GUI::SvgWriter svg;
    GUI::SvgCanvas canvas(svg, false);
    const GUI::ViewTransform view({0.0f, 0.0f}, {100.0f, 100.0f}, 20.0f);

    GUI::UIDiode diode(Core::ComponentType::DIODE, {0, 0}, GUI::Rotation::R0);
    diode.GetComponent().SetName("D1");
    diode.Draw(canvas, view, IM_COL32(255, 255, 255, 255), GUI::SymbolStyle::IEC);
    diode.GetComponent().SetFidelity(Core::ComponentFidelity::IDEAL);
    diode.Draw(canvas, view, IM_COL32(255, 255, 255, 255), GUI::SymbolStyle::IEC);

    GUI::UIBJT bjt(Core::ComponentType::NPN, {10, 0}, GUI::Rotation::R0);
    bjt.GetComponent().SetName("Q1");
    bjt.GetComponent().SetFidelity(Core::ComponentFidelity::IDEAL);
    bjt.Draw(canvas, view, IM_COL32(255, 255, 255, 255), GUI::SymbolStyle::IEC);

    GUI::UIMOSFET mosfet(Core::ComponentType::NMOS, {20, 0}, GUI::Rotation::R0);
    mosfet.GetComponent().SetName("M1");
    mosfet.GetComponent().SetFidelity(Core::ComponentFidelity::IDEAL);
    mosfet.Draw(canvas, view, IM_COL32(255, 255, 255, 255), GUI::SymbolStyle::IEC);

    ImGui::Render();
    gui.FinishFrame();

    const std::string output = svg.Finish({0.0, 0.0}, 600.0, 400.0);
    CHECK(output.contains(">1N4148<"));
    CHECK(output.contains(">1N4148 (ideal)<"));
    CHECK(output.contains(">2N3904 (ideal)<"));
    CHECK(output.contains(">2N7000 (ideal)<"));
}
