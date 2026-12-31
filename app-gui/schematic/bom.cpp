/**
 * @file    bom.cpp
 * @brief   Builds a grouped Bill of Materials from a schematic and formats it as Markdown or CSV.
 */

#include "schematic/bom.h"

#include "base/csv_fields.h"
#include "circuit/components/bbd.h"
#include "circuit/components/bbd_clock_driver.h"
#include "circuit/components/behavioral_source.h"
#include "circuit/components/bjt.h"
#include "circuit/components/charge_pump.h"
#include "circuit/components/clock.h"
#include "circuit/components/compander.h"
#include "circuit/components/comparator.h"
#include "circuit/components/component.h"
#include "circuit/components/diac.h"
#include "circuit/components/diode.h"
#include "circuit/components/dual_rail_charge_pump.h"
#include "circuit/components/fuse.h"
#include "circuit/components/igbt.h"
#include "circuit/components/jfet.h"
#include "circuit/components/linear_regulator.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/ota.h"
#include "circuit/components/ota_buffer.h"
#include "circuit/components/pentode.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/relay.h"
#include "circuit/components/rf_block.h"
#include "circuit/components/source.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/thyristor.h"
#include "circuit/components/touchstone_block.h"
#include "circuit/components/transfer_function_block.h"
#include "circuit/components/transformer.h"
#include "circuit/components/transmission_line.h"
#include "circuit/components/triode.h"
#include "circuit/components/voltage_controlled_switch.h"
#include "schematic/element_factory.h"
#include "schematic/schematic.h"
#include "spice/spice_value.h"
#include "ui_elements/ui_behavioral_source.h"
#include "ui_elements/ui_element.h"
#include "ui_elements/ui_source.h"
#include <algorithm>
#include <cctype>
#include <compare>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace GUI {

