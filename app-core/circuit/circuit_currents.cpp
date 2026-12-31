/**
 * @file    circuit_currents.cpp
 * @brief   The currents a simulation reports for each part: which terminals are probed and how they are named.
 */

#include "circuit/circuit_currents.h"

#include "circuit/circuit.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/behavioral_source.h"
#include "circuit/components/component.h"
#include "circuit/components/controlled_source.h"
#include "circuit/components/diode.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/switch.h"
#include "circuit/components/transfer_function_block.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Core {

namespace {

/// Most terminals a part probes, which a two-phase BBD clock driver has.
constexpr std::size_t MAX_FIXED_PROBES = 7;

/**
 * @struct  FixedProbes
 * @brief   The probed terminals of a kind of part whose probes do not depend on its settings.
 */
struct FixedProbes {
    ComponentType Type;
    std::array<CurrentProbe, MAX_FIXED_PROBES> Probes;
    std::size_t Count; ///< How many entries of Probes the kind uses.
};

constexpr auto FIXED_PROBES = std::to_array<FixedProbes>({
    {.Type = ComponentType::RELAY, .Probes = {{{0, "S"}, {2, "C"}}}, .Count = 2},
    {.Type = ComponentType::TRANSFORMER, .Probes = {{{0, "P"}, {2, "S"}}}, .Count = 2},
    {.Type = ComponentType::TRANSMISSION_LINE, .Probes = {{{0, "P1"}, {2, "P2"}}}, .Count = 2},
    {.Type = ComponentType::TOUCHSTONE_ONE_PORT, .Probes = {{{0, "P1"}}}, .Count = 1},
    {.Type = ComponentType::TOUCHSTONE_TWO_PORT, .Probes = {{{0, "P1"}, {1, "P2"}}}, .Count = 2},
    {.Type = ComponentType::RF_BLOCK, .Probes = {{{0, "IN"}, {1, "OUT"}}}, .Count = 2},
    {.Type = ComponentType::NPN, .Probes = {{{0, "C"}, {1, "B"}, {2, "E"}}}, .Count = 3},
    {.Type = ComponentType::PNP, .Probes = {{{0, "C"}, {1, "B"}, {2, "E"}}}, .Count = 3},
    {.Type = ComponentType::NMOS, .Probes = {{{0, "D"}, {1, "G"}, {2, "S"}}}, .Count = 3},
    {.Type = ComponentType::PMOS, .Probes = {{{0, "D"}, {1, "G"}, {2, "S"}}}, .Count = 3},
    {.Type = ComponentType::NJF, .Probes = {{{0, "D"}, {1, "G"}, {2, "S"}}}, .Count = 3},
    {.Type = ComponentType::PJF, .Probes = {{{0, "D"}, {1, "G"}, {2, "S"}}}, .Count = 3},
    {.Type = ComponentType::IGBT, .Probes = {{{0, "C"}, {1, "G"}, {2, "E"}}}, .Count = 3},
    {.Type = ComponentType::TRIODE, .Probes = {{{0, "P"}, {1, "G"}, {2, "K"}}}, .Count = 3},
    {.Type = ComponentType::PENTODE, .Probes = {{{0, "P"}, {1, "G1"}, {2, "G2"}, {3, "K"}}}, .Count = 4},
    {.Type = ComponentType::BBD,
     .Probes = {{{0, "IN"}, {1, "CTRL"}, {2, "VDD"}, {3, "GND"}, {4, "OUT1"}, {5, "OUT2"}}},
     .Count = 6},
    {.Type = ComponentType::BBD_CLOCK_DRIVER,
     .Probes = {{{0, "OSC"}, {1, "MOD"}, {2, "VDD"}, {3, "GND"}, {4, "CP1"}, {5, "CP2"}, {6, "VGG"}}},
     .Count = 7},
    {.Type = ComponentType::COMPANDER,
     .Probes = {{{0, "IN"}, {1, "CRECT"}, {2, "VDD"}, {3, "GND"}, {4, "OUT"}, {5, "VREF"}}},
     .Count = 6},
    {.Type = ComponentType::OTA,
     .Probes = {{{0, "INP"}, {1, "INN"}, {2, "IABC"}, {3, "VDD"}, {4, "VEE"}, {5, "OUT"}}},
     .Count = 6},
    {.Type = ComponentType::OTA_BUFFER, .Probes = {{{0, "IN"}, {1, "VDD"}, {2, "OUT"}}}, .Count = 3},
    {.Type = ComponentType::COMPARATOR,
     .Probes = {{{0, "INP"}, {1, "INN"}, {2, "VDD"}, {3, "VEE"}, {4, "OUT"}}},
     .Count = 5},
    {.Type = ComponentType::LINEAR_REGULATOR, .Probes = {{{0, "IN"}, {1, "REF"}, {2, "OUT"}}}, .Count = 3},
    {.Type = ComponentType::CHARGE_PUMP,
     .Probes = {{{0, "VDD"}, {1, "GND"}, {2, "CAP_P"}, {3, "CAP_N"}, {4, "VOUT"}}},
     .Count = 5},
    {.Type = ComponentType::DUAL_RAIL_CHARGE_PUMP,
     .Probes = {{{0, "VDD"}, {1, "GND"}, {2, "CAP_P"}, {3, "CAP_N"}, {4, "VOUT_NEG"}, {5, "VOUT_POS"}}},
     .Count = 6},
    {.Type = ComponentType::THYRISTOR, .Probes = {{{0, "A"}, {1, "K"}, {2, "G"}}}, .Count = 3},
    {.Type = ComponentType::GTO, .Probes = {{{0, "A"}, {1, "K"}, {2, "G"}}}, .Count = 3},
    {.Type = ComponentType::TRIAC, .Probes = {{{0, "MT2"}, {1, "MT1"}, {2, "G"}}}, .Count = 3},
    {.Type = ComponentType::POTENTIOMETER, .Probes = {{{0, "A"}, {1, "B"}, {2, "W"}}}, .Count = 3},
    {.Type = ComponentType::DUAL_POTENTIOMETER,
     .Probes = {{{0, "A1"}, {1, "A2"}, {2, "W1"}, {3, "B1"}, {4, "B2"}, {5, "W2"}}},
     .Count = 6},
    {.Type = ComponentType::SPDT, .Probes = {{{0, "COM"}}}, .Count = 1},
    {.Type = ComponentType::DPDT, .Probes = {{{0, "COM1"}, {3, "COM2"}}}, .Count = 2},
    {.Type = ComponentType::TPDT, .Probes = {{{0, "COM1"}, {3, "COM2"}, {6, "COM3"}}}, .Count = 3},
});

} // namespace

