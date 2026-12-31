/**
 * @file    element_factory_tests.cpp
 * @brief   Tests for the part names and the part search.
 */

#include "schematic/element_factory.h"

#include "ui_elements/ui_flip_flop.h"
#include "ui_elements/ui_gate.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>

TEST_CASE("GetPartName names parts as the user reads them", "[element_factory]") {
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::VOLTAGE_SOURCE)) == "Voltage source");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::NMOS)) == "N-channel MOSFET");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::NJF)) == "N-channel JFET");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::PJF)) == "P-channel JFET");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::TRIODE)) == "Vacuum tube triode");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::OP_AMP)) == "Op-amp");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::PUSH_BUTTON)) == "Push button");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::SPDT)) == "SPDT switch");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::DPDT)) == "DPDT switch");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::TPDT)) == "3PDT switch");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::V_SWITCH)) == "Voltage-controlled switch");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::RELAY)) == "Relay");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::FUSE)) == "Fuse");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::TRANSMISSION_LINE)) == "Transmission line");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::TOUCHSTONE_TWO_PORT)) == "Touchstone two-port (.s2p)");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::RF_BLOCK)) == "RF IC block");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::NAND)) == "NAND gate");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::JK_FLIP_FLOP)) == "JK flip-flop");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::CLOCK)) == "Clock");
    CHECK(std::string(GUI::GetPartName(Core::ComponentType::LOGIC_INPUT)) == "Logic input");
}

