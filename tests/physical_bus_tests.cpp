/**
 * @file    physical_bus_tests.cpp
 * @brief   Tests for schematic physical bus connectivity, sub-bus slicing, diagnostics, and Nodalys simulation.
 */

#include "circuit/components/bus_tap.h"
#include "circuit/components/net_label.h"
#include "circuit/components/source.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "schematic/connectivity.h"
#include "schematic/element_factory.h"
#include "schematic/ready_blocks.h"
#include "schematic/schematic.h"
#include "simulation/circuit_checks.h"
#include "simulation/simulator.h"
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

void AddNetLabel(GUI::Schematic &schematic, const GUI::GridPoint point, const std::string_view net) {
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::NET_LABEL, point, GUI::Rotation::R0));
    static_cast<Core::NetLabel &>(schematic.GetElements().back()->GetComponent()).SetNet(std::string(net));
}

GUI::GridPoint AddBusTap(GUI::Schematic &schematic, const GUI::GridPoint bus_point, const std::string_view member) {
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::BUS_TAP, bus_point, GUI::Rotation::R0));
    GUI::UIElement &element = *schematic.GetElements().back();
    static_cast<Core::BusTap &>(element.GetComponent()).SetMember(std::string(member));
    return element.GetTerminals()[1];
}

const GUI::ReadyBlock &FindReadyBlock(const std::string_view title) {
    for (const GUI::ReadyBlock &block : GUI::GetReadyBlocks()) {
        if (block.Title == title) {
            return block;
        }
    }
    FAIL(std::format("Missing ready block {}", title));
    return GUI::GetReadyBlocks().front();
}

} // namespace

TEST_CASE("Physical bus wires stay isolated from crossing signal wires and expand tapped bits into distinct nodes",
          "[physical_bus]") {
    GUI::Schematic schematic;
    // Physical bus along y = 0 from x = 0 to x = 20, crossing a vertical signal wire at x = 6
    schematic.AddWire({0, 0}, {20, 0}, GUI::WireKind::BUS);
    schematic.AddWire({6, -4}, {6, 4}, GUI::WireKind::SIGNAL);
    AddNetLabel(schematic, {0, 0}, "Q[0..7]");

    // Opposite ends tap bit 0 (shorthand "0" and explicit "Q[0]"), while middle taps bit 1
    const GUI::GridPoint tap0_a = AddBusTap(schematic, {2, 0}, "0");
    const GUI::GridPoint tap0_b = AddBusTap(schematic, {18, 0}, "Q[0]");
    const GUI::GridPoint tap1 = AddBusTap(schematic, {10, 0}, "1");

    // Standalone scalar label "Q[0]" elsewhere in the schematic joins the bus bit too
    const GUI::GridPoint standalone_q0 = {30, 10};
    AddNetLabel(schematic, standalone_q0, "Q[0]");

    const GUI::Connectivity &connectivity = schematic.GetConnectivity();
    CHECK(connectivity.GetBusDiagnostics().empty());
    REQUIRE(connectivity.GetNode(tap0_a).has_value());
    CHECK(connectivity.GetNode(tap0_a) == connectivity.GetNode(tap0_b));
    CHECK(connectivity.GetNode(tap0_a) == connectivity.GetNode(standalone_q0));
    REQUIRE(connectivity.GetNode(tap1).has_value());
    CHECK(connectivity.GetNode(tap1) != connectivity.GetNode(tap0_a));
    // Crossing signal wire at (6, 0) was neither shorted to the bus nor merged with tap nodes
    REQUIRE(connectivity.GetNode({6, -4}).has_value());
    CHECK(connectivity.GetNode({6, -4}) != connectivity.GetNode(tap0_a));
    CHECK(connectivity.GetNode({6, -4}) != connectivity.GetNode(tap1));

    const Core::Circuit &circuit = schematic.GetCircuit();
    CHECK(circuit.FindNodeOfNet("Q[0]") == connectivity.GetNode(tap0_a));
    CHECK(circuit.FindNodeOfNet("Q[1]") == connectivity.GetNode(tap1));
}

