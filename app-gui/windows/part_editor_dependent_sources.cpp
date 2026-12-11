/**
 * @file    part_editor_dependent_sources.cpp
 * @brief   The properties of controlled and behavioral sources: their gain, the quantity they follow and their
 * expression.
 */

#include "windows/part_editor_dependent_sources.h"

#include "base/theme.h"
#include "circuit/behavioral_expression.h"
#include "circuit/circuit_currents.h"
#include "misc/cpp/imgui_stdlib.h"
#include "simulation/circuit_checks.h"
#include "simulation/simulator.h"
#include "windows/part_fields.h"
#include <format>
#include <optional>

namespace GUI {

namespace {

/// Width of the expression field of a behavioral source, in font sizes, so a typical expression shows whole.
constexpr float EXPRESSION_FIELD_WIDTH = 20.0f;
/// Width at which the help below the expression wraps, in font sizes.
constexpr float EXPRESSION_HELP_WIDTH = 24.0f;

/**
 * @brief   Any current the results report can control the source, except its own; they read as the plots name them.
 */
void DrawControllingCurrent(Core::ControlledSource &source, Schematic &schematic) {
    const std::string &current = source.GetControllingCurrent();
    const std::string preview = current.empty() ? "(none)" : std::format("I({})", current);
    DrawFieldLabel("Follows");
    if (ImGui::BeginCombo("##Follows", preview.c_str())) {
        for (const auto &element : schematic.GetElements()) {
            if (&element->GetComponent() == &source) {
                continue;
            }
            for (const std::string &name : Core::GetCurrentNames(element->GetComponent())) {
                const bool selected = name == current;
                if (ImGui::Selectable(std::format("I({})", name).c_str(), selected) && !selected) {
                    source.SetControllingCurrent(name);
                    schematic.MarkModified();
                }
            }
        }
        ImGui::EndCombo();
    }
    if (current.empty()) {
        ImGui::TextColored(GetWarningTextColor(), "Pick the current the source follows");
    }
}

} // namespace

/**
 * @brief   The gain is the ratio of output to control, so the line below spells out what it multiplies.
 * @param[in,out] source      Controlled source (VCVS, VCCS, CCCS or CCVS) being edited.
 * @param[in,out] main_value  Value field editing the source gain.
 * @param[in,out] schematic   Schematic providing candidate controlling currents and marked modified on edits.
 */
void DrawControlledSource(Core::ControlledSource &source, ValueField &main_value, Schematic &schematic) {
    if (const std::optional<double> value = main_value.Draw("Gain", source.GetUnit(), AnyValue)) {
        source.SetValue(*value);
        schematic.MarkModified();
    }
    const Core::ComponentType type = source.GetType();
    if (Core::IsCurrentControlled(type)) {
        DrawControllingCurrent(source, schematic);
    }
    if (type == Core::ComponentType::VCVS) {
        ImGui::TextDisabled("V(1, 2) = gain x V(+, -) of the control pins");
    } else if (type == Core::ComponentType::VCCS) {
        ImGui::TextDisabled("Pushes gain x V(+, -) from terminal 1 to 2");
    } else if (type == Core::ComponentType::CCCS) {
        ImGui::TextDisabled("Pushes gain x I from terminal 1 to 2");
    } else {
        ImGui::TextDisabled("V(1, 2) = gain x I");
    }
    ImGui::TextDisabled("A negative gain inverts the output");
}

/**
 * @brief   The expression applies as soon as it parses, so a half-typed one keeps the last that did; below it, what is
 *          wrong with it in the circuit as it is now, or what it may use.
 * @param[in,out] source           Behavioral voltage or current source being edited.
 * @param[in,out] expression_text  Text buffer holding the expression currently typed.
 * @param[in,out] schematic        Schematic used to validate net/current references and marked modified on edits.
 */
void DrawBehavioralSource(Core::BehavioralSource &source, std::string &expression_text, Schematic &schematic) {
    const bool is_voltage = source.GetType() == Core::ComponentType::BEHAVIORAL_VOLTAGE;
    DrawFieldLabel(is_voltage ? "V =" : "I =");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * EXPRESSION_FIELD_WIDTH);
    const bool changed = ImGui::InputText("##expression", &expression_text);
    const auto parsed = Core::ParseBehavioralExpression(expression_text);
    if (changed && parsed) {
        source.SetExpression(expression_text);
        schematic.MarkModified();
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * EXPRESSION_HELP_WIDTH);
    if (!parsed) {
        ImGui::TextColored(GetErrorTextColor(), "%s", parsed.error().c_str());
    } else if (const std::optional<std::string> problem =
                   Core::CheckBehavioralExpression(schematic.GetCircuit(), source)) {
        ImGui::TextColored(GetErrorTextColor(), "%s", problem->c_str());
    }
    ImGui::TextDisabled("%s", is_voltage ? "Drives this voltage from + to -" : "Pushes this current from + to -");
    ImGui::TextDisabled("V(OUT), V(IN, OUT) by net label, I(R1), I(Q1.C), numbers such as 2.2k, + - * / ^, and "
                        "ngspice functions such as tanh(), exp(), abs(), min(), max(), x > 1 ? a : b, time, temper");
    ImGui::PopTextWrapPos();
}

