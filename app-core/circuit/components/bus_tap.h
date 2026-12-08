/**
 * @file    bus_tap.h
 * @brief   A bus tap marker in the simulation model: breaks out a bit or slice from a physical bus wire.
 */

#ifndef IMCSIM_BUS_TAP_H
#define IMCSIM_BUS_TAP_H

#include "circuit/components/component.h"
#include <memory>
#include <string>
#include <string_view>

namespace Core {

/**
 * @class   BusTap
 * @brief   Connects one signal net or sub-bus slice to an attached physical bus wire.
 * @details Produces no device in the netlist: connectivity resolves its member selector against the attached bus trunk
 *          and expands each bit into a scalar circuit node.
 */
class BusTap : public Component {
public:
    BusTap();
    ~BusTap() override = default;

    std::unique_ptr<Component> Clone() const override;

    const std::string &GetMember() const;
    void SetMember(std::string member);

    static bool IsValidMember(std::string_view member);

private:
    std::string m_Member;
};

} // namespace Core

#endif // IMCSIM_BUS_TAP_H
