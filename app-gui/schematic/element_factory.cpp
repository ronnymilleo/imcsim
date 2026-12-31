/**
 * @file    element_factory.cpp
 * @brief   Creates the schematic element that matches a component type, and names each kind of part for the user.
 */

#include "schematic/element_factory.h"

#include "ui_elements/ui_bbd.h"
#include "ui_elements/ui_bbd_clock_driver.h"
#include "ui_elements/ui_behavioral_source.h"
#include "ui_elements/ui_bjt.h"
#include "ui_elements/ui_bus_tap.h"
#include "ui_elements/ui_capacitor.h"
#include "ui_elements/ui_changeover_switch.h"
#include "ui_elements/ui_charge_pump.h"
#include "ui_elements/ui_clock.h"
#include "ui_elements/ui_compander.h"
#include "ui_elements/ui_comparator.h"
#include "ui_elements/ui_controlled_source.h"
#include "ui_elements/ui_controlled_switch.h"
#include "ui_elements/ui_current_source.h"
#include "ui_elements/ui_diac.h"
#include "ui_elements/ui_diode.h"
#include "ui_elements/ui_dual_potentiometer.h"
#include "ui_elements/ui_dual_rail_charge_pump.h"
#include "ui_elements/ui_flip_flop.h"
#include "ui_elements/ui_fuse.h"
#include "ui_elements/ui_gate.h"
#include "ui_elements/ui_ground.h"
#include "ui_elements/ui_igbt.h"
#include "ui_elements/ui_inductor.h"
#include "ui_elements/ui_initial_voltage.h"
#include "ui_elements/ui_jfet.h"
#include "ui_elements/ui_linear_regulator.h"
#include "ui_elements/ui_logic_input.h"
#include "ui_elements/ui_logic_output.h"
#include "ui_elements/ui_loop_probe.h"
#include "ui_elements/ui_mosfet.h"
#include "ui_elements/ui_net_label.h"
#include "ui_elements/ui_nodeset.h"
#include "ui_elements/ui_op_amp.h"
#include "ui_elements/ui_ota.h"
#include "ui_elements/ui_ota_buffer.h"
#include "ui_elements/ui_pentode.h"
#include "ui_elements/ui_potentiometer.h"
#include "ui_elements/ui_resistor.h"
#include "ui_elements/ui_rf_block.h"
#include "ui_elements/ui_seven_segment.h"
#include "ui_elements/ui_subcircuit.h"
#include "ui_elements/ui_subcircuit_pin.h"
#include "ui_elements/ui_switch.h"
#include "ui_elements/ui_thyristor.h"
#include "ui_elements/ui_touchstone_block.h"
#include "ui_elements/ui_transfer_function_block.h"
#include "ui_elements/ui_transformer.h"
#include "ui_elements/ui_transmission_line.h"
#include "ui_elements/ui_triode.h"
#include "ui_elements/ui_vcc.h"
#include "ui_elements/ui_voltage_source.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <type_traits>

