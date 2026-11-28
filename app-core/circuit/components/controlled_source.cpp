/**
 * @file    controlled_source.cpp
 * @brief   Sources whose output follows a voltage or a current elsewhere in the circuit (SPICE E, F, G and H).
 */

#include "circuit/components/controlled_source.h"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

namespace Core {

namespace {

/// Gain of any kind the table does not list.
constexpr double FALLBACK_GAIN = 1.0;

/**
 * @struct  ControlledSourceGain
 * @brief   The gain a kind of controlled source starts with.
 */
struct ControlledSourceGain {
    ComponentType Type;
    double Gain;
};

/// Gains that give round outputs from typical controlling values: 1 V or 1 mA in, 10 V, 1 mA, 10 mA or 1 V out.
constexpr auto CONTROLLED_SOURCE_GAINS = std::to_array<ControlledSourceGain>({
    {.Type = ComponentType::VCVS, .Gain = 10.0},
    {.Type = ComponentType::CCCS, .Gain = 10.0},
    {.Type = ComponentType::VCCS, .Gain = 1e-3},
    {.Type = ComponentType::CCVS, .Gain = 1e3},
});

double DefaultGain(const ComponentType type) {
    const auto found = std::ranges::find(CONTROLLED_SOURCE_GAINS, type, &ControlledSourceGain::Type);
    return found != CONTROLLED_SOURCE_GAINS.end() ? found->Gain : FALLBACK_GAIN;
}

} // namespace

/**
 * @brief   Creates a controlled source with a default gain and, for a current-controlled one, no controlling
 *          current yet.
 * @param[in] type  VCVS, VCCS, CCCS or CCVS.
 */
ControlledSource::ControlledSource(const ComponentType type) : Component(type, DefaultGain(type)) {
}

/**
 * @brief   Copies the component with its name, value and settings.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> ControlledSource::Clone() const {
    return std::make_unique<ControlledSource>(*this);
}

/**
 * @brief   Returns the current a current-controlled source follows.
 * @return  The current as the results name it, such as "R1" or "Q1.C"; empty until one is picked, and always
 *          empty for a voltage-controlled source.
 */
const std::string &ControlledSource::GetControllingCurrent() const {
    return m_ControllingCurrent;
}

/**
 * @brief   Sets the current a current-controlled source follows.
 * @param[in] current  A current as the results name it; it is checked against the circuit when it is simulated.
 */
void ControlledSource::SetControllingCurrent(std::string current) {
    m_ControllingCurrent = std::move(current);
}

/**
 * @brief   Tells whether a kind of component is a ControlledSource, so it can be cast to one.
 * @param[in] type  Kind of component.
 * @return  True for VCVS, VCCS, CCCS and CCVS.
 */
bool IsControlledSource(const ComponentType type) {
    return type == ComponentType::VCVS || type == ComponentType::VCCS || type == ComponentType::CCCS
        || type == ComponentType::CCVS;
}

/**
 * @brief   Tells whether a kind of controlled source follows a current instead of a voltage.
 * @param[in] type  Kind of component.
 * @return  True for CCCS and CCVS, which need a controlling current.
 */
bool IsCurrentControlled(const ComponentType type) {
    return type == ComponentType::CCCS || type == ComponentType::CCVS;
}

} // namespace Core
