/**
 * @file    switch.h
 * @brief   A manual switch and a push button in the simulation model.
 */

#ifndef IMCSIM_SWITCH_H
#define IMCSIM_SWITCH_H

#include "circuit/components/component.h"
#include <memory>

namespace Core {

/// Resistance of a closed manual switch contact, nearly a wire.
inline constexpr double SWITCH_CLOSED_RESISTANCE = 1e-3;
/// Resistance of an open manual switch contact, nearly an open circuit.
inline constexpr double SWITCH_OPEN_RESISTANCE = 1e12;

/**
 * @class   Switch
 * @brief   A two-terminal contact that is either closed or open, set by hand.
 * @details Both start open. For the simulation a toggle switch and a push button are the same, so a pressed button
 *          is a closed contact. The part has no value.
 */
class Switch : public Component {
public:
    explicit Switch(ComponentType type);
    ~Switch() override = default;

    std::unique_ptr<Component> Clone() const override;

    bool IsClosed() const;
    void SetClosed(bool closed);
    double GetResistance() const;

private:
    bool m_Closed = false;
};

bool IsSwitch(ComponentType type);

} // namespace Core

#endif // IMCSIM_SWITCH_H