namespace GUI {

namespace {

/// Builds the element of one kind of part; every entry of ELEMENT_FACTORIES points to one.
using ElementMaker = std::unique_ptr<UIElement> (*)(Core::ComponentType, GridPoint, Rotation);

/**
 * @struct  ElementFactory
 * @brief   The schematic element a component type is drawn and edited with.
 */
struct ElementFactory {
    Core::ComponentType Type;
    ElementMaker Create;
};

/**
 * @struct  PartInfo
 * @brief   How a kind of part is named to the user.
 */
struct PartInfo {
    Core::ComponentType Type;
    const char *Name;
    std::string_view Keywords = {};
};

constexpr auto PARTS = std::to_array<PartInfo>({
    {Core::ComponentType::RESISTOR, "Resistor"},
    {Core::ComponentType::CAPACITOR, "Capacitor"},
    {Core::ComponentType::INDUCTOR, "Inductor"},
    {Core::ComponentType::GROUND, "Ground"},
    {Core::ComponentType::VCC, "VCC supply"},
    {Core::ComponentType::VOLTAGE_SOURCE, "Voltage source"},
    {Core::ComponentType::CURRENT_SOURCE, "Current source"},
    {Core::ComponentType::DIODE, "Diode"},
    {Core::ComponentType::ZENER_DIODE, "Zener diode"},
    {Core::ComponentType::LED, "LED"},
    {Core::ComponentType::NPN, "NPN transistor"},
    {Core::ComponentType::PNP, "PNP transistor"},
    {Core::ComponentType::NMOS, "N-channel MOSFET"},
    {Core::ComponentType::PMOS, "P-channel MOSFET"},
    {Core::ComponentType::NJF, "N-channel JFET", "j201 2n5457 2n5458 bf245b"},
    {Core::ComponentType::PJF, "P-channel JFET", "j175 2n5460"},
    {Core::ComponentType::IGBT, "IGBT"},
    {Core::ComponentType::TRIODE, "Vacuum tube triode", "triode tube valve 12ax7 ecc83 12au7 ecc82 12at7 ecc81 6sn7"},
    {Core::ComponentType::PENTODE,
     "Vacuum tube pentode",
     "pentode tetrode beam power tube valve el34 6l6 6l6gc el84 6v6 6v6gt"},
    {Core::ComponentType::BBD,
     "Bucket-brigade delay (BBD)",
     "bbd bucket brigade delay chorus flanger mn3007 mn3207 mn3005 mn3205 mn3008 mn3208 sad1024 analog audio"},
    {Core::ComponentType::BBD_CLOCK_DRIVER,
     "BBD clock driver",
     "bbd clock driver oscillator mn3101 mn3102 two phase cp1 cp2 vgg chorus flanger analog audio"},
    {Core::ComponentType::COMPANDER,
     "Compander",
     "compander compressor expander ne570 sa571 v571 bbd delay audio noise reduction crect"},
    {Core::ComponentType::OTA,
     "OTA (transconductance amp)",
     "ota operational transconductance amplifier lm13700 ca3080 ca3094 vca vcf iabc audio synth"},
    {Core::ComponentType::OTA_BUFFER,
     "OTA Darlington buffer",
     "ota buffer darlington lm13700 emitter follower output stage audio synth"},
    {Core::ComponentType::COMPARATOR,
     "Comparator",
     "comparator lm311 lm393 lm339 tlv3501 open collector push pull hysteresis voltage"},
    {Core::ComponentType::LINEAR_REGULATOR,
     "Linear regulator",
     "linear voltage regulator ldo 7805 7812 7815 78l05 78l12 78l15 7912 7915 lm317 power supply"},
    {Core::ComponentType::CHARGE_PUMP,
     "Charge pump",
     "charge pump dc-dc doubler inverter lt1054 tc1044 tc1044scpa max1044 voltage converter power 18v 15v"},
    {Core::ComponentType::DUAL_RAIL_CHARGE_PUMP,
     "Dual-rail charge pump",
     "dual rail charge pump dc-dc bipolar split supply lt1054 tc1044 tc1044scpa max1044 icl7660s klon 18v -9v"},
    {Core::ComponentType::VCVS, "VCVS (E)"},
    {Core::ComponentType::VCCS, "VCCS (G)"},
    {Core::ComponentType::CCCS, "CCCS (F)"},
    {Core::ComponentType::CCVS, "CCVS (H)"},
    {Core::ComponentType::BEHAVIORAL_VOLTAGE, "Behavioral voltage source (B)"},
    {Core::ComponentType::BEHAVIORAL_CURRENT, "Behavioral current source (B)"},
    {Core::ComponentType::OP_AMP, "Op-amp"},
    {Core::ComponentType::NET_LABEL, "Net label"},
    {Core::ComponentType::BUS_TAP, "Bus tap"},
    {Core::ComponentType::INITIAL_VOLTAGE, "Initial voltage"},
    {Core::ComponentType::NODESET, "Nodeset"},
    {Core::ComponentType::PIN, "Block pin"},
    {Core::ComponentType::LOOP_PROBE, "Loop probe"},
    {Core::ComponentType::POTENTIOMETER, "Potentiometer"},
    {Core::ComponentType::DUAL_POTENTIOMETER, "Dual-gang potentiometer", "dual pot dual-gang stereo pot potentiometer"},
    {Core::ComponentType::SWITCH, "Switch"},
    {Core::ComponentType::PUSH_BUTTON, "Push button"},
    {Core::ComponentType::SPDT, "SPDT switch", "spdt toggle changeover selector single pole double throw"},
    {Core::ComponentType::DPDT, "DPDT switch", "dpdt toggle changeover bypass selector double pole double throw"},
    {Core::ComponentType::TPDT,
     "3PDT switch",
     "3pdt tpdt toggle changeover bypass footswitch led pedal selector three pole double throw"},
    {Core::ComponentType::V_SWITCH, "Voltage-controlled switch"},
    {Core::ComponentType::RELAY, "Relay"},
    {Core::ComponentType::FUSE, "Fuse"},
    {Core::ComponentType::THYRISTOR, "Thyristor (SCR)"},
    {Core::ComponentType::TRIAC, "TRIAC"},
    {Core::ComponentType::GTO, "GTO"},
    {Core::ComponentType::DIAC, "DIAC"},
    {Core::ComponentType::TRANSFORMER, "Transformer"},
    {Core::ComponentType::TRANSMISSION_LINE, "Transmission line"},
    {Core::ComponentType::TOUCHSTONE_ONE_PORT, "Touchstone one-port (.s1p)"},
    {Core::ComponentType::TOUCHSTONE_TWO_PORT, "Touchstone two-port (.s2p)"},
    {Core::ComponentType::LAPLACE_BLOCK, "Laplace block H(s)"},
    {Core::ComponentType::Z_DOMAIN_BLOCK, "Z-domain block H(z)"},
    {Core::ComponentType::RF_BLOCK, "RF IC block"},
    {Core::ComponentType::AND, "AND gate"},
    {Core::ComponentType::OR, "OR gate"},
    {Core::ComponentType::NOT, "NOT gate (inverter)"},
    {Core::ComponentType::NAND, "NAND gate"},
    {Core::ComponentType::NOR, "NOR gate"},
    {Core::ComponentType::XOR, "XOR gate"},
    {Core::ComponentType::XNOR, "XNOR gate"},
    {Core::ComponentType::BUFFER, "Buffer"},
    {Core::ComponentType::TRI_STATE_BUFFER, "Tri-state buffer"},
    {Core::ComponentType::D_FLIP_FLOP, "D flip-flop"},
    {Core::ComponentType::JK_FLIP_FLOP, "JK flip-flop"},
    {Core::ComponentType::T_FLIP_FLOP, "T flip-flop"},
    {Core::ComponentType::SR_FLIP_FLOP, "SR flip-flop"},
    {Core::ComponentType::CLOCK, "Clock"},
    {Core::ComponentType::LOGIC_INPUT, "Logic input"},
    {Core::ComponentType::LOGIC_OUTPUT, "Logic output"},
    {Core::ComponentType::SEVEN_SEGMENT, "7-segment display"},
});

/**
 * @brief   Creates an element of class T, passing the component type only to the classes that draw several kinds.
 */
template <typename T>
std::unique_ptr<UIElement>
MakeElement([[maybe_unused]] const Core::ComponentType type, const GridPoint position, const Rotation rotation) {
    if constexpr (std::is_constructible_v<T, Core::ComponentType, GridPoint, Rotation>) {
        return std::make_unique<T>(type, position, rotation);
    } else {
        return std::make_unique<T>(position, rotation);
    }
}

constexpr auto ELEMENT_FACTORIES = std::to_array<ElementFactory>({
    {.Type = Core::ComponentType::RESISTOR, .Create = &MakeElement<UIResistor>},
    {.Type = Core::ComponentType::CAPACITOR, .Create = &MakeElement<UICapacitor>},
    {.Type = Core::ComponentType::INDUCTOR, .Create = &MakeElement<UIInductor>},
    {.Type = Core::ComponentType::GROUND, .Create = &MakeElement<UIGround>},
    {.Type = Core::ComponentType::VCC, .Create = &MakeElement<UIVCC>},
    {.Type = Core::ComponentType::VOLTAGE_SOURCE, .Create = &MakeElement<UIVoltageSource>},
    {.Type = Core::ComponentType::CURRENT_SOURCE, .Create = &MakeElement<UICurrentSource>},
    {.Type = Core::ComponentType::DIODE, .Create = &MakeElement<UIDiode>},
    {.Type = Core::ComponentType::ZENER_DIODE, .Create = &MakeElement<UIDiode>},
    {.Type = Core::ComponentType::LED, .Create = &MakeElement<UIDiode>},
    {.Type = Core::ComponentType::NPN, .Create = &MakeElement<UIBJT>},
    {.Type = Core::ComponentType::PNP, .Create = &MakeElement<UIBJT>},
    {.Type = Core::ComponentType::NMOS, .Create = &MakeElement<UIMOSFET>},
    {.Type = Core::ComponentType::PMOS, .Create = &MakeElement<UIMOSFET>},
    {.Type = Core::ComponentType::NJF, .Create = &MakeElement<UIJFET>},
    {.Type = Core::ComponentType::PJF, .Create = &MakeElement<UIJFET>},
    {.Type = Core::ComponentType::IGBT, .Create = &MakeElement<UIIGBT>},
    {.Type = Core::ComponentType::TRIODE, .Create = &MakeElement<UITriode>},
    {.Type = Core::ComponentType::PENTODE, .Create = &MakeElement<UIPentode>},
    {.Type = Core::ComponentType::BBD, .Create = &MakeElement<UIBbd>},
    {.Type = Core::ComponentType::BBD_CLOCK_DRIVER, .Create = &MakeElement<UIBbdClockDriver>},
    {.Type = Core::ComponentType::COMPANDER, .Create = &MakeElement<UICompander>},
    {.Type = Core::ComponentType::OTA, .Create = &MakeElement<UIOta>},
    {.Type = Core::ComponentType::OTA_BUFFER, .Create = &MakeElement<UIOtaBuffer>},
    {.Type = Core::ComponentType::COMPARATOR, .Create = &MakeElement<UIComparator>},
    {.Type = Core::ComponentType::LINEAR_REGULATOR, .Create = &MakeElement<UILinearRegulator>},
    {.Type = Core::ComponentType::CHARGE_PUMP, .Create = &MakeElement<UIChargePump>},
    {.Type = Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, .Create = &MakeElement<UIDualRailChargePump>},
    {.Type = Core::ComponentType::VCVS, .Create = &MakeElement<UIControlledSource>},
    {.Type = Core::ComponentType::VCCS, .Create = &MakeElement<UIControlledSource>},
    {.Type = Core::ComponentType::CCCS, .Create = &MakeElement<UIControlledSource>},
    {.Type = Core::ComponentType::CCVS, .Create = &MakeElement<UIControlledSource>},
    {.Type = Core::ComponentType::BEHAVIORAL_VOLTAGE, .Create = &MakeElement<UIBehavioralSource>},
    {.Type = Core::ComponentType::BEHAVIORAL_CURRENT, .Create = &MakeElement<UIBehavioralSource>},
    {.Type = Core::ComponentType::OP_AMP, .Create = &MakeElement<UIOpAmp>},
    {.Type = Core::ComponentType::SUBCIRCUIT, .Create = &MakeElement<UISubcircuit>},
    {.Type = Core::ComponentType::NET_LABEL, .Create = &MakeElement<UINetLabel>},
    {.Type = Core::ComponentType::BUS_TAP, .Create = &MakeElement<UIBusTap>},
    {.Type = Core::ComponentType::INITIAL_VOLTAGE, .Create = &MakeElement<UIInitialVoltage>},
    {.Type = Core::ComponentType::NODESET, .Create = &MakeElement<UINodeset>},
    {.Type = Core::ComponentType::PIN, .Create = &MakeElement<UISubcircuitPin>},
    {.Type = Core::ComponentType::LOOP_PROBE, .Create = &MakeElement<UILoopProbe>},
    {.Type = Core::ComponentType::POTENTIOMETER, .Create = &MakeElement<UIPotentiometer>},
    {.Type = Core::ComponentType::DUAL_POTENTIOMETER, .Create = &MakeElement<UIDualPotentiometer>},
    {.Type = Core::ComponentType::SWITCH, .Create = &MakeElement<UISwitch>},
    {.Type = Core::ComponentType::PUSH_BUTTON, .Create = &MakeElement<UISwitch>},
    {.Type = Core::ComponentType::SPDT, .Create = &MakeElement<UIChangeoverSwitch>},
    {.Type = Core::ComponentType::DPDT, .Create = &MakeElement<UIChangeoverSwitch>},
    {.Type = Core::ComponentType::TPDT, .Create = &MakeElement<UIChangeoverSwitch>},
    {.Type = Core::ComponentType::V_SWITCH, .Create = &MakeElement<UIControlledSwitch>},
    {.Type = Core::ComponentType::RELAY, .Create = &MakeElement<UIControlledSwitch>},
    {.Type = Core::ComponentType::FUSE, .Create = &MakeElement<UIFuse>},
    {.Type = Core::ComponentType::THYRISTOR, .Create = &MakeElement<UIThyristor>},
    {.Type = Core::ComponentType::TRIAC, .Create = &MakeElement<UIThyristor>},
    {.Type = Core::ComponentType::GTO, .Create = &MakeElement<UIThyristor>},
    {.Type = Core::ComponentType::DIAC, .Create = &MakeElement<UIDiac>},
    {.Type = Core::ComponentType::TRANSFORMER, .Create = &MakeElement<UITransformer>},
    {.Type = Core::ComponentType::TRANSMISSION_LINE, .Create = &MakeElement<UITransmissionLine>},
    {.Type = Core::ComponentType::TOUCHSTONE_ONE_PORT, .Create = &MakeElement<UITouchstoneBlock>},
    {.Type = Core::ComponentType::TOUCHSTONE_TWO_PORT, .Create = &MakeElement<UITouchstoneBlock>},
    {.Type = Core::ComponentType::LAPLACE_BLOCK, .Create = &MakeElement<UITransferFunctionBlock>},
    {.Type = Core::ComponentType::Z_DOMAIN_BLOCK, .Create = &MakeElement<UITransferFunctionBlock>},
    {.Type = Core::ComponentType::RF_BLOCK, .Create = &MakeElement<UIRfBlock>},
    {.Type = Core::ComponentType::AND, .Create = &MakeElement<UIGate>},
    {.Type = Core::ComponentType::OR, .Create = &MakeElement<UIGate>},
    {.Type = Core::ComponentType::NOT, .Create = &MakeElement<UIGate>},
    {.Type = Core::ComponentType::NAND, .Create = &MakeElement<UIGate>},
    {.Type = Core::ComponentType::NOR, .Create = &MakeElement<UIGate>},
    {.Type = Core::ComponentType::XOR, .Create = &MakeElement<UIGate>},
    {.Type = Core::ComponentType::XNOR, .Create = &MakeElement<UIGate>},
    {.Type = Core::ComponentType::BUFFER, .Create = &MakeElement<UIGate>},
    {.Type = Core::ComponentType::TRI_STATE_BUFFER, .Create = &MakeElement<UIGate>},
    {.Type = Core::ComponentType::D_FLIP_FLOP, .Create = &MakeElement<UIFlipFlop>},
    {.Type = Core::ComponentType::JK_FLIP_FLOP, .Create = &MakeElement<UIFlipFlop>},
    {.Type = Core::ComponentType::T_FLIP_FLOP, .Create = &MakeElement<UIFlipFlop>},
    {.Type = Core::ComponentType::SR_FLIP_FLOP, .Create = &MakeElement<UIFlipFlop>},
    {.Type = Core::ComponentType::CLOCK, .Create = &MakeElement<UIClock>},
    {.Type = Core::ComponentType::LOGIC_INPUT, .Create = &MakeElement<UILogicInput>},
    {.Type = Core::ComponentType::LOGIC_OUTPUT, .Create = &MakeElement<UILogicOutput>},
    {.Type = Core::ComponentType::SEVEN_SEGMENT, .Create = &MakeElement<UISevenSegment>},
});

} // namespace

/**
 * @brief   Creates an element, with its simulation component, for a component type.
 * @param[in] type      Kind of component.
 * @param[in] position  Grid position in world units.
 * @param[in] rotation  Orientation on the grid.
 * @return  The new element; its component starts unnamed and with the default value.
 */
std::unique_ptr<UIElement>
CreateElement(const Core::ComponentType type, const GridPoint position, const Rotation rotation) {
    const auto factory = std::ranges::find(ELEMENT_FACTORIES, type, &ElementFactory::Type);
    return factory != ELEMENT_FACTORIES.end() ? factory->Create(type, position, rotation) : nullptr;
}

/**
 * @brief   Returns the name of a kind of part, as menus, tooltips and the part editor show it.
 * @param[in] type  Kind of part.
 * @return  Such as "Voltage source" or "N-channel MOSFET".
 */
const char *GetPartName(const Core::ComponentType type) {
    const auto part = std::ranges::find(PARTS, type, &PartInfo::Type);
    return part != PARTS.end() ? part->Name : Core::GetTypeName(type);
}

/**
 * @brief   Finds the parts whose name contains a query, ignoring case, spaces and punctuation.
 * @param[in] query  Text typed by the user, such as "mos", "opamp" or "vcvs".
 * @return  Matching part types, in the order the part list names them; every part for an empty query.
 * @note    The type name counts too, so "nmos" finds the N-channel MOSFET.
 */
std::vector<Core::ComponentType> FindParts(const std::string_view query) {
    const std::string normalized_query = NormalizeSearchText(query);
    std::vector<Core::ComponentType> found;
    for (const PartInfo &part : PARTS) {
        if (NormalizeSearchText(part.Name).contains(normalized_query)
            || NormalizeSearchText(Core::GetTypeName(part.Type)).contains(normalized_query)
            || NormalizeSearchText(part.Keywords).contains(normalized_query)) {
            found.push_back(part.Type);
        }
    }
    return found;
}

/**
 * @brief   Reduces a name or a query to what a search compares.
 * @param[in] text  A name or what the user typed.
 * @return  Its letters and digits only, in lowercase, so "opamp" finds "Op-amp" and "vcc" finds "VCC supply".
 */
std::string NormalizeSearchText(const std::string_view text) {
    std::string normalized;
    for (const char character : text) {
        if (std::isalnum(static_cast<unsigned char>(character)) != 0) {
            normalized += static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
        }
    }
    return normalized;
}

} // namespace GUI
