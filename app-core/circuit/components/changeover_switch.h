/**
 * @file    changeover_switch.h
 * @brief   SPDT, DPDT and 3PDT manual changeover switches in the simulation model.
 */

#ifndef IMCSIM_CHANGEOVER_SWITCH_H
#define IMCSIM_CHANGEOVER_SWITCH_H

#include "circuit/components/component.h"
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace Core {

/**
 * @enum    ChangeoverPosition
 * @brief   Active contact position of an SPDT, DPDT or 3PDT changeover switch.
 */
enum class ChangeoverPosition {
    THROW_A, ///< Throw A conducts and Throw B is open.
    OFF,     ///< Both throws are open (center-off mode only).
    THROW_B, ///< Throw B conducts and Throw A is open.
};

/**
 * @struct  ChangeoverBranch
 * @brief   One switched contact resistor inside an SPDT, DPDT or 3PDT changeover switch.
 */
struct ChangeoverBranch {
    std::string_view Suffix; ///< Element suffix after "R-<name>", such as "a" or "1b".
    std::size_t FirstNode;   ///< Terminal index of this pole's common contact.
    std::size_t SecondNode;  ///< Terminal index of this pole's throw contact.
    bool IsThrowB;           ///< True for the B throw, false for the A throw.
};

/**
 * @class   ChangeoverSwitch
 * @brief   A manual single-, double- or triple-pole double-throw switch with ganged poles.
 * @details Terminal order is `(COM, A, B)` for `SPDT`, `(COM1, A1, B1, COM2, A2, B2)` for `DPDT` and
 *          `(COM1, A1, B1, COM2, A2, B2, COM3, A3, B3)` for `TPDT`. All poles switch together between Throw A (default)
 *          and Throw B, and SPDT/DPDT switches may enable a center-off (On-Off-On) position where both throws are open.
 *          The part has no numeric value.
 */
class ChangeoverSwitch : public Component {
public:
    explicit ChangeoverSwitch(ComponentType type);
    ~ChangeoverSwitch() override = default;

    std::unique_ptr<Component> Clone() const override;

    bool IsCenterOff() const;
    void SetCenterOff(bool enabled);
    ChangeoverPosition GetPosition() const;
    void SetPosition(ChangeoverPosition position);
    bool IsOff() const;
    bool IsThrowB() const;
    void SetThrowB(bool throw_b);
    void Toggle();
    double GetThrowAResistance() const;
    double GetThrowBResistance() const;

private:
    ChangeoverPosition m_Position = ChangeoverPosition::THROW_A; ///< Active throw, or OFF when center-off is enabled.
    bool m_IsCenterOff = false;                                  ///< True when the switch uses On-Off-On cycling.
};

bool IsChangeoverSwitch(ComponentType type);
bool SupportsCenterOff(ComponentType type);
std::span<const ChangeoverBranch> GetChangeoverBranches(ComponentType type);
std::string_view GetChangeoverPositionName(ChangeoverPosition position);
std::optional<ChangeoverPosition> ParseChangeoverPosition(std::string_view name);

} // namespace Core

#endif // IMCSIM_CHANGEOVER_SWITCH_H