TEST_CASE("Two disconnected labeled bus trunks connect matching bits, while unlabeled trunks stay isolated",
          "[physical_bus]") {
    GUI::Schematic schematic;
    // Labeled pair: COL[0..7] on two separated bus trunks
    schematic.AddWire({0, 0}, {8, 0}, GUI::WireKind::BUS);
    AddNetLabel(schematic, {0, 0}, "COL[0..7]");
    const GUI::GridPoint col3_left = AddBusTap(schematic, {4, 0}, "3");

    schematic.AddWire({20, 0}, {28, 0}, GUI::WireKind::BUS);
    AddNetLabel(schematic, {20, 0}, "COL[0..7]");
    const GUI::GridPoint col3_right = AddBusTap(schematic, {24, 0}, "3");

    // Two separate unlabeled bus trunks both using shorthand bit "0"
    schematic.AddWire({0, 10}, {8, 10}, GUI::WireKind::BUS);
    const GUI::GridPoint u1_a = AddBusTap(schematic, {2, 10}, "0");
    const GUI::GridPoint u1_b = AddBusTap(schematic, {6, 10}, "0");

    schematic.AddWire({20, 10}, {28, 10}, GUI::WireKind::BUS);
    const GUI::GridPoint u2_a = AddBusTap(schematic, {22, 10}, "0");

    const GUI::Connectivity &connectivity = schematic.GetConnectivity();
    CHECK(connectivity.GetBusDiagnostics().empty());
    CHECK(connectivity.GetNode(col3_left) == connectivity.GetNode(col3_right));
    CHECK(connectivity.GetNode(u1_a) == connectivity.GetNode(u1_b));
    CHECK(connectivity.GetNode(u1_a) != connectivity.GetNode(u2_a));
}

TEST_CASE("Chained sub-bus slice taps propagate members cleanly and invalid taps emit diagnostics", "[physical_bus]") {
    GUI::Schematic schematic;
    // Main bus trunk COL[0..7]
    schematic.AddWire({0, 0}, {16, 0}, GUI::WireKind::BUS);
    AddNetLabel(schematic, {0, 0}, "COL[0..7]");
    const GUI::GridPoint main_bit2 = AddBusTap(schematic, {4, 0}, "2");

    // Slice tap "0..3" feeds a secondary bus trunk starting at (10, -1)
    const GUI::GridPoint sub_entry = AddBusTap(schematic, {10, 0}, "0..3");
    schematic.AddWire(sub_entry, {sub_entry.X, -10}, GUI::WireKind::BUS);
    const GUI::GridPoint sub_bit2 = AddBusTap(schematic, {sub_entry.X, -6}, "2");

    // Bad taps: out-of-range index on labeled bus, and tap floating off any bus wire
    AddBusTap(schematic, {14, 0}, "9");
    AddBusTap(schematic, {40, 40}, "0");

    const GUI::Connectivity &connectivity = schematic.GetConnectivity();
    CHECK(connectivity.GetNode(sub_bit2) == connectivity.GetNode(main_bit2));
    CHECK(connectivity.GetBusDiagnostics().size() == 2);
}

