/**
 * @file    live_change.cpp
 * @brief   What a live transient changes in the circuit it runs when the user flips a switch, presses a button, sets
 *          a logic input or turns a potentiometer.
 */

#include "simulation/live_change.h"

#include "circuit/components/changeover_switch.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/switch.h"
#include <format>

namespace Core {

/**
 * @brief   Tells whether a kind of part can change while a live transient runs.
 * @param[in] type  Kind of component.
 * @return  True for switches, push buttons, logic inputs and potentiometers, which the user sets by hand.
 */
bool IsLiveChangeable(const ComponentType type) {
    return IsSwitch(type) || IsChangeoverSwitch(type) || type == ComponentType::LOGIC_INPUT || IsPotentiometer(type);
}

/**
 * @brief   Describes the state of a part as the changes that bring a run in progress to it.
 * @param[in] component  Part whose state the run should take, as it is now.
 * @return  The resistance of a switch or manual push button, all contact branch resistances of an SPDT, DPDT or 3PDT
 *          switch, the voltage of a logic input or the two halves of the track of a potentiometer, with the values the
 *          netlist writes for that state; nothing for any other part or a timed push button.
 */
std::vector<LiveChange> DescribeLiveChange(const Component &component) {
    const std::string &name = component.GetName();
    const ComponentType type = component.GetType();
    if (IsSwitch(type)) {
        const auto &contact = static_cast<const Switch &>(component);
        if (type == ComponentType::PUSH_BUTTON && contact.HasTimedWindow()) {
            return {};
        }
        return {{.Element = std::format("R-{}", name),
                 .Quantity = LiveQuantity::RESISTANCE,
                 .Value = contact.GetResistance()}};
    }
    if (IsChangeoverSwitch(type)) {
        const auto &changeover = static_cast<const ChangeoverSwitch &>(component);
        std::vector<LiveChange> changes;
        for (const ChangeoverBranch &branch : GetChangeoverBranches(type)) {
            const double value = branch.IsThrowB ? changeover.GetThrowBResistance() : changeover.GetThrowAResistance();
            changes.push_back({.Element = std::format("R-{}{}", name, branch.Suffix),
                               .Quantity = LiveQuantity::RESISTANCE,
                               .Value = value});
        }
        return changes;
    }
    if (type == ComponentType::LOGIC_INPUT) {
        const auto &input = static_cast<const LogicInput &>(component);
        return {{.Element = name, .Quantity = LiveQuantity::DC_VOLTAGE, .Value = input.GetVoltage()}};
    }
    if (IsPotentiometer(type)) {
        const auto &pot = static_cast<const Potentiometer &>(component);
        const double first = pot.GetFirstTrackResistance();
        const double second = pot.GetSecondTrackResistance();
        std::vector<LiveChange> changes;
        for (const PotentiometerBranch &branch : GetPotentiometerBranches(type)) {
            changes.push_back({.Element = std::format("R-{}{}", name, branch.Suffix),
                               .Quantity = LiveQuantity::RESISTANCE,
                               .Value = branch.IsSecondTrack ? second : first});
        }
        return changes;
    }
    return {};
}

} // namespace Core
