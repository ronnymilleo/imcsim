/**
 * @file    part_editor_rf_block.cpp
 * @brief   The properties of an RF IC block: presets and editable datasheet fields.
 */

#include "windows/part_editor_rf_block.h"

#include "imgui.h"
#include <cmath>
#include <optional>
#include <span>

namespace GUI {

namespace {

void LoadAll(RfBlockFields &fields, const Core::RfBlockParameters &parameters) {
    fields.GainDecibels.Load(parameters.GainDecibels);
    fields.NoiseFigureDecibels.Load(parameters.NoiseFigureDecibels);
    fields.InputP1dBDbm.LoadOptional(parameters.InputP1dBDbm);
    fields.InputIip3Dbm.LoadOptional(parameters.InputIip3Dbm);
    fields.InputImpedanceOhms.Load(parameters.InputImpedanceOhms);
    fields.OutputImpedanceOhms.Load(parameters.OutputImpedanceOhms);
    fields.LoPhaseNoiseDbcHz.LoadOptional(parameters.LoPhaseNoiseDbcHz);
    fields.LoPhaseNoiseOffsetHz.Load(parameters.LoPhaseNoiseOffsetHz);
    fields.SupplyCurrentAmps.Load(parameters.SupplyCurrentAmps);
}

bool DrawPresetCombo(Core::RfBlock &block, RfBlockFields &fields, Schematic &schematic) {
    const Core::RfBlockPreset *current = Core::MatchRfBlockPreset(block.GetParameters());
    const char *preview = current != nullptr ? current->Name : "Custom";
    DrawFieldLabel("Preset");
    if (!ImGui::BeginCombo("##rf_preset", preview)) {
        return false;
    }
    bool changed = false;
    for (const Core::RfBlockPreset &preset : Core::GetRfBlockPresets()) {
        const bool is_selected = (current == &preset);
        if (ImGui::Selectable(preset.Name, is_selected)) {
            block.SetParameters(preset.Parameters);
            LoadAll(fields, preset.Parameters);
            schematic.MarkModified();
            changed = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", preset.Description);
        }
        if (is_selected) {
            ImGui::SetItemDefaultFocus();
        }
    }
    ImGui::EndCombo();
    return changed;
}

bool DrawRequiredField(ValueField &field,
                       const char *label,
                       const char *unit,
                       Core::RfBlockParameters &candidate,
                       double Core::RfBlockParameters::*member) {
    const auto is_valid = [&](const double value) {
        Core::RfBlockParameters test = candidate;
        test.*member = value;
        return Core::RfBlock::IsValidParameters(test);
    };
    if (const std::optional<double> value = field.Draw(label, unit, is_valid)) {
        candidate.*member = *value;
        return true;
    }
    return false;
}

bool DrawOptionalField(ValueField &field,
                       const char *label,
                       const char *unit,
                       Core::RfBlockParameters &candidate,
                       std::optional<double> Core::RfBlockParameters::*member) {
    const auto is_valid = [&](const double value) {
        Core::RfBlockParameters test = candidate;
        test.*member = value;
        return Core::RfBlock::IsValidParameters(test);
    };
    const OptionalValueEdit edit = field.DrawOptional(label, unit, is_valid);
    if (edit.Changed) {
        candidate.*member = edit.Value;
        return true;
    }
    return false;
}

} // namespace

/**
 * @brief   Populates the RF IC block text fields when an RF block is selected.
 * @param[in,out] fields     Value fields to populate.
 * @param[in]     component  Selected component; does nothing unless it is `Core::ComponentType::RF_BLOCK`.
 */
void LoadRfBlockFields(RfBlockFields &fields, const Core::Component &component) {
    if (component.GetType() != Core::ComponentType::RF_BLOCK) {
        return;
    }
    LoadAll(fields, static_cast<const Core::RfBlock &>(component).GetParameters());
}

/**
 * @brief   Draws the preset picker and all datasheet fields of an RF IC block.
 * @param[in,out] block      Selected RF IC block.
 * @param[in,out] fields     Editable value fields.
 * @param[in,out] schematic  Marked modified when a preset or field changes.
 */
void DrawRfBlock(Core::RfBlock &block, RfBlockFields &fields, Schematic &schematic) {
    if (DrawPresetCombo(block, fields, schematic)) {
        return;
    }
    Core::RfBlockParameters params = block.GetParameters();
    bool changed = false;
    changed |= DrawRequiredField(fields.GainDecibels, "Gain", "dB", params, &Core::RfBlockParameters::GainDecibels);
    changed |= DrawRequiredField(fields.NoiseFigureDecibels,
                                 "Noise figure",
                                 "dB",
                                 params,
                                 &Core::RfBlockParameters::NoiseFigureDecibels);
    changed |=
        DrawOptionalField(fields.InputP1dBDbm, "Input P1dB", "dBm", params, &Core::RfBlockParameters::InputP1dBDbm);
    changed |=
        DrawOptionalField(fields.InputIip3Dbm, "Input IIP3", "dBm", params, &Core::RfBlockParameters::InputIip3Dbm);
    changed |= DrawRequiredField(fields.InputImpedanceOhms,
                                 "Input Z",
                                 "Ohm",
                                 params,
                                 &Core::RfBlockParameters::InputImpedanceOhms);
    changed |= DrawRequiredField(fields.OutputImpedanceOhms,
                                 "Output Z",
                                 "Ohm",
                                 params,
                                 &Core::RfBlockParameters::OutputImpedanceOhms);
    changed |= DrawOptionalField(fields.LoPhaseNoiseDbcHz,
                                 "LO phase noise",
                                 "dBc/Hz",
                                 params,
                                 &Core::RfBlockParameters::LoPhaseNoiseDbcHz);
    if (params.LoPhaseNoiseDbcHz.has_value()) {
        changed |= DrawRequiredField(fields.LoPhaseNoiseOffsetHz,
                                     "LO offset",
                                     "Hz",
                                     params,
                                     &Core::RfBlockParameters::LoPhaseNoiseOffsetHz);
    }
    changed |= DrawRequiredField(fields.SupplyCurrentAmps,
                                 "Supply current",
                                 "A",
                                 params,
                                 &Core::RfBlockParameters::SupplyCurrentAmps);
    if (changed && Core::RfBlock::IsValidParameters(params)) {
        block.SetParameters(params);
        schematic.MarkModified();
    }
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Leave P1dB or IIP3 blank for linear gain; runs in AC, S-parameters, noise, transient, and "
                        "harmonic balance on Nodalys");
    ImGui::PopTextWrapPos();
}

} // namespace GUI