TEST_CASE("A physical COL[0..3] bus connects logic sources to the octal VDMOS array under Nodalys",
          "[physical_bus][nodalys]") {
    const TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;

    auto group = GUI::MakeReadyBlock(FindReadyBlock("Octal NMOS VDMOS array"));
    REQUIRE(group);
    REQUIRE(group->Elements.size() == 1);
    group->Elements.front()->SetPosition({40, 0});
    schematic.MergeSubcircuits(std::move(group->Subcircuits), group->Elements);
    schematic.AddElement(std::move(group->Elements.front()));

    const GUI::UIElement &array_block = *schematic.GetElements().back();
    const auto &instance = static_cast<const Core::SubcircuitInstance &>(array_block.GetComponent());
    std::vector<GUI::GridPoint> gate_pins(4);
    std::vector<GUI::GridPoint> drain_pins(4);
    GUI::GridPoint src_pin{};
    for (std::size_t idx = 0; idx < instance.GetPins().size(); ++idx) {
        const std::string &pin = instance.GetPins()[idx];
        const GUI::GridPoint pt = array_block.GetTerminals()[idx];
        if (pin == "SRC") {
            src_pin = pt;
        }
        for (int ch = 0; ch < 4; ++ch) {
            if (pin == std::format("G{}", ch)) {
                gate_pins[static_cast<std::size_t>(ch)] = pt;
            } else if (pin == std::format("D{}", ch)) {
                drain_pins[static_cast<std::size_t>(ch)] = pt;
            }
        }
    }
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::GROUND, src_pin, GUI::Rotation::R0));

    // Vertical physical bus trunk at x = 20 labeled COL[0..3]
    schematic.AddWire({20, -20}, {20, 20}, GUI::WireKind::BUS);
    AddNetLabel(schematic, {20, -20}, "COL[0..3]");

    // Drive COL[0] = 5 V, COL[1] = 0 V, COL[2] = 5 V, COL[3] = 0 V onto the bus via taps, and tap to G0..G3
    for (int ch = 0; ch < 4; ++ch) {
        const int y = -20 + ch * 12;
        const std::string bit_sel = std::to_string(ch);
        const GUI::GridPoint drive_tap = AddBusTap(schematic, {20, y}, bit_sel);

        // Place source rotated 180 deg so terminal 0 (+) is at x = -8 and terminal 1 (-) is at x = -12
        auto vsrc = GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {-10, y}, GUI::Rotation::R180);
        auto &src = static_cast<Core::VoltageSource &>(vsrc->GetComponent());
        src.SetSourceType(Core::Source::SourceType::DC);
        src.SetValue((ch % 2 == 0) ? 5.0 : 0.0);
        const GUI::GridPoint pos = vsrc->GetTerminals()[0];
        const GUI::GridPoint neg = vsrc->GetTerminals()[1];
        schematic.AddElement(std::move(vsrc));
        schematic.AddElement(GUI::CreateElement(Core::ComponentType::GROUND, neg, GUI::Rotation::R0));
        schematic.AddWire(pos, {drive_tap.X, pos.Y});
        schematic.AddWire({drive_tap.X, pos.Y}, drive_tap);

        const GUI::GridPoint gate_tap = AddBusTap(schematic, {20, y + 4}, std::format("COL[{}]", ch));
        const int route_x = 26 + ch * 2;
        schematic.AddWire(gate_tap, {route_x, gate_tap.Y});
        schematic.AddWire({route_x, gate_tap.Y}, {route_x, gate_pins[static_cast<std::size_t>(ch)].Y});
        schematic.AddWire({route_x, gate_pins[static_cast<std::size_t>(ch)].Y},
                          gate_pins[static_cast<std::size_t>(ch)]);

        // 12 V / 100 Ohm load on each drain
        const int load_y = drain_pins[static_cast<std::size_t>(ch)].Y;
        const int drain_x = 120 + ch * 16;
        auto vcc = GUI::CreateElement(Core::ComponentType::VCC, {drain_x + 10, load_y}, GUI::Rotation::R0);
        static_cast<Core::VCC &>(vcc->GetComponent()).SetValue(12.0);
        const GUI::GridPoint vcc_pt = vcc->GetTerminals().front();
        schematic.AddElement(std::move(vcc));
        auto load = GUI::CreateElement(Core::ComponentType::RESISTOR, {drain_x, load_y}, GUI::Rotation::R0);
        load->GetComponent().SetValue(100.0);
        const GUI::GridPoint r0 = load->GetTerminals()[0];
        const GUI::GridPoint r1 = load->GetTerminals()[1];
        schematic.AddElement(std::move(load));
        schematic.AddWire(drain_pins[static_cast<std::size_t>(ch)], r0);
        schematic.AddWire(r1, vcc_pt);
    }

    CHECK(schematic.GetConnectivity().GetBusDiagnostics().empty());
    const Core::Circuit &circuit = schematic.GetCircuit();
    REQUIRE_FALSE(Core::CheckCircuit(circuit).has_value());
    const Core::OperatingPointRun run = Core::RunOperatingPoint(circuit);
    if (!run.Result) {
        FAIL(run.Result.error());
    }

    for (int ch = 0; ch < 4; ++ch) {
        const std::optional<int> d_node = schematic.GetConnectivity().GetNode(drain_pins[static_cast<std::size_t>(ch)]);
        REQUIRE(d_node);
        const double v_drain = run.Result->NodeVoltages[static_cast<std::size_t>(*d_node)];
        if (ch % 2 == 0) {
            CHECK(v_drain < 0.1);
        } else {
            CHECK(v_drain > 11.8);
        }
    }
}
