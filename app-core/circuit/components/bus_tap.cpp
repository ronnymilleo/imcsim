/**
 * @file    bus_tap.cpp
 * @brief   A bus tap marker in the simulation model: breaks out a bit or slice from a physical bus wire.
 */

#include "circuit/components/bus_tap.h"

#include "circuit/bus_net.h"
#include <memory>
#include <utility>

namespace Core {

/**
 * @brief   Creates an unnamed bus tap marker.
 */
BusTap::BusTap() : Component(ComponentType::BUS_TAP, 0.0) {
}

/**
 * @brief   Copies the bus tap with its member selector.
 * @return  An independent BusTap component.
 */
std::unique_ptr<Component> BusTap::Clone() const {
    return std::make_unique<BusTap>(*this);
}

/**
 * @brief   Returns the member or slice selector typed on the bus tap.
 * @return  Selector such as `"3"`, `"0..3"`, or `"COL[3]"`, empty until named.
 */
const std::string &BusTap::GetMember() const {
    return m_Member;
}

/**
 * @brief   Sets the member or slice selector of the bus tap.
 * @param[in] member  Selector text; check it with IsValidMember() first, or pass empty to clear.
 */
void BusTap::SetMember(std::string member) {
    m_Member = std::move(member);
}

/**
 * @brief   Checks whether text is a valid bit index, slice, or explicit net selector for a bus tap.
 * @param[in] member  Candidate selector text.
 * @return  True when ParseBusTapTarget() accepts `member`.
 */
bool BusTap::IsValidMember(const std::string_view member) {
    return IsValidBusTapMember(member);
}

} // namespace Core
