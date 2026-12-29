/**
 * @file    changeover_switch.cpp
 * @brief   SPDT, DPDT and 3PDT manual changeover switches in the simulation model.
 */

#include "circuit/components/changeover_switch.h"

#include "circuit/components/switch.h"
#include <array>
#include <memory>

namespace Core {

namespace {

constexpr auto SPDT_BRANCHES = std::to_array<ChangeoverBranch>({
    {.Suffix = "a", .FirstNode = 0, .SecondNode = 1, .IsThrowB = false},
    {.Suffix = "b", .FirstNode = 0, .SecondNode = 2, .IsThrowB = true},
});

constexpr auto DPDT_BRANCHES = std::to_array<ChangeoverBranch>({
    {.Suffix = "1a", .FirstNode = 0, .SecondNode = 1, .IsThrowB = false},
    {.Suffix = "1b", .FirstNode = 0, .SecondNode = 2, .IsThrowB = true},
    {.Suffix = "2a", .FirstNode = 3, .SecondNode = 4, .IsThrowB = false},
    {.Suffix = "2b", .FirstNode = 3, .SecondNode = 5, .IsThrowB = true},
});

constexpr auto TPDT_BRANCHES = std::to_array<ChangeoverBranch>({
    {.Suffix = "1a", .FirstNode = 0, .SecondNode = 1, .IsThrowB = false},
    {.Suffix = "1b", .FirstNode = 0, .SecondNode = 2, .IsThrowB = true},
    {.Suffix = "2a", .FirstNode = 3, .SecondNode = 4, .IsThrowB = false},
    {.Suffix = "2b", .FirstNode = 3, .SecondNode = 5, .IsThrowB = true},
    {.Suffix = "3a", .FirstNode = 6, .SecondNode = 7, .IsThrowB = false},
    {.Suffix = "3b", .FirstNode = 6, .SecondNode = 8, .IsThrowB = true},
});

} // namespace

/**
 * @brief   Creates an SPDT, DPDT or 3PDT switch initially set to Throw A.
 * @param[in] type  ComponentType::SPDT, ComponentType::DPDT or ComponentType::TPDT.
 */
ChangeoverSwitch::ChangeoverSwitch(const ComponentType type) : Component(type, 0.0) {
}

/**
 * @brief   Copies the changeover switch with its name, center-off mode and active position.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> ChangeoverSwitch::Clone() const {
    return std::make_unique<ChangeoverSwitch>(*this);
}

/**
 * @brief   Tells whether center-off (On-Off-On) mode is enabled on this switch.
 * @return  True when the switch cycles through Throw A, Off and Throw B; false for two-position On-On operation.
 */
bool ChangeoverSwitch::IsCenterOff() const {
    return m_IsCenterOff;
}

/**
 * @brief   Enables or disables center-off (On-Off-On) mode on SPDT and DPDT switches.
 * @details Ignored when the switch type does not support center-off (such as 3PDT). Disabling center-off while in the
 *          OFF position snaps the switch back to Throw A.
 * @param[in] enabled  True to enable 3-position cycling, false to return to 2-position operation.
 */
void ChangeoverSwitch::SetCenterOff(const bool enabled) {
    if (!SupportsCenterOff(GetType())) {
        m_IsCenterOff = false;
        return;
    }
    m_IsCenterOff = enabled;
    if (!m_IsCenterOff && m_Position == ChangeoverPosition::OFF) {
        m_Position = ChangeoverPosition::THROW_A;
    }
}

/**
 * @brief   Returns the active position of all poles.
 * @return  THROW_A, OFF (when center-off is enabled) or THROW_B.
 */
ChangeoverPosition ChangeoverSwitch::GetPosition() const {
    return m_Position;
}

/**
 * @brief   Sets the active position for all poles together.
 * @details Setting OFF while center-off mode is disabled is ignored, keeping the current throw.
 * @param[in] position  Target switch position.
 */
void ChangeoverSwitch::SetPosition(const ChangeoverPosition position) {
    if (position == ChangeoverPosition::OFF && !m_IsCenterOff) {
        return;
    }
    m_Position = position;
}

/**
 * @brief   Tells whether both throws are open in the center-off position.
 * @return  True when the switch is in ChangeoverPosition::OFF; false otherwise.
 */
bool ChangeoverSwitch::IsOff() const {
    return m_Position == ChangeoverPosition::OFF;
}

/**
 * @brief   Tells whether the switch is set to Throw B.
 * @return  True when Throw B conducts and Throw A is isolated; false for Throw A or OFF.
 */
bool ChangeoverSwitch::IsThrowB() const {
    return m_Position == ChangeoverPosition::THROW_B;
}

/**
 * @brief   Selects Throw A or Throw B for all poles together.
 * @param[in] throw_b  True to engage Throw B, false for Throw A.
 */
void ChangeoverSwitch::SetThrowB(const bool throw_b) {
    m_Position = throw_b ? ChangeoverPosition::THROW_B : ChangeoverPosition::THROW_A;
}

/**
 * @brief   Advances all poles to the next position: A -> OFF -> B -> A in center-off mode, or A <-> B otherwise.
 */
void ChangeoverSwitch::Toggle() {
    if (!m_IsCenterOff) {
        m_Position =
            m_Position == ChangeoverPosition::THROW_A ? ChangeoverPosition::THROW_B : ChangeoverPosition::THROW_A;
        return;
    }
    switch (m_Position) {
    case ChangeoverPosition::THROW_A:
        m_Position = ChangeoverPosition::OFF;
        break;
    case ChangeoverPosition::OFF:
        m_Position = ChangeoverPosition::THROW_B;
        break;
    case ChangeoverPosition::THROW_B:
    default:
        m_Position = ChangeoverPosition::THROW_A;
        break;
    }
}

/**
 * @brief   Returns the resistance of each Throw A contact path.
 * @return  SWITCH_CLOSED_RESISTANCE when Throw A is active, SWITCH_OPEN_RESISTANCE otherwise.
 */
double ChangeoverSwitch::GetThrowAResistance() const {
    return m_Position == ChangeoverPosition::THROW_A ? SWITCH_CLOSED_RESISTANCE : SWITCH_OPEN_RESISTANCE;
}

/**
 * @brief   Returns the resistance of each Throw B contact path.
 * @return  SWITCH_CLOSED_RESISTANCE when Throw B is active, SWITCH_OPEN_RESISTANCE otherwise.
 */
double ChangeoverSwitch::GetThrowBResistance() const {
    return m_Position == ChangeoverPosition::THROW_B ? SWITCH_CLOSED_RESISTANCE : SWITCH_OPEN_RESISTANCE;
}

/**
 * @brief   Tells whether a kind of component is a ChangeoverSwitch, so it can be cast to one.
 * @param[in] type  Kind of component.
 * @return  True for SPDT, DPDT and 3PDT switches.
 */
bool IsChangeoverSwitch(const ComponentType type) {
    return type == ComponentType::SPDT || type == ComponentType::DPDT || type == ComponentType::TPDT;
}

/**
 * @brief   Tells whether a changeover switch type supports center-off (On-Off-On) mode.
 * @param[in] type  Kind of component.
 * @return  True for SPDT and DPDT switches; false for 3PDT and all other types.
 */
bool SupportsCenterOff(const ComponentType type) {
    return type == ComponentType::SPDT || type == ComponentType::DPDT;
}

/**
 * @brief   Lists the contact resistor branches of an SPDT, DPDT or 3PDT switch in terminal order.
 * @param[in] type  Kind of component.
 * @return  Two branches (`a`, `b`) for SPDT, four (`1a`..`2b`) for DPDT, six (`1a`..`3b`) for 3PDT, or an empty span
 *          otherwise.
 */
std::span<const ChangeoverBranch> GetChangeoverBranches(const ComponentType type) {
    if (type == ComponentType::SPDT) {
        return SPDT_BRANCHES;
    }
    if (type == ComponentType::DPDT) {
        return DPDT_BRANCHES;
    }
    if (type == ComponentType::TPDT) {
        return TPDT_BRANCHES;
    }
    return {};
}

/**
 * @brief   Returns the persisted lowercase token representing a changeover switch position.
 * @param[in] position  Position to name.
 * @return  "a", "off" or "b".
 */
std::string_view GetChangeoverPositionName(const ChangeoverPosition position) {
    switch (position) {
    case ChangeoverPosition::THROW_A:
        return "a";
    case ChangeoverPosition::OFF:
        return "off";
    case ChangeoverPosition::THROW_B:
        return "b";
    default:
        return "a";
    }
}

/**
 * @brief   Parses a persisted changeover switch position token.
 * @param[in] name  Token such as "a", "off" or "b".
 * @return  The matching ChangeoverPosition, or no value for unrecognized text.
 */
std::optional<ChangeoverPosition> ParseChangeoverPosition(const std::string_view name) {
    if (name == "a") {
        return ChangeoverPosition::THROW_A;
    }
    if (name == "off") {
        return ChangeoverPosition::OFF;
    }
    if (name == "b") {
        return ChangeoverPosition::THROW_B;
    }
    return std::nullopt;
}

} // namespace Core