TEST_CASE("FindParts ignores case, spaces and punctuation", "[element_factory]") {
    using Core::ComponentType;
    CHECK(GUI::FindParts("mos") == std::vector{ComponentType::NMOS, ComponentType::PMOS});
    CHECK(GUI::FindParts("jfet") == std::vector{ComponentType::NJF, ComponentType::PJF});
    CHECK(GUI::FindParts("j201") == std::vector{ComponentType::NJF});
    CHECK(GUI::FindParts("2n5457") == std::vector{ComponentType::NJF});
    CHECK(GUI::FindParts("j175") == std::vector{ComponentType::PJF});
    CHECK(GUI::FindParts("OPAMP") == std::vector{ComponentType::OP_AMP});
    CHECK(GUI::FindParts("zener diode") == std::vector{ComponentType::ZENER_DIODE});
    CHECK(GUI::FindParts("relay") == std::vector{ComponentType::RELAY});
    CHECK(GUI::FindParts("fuse") == std::vector{ComponentType::FUSE});
    CHECK(GUI::FindParts("thyristor") == std::vector{ComponentType::THYRISTOR});
    CHECK(GUI::FindParts("scr") == std::vector{ComponentType::THYRISTOR});
    CHECK(GUI::FindParts("triac") == std::vector{ComponentType::TRIAC});
    CHECK(GUI::FindParts("gto") == std::vector{ComponentType::OTA_BUFFER, ComponentType::GTO});
    CHECK(GUI::FindParts("igbt") == std::vector{ComponentType::IGBT});
    CHECK(GUI::FindParts("triode") == std::vector{ComponentType::TRIODE});
    CHECK(GUI::FindParts("12ax7") == std::vector{ComponentType::TRIODE});
    CHECK(GUI::FindParts("pentode") == std::vector{ComponentType::PENTODE});
    CHECK(GUI::FindParts("el34") == std::vector{ComponentType::PENTODE});
    CHECK(GUI::FindParts("6l6gc") == std::vector{ComponentType::PENTODE});
    CHECK(GUI::FindParts("diac") == std::vector{ComponentType::DIAC});
    CHECK(GUI::FindParts("transmission line") == std::vector{ComponentType::TRANSMISSION_LINE});
    CHECK(GUI::FindParts("touchstone")
          == std::vector{ComponentType::TOUCHSTONE_ONE_PORT, ComponentType::TOUCHSTONE_TWO_PORT});
    CHECK(GUI::FindParts("s2p") == std::vector{ComponentType::TOUCHSTONE_TWO_PORT});
    CHECK(GUI::FindParts("rf ic") == std::vector{ComponentType::RF_BLOCK});
    CHECK(GUI::FindParts("controlled switch") == std::vector{ComponentType::V_SWITCH});
    CHECK(GUI::FindParts("spdt") == std::vector{ComponentType::SPDT});
    CHECK(GUI::FindParts("dpdt") == std::vector{ComponentType::DPDT});
    CHECK(GUI::FindParts("3pdt") == std::vector{ComponentType::TPDT});
    CHECK(GUI::FindParts("changeover") == std::vector{ComponentType::SPDT, ComponentType::DPDT, ComponentType::TPDT});
    CHECK(GUI::FindParts("bypass") == std::vector{ComponentType::DPDT, ComponentType::TPDT});
    CHECK(GUI::FindParts("dual pot") == std::vector{ComponentType::DUAL_POTENTIOMETER});
    CHECK(GUI::FindParts("dual-gang") == std::vector{ComponentType::DUAL_POTENTIOMETER});
    CHECK(GUI::FindParts("stereo pot") == std::vector{ComponentType::DUAL_POTENTIOMETER});
    CHECK(GUI::FindParts("potentiometer")
          == std::vector{ComponentType::POTENTIOMETER, ComponentType::DUAL_POTENTIOMETER});
    CHECK(GUI::FindParts("and") == std::vector{ComponentType::COMPANDER, ComponentType::AND, ComponentType::NAND});
    CHECK(GUI::FindParts("inverter") == std::vector{ComponentType::CHARGE_PUMP, ComponentType::NOT});
    CHECK(GUI::FindParts("clock") == std::vector{ComponentType::BBD_CLOCK_DRIVER, ComponentType::CLOCK});
    CHECK(GUI::FindParts("compander") == std::vector{ComponentType::COMPANDER});
    CHECK(GUI::FindParts("ne570") == std::vector{ComponentType::COMPANDER});
    CHECK(GUI::FindParts("ota") == std::vector{ComponentType::OTA, ComponentType::OTA_BUFFER});
    CHECK(GUI::FindParts("ota buffer") == std::vector{ComponentType::OTA_BUFFER});
    CHECK(GUI::FindParts("darlington") == std::vector{ComponentType::OTA_BUFFER});
    CHECK(GUI::FindParts("lm13700") == std::vector{ComponentType::OTA, ComponentType::OTA_BUFFER});
    CHECK(GUI::FindParts("ca3080") == std::vector{ComponentType::OTA});
    CHECK(GUI::FindParts("ca3094") == std::vector{ComponentType::OTA});
    CHECK(GUI::FindParts("comparator") == std::vector{ComponentType::COMPARATOR});
    CHECK(GUI::FindParts("lm311") == std::vector{ComponentType::COMPARATOR});
    CHECK(GUI::FindParts("lm393") == std::vector{ComponentType::COMPARATOR});
    CHECK(GUI::FindParts("lm339") == std::vector{ComponentType::COMPARATOR});
    CHECK(GUI::FindParts("tlv3501") == std::vector{ComponentType::COMPARATOR});
    CHECK(GUI::FindParts("lm317") == std::vector{ComponentType::LINEAR_REGULATOR});
    CHECK(GUI::FindParts("7805") == std::vector{ComponentType::LINEAR_REGULATOR});
    CHECK(GUI::FindParts("linear regulator") == std::vector{ComponentType::LINEAR_REGULATOR});
    CHECK(GUI::FindParts("logic input") == std::vector{ComponentType::LOGIC_INPUT});
    CHECK(GUI::FindParts("block pin") == std::vector{ComponentType::PIN});
    CHECK(GUI::FindParts("bus tap") == std::vector{ComponentType::BUS_TAP});
    CHECK(GUI::FindParts("loop probe") == std::vector{ComponentType::LOOP_PROBE});
    CHECK(GUI::FindParts("flip flop")
          == std::vector{ComponentType::D_FLIP_FLOP,
                         ComponentType::JK_FLIP_FLOP,
                         ComponentType::T_FLIP_FLOP,
                         ComponentType::SR_FLIP_FLOP});
    CHECK(GUI::FindParts("behavioral")
          == std::vector{ComponentType::BEHAVIORAL_VOLTAGE, ComponentType::BEHAVIORAL_CURRENT});
    CHECK(GUI::FindParts("xyz").empty());

    SECTION("type names count too") {
        CHECK(GUI::FindParts("nmos") == std::vector{ComponentType::NMOS});
        CHECK(GUI::FindParts("njf") == std::vector{ComponentType::NJF});
        CHECK(GUI::FindParts("pjf") == std::vector{ComponentType::PJF});
    }
    SECTION("an empty query lists every part") {
        const std::vector<ComponentType> all = GUI::FindParts("");
        CHECK(all.size() == 79);
        CHECK(std::ranges::contains(all, ComponentType::COMPARATOR));
        CHECK(std::ranges::contains(all, ComponentType::DUAL_POTENTIOMETER));
        CHECK(std::ranges::contains(all, ComponentType::BBD));
        CHECK(std::ranges::contains(all, ComponentType::BBD_CLOCK_DRIVER));
        CHECK(std::ranges::contains(all, ComponentType::COMPANDER));
        CHECK(std::ranges::contains(all, ComponentType::OTA));
        CHECK(std::ranges::contains(all, ComponentType::OTA_BUFFER));
        CHECK(std::ranges::contains(all, ComponentType::LINEAR_REGULATOR));
        CHECK(std::ranges::contains(all, ComponentType::CHARGE_PUMP));
        CHECK(std::ranges::contains(all, ComponentType::DUAL_RAIL_CHARGE_PUMP));
        CHECK(std::ranges::contains(all, ComponentType::TRIODE));
        CHECK(std::ranges::contains(all, ComponentType::PENTODE));
        CHECK(std::ranges::contains(all, ComponentType::SPDT));
        CHECK(std::ranges::contains(all, ComponentType::DPDT));
        CHECK(std::ranges::contains(all, ComponentType::TPDT));
        CHECK(std::ranges::contains(all, ComponentType::NJF));
        CHECK(std::ranges::contains(all, ComponentType::PJF));
        CHECK(std::ranges::contains(all, ComponentType::LAPLACE_BLOCK));
        CHECK(std::ranges::contains(all, ComponentType::Z_DOMAIN_BLOCK));
        CHECK(std::ranges::contains(all, ComponentType::RF_BLOCK));
        CHECK(std::ranges::contains(all, ComponentType::BUS_TAP));
        CHECK(std::ranges::contains(all, ComponentType::TRI_STATE_BUFFER));
        CHECK(std::ranges::contains(all, ComponentType::RESISTOR));
        CHECK(std::ranges::contains(all, ComponentType::TRANSMISSION_LINE));
        CHECK(std::ranges::contains(all, ComponentType::TOUCHSTONE_ONE_PORT));
        CHECK(std::ranges::contains(all, ComponentType::TOUCHSTONE_TWO_PORT));
        CHECK(std::ranges::contains(all, ComponentType::THYRISTOR));
        CHECK(std::ranges::contains(all, ComponentType::TRIAC));
        CHECK(std::ranges::contains(all, ComponentType::GTO));
        CHECK(std::ranges::contains(all, ComponentType::IGBT));
        CHECK(std::ranges::contains(all, ComponentType::DIAC));
        CHECK(std::ranges::contains(all, ComponentType::CLOCK));
        CHECK(std::ranges::contains(all, ComponentType::LOGIC_INPUT));
        CHECK(std::ranges::contains(all, ComponentType::LOOP_PROBE));
    }
}

