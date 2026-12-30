/**
 * @file    part_properties.cpp
 * @brief   Which fields the properties of a part have: a value, a model, parameters, a name or a state.
 */

#include "schematic/part_properties.h"

#include "circuit/components/bbd.h"
#include "circuit/components/bbd_clock_driver.h"
#include "circuit/components/bjt.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/charge_pump.h"
#include "circuit/components/compander.h"
#include "circuit/components/comparator.h"
#include "circuit/components/diode.h"
#include "circuit/components/dual_rail_charge_pump.h"
#include "circuit/components/igbt.h"
#include "circuit/components/jfet.h"
#include "circuit/components/linear_regulator.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/ota.h"
#include "circuit/components/pentode.h"
#include "circuit/components/source.h"
#include "circuit/components/switch.h"
#include "circuit/components/triode.h"
#include <algorithm>
#include <array>

namespace GUI {

namespace {

struct ModeledPropertyEntry {
    bool (*Matches)(Core::ComponentType);
    bool (*ShowsValues)(const Core::Component &);
};

/// The switches that follow a voltage, the thyristors, a clock and a logic input, which have only their parameters.
constexpr auto PARAMETER_ONLY_TYPES = std::to_array({Core::ComponentType::V_SWITCH,
                                                     Core::ComponentType::RELAY,
                                                     Core::ComponentType::FUSE,
                                                     Core::ComponentType::THYRISTOR,
                                                     Core::ComponentType::TRIAC,
                                                     Core::ComponentType::GTO,
                                                     Core::ComponentType::DIAC,
                                                     Core::ComponentType::LAPLACE_BLOCK,
                                                     Core::ComponentType::Z_DOMAIN_BLOCK,
                                                     Core::ComponentType::CLOCK,
                                                     Core::ComponentType::LOGIC_INPUT,
                                                     Core::ComponentType::RF_BLOCK});

/**
 * @brief   Whether the part is set by its parameters alone: the types above, the logic parts and the logic displays.
 */
bool HasParametersOnly(const Core::ComponentType type) {
    return std::ranges::contains(PARAMETER_ONLY_TYPES, type) || Core::IsLogicPart(type) || Core::IsLogicDisplay(type);
}

template <typename Part>
bool IsCustomModel(const Core::Component &component) {
    return static_cast<const Part &>(component).IsCustom();
}

bool IsOpAmpType(const Core::ComponentType type) {
    return type == Core::ComponentType::OP_AMP;
}

bool ShowsOpAmpValues(const Core::Component &component) {
    const auto &op_amp = static_cast<const Core::OpAmp &>(component);
    return op_amp.IsCustom() || op_amp.IsIdeal();
}

constexpr auto MODELED_PROPERTIES = std::to_array<ModeledPropertyEntry>({
    {&Core::IsDiode, &IsCustomModel<Core::Diode>},
    {&Core::IsBJT, &IsCustomModel<Core::BJT>},
    {&Core::IsMOSFET, &IsCustomModel<Core::MOSFET>},
    {&Core::IsJFET, &IsCustomModel<Core::JFET>},
    {&Core::IsIGBT, &IsCustomModel<Core::IGBT>},
    {&Core::IsTriode, &IsCustomModel<Core::Triode>},
    {&Core::IsPentode, &IsCustomModel<Core::Pentode>},
    {&Core::IsBbd, &IsCustomModel<Core::Bbd>},
    {&Core::IsBbdClockDriver, &IsCustomModel<Core::BbdClockDriver>},
    {&Core::IsCompander, &IsCustomModel<Core::Compander>},
    {&Core::IsOta, &IsCustomModel<Core::Ota>},
    {&Core::IsComparator, &IsCustomModel<Core::Comparator>},
    {&Core::IsLinearRegulator, &IsCustomModel<Core::LinearRegulator>},
    {&Core::IsChargePump, &IsCustomModel<Core::ChargePump>},
    {&Core::IsDualRailChargePump, &IsCustomModel<Core::DualRailChargePump>},
    {&IsOpAmpType, &ShowsOpAmpValues},
});

const ModeledPropertyEntry *FindModeledProperty(const Core::ComponentType type) {
    const auto found = std::ranges::find_if(MODELED_PROPERTIES,
                                            [type](const ModeledPropertyEntry &entry) { return entry.Matches(type); });
    return found == MODELED_PROPERTIES.end() ? nullptr : &*found;
}

} // namespace

/**
 * @brief   Parts with something to edit: a value, a model, a name, a state or parameters; ground has nothing.
 * @param[in] component  Component to inspect.
 * @return  True when the part editor has at least one property field for this component.
 */
bool HasPropertyFields(const Core::Component &component) {
    const Core::ComponentType type = component.GetType();
    if (component.HasValue() || Core::IsSwitch(type) || Core::IsChangeoverSwitch(type) || Core::IsLogicPart(type)
        || Core::IsSubcircuitPin(type)) {
        return true;
    }
    static constexpr auto OTHER_TYPES = std::to_array({Core::ComponentType::NET_LABEL,
                                                       Core::ComponentType::BUS_TAP,
                                                       Core::ComponentType::SUBCIRCUIT,
                                                       Core::ComponentType::V_SWITCH,
                                                       Core::ComponentType::RELAY,
                                                       Core::ComponentType::FUSE,
                                                       Core::ComponentType::THYRISTOR,
                                                       Core::ComponentType::TRIAC,
                                                       Core::ComponentType::GTO,
                                                       Core::ComponentType::DIAC,
                                                       Core::ComponentType::CLOCK,
                                                       Core::ComponentType::LOGIC_INPUT,
                                                       Core::ComponentType::LOGIC_OUTPUT,
                                                       Core::ComponentType::SEVEN_SEGMENT,
                                                       Core::ComponentType::BEHAVIORAL_VOLTAGE,
                                                       Core::ComponentType::BEHAVIORAL_CURRENT,
                                                       Core::ComponentType::LAPLACE_BLOCK,
                                                       Core::ComponentType::Z_DOMAIN_BLOCK,
                                                       Core::ComponentType::RF_BLOCK,
                                                       Core::ComponentType::LOOP_PROBE});
    return std::ranges::contains(OTHER_TYPES, type);
}

/**
 * @brief   Whether a model sets the part: diodes, transistors, IGBTs and op-amps.
 * @param[in] type  Component type to inspect.
 * @return  True when the part offers ready, library or custom device models.
 */
bool HasModelChoice(const Core::ComponentType type) {
    return FindModeledProperty(type) != nullptr;
}

/**
 * @brief   Value fields show for parts with a value, and for parts with a model only while they are custom.
 * @param[in] component  Component to inspect.
 * @return  True when numeric parameter or value inputs are shown for the component in its current state.
 */
bool ShowsValueFields(const Core::Component &component) {
    const Core::ComponentType type = component.GetType();
    if (const ModeledPropertyEntry *entry = FindModeledProperty(type)) {
        return entry->ShowsValues(component);
    }
    return HasParametersOnly(type) || component.HasValue();
}

/**
 * @brief   Tells whether a part has a main value that typing can start editing.
 * @param[in] component  Component to inspect.
 * @return  True for parts with a value (resistors, capacitors, inductors, VCC, controlled sources), DC sources and
 *          ideal op-amps; false for parts set by a model or a waveform.
 */
bool CanStartTypingValue(const Core::Component &component) {
    const Core::ComponentType type = component.GetType();
    if (Core::IsSource(type)) {
        return static_cast<const Core::Source &>(component).GetSourceType() == Core::Source::SourceType::DC;
    }
    if (type == Core::ComponentType::OP_AMP) {
        return static_cast<const Core::OpAmp &>(component).IsIdeal();
    }
    return component.HasValue() && !HasModelChoice(type);
}

} // namespace GUI
