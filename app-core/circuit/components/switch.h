/**
 * @file    switch.h
 * @brief   A manual switch and a push button in the simulation model.
 */

#ifndef IMCSIM_SWITCH_H
#define IMCSIM_SWITCH_H

#include "circuit/components/component.h"
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace Core {

/// Resistance of a closed manual switch contact, nearly a wire.
inline constexpr double SWITCH_CLOSED_RESISTANCE = 1e-3;
/// Resistance of an open manual switch contact, nearly an open circuit.
inline constexpr double SWITCH_OPEN_RESISTANCE = 1e12;
/// Default press time offered when enabling timed actuation on a push button, in seconds.
inline constexpr double DEFAULT_PUSH_BUTTON_PRESS_TIME = 0.05;
/// Default release time offered when enabling timed actuation on a push button, in seconds.
inline constexpr double DEFAULT_PUSH_BUTTON_RELEASE_TIME = 0.15;

/**
 * @struct  PushButtonTiming
 * @brief   Timed actuation window for a momentary push button during transient runs.
 */
struct PushButtonTiming {
    double PressTime = 0.0;   ///< Time at which the button is pressed, in seconds.
    double ReleaseTime = 0.0; ///< Time at which the button is released, in seconds.

    /**
     * @brief   Compares two actuation windows field by field.
     * @return  True when both press and release times match.
     */
    bool operator==(const PushButtonTiming &) const = default;
};

/**
 * @class   Switch
 * @brief   A two-terminal contact that is either closed or open, set by hand.
 * @details A toggle switch starts open and conducts while closed. A push button may be normally open (default) or
 *          normally closed, supports press-and-hold in live mode, and can optionally carry a timed press/release window
 *          for transient runs. The part has no numeric value.
 */
class Switch : public Component {
public:
    explicit Switch(ComponentType type);
    ~Switch() override = default;

    std::unique_ptr<Component> Clone() const override;

    static bool IsValidTiming(const PushButtonTiming &timing);

    bool IsClosed() const;
    void SetClosed(bool closed);
    bool IsNormallyClosed() const;
    void SetNormallyClosed(bool normally_closed);
    bool IsConducting() const;
    bool IsConductingAt(double time_seconds) const;
    bool HasTimedWindow() const;
    const std::optional<PushButtonTiming> &GetTimedWindow() const;
    void SetTimedWindow(PushButtonTiming timing);
    void ClearTimedWindow();
    double GetResistance() const;

private:
    bool m_Closed = false;         ///< Switch closure, or whether a push button is currently pressed.
    bool m_NormallyClosed = false; ///< True for a normally closed push button; ignored by toggle switches.
    /// Optional press/release window for transient actuation of a push button.
    std::optional<PushButtonTiming> m_TimedWindow;
};

bool IsSwitch(ComponentType type);
std::vector<std::pair<double, double>> BuildPushButtonControlPoints(const Switch &contact);

} // namespace Core

#endif // IMCSIM_SWITCH_H