namespace {

bool IsDigit(const char character) {
    return std::isdigit(static_cast<unsigned char>(character)) != 0;
}

bool IsBomComponent(const Core::ComponentType type) {
    switch (type) {
    case Core::ComponentType::GROUND:
    case Core::ComponentType::NET_LABEL:
    case Core::ComponentType::BUS_TAP:
    case Core::ComponentType::INITIAL_VOLTAGE:
    case Core::ComponentType::NODESET:
    case Core::ComponentType::PIN:
    case Core::ComponentType::LOOP_PROBE:
    case Core::ComponentType::LOGIC_OUTPUT:
    case Core::ComponentType::SEVEN_SEGMENT:
        return false;
    case Core::ComponentType::RESISTOR:
    case Core::ComponentType::CAPACITOR:
    case Core::ComponentType::INDUCTOR:
    case Core::ComponentType::VCC:
    case Core::ComponentType::VOLTAGE_SOURCE:
    case Core::ComponentType::CURRENT_SOURCE:
    case Core::ComponentType::DIODE:
    case Core::ComponentType::ZENER_DIODE:
    case Core::ComponentType::LED:
    case Core::ComponentType::NPN:
    case Core::ComponentType::PNP:
    case Core::ComponentType::NMOS:
    case Core::ComponentType::PMOS:
    case Core::ComponentType::VCVS:
    case Core::ComponentType::VCCS:
    case Core::ComponentType::CCCS:
    case Core::ComponentType::CCVS:
    case Core::ComponentType::BEHAVIORAL_VOLTAGE:
    case Core::ComponentType::BEHAVIORAL_CURRENT:
    case Core::ComponentType::OP_AMP:
    case Core::ComponentType::SUBCIRCUIT:
    case Core::ComponentType::POTENTIOMETER:
    case Core::ComponentType::DUAL_POTENTIOMETER:
    case Core::ComponentType::SWITCH:
    case Core::ComponentType::PUSH_BUTTON:
    case Core::ComponentType::V_SWITCH:
    case Core::ComponentType::RELAY:
    case Core::ComponentType::FUSE:
    case Core::ComponentType::TRANSFORMER:
    case Core::ComponentType::TRANSMISSION_LINE:
    case Core::ComponentType::TOUCHSTONE_ONE_PORT:
    case Core::ComponentType::TOUCHSTONE_TWO_PORT:
    case Core::ComponentType::LAPLACE_BLOCK:
    case Core::ComponentType::Z_DOMAIN_BLOCK:
    case Core::ComponentType::RF_BLOCK:
    case Core::ComponentType::AND:
    case Core::ComponentType::OR:
    case Core::ComponentType::NOT:
    case Core::ComponentType::NAND:
    case Core::ComponentType::NOR:
    case Core::ComponentType::XOR:
    case Core::ComponentType::XNOR:
    case Core::ComponentType::BUFFER:
    case Core::ComponentType::TRI_STATE_BUFFER:
    case Core::ComponentType::D_FLIP_FLOP:
    case Core::ComponentType::JK_FLIP_FLOP:
    case Core::ComponentType::T_FLIP_FLOP:
    case Core::ComponentType::SR_FLIP_FLOP:
    case Core::ComponentType::CLOCK:
    case Core::ComponentType::LOGIC_INPUT:
    case Core::ComponentType::THYRISTOR:
    case Core::ComponentType::TRIAC:
    case Core::ComponentType::DIAC:
    case Core::ComponentType::GTO:
    case Core::ComponentType::IGBT:
    case Core::ComponentType::NJF:
    case Core::ComponentType::PJF:
    case Core::ComponentType::SPDT:
    case Core::ComponentType::DPDT:
    case Core::ComponentType::TPDT:
    case Core::ComponentType::TRIODE:
    case Core::ComponentType::PENTODE:
    case Core::ComponentType::BBD:
    case Core::ComponentType::BBD_CLOCK_DRIVER:
    case Core::ComponentType::COMPANDER:
    case Core::ComponentType::OTA:
    case Core::ComponentType::OTA_BUFFER:
    case Core::ComponentType::COMPARATOR:
    case Core::ComponentType::LINEAR_REGULATOR:
    case Core::ComponentType::CHARGE_PUMP:
    case Core::ComponentType::DUAL_RAIL_CHARGE_PUMP:
        return true;
    default:
        return false;
    }
}

template <typename T>
std::string FormatModeledPart(const Core::Component &component) {
    const auto &part = static_cast<const T &>(component);
    if (part.GetFidelity() == Core::ComponentFidelity::IDEAL) {
        return std::format("{} (ideal)", part.GetModelName());
    }
    return part.GetModelName();
}

std::string FormatLogicPartValue(const Core::Component &component) {
    const auto &part = static_cast<const Core::LogicPart &>(component);
    const std::string level = Core::FormatValue(part.GetParameters().LogicLevel);
    if (Core::HasVariableInputs(component.GetType())) {
        return std::format("{}-in, {}V", part.GetInputCount(), level);
    }
    return std::format("{}V", level);
}

std::string FormatRfBlockValue(const Core::RfBlock &block) {
    const Core::RfBlockParameters &params = block.GetParameters();
    if (const Core::RfBlockPreset *preset = Core::MatchRfBlockPreset(params)) {
        return preset->Name;
    }
    return std::format("{} dB, NF {} dB",
                       Core::FormatFixed(params.GainDecibels, 1),
                       Core::FormatFixed(params.NoiseFigureDecibels, 1));
}

std::string FormatValueOrModel(const Core::Component &component) {
    switch (component.GetType()) {
    case Core::ComponentType::RESISTOR:
    case Core::ComponentType::CAPACITOR:
    case Core::ComponentType::INDUCTOR:
        return GetValueLabel(component);
    case Core::ComponentType::POTENTIOMETER:
    case Core::ComponentType::DUAL_POTENTIOMETER: {
        const auto &pot = static_cast<const Core::Potentiometer &>(component);
        return std::format("{} {}", GetValueLabel(component), Core::GetPotentiometerTaperLabel(pot.GetTaper()));
    }
    case Core::ComponentType::VCC:
        return std::format("{}V", Core::FormatValue(component.GetValue()));
    case Core::ComponentType::VOLTAGE_SOURCE:
    case Core::ComponentType::CURRENT_SOURCE: {
        const auto &source = static_cast<const Core::Source &>(component);
        if (const std::optional<std::string> waveform = DescribeWaveform(source)) {
            return *waveform;
        }
        return std::format("{}{}", GetValueLabel(component), component.GetUnit());
    }
    case Core::ComponentType::VCVS:
    case Core::ComponentType::VCCS:
    case Core::ComponentType::CCCS:
    case Core::ComponentType::CCVS:
        return Core::FormatValue(component.GetValue()) + component.GetUnit();
    case Core::ComponentType::BEHAVIORAL_VOLTAGE:
    case Core::ComponentType::BEHAVIORAL_CURRENT:
        return FormatBehavioralLabel(static_cast<const Core::BehavioralSource &>(component));
    case Core::ComponentType::DIODE:
    case Core::ComponentType::ZENER_DIODE:
    case Core::ComponentType::LED:
        return FormatModeledPart<Core::Diode>(component);
    case Core::ComponentType::NPN:
    case Core::ComponentType::PNP:
        return FormatModeledPart<Core::BJT>(component);
    case Core::ComponentType::NMOS:
    case Core::ComponentType::PMOS:
        return FormatModeledPart<Core::MOSFET>(component);
    case Core::ComponentType::NJF:
    case Core::ComponentType::PJF:
        return FormatModeledPart<Core::JFET>(component);
    case Core::ComponentType::IGBT:
        return FormatModeledPart<Core::IGBT>(component);
    case Core::ComponentType::TRIODE:
        return FormatModeledPart<Core::Triode>(component);
    case Core::ComponentType::PENTODE:
        return FormatModeledPart<Core::Pentode>(component);
    case Core::ComponentType::BBD:
        return FormatModeledPart<Core::Bbd>(component);
    case Core::ComponentType::BBD_CLOCK_DRIVER:
        return FormatModeledPart<Core::BbdClockDriver>(component);
    case Core::ComponentType::COMPANDER:
        return FormatModeledPart<Core::Compander>(component);
    case Core::ComponentType::OTA:
        return FormatModeledPart<Core::Ota>(component);
    case Core::ComponentType::OTA_BUFFER:
        return FormatModeledPart<Core::OtaBuffer>(component);
    case Core::ComponentType::COMPARATOR:
        return FormatModeledPart<Core::Comparator>(component);
    case Core::ComponentType::LINEAR_REGULATOR:
        return FormatModeledPart<Core::LinearRegulator>(component);
    case Core::ComponentType::CHARGE_PUMP:
        return FormatModeledPart<Core::ChargePump>(component);
    case Core::ComponentType::DUAL_RAIL_CHARGE_PUMP:
        return FormatModeledPart<Core::DualRailChargePump>(component);
    case Core::ComponentType::OP_AMP: {
        const auto &op_amp = static_cast<const Core::OpAmp &>(component);
        std::string model = op_amp.GetModelName();
        if (op_amp.IsIdeal()) {
            model += std::format(" {}Hz", Core::FormatValue(op_amp.GetIdealBandwidth()));
        }
        return model;
    }
    case Core::ComponentType::SUBCIRCUIT:
        return static_cast<const Core::SubcircuitInstance &>(component).GetDefinitionName();
    case Core::ComponentType::TOUCHSTONE_ONE_PORT:
    case Core::ComponentType::TOUCHSTONE_TWO_PORT:
        return static_cast<const Core::TouchstoneBlock &>(component).GetFileName();
    case Core::ComponentType::LAPLACE_BLOCK:
        return static_cast<const Core::LaplaceBlock &>(component).FormatLaplaceExpression();
    case Core::ComponentType::Z_DOMAIN_BLOCK:
        return std::format("fs={}Hz",
                           Core::FormatValue(static_cast<const Core::ZDomainBlock &>(component).GetSampleRateHz()));
    case Core::ComponentType::RF_BLOCK:
        return FormatRfBlockValue(static_cast<const Core::RfBlock &>(component));
    case Core::ComponentType::TRANSFORMER: {
        const auto &transformer = static_cast<const Core::Transformer &>(component);
        return std::format("{} {:g}:1",
                           Core::FormatValue(transformer.GetValue()),
                           transformer.GetParameters().TurnsRatio);
    }
    case Core::ComponentType::TRANSMISSION_LINE: {
        const auto &line = static_cast<const Core::TransmissionLine &>(component);
        return std::format("{} Ohm {}s",
                           Core::FormatValue(line.GetValue()),
                           Core::FormatValue(line.GetParameters().Delay));
    }
    case Core::ComponentType::FUSE:
        return Core::FormatValue(static_cast<const Core::Fuse &>(component).GetParameters().RatedCurrent) + "A";
    case Core::ComponentType::THYRISTOR:
    case Core::ComponentType::TRIAC:
    case Core::ComponentType::GTO:
        return std::format(
            "IH {}A",
            Core::FormatValue(static_cast<const Core::Thyristor &>(component).GetParameters().HoldingCurrent));
    case Core::ComponentType::DIAC:
        return std::format(
            "VBO {}V",
            Core::FormatValue(static_cast<const Core::Diac &>(component).GetParameters().BreakoverVoltage));
    case Core::ComponentType::CLOCK: {
        const Core::ClockParameters &figures = static_cast<const Core::Clock &>(component).GetParameters();
        return std::format("{}Hz {}%",
                           Core::FormatValue(figures.Frequency),
                           Core::FormatValue(figures.DutyCycle * 100.0));
    }
    case Core::ComponentType::LOGIC_INPUT:
        return std::format(
            "{}V",
            Core::FormatValue(static_cast<const Core::LogicInput &>(component).GetParameters().LogicLevel));
    case Core::ComponentType::AND:
    case Core::ComponentType::OR:
    case Core::ComponentType::NOT:
    case Core::ComponentType::NAND:
    case Core::ComponentType::NOR:
    case Core::ComponentType::XOR:
    case Core::ComponentType::XNOR:
    case Core::ComponentType::BUFFER:
    case Core::ComponentType::TRI_STATE_BUFFER:
    case Core::ComponentType::D_FLIP_FLOP:
    case Core::ComponentType::JK_FLIP_FLOP:
    case Core::ComponentType::T_FLIP_FLOP:
    case Core::ComponentType::SR_FLIP_FLOP:
        return FormatLogicPartValue(component);
    case Core::ComponentType::V_SWITCH:
        return std::format(
            "Vth {}V",
            Core::FormatValue(static_cast<const Core::VoltageControlledSwitch &>(component).GetParameters().Threshold));
    case Core::ComponentType::RELAY:
        return std::format(
            "Vpull {}V",
            Core::FormatValue(static_cast<const Core::Relay &>(component).GetParameters().PullInVoltage));
    case Core::ComponentType::SWITCH:
    case Core::ComponentType::PUSH_BUTTON:
    case Core::ComponentType::SPDT:
    case Core::ComponentType::DPDT:
    case Core::ComponentType::TPDT:
    case Core::ComponentType::GROUND:
    case Core::ComponentType::NET_LABEL:
    case Core::ComponentType::BUS_TAP:
    case Core::ComponentType::INITIAL_VOLTAGE:
    case Core::ComponentType::NODESET:
    case Core::ComponentType::PIN:
    case Core::ComponentType::LOOP_PROBE:
    case Core::ComponentType::LOGIC_OUTPUT:
    case Core::ComponentType::SEVEN_SEGMENT:
    default:
        return "";
    }
}

std::size_t AdvanceDigits(const std::string_view text, std::size_t index) {
    while (index < text.size() && IsDigit(text[index])) {
        ++index;
    }
    return index;
}

std::string_view SignificantDigits(const std::string_view text, std::size_t start, const std::size_t end) {
    // Strip leading zeros so "02" and "2" compare equal numerically without risking integer overflow
    while (start < end && text[start] == '0') {
        ++start;
    }
    return text.substr(start, end - start);
}

std::strong_ordering CompareNumericRun(const std::string_view first,
                                       std::size_t &first_index,
                                       const std::string_view second,
                                       std::size_t &second_index) {
    const std::size_t first_end = AdvanceDigits(first, first_index);
    const std::size_t second_end = AdvanceDigits(second, second_index);
    const std::string_view first_digits = SignificantDigits(first, first_index, first_end);
    const std::string_view second_digits = SignificantDigits(second, second_index, second_end);
    if (first_digits.size() != second_digits.size()) {
        return first_digits.size() <=> second_digits.size();
    }
    if (first_digits != second_digits) {
        return first_digits <=> second_digits;
    }
    first_index = first_end;
    second_index = second_end;
    return std::strong_ordering::equal;
}

bool CompareDesignators(const std::string_view first, const std::string_view second) {
    std::size_t first_index = 0;
    std::size_t second_index = 0;
    while (first_index < first.size() && second_index < second.size()) {
        if (IsDigit(first[first_index]) && IsDigit(second[second_index])) {
            const std::strong_ordering order = CompareNumericRun(first, first_index, second, second_index);
            if (order != std::strong_ordering::equal) {
                return order == std::strong_ordering::less;
            }
            continue;
        }
        const auto first_char =
            static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(first[first_index])));
        const auto second_char =
            static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(second[second_index])));
        if (first_char != second_char) {
            return first_char < second_char;
        }
        ++first_index;
        ++second_index;
    }
    if (first_index != first.size() || second_index != second.size()) {
        return first_index == first.size();
    }
    return first < second;
}