/**
 * @brief   Supplies and voltage sources carry their own branch current, which a CCCS or CCVS can follow directly.
 * @param[in] type  Type of the part.
 * @return  True for supplies, voltage sources, clocks and logic inputs.
 */
bool HasBranchCurrent(const ComponentType type) {
    return type == ComponentType::VCC || type == ComponentType::VOLTAGE_SOURCE || type == ComponentType::CLOCK
        || type == ComponentType::LOGIC_INPUT || type == ComponentType::LOOP_PROBE;
}

/**
 * @brief   Lists the terminals of a component whose current is measured with a probe.
 * @param[in] component  Any component.
 * @return  The anode of a diode part, the first terminal of a switch, a fuse or a DIAC, every terminal of a transistor,
 *          an IGBT, a thyristor, a GTO or a potentiometer, the contact and the coil of a relay, the two windings of a
 *          transformer, the ports of a transmission line or a Touchstone block, and the first output terminal of a
 * controlled source or the output of an op-amp; nothing for the others, whose currents ngspice reports directly.
 */
std::vector<CurrentProbe> GetCurrentProbes(const Component &component) {
    const ComponentType type = component.GetType();
    if (IsDiode(type) || IsControlledSource(type) || IsBehavioralSource(type) || IsSwitch(type)
        || type == ComponentType::V_SWITCH || type == ComponentType::FUSE || type == ComponentType::DIAC
        || type == ComponentType::OP_AMP) {
        return {{0, ""}};
    }
    if (IsTransferFunctionBlock(type)) {
        return {{2, ""}};
    }
    if (IsLogicGate(type)) {
        return {{static_cast<const LogicPart &>(component).GetInputCount(), ""}};
    }
    if (IsFlipFlop(type)) {
        const auto outputs = static_cast<int>(GetLogicInputLabels(type).size());
        return {{outputs, "Q"}, {outputs + 1, "QN"}};
    }
    const auto fixed = std::ranges::find(FIXED_PROBES, type, &FixedProbes::Type);
    if (fixed != FIXED_PROBES.end()) {
        return {fixed->Probes.begin(), fixed->Probes.begin() + static_cast<std::ptrdiff_t>(fixed->Count)};
    }
    return {};
}

