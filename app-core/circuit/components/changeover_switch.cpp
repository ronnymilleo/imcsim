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
 * @brief   Copies the changeover switch with its name and active throw.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> ChangeoverSwitch::Clone() const {
    return std::make_unique<ChangeoverSwitch>(*this);
}

/**
 * @brief   Tells whether the switch is set to Throw B.
 * @return  True when Throw B conducts and Throw A is isolated; false for Throw A.
 */
bool ChangeoverSwitch::IsThrowB() const {
    return m_IsThrowB;
}

/**
 * @brief   Selects Throw A or Throw B for all poles together.
 * @param[in] throw_b  True to engage Throw B, false for Throw A.
 */
void ChangeoverSwitch::SetThrowB(const bool throw_b) {
    m_IsThrowB = throw_b;
}

/**
 * @brief   Flips all poles between Throw A and Throw B.
 */
void ChangeoverSwitch::Toggle() {
    m_IsThrowB = !m_IsThrowB;
}

/**
 * @brief   Returns the resistance of each Throw A contact path.
 * @return  SWITCH_CLOSED_RESISTANCE when Throw A is active, SWITCH_OPEN_RESISTANCE otherwise.
 */
double ChangeoverSwitch::GetThrowAResistance() const {
    return m_IsThrowB ? SWITCH_OPEN_RESISTANCE : SWITCH_CLOSED_RESISTANCE;
}

/**
 * @brief   Returns the resistance of each Throw B contact path.
 * @return  SWITCH_CLOSED_RESISTANCE when Throw B is active, SWITCH_OPEN_RESISTANCE otherwise.
 */
double ChangeoverSwitch::GetThrowBResistance() const {
    return m_IsThrowB ? SWITCH_CLOSED_RESISTANCE : SWITCH_OPEN_RESISTANCE;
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

} // namespace Core