std::string EscapeMarkdownCell(const std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size());
    for (const char character : text) {
        if (character == '|') {
            escaped += "\\|";
        } else if (character == '\r' || character == '\n') {
            escaped += ' ';
        } else {
            escaped += character;
        }
    }
    return escaped;
}

} // namespace

/**
 * @brief   Collects physical and simulatable parts from a schematic, grouped by kind and value or model.
 * @param[in] schematic  Schematic whose placed elements are summarized; markers, probes and annotations are skipped.
 * @return  Rows sorted deterministically by `(Type, ValueOrModel)`, with naturally sorted designators.
 */
std::vector<BomRow> BuildBillOfMaterials(const Schematic &schematic) {
    std::map<std::pair<std::string, std::string>, BomRow> grouped;
    for (const auto &element : schematic.GetElements()) {
        const Core::Component &component = element->GetComponent();
        const Core::ComponentType type = component.GetType();
        if (!IsBomComponent(type)) {
            continue;
        }
        std::string type_name = GetPartName(type);
        std::string value_or_model = FormatValueOrModel(component);
        const std::pair<std::string, std::string> key{type_name, value_or_model};
        auto [entry, inserted] = grouped.try_emplace(key);
        if (inserted) {
            entry->second.Type = std::move(type_name);
            entry->second.ValueOrModel = std::move(value_or_model);
        }
        ++entry->second.Quantity;
        if (!component.GetName().empty()) {
            entry->second.Designators.push_back(component.GetName());
        }
    }

    std::vector<BomRow> rows;
    rows.reserve(grouped.size());
    for (auto &[key, row] : grouped) {
        std::ranges::sort(row.Designators, CompareDesignators);
        rows.push_back(std::move(row));
    }
    return rows;
}