/**
 * @brief   Populates coefficient texts and sample rate from the selected transfer-function block.
 * @param[out] fields     Editor buffer populated from `component`.
 * @param[in]  component  Selected component; ignored when not a transfer-function block.
 */
void LoadTransferFunctionFields(TransferFunctionFields &fields, const Core::Component &component) {
    fields.Error.clear();
    if (component.GetType() == Core::ComponentType::LAPLACE_BLOCK) {
        const auto &block = static_cast<const Core::LaplaceBlock &>(component);
        fields.NumeratorText = Core::FormatCoefficientList(block.GetNumerator());
        fields.DenominatorText = Core::FormatCoefficientList(block.GetDenominator());
        return;
    }
    if (component.GetType() == Core::ComponentType::Z_DOMAIN_BLOCK) {
        const auto &block = static_cast<const Core::ZDomainBlock &>(component);
        fields.NumeratorText = Core::FormatCoefficientList(block.GetNumerator());
        fields.DenominatorText = Core::FormatCoefficientList(block.GetDenominator());
        fields.SampleRate.Load(block.GetSampleRateHz());
    }
}

/**
 * @brief   Draws and validates numerator, denominator, and (for Z-domain) sample-rate fields.
 * @param[in,out] component  `Core::LaplaceBlock` or `Core::ZDomainBlock` being edited.
 * @param[in,out] fields     Input buffers and error message kept across frames.
 * @param[in,out] schematic  Schematic marked modified when a valid edit is applied.
 */
void DrawTransferFunctionBlock(Core::Component &component, TransferFunctionFields &fields, Schematic &schematic) {
    const bool is_laplace = component.GetType() == Core::ComponentType::LAPLACE_BLOCK;
    DrawFieldLabel("Numerator");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * EXPRESSION_FIELD_WIDTH);
    const bool num_changed = ImGui::InputText("##tf_numerator", &fields.NumeratorText);

    DrawFieldLabel("Denominator");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * EXPRESSION_FIELD_WIDTH);
    const bool den_changed = ImGui::InputText("##tf_denominator", &fields.DenominatorText);

    bool fs_changed = false;
    std::optional<double> updated_fs;
    if (!is_laplace) {
        updated_fs = fields.SampleRate.Draw("Sample rate", "Hz", IsPositive);
        fs_changed = updated_fs.has_value();
    }

    if (num_changed || den_changed || fs_changed) {
        const auto parsed_num = Core::ParseCoefficientListText(fields.NumeratorText);
        const auto parsed_den = Core::ParseCoefficientListText(fields.DenominatorText);
        if (!parsed_num) {
            fields.Error = std::format("Numerator: {}", parsed_num.error());
        } else if (!parsed_den) {
            fields.Error = std::format("Denominator: {}", parsed_den.error());
        } else if (is_laplace) {
            if (!Core::LaplaceBlock::IsValidTransferFunction(*parsed_num, *parsed_den)) {
                fields.Error = "Laplace H(s) must be proper with a non-zero leading denominator coefficient";
            } else {
                fields.Error.clear();
                auto &block = static_cast<Core::LaplaceBlock &>(component);
                block.SetNumerator(*parsed_num);
                block.SetDenominator(*parsed_den);
                schematic.MarkModified();
            }
        } else {
            auto &block = static_cast<Core::ZDomainBlock &>(component);
            const double sample_rate = updated_fs.value_or(block.GetSampleRateHz());
            if (!Core::ZDomainBlock::IsValidTransferFunction(*parsed_num, *parsed_den, sample_rate)) {
                fields.Error = "Z-domain H(z) needs a positive sample rate and non-zero leading denominator a0";
            } else {
                fields.Error.clear();
                block.SetNumerator(*parsed_num);
                block.SetDenominator(*parsed_den);
                block.SetSampleRateHz(sample_rate);
                schematic.MarkModified();
            }
        }
    }

    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * EXPRESSION_HELP_WIDTH);
    if (!fields.Error.empty()) {
        ImGui::TextColored(GetErrorTextColor(), "%s", fields.Error.c_str());
    }
    if (is_laplace) {
        ImGui::TextDisabled("Ascending powers of s: b0, b1, ... / a0, a1, ... (comma or space separated)");
    } else {
        ImGui::TextDisabled("Ascending powers of z^-1: b0, b1, ... / a0, a1, ... with zero-order hold at fs");
    }
    ImGui::PopTextWrapPos();
}

} // namespace GUI