TEST_CASE("Gates and flip-flops are drawn by symbols of their own", "[element_factory]") {
    for (const Core::ComponentType type : {Core::ComponentType::AND,
                                           Core::ComponentType::OR,
                                           Core::ComponentType::NOT,
                                           Core::ComponentType::NAND,
                                           Core::ComponentType::NOR,
                                           Core::ComponentType::XOR,
                                           Core::ComponentType::XNOR,
                                           Core::ComponentType::BUFFER}) {
        const std::unique_ptr<GUI::UIElement> gate = GUI::CreateElement(type, {0, 0}, GUI::Rotation::R0);
        CHECK(dynamic_cast<const GUI::UIGate *>(gate.get()) != nullptr);
        CHECK(gate->GetComponent().GetType() == type);
    }
    for (const Core::ComponentType type : {Core::ComponentType::D_FLIP_FLOP,
                                           Core::ComponentType::JK_FLIP_FLOP,
                                           Core::ComponentType::T_FLIP_FLOP,
                                           Core::ComponentType::SR_FLIP_FLOP}) {
        const std::unique_ptr<GUI::UIElement> flip_flop = GUI::CreateElement(type, {0, 0}, GUI::Rotation::R0);
        CHECK(dynamic_cast<const GUI::UIFlipFlop *>(flip_flop.get()) != nullptr);
        CHECK(flip_flop->GetComponent().GetType() == type);
    }
}

TEST_CASE("Every component type creates an element of its own type", "[element_factory]") {
    for (int index = 0; index <= static_cast<int>(Core::LAST_COMPONENT_TYPE); ++index) {
        const auto type = static_cast<Core::ComponentType>(index);
        CAPTURE(Core::GetTypeName(type));
        const std::unique_ptr<GUI::UIElement> element = GUI::CreateElement(type, {0, 0}, GUI::Rotation::R0);
        REQUIRE(element != nullptr);
        CHECK(element->GetComponent().GetType() == type);
    }
}
