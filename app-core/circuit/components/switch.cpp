/**
 * @file    switch.cpp
 * @brief   A manual switch and a push button in the simulation model.
 */

#include "circuit/components/switch.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace Core {

namespace {

/// Maximum transition edge duration when lowering a timed push button to a PWL control source, in seconds.
constexpr double MAX_PUSH_BUTTON_EDGE_SECONDS = 1e-9;
/// Fraction of the press duration used as the transition edge when the press window is very short.
constexpr double PUSH_BUTTON_EDGE_FRACTION = 0.01;

} // namespace

/**
 * @brief   Creates an open switch or unpressed normally open push button.
 * @param[in] type  ComponentType::SWITCH or ComponentType::PUSH_BUTTON.
 */
Switch::Switch(const ComponentType type) : Component(type, 0.0) {
}

/**
 * @brief   Copies the component with its name, contact state, polarity and timed window.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> Switch::Clone() const {
    return std::make_unique<Switch>(*this);
}

/**
 * @brief   Checks whether a timed push-button actuation window is finite and non-empty.
 * @param[in] timing  Candidate press and release times in seconds.
 * @return  True when both times are finite, PressTime is non-negative and ReleaseTime is after PressTime.
 */
bool Switch::IsValidTiming(const PushButtonTiming &timing) {
    return std::isfinite(timing.PressTime) && std::isfinite(timing.ReleaseTime) && timing.PressTime >= 0.0
        && timing.ReleaseTime > timing.PressTime;
}

/**
 * @brief   Tells whether a switch is closed or a push button is currently pressed.
 * @return  True when closed, or when a push button is pressed.
 */
bool Switch::IsClosed() const {
    return m_Closed;
}

/**
 * @brief   Closes or opens a switch, or presses or releases a push button.
 * @param[in] closed  True to close a switch or press a push button.
 */
void Switch::SetClosed(const bool closed) {
    m_Closed = closed;
}

/**
 * @brief   Tells whether a push button opens when pressed instead of closing.
 * @return  True for a normally closed push button; always false for a toggle switch.
 */
bool Switch::IsNormallyClosed() const {
    return m_NormallyClosed;
}

/**
 * @brief   Configures a push button as normally closed or normally open.
 * @param[in] normally_closed  True for normally closed, false for normally open.
 * @note    Ignored on toggle switches.
 */
void Switch::SetNormallyClosed(const bool normally_closed) {
    if (m_Type == ComponentType::PUSH_BUTTON) {
        m_NormallyClosed = normally_closed;
    }
}

/**
 * @brief   Tells whether the contact currently conducts.
 * @return  For a normally closed push button, true when not pressed; otherwise true when closed/pressed.
 */
bool Switch::IsConducting() const {
    if (m_Type == ComponentType::PUSH_BUTTON && m_NormallyClosed) {
        return !m_Closed;
    }
    return m_Closed;
}

/**
 * @brief   Tells whether the contact conducts at a given transient simulation time.
 * @param[in] time_seconds  Simulation time in seconds.
 * @return  When a timed window is set, actuation occurs during `[PressTime, ReleaseTime)` inverted for normally closed
 *          buttons; otherwise matches IsConducting().
 */
bool Switch::IsConductingAt(const double time_seconds) const {
    if (m_Type != ComponentType::PUSH_BUTTON || !m_TimedWindow) {
        return IsConducting();
    }
    const bool is_actuated = time_seconds >= m_TimedWindow->PressTime && time_seconds < m_TimedWindow->ReleaseTime;
    return m_NormallyClosed ? !is_actuated : is_actuated;
}

/**
 * @brief   Tells whether a push button carries a timed actuation window for transient runs.
 * @return  True when a valid PushButtonTiming window is configured.
 */
bool Switch::HasTimedWindow() const {
    return m_Type == ComponentType::PUSH_BUTTON && m_TimedWindow.has_value();
}

/**
 * @brief   Returns the optional timed actuation window of a push button.
 * @return  Configured press and release times, or empty when operated manually only.
 */
const std::optional<PushButtonTiming> &Switch::GetTimedWindow() const {
    return m_TimedWindow;
}

/**
 * @brief   Sets the timed press/release window of a push button.
 * @param[in] timing  Press and release times in seconds; ignored when invalid or on a toggle switch.
 */
void Switch::SetTimedWindow(const PushButtonTiming timing) {
    if (m_Type == ComponentType::PUSH_BUTTON && IsValidTiming(timing)) {
        m_TimedWindow = timing;
    }
}

/**
 * @brief   Removes any timed actuation window so the push button stays manual.
 */
void Switch::ClearTimedWindow() {
    m_TimedWindow.reset();
}

/**
 * @brief   Returns the resistance the contact is simulated with when not using a timed window.
 * @return  1 mOhm when conducting and 1 TOhm when open.
 */
double Switch::GetResistance() const {
    return IsConducting() ? SWITCH_CLOSED_RESISTANCE : SWITCH_OPEN_RESISTANCE;
}

/**
 * @brief   Tells whether a kind of component is a Switch, so it can be cast to one.
 * @param[in] type  Kind of component.
 * @return  True for a switch and a push button.
 */
bool IsSwitch(const ComponentType type) {
    return type == ComponentType::SWITCH || type == ComponentType::PUSH_BUTTON;
}

/**
 * @brief   Builds the PWL control voltage waveform driving a timed push-button switch in both Nodalys and ngspice.
 * @param[in] contact  Timed push-button component.
 * @return  Ordered `(time_seconds, volts)` breakpoints with 1.0 V meaning conducting and 0.0 V meaning open, or an
 *          empty vector when `contact` has no timed window.
 */
std::vector<std::pair<double, double>> BuildPushButtonControlPoints(const Switch &contact) {
    const std::optional<PushButtonTiming> &window = contact.GetTimedWindow();
    if (contact.GetType() != ComponentType::PUSH_BUTTON || !window) {
        return {};
    }
    const PushButtonTiming &timing = *window;
    const double rest = contact.IsNormallyClosed() ? 1.0 : 0.0;
    const double actuated = contact.IsNormallyClosed() ? 0.0 : 1.0;
    const double duration = timing.ReleaseTime - timing.PressTime;
    const double edge = std::min(MAX_PUSH_BUTTON_EDGE_SECONDS, PUSH_BUTTON_EDGE_FRACTION * duration);
    if (timing.PressTime == 0.0) {
        return {
            {0.0, actuated},
            {std::max(0.0, timing.ReleaseTime - edge), actuated},
            {timing.ReleaseTime, rest},
        };
    }
    return {
        {0.0, rest},
        {timing.PressTime, rest},
        {timing.PressTime + edge, actuated},
        {timing.ReleaseTime, actuated},
        {timing.ReleaseTime + edge, rest},
    };
}

} // namespace Core