/**
 * @brief   Formats Bill of Materials rows as a GitHub-Flavored Markdown table.
 * @param[in] rows  Grouped BOM rows to format.
 * @return  Markdown table with header, separator and one line per row, with pipes escaped.
 */
std::string FormatBomMarkdown(const std::span<const BomRow> rows) {
    std::string markdown = "| Type | Value / Model | Qty | Designators |\n"
                           "| --- | --- | --- | --- |\n";
    for (const BomRow &row : rows) {
        markdown += std::format("| {} | {} | {} | {} |\n",
                                EscapeMarkdownCell(row.Type),
                                EscapeMarkdownCell(row.ValueOrModel),
                                row.Quantity,
                                EscapeMarkdownCell(JoinBomDesignators(row.Designators)));
    }
    return markdown;
}

/**
 * @brief   Formats Bill of Materials rows as an RFC 4180 CSV table.
 * @param[in] rows  Grouped BOM rows to format.
 * @return  CSV text with header row and one line per row, quoting fields containing commas, quotes or newlines.
 */
std::string FormatBomCsv(const std::span<const BomRow> rows) {
    std::string csv = "Type,Value / Model,Quantity,Designators\n";
    for (const BomRow &row : rows) {
        csv += std::format("{},{},{},{}\n",
                           QuoteCsvField(row.Type),
                           QuoteCsvField(row.ValueOrModel),
                           row.Quantity,
                           QuoteCsvField(JoinBomDesignators(row.Designators)));
    }
    return csv;
}

/**
 * @brief   Joins designators with commas for display and export.
 * @param[in] designators  List of designator strings, such as `{"R1", "R2"}`.
 * @return  Comma-separated list, or an empty string when `designators` is empty.
 */
std::string JoinBomDesignators(const std::span<const std::string> designators) {
    std::string joined;
    for (std::size_t index = 0; index < designators.size(); ++index) {
        if (index > 0) {
            joined += ", ";
        }
        joined += designators[index];
    }
    return joined;
}

} // namespace GUI
