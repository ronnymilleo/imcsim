/**
 * @file    part_catalog.cpp
 * @brief   How the placeable parts are grouped on the part rail, the one list the rail and the part search share.
 */

#include "schematic/part_catalog.h"

#include <array>

namespace GUI {

namespace {

using Core::ComponentType;

// Parts with a button of their own
constexpr auto RESISTOR = std::to_array({ComponentType::RESISTOR});
constexpr auto CAPACITOR = std::to_array({ComponentType::CAPACITOR});
constexpr auto INDUCTOR = std::to_array({ComponentType::INDUCTOR});
constexpr auto TRANSMISSION_LINE = std::to_array({ComponentType::TRANSMISSION_LINE});
constexpr auto GROUND = std::to_array({ComponentType::GROUND});
constexpr auto OP_AMP = std::to_array({ComponentType::OP_AMP});
constexpr auto BBD = std::to_array({ComponentType::BBD, ComponentType::BBD_CLOCK_DRIVER});
constexpr auto COMPANDER = std::to_array({ComponentType::COMPANDER});
constexpr auto OTA = std::to_array({ComponentType::OTA, ComponentType::OTA_BUFFER});
constexpr auto COMPARATOR = std::to_array({ComponentType::COMPARATOR});
constexpr auto LINEAR_REGULATOR = std::to_array({ComponentType::LINEAR_REGULATOR});
constexpr auto CHARGE_PUMP = std::to_array({ComponentType::CHARGE_PUMP, ComponentType::DUAL_RAIL_CHARGE_PUMP});

// Groups, the first part being the one a group places until another is picked
constexpr auto SOURCES =
    std::to_array({ComponentType::VOLTAGE_SOURCE, ComponentType::CURRENT_SOURCE, ComponentType::CLOCK});
constexpr auto SUPPLIES = std::to_array({ComponentType::VCC,
                                         ComponentType::NET_LABEL,
                                         ComponentType::BUS_TAP,
                                         ComponentType::INITIAL_VOLTAGE,
                                         ComponentType::NODESET,
                                         ComponentType::PIN,
                                         ComponentType::LOOP_PROBE});
constexpr auto DIODES = std::to_array({ComponentType::DIODE, ComponentType::ZENER_DIODE, ComponentType::LED});
constexpr auto TRANSISTORS = std::to_array({ComponentType::NPN,
                                            ComponentType::PNP,
                                            ComponentType::NMOS,
                                            ComponentType::PMOS,
                                            ComponentType::NJF,
                                            ComponentType::PJF,
                                            ComponentType::IGBT});
constexpr auto VACUUM_TUBES = std::to_array({ComponentType::TRIODE, ComponentType::PENTODE});
constexpr auto CONTROLLED = std::to_array({ComponentType::VCVS,
                                           ComponentType::VCCS,
                                           ComponentType::CCCS,
                                           ComponentType::CCVS,
                                           ComponentType::BEHAVIORAL_VOLTAGE,
                                           ComponentType::BEHAVIORAL_CURRENT});
constexpr auto TOUCHSTONE_BLOCKS =
    std::to_array({ComponentType::TOUCHSTONE_TWO_PORT, ComponentType::TOUCHSTONE_ONE_PORT});
constexpr auto TRANSFER_FUNCTIONS = std::to_array({ComponentType::LAPLACE_BLOCK, ComponentType::Z_DOMAIN_BLOCK});
constexpr auto RF_BLOCK = std::to_array({ComponentType::RF_BLOCK});
constexpr auto ADJUSTABLE =
    std::to_array({ComponentType::POTENTIOMETER, ComponentType::DUAL_POTENTIOMETER, ComponentType::TRANSFORMER});
constexpr auto SWITCHES = std::to_array({ComponentType::SWITCH,
                                         ComponentType::PUSH_BUTTON,
                                         ComponentType::SPDT,
                                         ComponentType::DPDT,
                                         ComponentType::TPDT,
                                         ComponentType::V_SWITCH,
                                         ComponentType::RELAY,
                                         ComponentType::FUSE,
                                         ComponentType::THYRISTOR,
                                         ComponentType::TRIAC,
                                         ComponentType::GTO,
                                         ComponentType::DIAC});
constexpr auto LOGIC_IO =
    std::to_array({ComponentType::LOGIC_INPUT, ComponentType::LOGIC_OUTPUT, ComponentType::SEVEN_SEGMENT});
constexpr auto GATES = std::to_array({ComponentType::AND,
                                      ComponentType::OR,
                                      ComponentType::NOT,
                                      ComponentType::NAND,
                                      ComponentType::NOR,
                                      ComponentType::XOR,
                                      ComponentType::XNOR,
                                      ComponentType::BUFFER,
                                      ComponentType::TRI_STATE_BUFFER});
constexpr auto FLIP_FLOPS = std::to_array(
    {ComponentType::D_FLIP_FLOP, ComponentType::JK_FLIP_FLOP, ComponentType::T_FLIP_FLOP, ComponentType::SR_FLIP_FLOP});

// Sections of the rail, which a separator divides
const auto PASSIVE_SECTION = std::to_array<RailEntry>({
    {.Name = "Resistor", .Parts = RESISTOR},
    {.Name = "Capacitor", .Parts = CAPACITOR},
    {.Name = "Inductor", .Parts = INDUCTOR},
    {.Name = "Transmission line", .Parts = TRANSMISSION_LINE},
});
const auto SOURCE_SECTION = std::to_array<RailEntry>({
    {.Name = "Ground", .Parts = GROUND},
    {.Name = "Sources", .Parts = SOURCES},
    {.Name = "Supplies and labels", .Parts = SUPPLIES},
});
const auto ACTIVE_SECTION = std::to_array<RailEntry>({
    {.Name = "Diodes", .Parts = DIODES},
    {.Name = "Transistors", .Parts = TRANSISTORS},
    {.Name = "Vacuum tubes", .Parts = VACUUM_TUBES},
    {.Name = "Op-amp", .Parts = OP_AMP},
    {.Name = "Bucket-brigade delay", .Parts = BBD},
    {.Name = "Compander", .Parts = COMPANDER},
    {.Name = "OTA", .Parts = OTA},
    {.Name = "Comparator", .Parts = COMPARATOR},
    {.Name = "Linear regulator", .Parts = LINEAR_REGULATOR},
    {.Name = "Charge pump", .Parts = CHARGE_PUMP},
    {.Name = "Controlled sources", .Parts = CONTROLLED},
});
const auto CONTROL_SECTION = std::to_array<RailEntry>({
    {.Name = "Adjustable parts", .Parts = ADJUSTABLE},
    {.Name = "Switches and fuses", .Parts = SWITCHES},
    {.Name = "Touchstone blocks", .Parts = TOUCHSTONE_BLOCKS},
    {.Name = "Transfer functions", .Parts = TRANSFER_FUNCTIONS},
    {.Name = "RF IC block", .Parts = RF_BLOCK},
});
const auto LOGIC_SECTION = std::to_array<RailEntry>({
    {.Name = "Logic inputs and outputs", .Parts = LOGIC_IO},
    {.Name = "Logic gates", .Parts = GATES},
    {.Name = "Flip-flops", .Parts = FLIP_FLOPS},
    {.Name = "Logic blocks", .Parts = {}, .IsReadyBlocks = true},
});
const auto SECTIONS = std::to_array<std::span<const RailEntry>>(
    {PASSIVE_SECTION, SOURCE_SECTION, ACTIVE_SECTION, CONTROL_SECTION, LOGIC_SECTION});

} // namespace

/**
 * @brief   Tells a button with a list from a button of one part.
 * @return  True for a group of parts and for the ready blocks, whose buttons open a list.
 */
bool RailEntry::IsGroup() const {
    return IsReadyBlocks || Parts.size() > 1;
}

/**
 * @brief   The buttons of the part rail, top to bottom, in sections a separator divides: passive parts, ground and
 *          sources, semiconductors and amplifiers, parts set by hand or by a file, and logic.
 * @return  Every section, each a list of buttons; together they hold every part the part search finds.
 */
std::span<const std::span<const RailEntry>> GetRailSections() {
    return SECTIONS;
}

} // namespace GUI
