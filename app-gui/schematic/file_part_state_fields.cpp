/**
 * @file    file_part_state_fields.cpp
 * @brief   Writes and reads the state that only some kinds of part carry in the schematic file.
 */

#include "schematic/file_part_state_fields.h"

#include "circuit/components/behavioral_source.h"
#include "circuit/components/bus_tap.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/controlled_source.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/net_label.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/rf_block.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/subcircuit_pin.h"
#include "circuit/components/switch.h"
#include "circuit/components/transfer_function_block.h"
#include "nlohmann/json.hpp"
#include "schematic/file_json.h"
#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <vector>

namespace GUI {

namespace {

// Each pair fills what one kind of part carries, and does nothing for the others; a missing key keeps the default

/**
 * @brief   The current a controlled source follows; a missing one loads as none, and the simulation then asks for one.
 */
void WriteControllingCurrent(const Core::Component &component, nlohmann::json &object) {
    if (Core::IsCurrentControlled(component.GetType())) {
        object["control"] = static_cast<const Core::ControlledSource &>(component).GetControllingCurrent();
    }
}

std::expected<void, std::string> ReadControllingCurrent(const nlohmann::json &object, Core::Component &component) {
    if (!Core::IsCurrentControlled(component.GetType())) {
        return {};
    }
    std::string current;
    const std::expected<bool, std::string> has_current =
        ReadOptionalString(object, "control", current, "has a controlling current that is not text");
    if (!has_current) {
        return std::unexpected(has_current.error());
    }
    if (*has_current) {
        static_cast<Core::ControlledSource &>(component).SetControllingCurrent(current);
    }
    return {};
}

/**
 * @brief   The expression of a behavioral source, kept as written; a missing one loads as the default.
 */
void WriteBehavioralExpression(const Core::Component &component, nlohmann::json &object) {
    if (Core::IsBehavioralSource(component.GetType())) {
        object["expression"] = static_cast<const Core::BehavioralSource &>(component).GetExpression();
    }
}

std::expected<void, std::string> ReadBehavioralExpression(const nlohmann::json &object, Core::Component &component) {
    if (!Core::IsBehavioralSource(component.GetType())) {
        return {};
    }
    std::string expression;
    const std::expected<bool, std::string> has_expression =
        ReadOptionalString(object, "expression", expression, "has an expression that is not text");
    if (!has_expression) {
        return std::unexpected(has_expression.error());
    }
    if (*has_expression) {
        static_cast<Core::BehavioralSource &>(component).SetExpression(expression);
    }
    return {};
}

/**
 * @brief   The net of a label or of a pin marker.
 */
void WriteNetName(const Core::Component &component, nlohmann::json &object) {
    const Core::ComponentType type = component.GetType();
    if (type != Core::ComponentType::NET_LABEL && !Core::IsSubcircuitPin(type)) {
        return;
    }
    // A label or pin marker with no name yet is saved without the key
    if (const std::string &net = static_cast<const Core::NetLabel &>(component).GetNet(); !net.empty()) {
        object["net"] = net;
    }
}

std::expected<void, std::string> ReadNetName(const nlohmann::json &object, Core::Component &component) {
    const Core::ComponentType type = component.GetType();
    if ((type != Core::ComponentType::NET_LABEL && !Core::IsSubcircuitPin(type)) || !object.contains("net")) {
        return {};
    }
    const std::optional<std::string> net = ReadString(object, "net");
    const bool is_pin = Core::IsSubcircuitPin(type);
    const bool valid =
        net && (is_pin ? Core::SubcircuitInstance::IsValidIdentifier(*net) : Core::NetLabel::IsValidLabel(*net));
    if (!valid) {
        return std::unexpected(is_pin ? "has a subcircuit pin name that is not an identifier"
                                      : "has a net name that is not a valid net or bus specification");
    }
    static_cast<Core::NetLabel &>(component).SetNet(*net);
    return {};
}

/**
 * @brief   The bit or slice selector of a bus tap.
 */
void WriteBusTapMember(const Core::Component &component, nlohmann::json &object) {
    if (component.GetType() != Core::ComponentType::BUS_TAP) {
        return;
    }
    if (const std::string &member = static_cast<const Core::BusTap &>(component).GetMember(); !member.empty()) {
        object["member"] = member;
    }
}

std::expected<void, std::string> ReadBusTapMember(const nlohmann::json &object, Core::Component &component) {
    if (component.GetType() != Core::ComponentType::BUS_TAP || !object.contains("member")) {
        return {};
    }
    const std::optional<std::string> member = ReadString(object, "member");
    if (!member || !Core::BusTap::IsValidMember(*member)) {
        return std::unexpected("has a bus tap member that is not a valid index, slice, or net");
    }
    static_cast<Core::BusTap &>(component).SetMember(*member);
    return {};
}

/**
 * @brief   A marker that is a port saves its number and reference impedance; one that is not saves nothing, and a pin
 *          marker saved without a port is no port.
 */
void WritePortSettings(const Core::Component &component, nlohmann::json &object) {
    if (!Core::IsSubcircuitPin(component.GetType())) {
        return;
    }
    const Core::PortSettings &port = static_cast<const Core::SubcircuitPinMarker &>(component).GetPort();
    if (port.IsPort) {
        object["port"] = {{"number", port.Number}, {"z0", port.ReferenceOhms}};
    }
}

std::expected<void, std::string> ReadPortSettings(const nlohmann::json &object, Core::Component &component) {
    if (!Core::IsSubcircuitPin(component.GetType()) || !object.contains("port")) {
        return {};
    }
    const nlohmann::json &port = object["port"];
    const std::optional<int> number = port.is_object() ? ReadInt(port, "number") : std::nullopt;
    const std::optional<double> reference = port.is_object() ? ReadNumber(port, "z0") : std::nullopt;
    if (!number || !reference || *number < 1 || *reference <= 0.0) {
        return std::unexpected("has an S-parameter port without a valid number and reference impedance");
    }
    static_cast<Core::SubcircuitPinMarker &>(component).SetPort(
        {.IsPort = true, .Number = *number, .ReferenceOhms = *reference});
    return {};
}

/**
 * @brief   A switch saved without a state stays open; a push button keeps optional polarity and timed window fields.
 */
void WriteSwitchState(const Core::Component &component, nlohmann::json &object) {
    if (!Core::IsSwitch(component.GetType())) {
        return;
    }
    const auto &contact = static_cast<const Core::Switch &>(component);
    object["closed"] = contact.IsClosed();
    if (component.GetType() != Core::ComponentType::PUSH_BUTTON) {
        return;
    }
    if (contact.IsNormallyClosed()) {
        object["normally_closed"] = true;
    }
    if (const std::optional<Core::PushButtonTiming> &timing = contact.GetTimedWindow()) {
        object["press_time"] = timing->PressTime;
        object["release_time"] = timing->ReleaseTime;
    }
}

std::expected<void, std::string> ReadPushButtonTiming(const nlohmann::json &object, Core::Switch &contact) {
    const bool has_press = object.contains("press_time");
    const bool has_release = object.contains("release_time");
    if (!has_press && !has_release) {
        return {};
    }
    if (has_press != has_release) {
        return std::unexpected("has a push button timed window missing press_time or release_time");
    }
    const std::optional<double> press_time = ReadNumber(object, "press_time");
    const std::optional<double> release_time = ReadNumber(object, "release_time");
    if (!press_time || !release_time) {
        return std::unexpected("has a push button press_time or release_time that is not a number");
    }
    const Core::PushButtonTiming timing{.PressTime = *press_time, .ReleaseTime = *release_time};
    if (!Core::Switch::IsValidTiming(timing)) {
        return std::unexpected("has an invalid push button timed window");
    }
    contact.SetTimedWindow(timing);
    return {};
}

std::expected<void, std::string> ReadSwitchState(const nlohmann::json &object, Core::Component &component) {
    if (!Core::IsSwitch(component.GetType())) {
        return {};
    }
    auto &contact = static_cast<Core::Switch &>(component);
    bool is_closed = false;
    const std::expected<bool, std::string> has_state =
        ReadOptionalBool(object, "closed", is_closed, "has a closed flag that is not true or false");
    if (!has_state) {
        return std::unexpected(has_state.error());
    }
    if (*has_state) {
        contact.SetClosed(is_closed);
    }
    if (component.GetType() != Core::ComponentType::PUSH_BUTTON) {
        return {};
    }
    bool is_nc = false;
    const std::expected<bool, std::string> has_nc =
        ReadOptionalBool(object, "normally_closed", is_nc, "has a normally_closed flag that is not true or false");
    if (!has_nc) {
        return std::unexpected(has_nc.error());
    }
    if (*has_nc) {
        contact.SetNormallyClosed(is_nc);
    }
    return ReadPushButtonTiming(object, contact);
}

/**
 * @brief   A changeover switch saved without a throw state stays on Throw A in two-position mode.
 */
void WriteChangeoverSwitchState(const Core::Component &component, nlohmann::json &object) {
    if (!Core::IsChangeoverSwitch(component.GetType())) {
        return;
    }
    const auto &changeover = static_cast<const Core::ChangeoverSwitch &>(component);
    object["throw_b"] = changeover.IsThrowB();
    if (changeover.IsCenterOff()) {
        object["center_off"] = true;
        object["position"] = Core::GetChangeoverPositionName(changeover.GetPosition());
    }
}

std::expected<void, std::string> ReadChangeoverSwitchState(const nlohmann::json &object, Core::Component &component) {
    if (!Core::IsChangeoverSwitch(component.GetType())) {
        return {};
    }
    auto &changeover = static_cast<Core::ChangeoverSwitch &>(component);
    bool is_center_off = false;
    bool is_throw_b = false;
    std::string position_text;
    const std::expected<bool, std::string> has_center_off =
        ReadOptionalBool(object, "center_off", is_center_off, "has a center_off flag that is not true or false");
    const std::expected<bool, std::string> has_throw_b =
        ReadOptionalBool(object, "throw_b", is_throw_b, "has a throw_b flag that is not true or false");
    const std::expected<bool, std::string> has_position =
        ReadOptionalString(object, "position", position_text, "has a position that is not text");
    if (const std::expected<void, std::string> error = FirstError({has_center_off, has_throw_b, has_position});
        !error) {
        return error;
    }
    if (*has_center_off) {
        changeover.SetCenterOff(is_center_off);
    }
    if (*has_position) {
        const std::optional<Core::ChangeoverPosition> parsed = Core::ParseChangeoverPosition(position_text);
        if (!parsed) {
            return std::unexpected(std::format("has an unknown switch position \"{}\"", position_text));
        }
        changeover.SetPosition(*parsed);
    } else if (*has_throw_b) {
        changeover.SetThrowB(is_throw_b);
    }
    return {};
}

/**
 * @brief   A potentiometer saved without a wiper keeps it in the middle, and without a taper stays linear.
 */
void WriteWiper(const Core::Component &component, nlohmann::json &object) {
    if (component.GetType() == Core::ComponentType::POTENTIOMETER) {
        const auto &pot = static_cast<const Core::Potentiometer &>(component);
        object["wiper"] = pot.GetWiper();
        object["taper"] = Core::GetPotentiometerTaperName(pot.GetTaper());
    }
}

std::expected<void, std::string> ReadWiper(const nlohmann::json &object, Core::Component &component) {
    if (component.GetType() != Core::ComponentType::POTENTIOMETER) {
        return {};
    }
    auto &pot = static_cast<Core::Potentiometer &>(component);
    double wiper = 0.0;
    const std::expected<bool, std::string> has_wiper =
        ReadOptionalNumber(object,
                           "wiper",
                           wiper,
                           "has a wiper that is not a number from 0 to 1",
                           &Core::Potentiometer::IsValidWiper);
    if (!has_wiper) {
        return std::unexpected(has_wiper.error());
    }
    if (*has_wiper) {
        pot.SetWiper(wiper);
    }
    std::string taper_name;
    const std::expected<bool, std::string> has_taper =
        ReadOptionalString(object, "taper", taper_name, "has a taper that is not text");
    if (!has_taper) {
        return std::unexpected(has_taper.error());
    }
    if (*has_taper) {
        const std::optional<Core::PotentiometerTaper> taper = Core::ParsePotentiometerTaper(taper_name);
        if (!taper) {
            return std::unexpected(std::format("has an unknown taper \"{}\"", taper_name));
        }
        pot.SetTaper(*taper);
    }
    return {};
}

/**
 * @brief   A logic input saved without a state stays low.
 */
void WriteLogicInputState(const Core::Component &component, nlohmann::json &object) {
    if (component.GetType() == Core::ComponentType::LOGIC_INPUT) {
        object["high"] = static_cast<const Core::LogicInput &>(component).IsHigh();
    }
}

std::expected<void, std::string> ReadLogicInputState(const nlohmann::json &object, Core::Component &component) {
    if (component.GetType() != Core::ComponentType::LOGIC_INPUT) {
        return {};
    }
    bool is_high = false;
    const std::expected<bool, std::string> has_state =
        ReadOptionalBool(object, "high", is_high, "has a high flag that is not true or false");
    if (!has_state) {
        return std::unexpected(has_state.error());
    }
    if (*has_state) {
        static_cast<Core::LogicInput &>(component).SetHigh(is_high);
    }
    return {};
}

std::expected<bool, std::string> ReadNumberArray(const nlohmann::json &object,
                                                 const char *key,
                                                 std::vector<double> &target,
                                                 const std::string_view error_text) {
    if (!object.contains(key)) {
        return false;
    }
    const nlohmann::json &entry = object.at(key);
    if (!entry.is_array() || entry.empty()) {
        return std::unexpected(std::string(error_text));
    }
    std::vector<double> values;
    values.reserve(entry.size());
    for (const nlohmann::json &item : entry) {
        if (!item.is_number()) {
            return std::unexpected(std::string(error_text));
        }
        const double value = item.get<double>();
        if (!std::isfinite(value)) {
            return std::unexpected(std::string(error_text));
        }
        values.push_back(value);
    }
    target = std::move(values);
    return true;
}

/**
 * @brief   Writes numerator, denominator, and (for Z-domain) sample rate of a transfer-function block.
 */
void WriteTransferFunctionFields(const Core::Component &component, nlohmann::json &object) {
    if (component.GetType() == Core::ComponentType::LAPLACE_BLOCK) {
        const auto &block = static_cast<const Core::LaplaceBlock &>(component);
        object["numerator"] = block.GetNumerator();
        object["denominator"] = block.GetDenominator();
        return;
    }
    if (component.GetType() == Core::ComponentType::Z_DOMAIN_BLOCK) {
        const auto &block = static_cast<const Core::ZDomainBlock &>(component);
        object["numerator"] = block.GetNumerator();
        object["denominator"] = block.GetDenominator();
        object["sample_rate_hz"] = block.GetSampleRateHz();
    }
}

std::expected<void, std::string> ReadTransferFunctionFields(const nlohmann::json &object, Core::Component &component) {
    const Core::ComponentType type = component.GetType();
    if (!Core::IsTransferFunctionBlock(type)) {
        return {};
    }
    if (type == Core::ComponentType::LAPLACE_BLOCK) {
        auto &block = static_cast<Core::LaplaceBlock &>(component);
        std::vector<double> numerator = block.GetNumerator();
        std::vector<double> denominator = block.GetDenominator();
        const auto read_num = ReadNumberArray(object, "numerator", numerator, "has invalid numerator coefficients");
        if (!read_num) {
            return std::unexpected(read_num.error());
        }
        const auto read_den =
            ReadNumberArray(object, "denominator", denominator, "has invalid denominator coefficients");
        if (!read_den) {
            return std::unexpected(read_den.error());
        }
        if (!Core::LaplaceBlock::IsValidTransferFunction(numerator, denominator)) {
            return std::unexpected("has an improper or invalid Laplace transfer function");
        }
        block.SetNumerator(std::move(numerator));
        block.SetDenominator(std::move(denominator));
        return {};
    }
    auto &block = static_cast<Core::ZDomainBlock &>(component);
    std::vector<double> numerator = block.GetNumerator();
    std::vector<double> denominator = block.GetDenominator();
    double sample_rate = block.GetSampleRateHz();
    const auto read_num = ReadNumberArray(object, "numerator", numerator, "has invalid numerator coefficients");
    if (!read_num) {
        return std::unexpected(read_num.error());
    }
    const auto read_den = ReadNumberArray(object, "denominator", denominator, "has invalid denominator coefficients");
    if (!read_den) {
        return std::unexpected(read_den.error());
    }
    const auto read_fs = ReadOptionalNumber(object,
                                            "sample_rate_hz",
                                            sample_rate,
                                            "has a sample rate that is not a positive number",
                                            [](const double value) { return std::isfinite(value) && value > 0.0; });
    if (!read_fs) {
        return std::unexpected(read_fs.error());
    }
    if (!Core::ZDomainBlock::IsValidTransferFunction(numerator, denominator, sample_rate)) {
        return std::unexpected("has an invalid Z-domain transfer function");
    }
    block.SetNumerator(std::move(numerator));
    block.SetDenominator(std::move(denominator));
    block.SetSampleRateHz(sample_rate);
    return {};
}

std::expected<void, std::string>
ReadOptionalDoubleField(const nlohmann::json &object, const char *key, std::optional<double> &target) {
    const auto it = object.find(key);
    if (it == object.end() || it->is_null()) {
        target.reset();
        return {};
    }
    if (!it->is_number()) {
        return std::unexpected(std::format("has an RF block {} that is not a number", key));
    }
    target = it->get<double>();
    return {};
}

/**
 * @brief   An RF IC block saves its datasheet parameters in a nested "rf_block" object.
 */
void WriteRfBlockParameters(const Core::Component &component, nlohmann::json &object) {
    if (component.GetType() != Core::ComponentType::RF_BLOCK) {
        return;
    }
    const Core::RfBlockParameters &params = static_cast<const Core::RfBlock &>(component).GetParameters();
    nlohmann::json rf = {
        {"gain_db", params.GainDecibels},
        {"nf_db", params.NoiseFigureDecibels},
        {"zin", params.InputImpedanceOhms},
        {"zout", params.OutputImpedanceOhms},
        {"lo_phase_noise_offset_hz", params.LoPhaseNoiseOffsetHz},
        {"supply_current_a", params.SupplyCurrentAmps},
    };
    if (params.InputP1dBDbm) {
        rf["p1db_dbm"] = *params.InputP1dBDbm;
    }
    if (params.InputIip3Dbm) {
        rf["iip3_dbm"] = *params.InputIip3Dbm;
    }
    if (params.LoPhaseNoiseDbcHz) {
        rf["lo_phase_noise_dbc_hz"] = *params.LoPhaseNoiseDbcHz;
    }
    object["rf_block"] = std::move(rf);
}

std::expected<void, std::string> ReadRfBlockParameters(const nlohmann::json &object, Core::Component &component) {
    if (component.GetType() != Core::ComponentType::RF_BLOCK) {
        return {};
    }
    const auto it = object.find("rf_block");
    if (it == object.end()) {
        return {};
    }
    if (!it->is_object()) {
        return std::unexpected("has RF block settings that are not an object");
    }
    Core::RfBlockParameters params;
    params.InputP1dBDbm.reset();
    params.InputIip3Dbm.reset();
    params.LoPhaseNoiseDbcHz.reset();
    if (const auto required = FirstError({
            ReadOptionalNumber(*it, "gain_db", params.GainDecibels, "has an RF block gain that is not a number"),
            ReadOptionalNumber(*it, "nf_db", params.NoiseFigureDecibels, "has an RF block NF that is not a number"),
            ReadOptionalNumber(*it, "zin", params.InputImpedanceOhms, "has an RF block Zin that is not a number"),
            ReadOptionalNumber(*it, "zout", params.OutputImpedanceOhms, "has an RF block Zout that is not a number"),
            ReadOptionalNumber(*it,
                               "lo_phase_noise_offset_hz",
                               params.LoPhaseNoiseOffsetHz,
                               "has an RF block LO offset that is not a number"),
            ReadOptionalNumber(*it,
                               "supply_current_a",
                               params.SupplyCurrentAmps,
                               "has an RF block supply current that is not a number"),
        });
        !required) {
        return required;
    }
    for (const auto &[key, target] : {std::pair{"p1db_dbm", &params.InputP1dBDbm},
                                      std::pair{"iip3_dbm", &params.InputIip3Dbm},
                                      std::pair{"lo_phase_noise_dbc_hz", &params.LoPhaseNoiseDbcHz}}) {
        if (const auto opt = ReadOptionalDoubleField(*it, key, *target); !opt) {
            return opt;
        }
    }
    if (!Core::RfBlock::IsValidParameters(params)) {
        return std::unexpected("has RF block parameters outside valid ranges");
    }
    static_cast<Core::RfBlock &>(component).SetParameters(params);
    return {};
}

/**
 * @struct  StateCodec
 * @brief   The functions that write and read one piece of state, side by side so a key is never added to one only.
 */
struct StateCodec {
    void (*Write)(const Core::Component &, nlohmann::json &);
    std::expected<void, std::string> (*Read)(const nlohmann::json &, Core::Component &);
};

constexpr auto STATE_CODECS = std::to_array<StateCodec>({
    {&WriteControllingCurrent, &ReadControllingCurrent},
    {&WriteBehavioralExpression, &ReadBehavioralExpression},
    {&WriteNetName, &ReadNetName},
    {&WriteBusTapMember, &ReadBusTapMember},
    {&WritePortSettings, &ReadPortSettings},
    {&WriteSwitchState, &ReadSwitchState},
    {&WriteChangeoverSwitchState, &ReadChangeoverSwitchState},
    {&WriteWiper, &ReadWiper},
    {&WriteLogicInputState, &ReadLogicInputState},
    {&WriteTransferFunctionFields, &ReadTransferFunctionFields},
    {&WriteRfBlockParameters, &ReadRfBlockParameters},
});

} // namespace

/**
 * @brief   Writes the state of the parts that have one, such as the current a controlled source follows, the
 *          expression of a behavioral source, a net name or a switch position.
 * @param[in]     component  Part to write.
 * @param[in,out] object     Element object that receives the keys.
 */
void WriteStateFields(const Core::Component &component, nlohmann::json &object) {
    for (const StateCodec &codec : STATE_CODECS) {
        codec.Write(component, object);
    }
}

/**
 * @brief   Reads what only some kinds of part carry: the current a controlled source follows, the expression of a
 *          behavioral source, a net name, a port, a switch state, a wiper and the state of a logic input.
 * @param[in]     object     Element object to read.
 * @param[in,out] component  Part that receives the state.
 * @return  Nothing on success, or what is wrong with the state.
 */
std::expected<void, std::string> ReadStateFields(const nlohmann::json &object, Core::Component &component) {
    for (const StateCodec &codec : STATE_CODECS) {
        if (const auto read = codec.Read(object, component); !read) {
            return read;
        }
    }
    return {};
}

} // namespace GUI