/**
 * @brief   Returns the name of the 0 V source that measures the current of a terminal in a netlist with probes.
 * @param[in] component  Part the probe belongs to.
 * @param[in] label      Label of the probed terminal, from GetCurrentProbes().
 * @return  "Vprobe-" followed by the part name and, when there is one, "-" and the label, such as "Vprobe-Q1-C".
 *          The dash keeps it apart from any name IsValidName() accepts.
 */
std::string GetCurrentProbeName(const Component &component, const std::string_view label) {
    if (label.empty()) {
        return std::format("Vprobe-{}", component.GetName());
    }
    return std::format("Vprobe-{}-{}", component.GetName(), label);
}

/**
 * @brief   Returns the name a probed terminal current has in the simulation results.
 * @param[in] component  Part the probe belongs to.
 * @param[in] label      Label of the probed terminal, from GetCurrentProbes().
 * @return  The part name and, when there is one, "." and the label, such as "Q1.C"; just "D1" for a diode.
 */
std::string GetCurrentName(const Component &component, const std::string_view label) {
    if (label.empty()) {
        return component.GetName();
    }
    return std::format("{}.{}", component.GetName(), label);
}

/**
 * @brief   Tells whether a part with no probes reports one current, through its two terminals.
 * @param[in] type  Type of the part.
 * @return  True for resistors, capacitors, inductors and every source; false for ground, net labels and the parts that
 *          report their currents through probes or not at all, such as the logic parts.
 */
bool HasSingleCurrent(const ComponentType type) {
    static constexpr std::array SINGLE_CURRENT_TYPES = {
        ComponentType::RESISTOR,
        ComponentType::CAPACITOR,
        ComponentType::INDUCTOR,
        ComponentType::VCC,
        ComponentType::VOLTAGE_SOURCE,
        ComponentType::CLOCK,
        ComponentType::LOGIC_INPUT,
        ComponentType::CURRENT_SOURCE,
        ComponentType::LOOP_PROBE,
    };
    return std::ranges::contains(SINGLE_CURRENT_TYPES, type);
}

/**
 * @brief   Lists the currents a component reports in simulation results, in the order they appear.
 * @param[in] component  Any component.
 * @return  The component name for a two-terminal part or a supply, one name per terminal for a transistor
 *          (such as "Q1.C"), and nothing for ground.
 */
std::vector<std::string> GetCurrentNames(const Component &component) {
    std::vector<std::string> names;
    const std::vector<CurrentProbe> probes = GetCurrentProbes(component);
    for (const CurrentProbe &probe : probes) {
        names.push_back(GetCurrentName(component, probe.Label));
    }
    if (probes.empty() && HasSingleCurrent(component.GetType())) {
        names.push_back(component.GetName());
    }
    return names;
}

/**
 * @brief   Tells which terminal each current of GetCurrentNames() flows into.
 * @param[in] component  Any component.
 * @return  One terminal index per current, in the same order: the probed terminal for a part with probes, and the
 *          first terminal for a part whose single current enters there and leaves by the second.
 */
std::vector<std::size_t> GetCurrentTerminals(const Component &component) {
    std::vector<std::size_t> terminals;
    const std::vector<CurrentProbe> probes = GetCurrentProbes(component);
    if (probes.empty()) {
        terminals.assign(GetCurrentNames(component).size(), 0);
        return terminals;
    }
    for (const CurrentProbe &probe : probes) {
        terminals.push_back(static_cast<std::size_t>(probe.Terminal));
    }
    return terminals;
}

/**
 * @brief   Finds the voltage source a CCCS or CCVS follows to get a current of the circuit.
 * @param[in] circuit   Circuit the current belongs to.
 * @param[in] current   A current as the results name it, such as "R1", "Vin1" or "Q1.C".
 * @return  The supply or voltage source itself, or the probe on the part's terminal, which ToSpiceNetlist() adds
 *          for every current a CCCS or CCVS follows; no value when no part reports that current.
 */
std::optional<std::string> FindControllingSource(const Circuit &circuit, const std::string_view current) {
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const Component &component = *entry.Part;
        if (component.GetName().empty()) {
            continue;
        }
        const std::vector<CurrentProbe> probes = GetCurrentProbes(component);
        for (const CurrentProbe &probe : probes) {
            if (current == GetCurrentName(component, probe.Label)) {
                return GetCurrentProbeName(component, probe.Label);
            }
        }
        if (probes.empty() && current == component.GetName()) {
            if (component.GetType() == ComponentType::LOOP_PROBE) {
                return std::format("V-{}", component.GetName());
            }
            return HasBranchCurrent(component.GetType()) ? component.GetName() : GetCurrentProbeName(component, "");
        }
    }
    return std::nullopt;
}

} // namespace Core
