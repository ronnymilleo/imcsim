/**
 * @file    part_editor_models.cpp
 * @brief   The properties of diodes, transistors and op-amps: the model they use and its parameters.
 */

#include "windows/part_editor_models.h"

#include "circuit/components/component.h"
#include "spice/spice_value.h"
#include "windows/part_fields.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <span>
#include <string>

namespace GUI {

namespace {

/// Custom model parameters beyond this many scroll.
constexpr float MAX_VISIBLE_PARAMETERS = 10.0f;
/// Width, in font sizes, at which the description of a ready model wraps, so a long one does not widen the popover.
constexpr float DESCRIPTION_WRAP_FONT_SIZES = 26.0f;

/// Labeled with the SPICE parameter names, as datasheet models list them.
constexpr auto DIODE_FIELDS = std::to_array<ParameterField<Core::DiodeParameters>>({
    {"IS", &Core::DiodeParameters::SaturationCurrent, "A"},
    {"N", &Core::DiodeParameters::EmissionCoefficient, ""},
    {"RS", &Core::DiodeParameters::SeriesResistance, "Ohm"},
    {"BV", &Core::DiodeParameters::BreakdownVoltage, "V"},
    {"IBV", &Core::DiodeParameters::BreakdownCurrent, "A"},
    {"CJO", &Core::DiodeParameters::JunctionCapacitance, "F"},
    {"VJ", &Core::DiodeParameters::JunctionPotential, "V"},
    {"M", &Core::DiodeParameters::GradingCoefficient, ""},
    {"TT", &Core::DiodeParameters::TransitTime, "s"},
    {"IF max", &Core::DiodeParameters::MaxForwardCurrent, "A"},
    {"P max", &Core::DiodeParameters::MaxPower, "W"},
});

constexpr auto BJT_FIELDS = std::to_array<ParameterField<Core::BJTParameters>>({
    {"IS", &Core::BJTParameters::SaturationCurrent, "A"},
    {"BF", &Core::BJTParameters::ForwardBeta, ""},
    {"BR", &Core::BJTParameters::ReverseBeta, ""},
    {"VAF", &Core::BJTParameters::EarlyVoltage, "V"},
    {"IKF", &Core::BJTParameters::ForwardKneeCurrent, "A"},
    {"ISE", &Core::BJTParameters::LeakageSaturationCurrent, "A"},
    {"NE", &Core::BJTParameters::LeakageEmissionCoefficient, ""},
    {"RB", &Core::BJTParameters::BaseResistance, "Ohm"},
    {"RC", &Core::BJTParameters::CollectorResistance, "Ohm"},
    {"RE", &Core::BJTParameters::EmitterResistance, "Ohm"},
    {"CJE", &Core::BJTParameters::EmitterCapacitance, "F"},
    {"CJC", &Core::BJTParameters::CollectorCapacitance, "F"},
    {"TF", &Core::BJTParameters::TransitTime, "s"},
    {"VCEO", &Core::BJTParameters::MaxCollectorEmitterVoltage, "V"},
    {"IC max", &Core::BJTParameters::MaxCollectorCurrent, "A"},
    {"P max", &Core::BJTParameters::MaxPower, "W"},
});

constexpr auto MOSFET_FIELDS = std::to_array<ParameterField<Core::MOSFETParameters>>({
    {"VTO", &Core::MOSFETParameters::ThresholdVoltage, "V"},
    {"KP", &Core::MOSFETParameters::Transconductance, "A/V2"},
    {"LAMBDA", &Core::MOSFETParameters::ChannelModulation, "1/V"},
    {"RD", &Core::MOSFETParameters::DrainResistance, "Ohm"},
    {"RS", &Core::MOSFETParameters::SourceResistance, "Ohm"},
    {"CGSO", &Core::MOSFETParameters::GateSourceOverlap, "F/m"},
    {"CGDO", &Core::MOSFETParameters::GateDrainOverlap, "F/m"},
    {"W", &Core::MOSFETParameters::Width, "m"},
    {"L", &Core::MOSFETParameters::Length, "m"},
    {"IS", &Core::MOSFETParameters::BodySaturationCurrent, "A"},
    {"N", &Core::MOSFETParameters::BodyEmissionCoefficient, ""},
    {"RB", &Core::MOSFETParameters::BodySeriesResistance, "Ohm"},
    {"CJO", &Core::MOSFETParameters::BodyJunctionCapacitance, "F"},
    {"VJ", &Core::MOSFETParameters::BodyJunctionPotential, "V"},
    {"M", &Core::MOSFETParameters::BodyGradingCoefficient, ""},
    {"TT", &Core::MOSFETParameters::BodyTransitTime, "s"},
    {"VDS max", &Core::MOSFETParameters::MaxDrainSourceVoltage, "V"},
    {"VGS max", &Core::MOSFETParameters::MaxGateSourceVoltage, "V"},
    {"ID max", &Core::MOSFETParameters::MaxDrainCurrent, "A"},
    {"P max", &Core::MOSFETParameters::MaxPower, "W"},
    {"RG", &Core::MOSFETParameters::GateResistance, "Ohm"},
    {"CGS", &Core::MOSFETParameters::GateSourceCapacitance, "F"},
    {"CGDMIN", &Core::MOSFETParameters::GateDrainMinCapacitance, "F"},
    {"CGDMAX", &Core::MOSFETParameters::GateDrainMaxCapacitance, "F"},
    {"A", &Core::MOSFETParameters::MillerShapeA, "1/V"},
});

constexpr auto JFET_FIELDS = std::to_array<ParameterField<Core::JFETParameters>>({
    {"VTO", &Core::JFETParameters::ThresholdVoltage, "V"},
    {"BETA", &Core::JFETParameters::Beta, "A/V2"},
    {"LAMBDA", &Core::JFETParameters::ChannelModulation, "1/V"},
    {"RD", &Core::JFETParameters::DrainResistance, "Ohm"},
    {"RS", &Core::JFETParameters::SourceResistance, "Ohm"},
    {"IS", &Core::JFETParameters::GateSaturationCurrent, "A"},
    {"CGS", &Core::JFETParameters::GateSourceCapacitance, "F"},
    {"CGD", &Core::JFETParameters::GateDrainCapacitance, "F"},
    {"PB", &Core::JFETParameters::GateJunctionPotential, "V"},
    {"VDS max", &Core::JFETParameters::MaxDrainSourceVoltage, "V"},
    {"VGS max", &Core::JFETParameters::MaxGateSourceVoltage, "V"},
    {"ID max", &Core::JFETParameters::MaxDrainCurrent, "A"},
    {"P max", &Core::JFETParameters::MaxPower, "W"},
});

constexpr auto IGBT_FIELDS = std::to_array<ParameterField<Core::IGBTParameters>>({
    {"VGE(th)", &Core::IGBTParameters::GateThresholdVoltage, "V"},
    {"gfs", &Core::IGBTParameters::Transconductance, "S"},
    {"gfs at IC", &Core::IGBTParameters::TransconductanceCurrent, "A"},
    {"V0", &Core::IGBTParameters::OnThresholdVoltage, "V"},
    {"RCE", &Core::IGBTParameters::OnResistance, "Ohm"},
    {"Cies", &Core::IGBTParameters::InputCapacitance, "F"},
    {"Coes", &Core::IGBTParameters::OutputCapacitance, "F"},
    {"Cres", &Core::IGBTParameters::ReverseTransferCapacitance, "F"},
    {"Tail share", &Core::IGBTParameters::TailFraction, ""},
    {"Tail tau", &Core::IGBTParameters::TailTimeConstant, "s"},
    {"Diode VF", &Core::IGBTParameters::DiodeForwardVoltage, "V"},
    {"VCES", &Core::IGBTParameters::MaxCollectorEmitterVoltage, "V"},
    {"VGES", &Core::IGBTParameters::MaxGateEmitterVoltage, "V"},
    {"IC max", &Core::IGBTParameters::MaxCollectorCurrent, "A"},
    {"P max", &Core::IGBTParameters::MaxPower, "W"},
});

constexpr auto TRIODE_FIELDS = std::to_array<ParameterField<Core::TriodeParameters>>({
    {"Mu", &Core::TriodeParameters::Mu, ""},
    {"Ex", &Core::TriodeParameters::Exponent, ""},
    {"Kg1", &Core::TriodeParameters::Kg1, ""},
    {"Kp", &Core::TriodeParameters::Kp, ""},
    {"Kvb", &Core::TriodeParameters::Kvb, ""},
    {"Rgi", &Core::TriodeParameters::GridResistance, "Ohm"},
    {"Cgp", &Core::TriodeParameters::GridPlateCapacitance, "F"},
    {"Cgk", &Core::TriodeParameters::GridCathodeCapacitance, "F"},
    {"Cpk", &Core::TriodeParameters::PlateCathodeCapacitance, "F"},
    {"Va max", &Core::TriodeParameters::MaxPlateVoltage, "V"},
    {"Ia max", &Core::TriodeParameters::MaxPlateCurrent, "A"},
    {"Pa max", &Core::TriodeParameters::MaxPlatePower, "W"},
});

constexpr auto PENTODE_FIELDS = std::to_array<ParameterField<Core::PentodeParameters>>({
    {"Mu", &Core::PentodeParameters::Mu, ""},
    {"Ex", &Core::PentodeParameters::Exponent, ""},
    {"Kg1", &Core::PentodeParameters::Kg1, ""},
    {"Kg2", &Core::PentodeParameters::Kg2, ""},
    {"Kp", &Core::PentodeParameters::Kp, ""},
    {"Kvb", &Core::PentodeParameters::Kvb, ""},
    {"Rgi", &Core::PentodeParameters::GridResistance, "Ohm"},
    {"Cg1p", &Core::PentodeParameters::ControlGridPlateCapacitance, "F"},
    {"Cg1k", &Core::PentodeParameters::ControlGridCathodeCapacitance, "F"},
    {"Cpk", &Core::PentodeParameters::PlateCathodeCapacitance, "F"},
    {"Cg2k", &Core::PentodeParameters::ScreenGridCathodeCapacitance, "F"},
    {"Va max", &Core::PentodeParameters::MaxPlateVoltage, "V"},
    {"Vg2 max", &Core::PentodeParameters::MaxScreenVoltage, "V"},
    {"Ia max", &Core::PentodeParameters::MaxPlateCurrent, "A"},
    {"Pg2 max", &Core::PentodeParameters::MaxScreenPower, "W"},
    {"Pa max", &Core::PentodeParameters::MaxPlatePower, "W"},
});

constexpr auto BBD_FIELDS = std::to_array<ParameterField<Core::BbdParameters>>({
    {"Min clock", &Core::BbdParameters::MinClockHz, "Hz"},
    {"Max clock", &Core::BbdParameters::MaxClockHz, "Hz"},
    {"Vctrl min", &Core::BbdParameters::ControlMinVoltage, "V"},
    {"Vctrl max", &Core::BbdParameters::ControlMaxVoltage, "V"},
    {"Clk thresh", &Core::BbdParameters::ClockThresholdVoltage, "V"},
    {"Clk hyst", &Core::BbdParameters::ClockHysteresisVoltage, "V"},
    {"CTE loss", &Core::BbdParameters::ChargeTransferLoss, ""},
    {"DC gain", &Core::BbdParameters::DcGain, ""},
    {"Bias ratio", &Core::BbdParameters::BiasRatio, ""},
    {"Headroom ratio", &Core::BbdParameters::HeadroomRatio, ""},
    {"Rin", &Core::BbdParameters::InputResistance, "Ohm"},
    {"Cin", &Core::BbdParameters::InputCapacitance, "F"},
    {"Rout", &Core::BbdParameters::OutputResistance, "Ohm"},
    {"Supply current", &Core::BbdParameters::SupplyCurrent, "A"},
    {"Clk feedthrough", &Core::BbdParameters::ClockFeedthroughVolts, "V"},
    {"Noise density", &Core::BbdParameters::NoiseDensityVPerSqrtHz, "V/rtHz"},
});

constexpr auto BBD_CLOCK_FIELDS = std::to_array<ParameterField<Core::BbdClockDriverParameters>>({
    {"Min clock", &Core::BbdClockDriverParameters::MinClockHz, "Hz"},
    {"Max clock", &Core::BbdClockDriverParameters::MaxClockHz, "Hz"},
    {"MOD min", &Core::BbdClockDriverParameters::ModMinVoltage, "V"},
    {"MOD max", &Core::BbdClockDriverParameters::ModMaxVoltage, "V"},
    {"CV out min", &Core::BbdClockDriverParameters::CvOutMinVoltage, "V"},
    {"CV out max", &Core::BbdClockDriverParameters::CvOutMaxVoltage, "V"},
    {"VGG ratio", &Core::BbdClockDriverParameters::VggRatio, ""},
    {"OSC low ratio", &Core::BbdClockDriverParameters::OscLowThresholdRatio, ""},
    {"OSC high ratio", &Core::BbdClockDriverParameters::OscHighThresholdRatio, ""},
    {"OSC drive R", &Core::BbdClockDriverParameters::OscDriveResistance, "Ohm"},
    {"Rout", &Core::BbdClockDriverParameters::OutputResistance, "Ohm"},
    {"Supply current", &Core::BbdClockDriverParameters::SupplyCurrent, "A"},
});

constexpr auto COMPANDER_FIELDS = std::to_array<ParameterField<Core::CompanderParameters>>({
    {"Ref voltage", &Core::CompanderParameters::ReferenceVoltage, "V"},
    {"Max gain", &Core::CompanderParameters::MaxGain, "V/V"},
    {"Rectifier R", &Core::CompanderParameters::RectifierResistance, "Ohm"},
    {"Rin", &Core::CompanderParameters::InputResistance, "Ohm"},
    {"Rout", &Core::CompanderParameters::OutputResistance, "Ohm"},
    {"Bias ratio", &Core::CompanderParameters::BiasRatio, ""},
    {"Headroom", &Core::CompanderParameters::Headroom, "V"},
    {"Supply current", &Core::CompanderParameters::SupplyCurrent, "A"},
});

constexpr auto OTA_FIELDS = std::to_array<ParameterField<Core::OtaParameters>>({
    {"gm / Iabc", &Core::OtaParameters::TransconductancePerAmp, "1/V"},
    {"Bias drop", &Core::OtaParameters::BiasPinDrop, "V"},
    {"Bias pin R", &Core::OtaParameters::BiasPinResistance, "Ohm"},
    {"Iabc max", &Core::OtaParameters::MaxBiasCurrent, "A"},
    {"Rin", &Core::OtaParameters::InputResistance, "Ohm"},
    {"Rout", &Core::OtaParameters::OutputResistance, "Ohm"},
    {"Headroom", &Core::OtaParameters::Headroom, "V"},
    {"Supply current", &Core::OtaParameters::SupplyCurrent, "A"},
    {"Bias drop TC", &Core::OtaParameters::BiasPinDropTempco, "V/K"},
    {"Cin", &Core::OtaParameters::InputCapacitance, "F"},
    {"Cout", &Core::OtaParameters::OutputCapacitance, "F"},
    {"Diode bias (ID)", &Core::OtaParameters::DiodeBiasCurrent, "A"},
    {"VOS", &Core::OtaParameters::InputOffsetVoltage, "V"},
    {"IB", &Core::OtaParameters::InputBiasCurrent, "A"},
    {"IOS", &Core::OtaParameters::InputOffsetCurrent, "A"},
    {"Noise density", &Core::OtaParameters::NoiseDensityVPerSqrtHz, "V/sqrt(Hz)"},
});

constexpr auto OTA_BUFFER_FIELDS = std::to_array<ParameterField<Core::OtaBufferParameters>>({
    {"IS", &Core::OtaBufferParameters::SaturationCurrent, "A"},
    {"BF", &Core::OtaBufferParameters::ForwardBeta, ""},
    {"VAF", &Core::OtaBufferParameters::EarlyVoltage, "V"},
    {"IKF", &Core::OtaBufferParameters::ForwardKneeCurrent, "A"},
    {"RB", &Core::OtaBufferParameters::BaseResistance, "Ohm"},
    {"RC", &Core::OtaBufferParameters::CollectorResistance, "Ohm"},
    {"RE", &Core::OtaBufferParameters::EmitterResistance, "Ohm"},
    {"CJE", &Core::OtaBufferParameters::EmitterCapacitance, "F"},
    {"CJC", &Core::OtaBufferParameters::CollectorCapacitance, "F"},
    {"TF", &Core::OtaBufferParameters::TransitTime, "s"},
    {"Area scale", &Core::OtaBufferParameters::OutputAreaScale, ""},
    {"IO max", &Core::OtaBufferParameters::MaxOutputCurrent, "A"},
});

constexpr auto COMPARATOR_FIELDS = std::to_array<ParameterField<Core::ComparatorParameters>>({
    {"Avol", &Core::ComparatorParameters::OpenLoopGain, "V/V"},
    {"Rin", &Core::ComparatorParameters::InputResistance, "Ohm"},
    {"Rsink", &Core::ComparatorParameters::SinkResistance, "Ohm"},
    {"Isink max", &Core::ComparatorParameters::MaxSinkCurrent, "A"},
    {"Rleak", &Core::ComparatorParameters::PullUpLeakageResistance, "Ohm"},
    {"Neg headroom", &Core::ComparatorParameters::NegativeHeadroom, "V"},
    {"Pos headroom", &Core::ComparatorParameters::PositiveHeadroom, "V"},
    {"Hysteresis", &Core::ComparatorParameters::HysteresisVoltage, "V"},
    {"t_pd", &Core::ComparatorParameters::PropagationDelaySeconds, "s"},
    {"Supply current", &Core::ComparatorParameters::SupplyCurrent, "A"},
});

constexpr auto LINEAR_REGULATOR_FIELDS = std::to_array<ParameterField<Core::LinearRegulatorParameters>>({
    {"Vreg", &Core::LinearRegulatorParameters::RegulatedVoltage, "V"},
    {"Dropout", &Core::LinearRegulatorParameters::DropoutVoltage, "V"},
    {"Rout", &Core::LinearRegulatorParameters::OutputResistance, "Ohm"},
    {"I limit", &Core::LinearRegulatorParameters::CurrentLimit, "A"},
    {"Iq / Iadj", &Core::LinearRegulatorParameters::QuiescentCurrent, "A"},
    {"PSRR", &Core::LinearRegulatorParameters::PsrrDecibels, "dB"},
});

constexpr auto CHARGE_PUMP_FIELDS = std::to_array<ParameterField<Core::ChargePumpParameters>>({
    {"Fsw", &Core::ChargePumpParameters::SwitchingFrequencyHz, "Hz"},
    {"Rout", &Core::ChargePumpParameters::OutputResistance, "Ohm"},
    {"Rsw", &Core::ChargePumpParameters::SwitchResistance, "Ohm"},
    {"Vdiode", &Core::ChargePumpParameters::DiodeDrop, "V"},
    {"Iq", &Core::ChargePumpParameters::QuiescentCurrent, "A"},
    {"Imax", &Core::ChargePumpParameters::MaxOutputCurrent, "A"},
});

constexpr auto DUAL_RAIL_CHARGE_PUMP_FIELDS = std::to_array<ParameterField<Core::DualRailChargePumpParameters>>({
    {"Fsw", &Core::DualRailChargePumpParameters::SwitchingFrequencyHz, "Hz"},
    {"Rout", &Core::DualRailChargePumpParameters::OutputResistance, "Ohm"},
    {"Rsw", &Core::DualRailChargePumpParameters::SwitchResistance, "Ohm"},
    {"Vdiode", &Core::DualRailChargePumpParameters::DiodeDrop, "V"},
    {"Iq", &Core::DualRailChargePumpParameters::QuiescentCurrent, "A"},
    {"Imax", &Core::DualRailChargePumpParameters::MaxOutputCurrent, "A"},
    {"Cboost", &Core::DualRailChargePumpParameters::BoostCapacitance, "F"},
    {"Kcross", &Core::DualRailChargePumpParameters::CrossCouplingFactor, ""},
});

/// Datasheet specifications, from which the macromodel is built.
constexpr auto OP_AMP_FIELDS = std::to_array<ParameterField<Core::OpAmpParameters>>({
    {"Avol", &Core::OpAmpParameters::OpenLoopGainDecibels, "dB"},
    {"GBW", &Core::OpAmpParameters::GainBandwidth, "Hz"},
    {"Slew rate", &Core::OpAmpParameters::SlewRate, "V/us"},
    {"Phase margin", &Core::OpAmpParameters::PhaseMarginDegrees, "deg"},
    {"IB", &Core::OpAmpParameters::InputBiasCurrent, "A"},
    {"CMRR", &Core::OpAmpParameters::CommonModeRejectionDecibels, "dB"},
    {"Rout", &Core::OpAmpParameters::OutputResistance, "Ohm"},
    {"Isc", &Core::OpAmpParameters::ShortCircuitCurrent, "A"},
    {"V+ headroom", &Core::OpAmpParameters::PositiveHeadroom, "V"},
    {"V- headroom", &Core::OpAmpParameters::NegativeHeadroom, "V"},
    {"Supply current", &Core::OpAmpParameters::SupplyCurrent, "A"},
    {"VOS", &Core::OpAmpParameters::InputOffsetVoltage, "V"},
});

/**
 * @brief   Draws the combo of the ready models, the library models that fit the part and the custom choice, and
 *          applies the pick.
 * @return  True when the part changed model.
 */
template <typename Part, typename Model>
bool DrawModelCombo(Part &part,
                    const std::span<const Model> models,
                    const char *custom_name,
                    const std::span<const Core::LibraryModel> library_models) {
    // A library model may share its name with a ready one, so it says where it comes from
    const std::string preview =
        part.HasLibraryModel() ? std::format("{} (library)", part.GetModelName()) : std::string(part.GetModelName());
    if (!ImGui::BeginCombo("##Model", preview.c_str())) {
        return false;
    }
    bool changed = false;
    for (const Model &model : models) {
        const bool selected = &model == part.GetModel();
        if (ImGui::Selectable(model.Name, selected) && !selected) {
            part.SetModel(model);
            changed = true;
        }
        if (selected) {
            ImGui::SetItemDefaultFocus();
        }
    }
    // The models imported from libraries that fit the part, after the ready ones
    for (const Core::LibraryModel &model : library_models) {
        if (!Core::CanUseLibraryModel(part.GetType(), model.Kind)) {
            continue;
        }
        const bool selected = part.GetLibraryModel() == model.Name;
        if (ImGui::Selectable(std::format("{} (library)", model.Name).c_str(), selected) && !selected) {
            part.SetLibraryModel(model.Name);
            changed = true;
        }
    }
    if (ImGui::Selectable(custom_name, part.IsCustom()) && !part.IsCustom()) {
        part.SetCustom();
        changed = true;
    }
    ImGui::EndCombo();
    return changed;
}

/**
 * @brief   Draws what the model of a part says: where a library model comes from, the description of a ready model,
 *          or the fields of custom parameters, and applies an edit of those.
 * @return  True when a custom parameter changed.
 */
template <typename Part, typename Parameters, std::size_t Count>
bool DrawModelDetails(Part &part,
                      const std::array<ParameterField<Parameters>, Count> &fields,
                      std::array<ValueField, Count> &value_fields) {
    if (part.HasLibraryModel()) {
        ImGui::TextDisabled("From a SPICE library: its parameters are those of its .model text");
        return false;
    }
    if (!part.IsCustom()) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * DESCRIPTION_WRAP_FONT_SIZES);
        ImGui::TextDisabled("%s", part.GetModel()->Description);
        ImGui::PopTextWrapPos();
        return false;
    }
    Parameters parameters = part.GetParameters();
    const auto is_valid = [&part](const Parameters &candidate) { return part.IsValidParameters(candidate); };
    // A long list scrolls, so the editor stays small enough for a popover
    ImGui::SetNextWindowSizeConstraints({0.0f, 0.0f},
                                        {FLT_MAX, ImGui::GetFrameHeightWithSpacing() * MAX_VISIBLE_PARAMETERS});
    ImGui::BeginChild("parameters", {0.0f, 0.0f}, ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY);
    bool changed = false;
    if (DrawParameterFields(fields, value_fields, "", is_valid, parameters)) {
        part.SetCustomParameters(parameters);
        changed = true;
    }
    ImGui::EndChild();
    return changed;
}

/**
 * @brief   Draws the model combo of a part that offers ready models, models imported from libraries or custom
 *          parameters, its description or its custom fields, and applies a change; returns whether the part changed.
 * @details Custom starts from the parameters of the model it replaces, so a ready part can be tweaked.
 */
template <typename Part, typename Model, typename Parameters, std::size_t Count>
bool DrawModelChoice(Part &part,
                     const std::span<const Model> models,
                     const char *custom_name,
                     const std::array<ParameterField<Parameters>, Count> &fields,
                     std::array<ValueField, Count> &value_fields,
                     const std::span<const Core::LibraryModel> library_models = {}) {
    DrawFieldLabel("Model");
    const bool was_custom = part.IsCustom();
    const bool is_model_changed = DrawModelCombo(part, models, custom_name, library_models);
    if (part.IsCustom() && !was_custom) {
        LoadParameterFields(fields, value_fields, part.GetParameters());
    }
    const bool are_parameters_changed = DrawModelDetails(part, fields, value_fields);
    return is_model_changed || are_parameters_changed;
}

void DrawWrappedNote(const char *text) {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * DESCRIPTION_WRAP_FONT_SIZES);
    ImGui::TextDisabled("%s", text);
    ImGui::PopTextWrapPos();
}

bool DrawFidelityChoice(Core::Component &component) {
    if (!component.SupportsFidelity()) {
        return false;
    }
    const Core::ComponentFidelity current = component.GetFidelity();
    DrawFieldLabel("Fidelity");
    bool changed = false;
    if (ImGui::RadioButton("Real", current == Core::ComponentFidelity::REAL)
        && current != Core::ComponentFidelity::REAL) {
        component.SetFidelity(Core::ComponentFidelity::REAL);
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Ideal", current == Core::ComponentFidelity::IDEAL)
        && current != Core::ComponentFidelity::IDEAL) {
        component.SetFidelity(Core::ComponentFidelity::IDEAL);
        changed = true;
    }
    return changed;
}

void DrawBbdClockMode(Core::Bbd &bbd, ModelFields &fields, Schematic &schematic) {
    Core::BbdParameters parameters = bbd.GetParameters();
    DrawFieldLabel("Clock mode");
    if (!ImGui::BeginCombo("##bbd_clock_mode", Core::GetBbdClockModeLabel(parameters.ClockMode))) {
        return;
    }
    for (const Core::BbdClockMode mode : Core::GetBbdClockModes()) {
        const bool is_selected = mode == parameters.ClockMode;
        if (ImGui::Selectable(Core::GetBbdClockModeLabel(mode), is_selected) && !is_selected) {
            const bool was_custom = bbd.IsCustom();
            parameters.ClockMode = mode;
            bbd.SetCustomParameters(parameters);
            if (!was_custom) {
                LoadParameterFields(BBD_FIELDS, fields.Bbd, parameters);
                fields.BbdStageCount.Load(static_cast<double>(parameters.StageCount));
            }
            schematic.MarkModified();
        }
    }
    ImGui::EndCombo();
}

void DrawBbdClockOutputMode(Core::BbdClockDriver &driver, ModelFields &fields, Schematic &schematic) {
    Core::BbdClockDriverParameters parameters = driver.GetParameters();
    DrawFieldLabel("Output mode");
    if (!ImGui::BeginCombo("##bbd_clock_output_mode", Core::GetBbdClockOutputModeLabel(parameters.OutputMode))) {
        return;
    }
    for (const Core::BbdClockOutputMode mode : Core::GetBbdClockOutputModes()) {
        const bool is_selected = mode == parameters.OutputMode;
        if (ImGui::Selectable(Core::GetBbdClockOutputModeLabel(mode), is_selected) && !is_selected) {
            const bool was_custom = driver.IsCustom();
            parameters.OutputMode = mode;
            driver.SetCustomParameters(parameters);
            if (!was_custom) {
                LoadParameterFields(BBD_CLOCK_FIELDS, fields.BbdClockDriver, parameters);
            }
            schematic.MarkModified();
        }
    }
    ImGui::EndCombo();
}

void DrawCompanderMode(Core::Compander &compander, Schematic &schematic) {
    const Core::CompanderMode current = compander.GetMode();
    DrawFieldLabel("Mode");
    if (!ImGui::BeginCombo("##compander_mode", Core::GetCompanderModeLabel(current))) {
        return;
    }
    for (const Core::CompanderMode mode : Core::GetCompanderModes()) {
        const bool is_selected = mode == current;
        if (ImGui::Selectable(Core::GetCompanderModeLabel(mode), is_selected) && !is_selected) {
            compander.SetMode(mode);
            schematic.MarkModified();
        }
    }
    ImGui::EndCombo();
}

void DrawComparatorOutputStage(Core::Comparator &comparator, Schematic &schematic) {
    const Core::ComparatorOutputStage current = comparator.GetOutputStage();
    DrawFieldLabel("Output stage");
    if (!ImGui::BeginCombo("##comparator_output_stage", Core::GetComparatorOutputStageLabel(current))) {
        return;
    }
    for (const Core::ComparatorOutputStage stage : Core::GetComparatorOutputStages()) {
        const bool is_selected = stage == current;
        if (ImGui::Selectable(Core::GetComparatorOutputStageLabel(stage), is_selected) && !is_selected) {
            comparator.SetOutputStage(stage);
            schematic.MarkModified();
        }
    }
    ImGui::EndCombo();
}

void DrawChargePumpTopology(Core::ChargePump &pump, Schematic &schematic) {
    const Core::ChargePumpTopology current = pump.GetTopology();
    DrawFieldLabel("Topology");
    if (!ImGui::BeginCombo("##charge_pump_topology", Core::GetChargePumpTopologyLabel(current))) {
        return;
    }
    for (const Core::ChargePumpTopology topology : Core::GetChargePumpTopologies()) {
        const bool is_selected = topology == current;
        if (ImGui::Selectable(Core::GetChargePumpTopologyLabel(topology), is_selected) && !is_selected) {
            pump.SetTopology(topology);
            schematic.MarkModified();
        }
    }
    ImGui::EndCombo();
}

template <typename Pump>
void DrawChargePumpSimulationMode(Pump &pump, Schematic &schematic) {
    const Core::ChargePumpSimulationMode current = pump.GetSimulationMode();
    DrawFieldLabel("Simulation mode");
    if (!ImGui::BeginCombo("##charge_pump_mode", Core::GetChargePumpSimulationModeLabel(current))) {
        return;
    }
    for (const Core::ChargePumpSimulationMode mode : Core::GetChargePumpSimulationModes()) {
        const bool is_selected = mode == current;
        if (ImGui::Selectable(Core::GetChargePumpSimulationModeLabel(mode), is_selected) && !is_selected) {
            pump.SetSimulationMode(mode);
            schematic.MarkModified();
        }
    }
    ImGui::EndCombo();
}

template <typename Pump>
void DrawChargePumpBoost(Pump &pump, Schematic &schematic) {
    if (!pump.SupportsBoost()) {
        return;
    }
    bool is_boost = pump.IsBoostEnabled();
    if (ImGui::Checkbox("Boost (Pin 1 -> V+)", &is_boost)) {
        pump.SetBoostEnabled(is_boost);
        schematic.MarkModified();
    }
    if (const auto *model = pump.GetModel(); model != nullptr) {
        ImGui::TextDisabled("f_pump: %.3g kHz nominal, %.3g kHz boosted",
                            model->Parameters.SwitchingFrequencyHz * 1.0e-3,
                            model->BoostedSwitchingFrequencyHz * 1.0e-3);
    }
}

void DrawBbdStageCount(Core::Bbd &bbd, ValueField &field, Schematic &schematic) {
    const auto is_valid_stage_count = [](const double value) {
        return std::isfinite(value) && value >= 1.0 && std::trunc(value) == value
            && value <= static_cast<double>(std::numeric_limits<int>::max());
    };
    if (const std::optional<double> stages = field.Draw("Stages", "", is_valid_stage_count)) {
        Core::BbdParameters parameters = bbd.GetParameters();
        parameters.StageCount = static_cast<int>(*stages);
        bbd.SetCustomParameters(parameters);
        schematic.MarkModified();
    }
}

/**
 * @brief   The transistors of the input pair of a custom macromodel, which the specification fields leave out since
 *          they are not a number.
 */
void DrawOpAmpInputStage(Core::OpAmp &op_amp, Schematic &schematic) {
    Core::OpAmpParameters parameters = op_amp.GetParameters();
    DrawFieldLabel("Input stage");
    if (ImGui::BeginCombo("##input_stage", Core::GetOpAmpInputStageName(parameters.InputStage))) {
        for (const Core::OpAmpInputStage stage : Core::GetOpAmpInputStages()) {
            const bool is_selected = stage == parameters.InputStage;
            if (ImGui::Selectable(Core::GetOpAmpInputStageName(stage), is_selected) && !is_selected) {
                parameters.InputStage = stage;
                op_amp.SetCustomParameters(parameters);
                schematic.MarkModified();
            }
        }
        ImGui::EndCombo();
    }
}

struct ModelFieldLoader {
    bool (*Matches)(Core::ComponentType);
    void (*Load)(ModelFields &, const Core::Component &, ValueField &);
};

template <typename Part, const auto &FieldTable, auto ModelFields::*Target>
void LoadSimpleModelFields(ModelFields &fields, const Core::Component &component, ValueField & /*main_value*/) {
    LoadParameterFields(FieldTable, fields.*Target, static_cast<const Part &>(component).GetParameters());
}

void LoadBbdFields(ModelFields &fields, const Core::Component &component, ValueField & /*main_value*/) {
    const Core::BbdParameters &parameters = static_cast<const Core::Bbd &>(component).GetParameters();
    LoadParameterFields(BBD_FIELDS, fields.Bbd, parameters);
    fields.BbdStageCount.Load(static_cast<double>(parameters.StageCount));
}

bool IsOpAmpType(const Core::ComponentType type) {
    return type == Core::ComponentType::OP_AMP;
}

void LoadOpAmpFields(ModelFields &fields, const Core::Component &component, ValueField &main_value) {
    const auto &op_amp = static_cast<const Core::OpAmp &>(component);
    LoadParameterFields(OP_AMP_FIELDS, fields.OpAmp, op_amp.GetParameters());
    main_value.Load(op_amp.GetIdealBandwidth());
}

constexpr auto MODEL_FIELD_LOADERS = std::to_array<ModelFieldLoader>({
    {&Core::IsDiode, &LoadSimpleModelFields<Core::Diode, DIODE_FIELDS, &ModelFields::Diode>},
    {&Core::IsBJT, &LoadSimpleModelFields<Core::BJT, BJT_FIELDS, &ModelFields::BJT>},
    {&Core::IsMOSFET, &LoadSimpleModelFields<Core::MOSFET, MOSFET_FIELDS, &ModelFields::MOSFET>},
    {&Core::IsJFET, &LoadSimpleModelFields<Core::JFET, JFET_FIELDS, &ModelFields::JFET>},
    {&Core::IsIGBT, &LoadSimpleModelFields<Core::IGBT, IGBT_FIELDS, &ModelFields::IGBT>},
    {&Core::IsTriode, &LoadSimpleModelFields<Core::Triode, TRIODE_FIELDS, &ModelFields::Triode>},
    {&Core::IsPentode, &LoadSimpleModelFields<Core::Pentode, PENTODE_FIELDS, &ModelFields::Pentode>},
    {&Core::IsBbd, &LoadBbdFields},
    {&Core::IsBbdClockDriver,
     &LoadSimpleModelFields<Core::BbdClockDriver, BBD_CLOCK_FIELDS, &ModelFields::BbdClockDriver>},
    {&Core::IsCompander, &LoadSimpleModelFields<Core::Compander, COMPANDER_FIELDS, &ModelFields::Compander>},
    {&Core::IsOtaBuffer, &LoadSimpleModelFields<Core::OtaBuffer, OTA_BUFFER_FIELDS, &ModelFields::OtaBuffer>},
    {&Core::IsLinearRegulator,
     &LoadSimpleModelFields<Core::LinearRegulator, LINEAR_REGULATOR_FIELDS, &ModelFields::LinearRegulator>},
    {&Core::IsChargePump, &LoadSimpleModelFields<Core::ChargePump, CHARGE_PUMP_FIELDS, &ModelFields::ChargePump>},
    {&Core::IsDualRailChargePump,
     &LoadSimpleModelFields<Core::DualRailChargePump, DUAL_RAIL_CHARGE_PUMP_FIELDS, &ModelFields::DualRailChargePump>},
    {&IsOpAmpType, &LoadOpAmpFields},
});

} // namespace

/**
 * @brief   The custom parameters of diodes, transistors, IGBTs and op-amps, and the bandwidth of the ideal op-amp.
 * @param[in,out] fields      Value field arrays populated from the semiconductor or op-amp parameters.
 * @param[in]     component   Diode, BJT, MOSFET, IGBT or op-amp being loaded.
 * @param[in,out] main_value  Main value field loaded with the ideal op-amp gain-bandwidth product when applicable.
 */
void LoadModelFields(ModelFields &fields, const Core::Component &component, ValueField &main_value) {
    const Core::ComponentType type = component.GetType();
    const auto found = std::ranges::find_if(MODEL_FIELD_LOADERS,
                                            [type](const ModelFieldLoader &entry) { return entry.Matches(type); });
    if (found != MODEL_FIELD_LOADERS.end()) {
        found->Load(fields, component, main_value);
    }
}

/**
 * @brief   Draws the model selector and custom SPICE parameter fields for a diode, Zener or LED.
 * @param[in,out] diode      Diode component being edited.
 * @param[in,out] fields     Custom parameter fields for the diode.
 * @param[in,out] schematic  Schematic providing library models and marked modified on edits.
 */
void DrawDiode(Core::Diode &diode, ModelFields &fields, Schematic &schematic) {
    if (DrawFidelityChoice(diode)) {
        schematic.MarkModified();
    }
    if (diode.GetFidelity() == Core::ComponentFidelity::IDEAL) {
        DrawWrappedNote(diode.GetType() == Core::ComponentType::ZENER_DIODE
                            ? "Ideal: strips RS, CJO, and TT with a sharp knee while keeping Zener BV regulation and "
                              "the selected model"
                            : "Ideal: strips RS, CJO, and TT with a sharp junction (N=0.05) while keeping the selected "
                              "model");
    }
    if (DrawModelChoice(diode,
                        Core::GetDiodeModels(diode.GetType()),
                        Core::CUSTOM_DIODE_MODEL_NAME,
                        DIODE_FIELDS,
                        fields.Diode,
                        std::span(schematic.GetLibraryModels()))) {
        schematic.MarkModified();
    }
    if (diode.IsCustom()) {
        ImGui::TextDisabled("%s",
                            diode.GetType() == Core::ComponentType::ZENER_DIODE
                                ? "BV is the voltage the Zener regulates at"
                                : "BV is the reverse voltage the diode is rated for");
    }
}

/**
 * @brief   Draws the model selector and custom Gummel-Poon parameter fields for a BJT.
 * @param[in,out] bjt        BJT component being edited.
 * @param[in,out] fields     Custom parameter fields for the BJT.
 * @param[in,out] schematic  Schematic providing library models and marked modified on edits.
 */
void DrawBJT(Core::BJT &bjt, ModelFields &fields, Schematic &schematic) {
    if (DrawFidelityChoice(bjt)) {
        schematic.MarkModified();
    }
    if (bjt.GetFidelity() == Core::ComponentFidelity::IDEAL) {
        DrawWrappedNote("Ideal: strips Early effect (VAF), IKF, ISE, terminal resistances, capacitances, and TF "
                        "while keeping IS, BF/BR, and the selected model");
    }
    if (DrawModelChoice(bjt,
                        Core::GetBJTModels(bjt.GetType()),
                        Core::CUSTOM_BJT_MODEL_NAME,
                        BJT_FIELDS,
                        fields.BJT,
                        std::span(schematic.GetLibraryModels()))) {
        schematic.MarkModified();
    }
    if (bjt.IsCustom()) {
        ImGui::TextDisabled("A VAF or IKF of 0 turns that effect off");
        ImGui::TextDisabled("VCEO, IC max and P max are checked after each simulation");
    }
}

/**
 * @brief   Draws the model selector and custom Level 1 parameter fields for a MOSFET.
 * @param[in,out] mosfet     MOSFET component being edited.
 * @param[in,out] fields     Custom parameter fields for the MOSFET.
 * @param[in,out] schematic  Schematic providing library models and marked modified on edits.
 */
void DrawMOSFET(Core::MOSFET &mosfet, ModelFields &fields, Schematic &schematic) {
    if (DrawFidelityChoice(mosfet)) {
        schematic.MarkModified();
    }
    if (mosfet.GetFidelity() == Core::ComponentFidelity::IDEAL) {
        DrawWrappedNote("Ideal: strips LAMBDA, RD/RS, overlap/gate/Miller capacitances, RG, and body parasitics "
                        "while keeping VTO, KP, and the selected model");
    }
    if (DrawModelChoice(mosfet,
                        Core::GetMOSFETModels(mosfet.GetType()),
                        Core::CUSTOM_MOSFET_MODEL_NAME,
                        MOSFET_FIELDS,
                        fields.MOSFET,
                        std::span(schematic.GetLibraryModels()))) {
        schematic.MarkModified();
    }
    if (mosfet.IsCustom()) {
        Core::MOSFETParameters parameters = mosfet.GetParameters();
        if (ImGui::Checkbox("VDMOS model (Nodalys)", &parameters.IsVdmos)) {
            mosfet.SetCustomParameters(parameters);
            schematic.MarkModified();
        }
        ImGui::TextDisabled("Level 1: ID = KP/2 W/L (VGS - VTO)^2; VTO is negative for PMOS");
        ImGui::TextDisabled("VDMOS uses RG, CGS, CGDMIN, CGDMAX and A on Nodalys; ngspice runs level 1 with a warning");
        ImGui::TextDisabled("The body diode runs on both engines, but N, RB and TT on Nodalys only; ngspice warns "
                            "when they are set");
        ImGui::TextDisabled("The max ratings are checked after each simulation");
    } else if (mosfet.GetParameters().IsVdmos && mosfet.GetFidelity() != Core::ComponentFidelity::IDEAL) {
        ImGui::TextDisabled("Power VDMOS runs natively on Nodalys; ngspice runs a level 1 approximation");
    }
}

/**
 * @brief   Draws the model selector and custom Shichman-Hodges parameter fields for a JFET.
 * @param[in,out] jfet       JFET component being edited.
 * @param[in,out] fields     Custom parameter fields for the JFET.
 * @param[in,out] schematic  Schematic providing library models and marked modified on edits.
 */
void DrawJFET(Core::JFET &jfet, ModelFields &fields, Schematic &schematic) {
    if (DrawFidelityChoice(jfet)) {
        schematic.MarkModified();
    }
    if (jfet.GetFidelity() == Core::ComponentFidelity::IDEAL) {
        DrawWrappedNote("Ideal: strips LAMBDA, RD/RS, and gate capacitances (CGS/CGD) "
                        "while keeping VTO, BETA, IS, PB, and the selected model");
    }
    if (DrawModelChoice(jfet,
                        Core::GetJFETModels(jfet.GetType()),
                        Core::CUSTOM_JFET_MODEL_NAME,
                        JFET_FIELDS,
                        fields.JFET,
                        std::span(schematic.GetLibraryModels()))) {
        schematic.MarkModified();
    }
    if (jfet.IsCustom()) {
        ImGui::TextDisabled("Shichman-Hodges: ID = BETA * (vgs_eff - VTO)^2 * (1 + LAMBDA * vds_eff)");
        ImGui::TextDisabled("VTO is negative for both NJF and PJF (PJF pinches off at VSG = VTO)");
        ImGui::TextDisabled("VDS max, VGS max, ID max and P max are checked after each simulation");
    }
}

/**
 * @brief   An IGBT runs on Nodalys only; when custom, the fields are the figures of its datasheet.
 * @param[in,out] igbt       IGBT component being edited.
 * @param[in,out] fields     Custom parameter fields for the IGBT.
 * @param[in,out] schematic  Marked modified when model or parameters change.
 */
void DrawIGBT(Core::IGBT &igbt, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(igbt, Core::GetIGBTModels(), Core::CUSTOM_IGBT_MODEL_NAME, IGBT_FIELDS, fields.IGBT)) {
        schematic.MarkModified();
    }
    if (igbt.IsCustom()) {
        ImGui::TextDisabled("IC is the smaller of the channel, from VGE(th) and gfs, and the line V0 + RCE IC");
        ImGui::TextDisabled("The tail starts at its share of the current cut and decays with tau; a diode VF of 0 "
                            "leaves the diode out");
        ImGui::TextDisabled("VCES, VGES, IC max and P max are checked after each simulation");
    }
    ImGui::TextDisabled("Nodalys simulates the IGBT; ngspice refuses it");
}

/**
 * @brief   A triode runs on Nodalys only; when custom, the fields are its Norman Koren parameters and ratings.
 * @param[in,out] triode     Triode component being edited.
 * @param[in,out] fields     Custom parameter fields for the triode.
 * @param[in,out] schematic  Marked modified when model or parameters change.
 */
void DrawTriode(Core::Triode &triode, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(triode,
                        Core::GetTriodeModels(),
                        Core::CUSTOM_TRIODE_MODEL_NAME,
                        TRIODE_FIELDS,
                        fields.Triode)) {
        schematic.MarkModified();
    }
    if (triode.IsCustom()) {
        ImGui::TextDisabled("Norman Koren model with smooth grid conduction above Vgk = 0 V");
        ImGui::TextDisabled("Va max, Ia max and Pa max are checked after each simulation");
    }
    ImGui::TextDisabled("Nodalys simulates the triode; ngspice refuses it");
}

/**
 * @brief   A pentode runs on Nodalys only; when custom, the fields are its Norman Koren parameters and ratings.
 * @param[in,out] pentode    Pentode component being edited.
 * @param[in,out] fields     Custom parameter fields for the pentode.
 * @param[in,out] schematic  Marked modified when model or parameters change.
 */
void DrawPentode(Core::Pentode &pentode, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(pentode,
                        Core::GetPentodeModels(),
                        Core::CUSTOM_PENTODE_MODEL_NAME,
                        PENTODE_FIELDS,
                        fields.Pentode)) {
        schematic.MarkModified();
    }
    if (pentode.IsCustom()) {
        ImGui::TextDisabled("Norman Koren pentode model with smooth control-grid conduction");
        ImGui::TextDisabled("Va max, Vg2 max, Ia max, Pa max and Pg2 max are checked after each simulation");
    }
    ImGui::TextDisabled("Nodalys simulates the pentode; ngspice refuses it");
}

/**
 * @brief   A BBD runs on Nodalys only; lets the user pick a built-in IC, switch clock mode, or edit custom parameters.
 * @param[in,out] bbd        BBD component being edited.
 * @param[in,out] fields     Custom parameter fields for the BBD.
 * @param[in,out] schematic  Marked modified when model, clock mode or parameters change.
 */
void DrawBbd(Core::Bbd &bbd, ModelFields &fields, Schematic &schematic) {
    const bool was_custom = bbd.IsCustom();
    if (DrawModelChoice(bbd, Core::GetBbdModels(), Core::CUSTOM_BBD_MODEL_NAME, BBD_FIELDS, fields.Bbd)) {
        if (bbd.IsCustom() && !was_custom) {
            fields.BbdStageCount.Load(static_cast<double>(bbd.GetParameters().StageCount));
        }
        schematic.MarkModified();
    }
    DrawBbdClockMode(bbd, fields, schematic);
    if (bbd.IsCustom()) {
        DrawBbdStageCount(bbd, fields.BbdStageCount, schematic);
        ImGui::TextDisabled("Nominal delay: Td = N / (2 * f_clk)");
    }
    ImGui::TextDisabled("Nodalys simulates the BBD; ngspice refuses it");
}

/**
 * @brief   A BBD clock driver runs on Nodalys only; lets the user pick MN3101/MN3102, output mode, or custom fields.
 * @param[in,out] driver     BBD clock driver component being edited.
 * @param[in,out] fields     Custom parameter fields for the clock driver.
 * @param[in,out] schematic  Marked modified when model, output mode or parameters change.
 */
void DrawBbdClockDriver(Core::BbdClockDriver &driver, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(driver,
                        Core::GetBbdClockDriverModels(),
                        Core::CUSTOM_BBD_CLOCK_DRIVER_MODEL_NAME,
                        BBD_CLOCK_FIELDS,
                        fields.BbdClockDriver)) {
        schematic.MarkModified();
    }
    DrawBbdClockOutputMode(driver, fields, schematic);
    ImGui::TextDisabled("Nodalys simulates the clock driver; ngspice refuses it");
}

/**
 * @brief   A compander runs on Nodalys only; lets the user pick NE570/SA571/V571, mode, or custom fields.
 * @param[in,out] compander  Compander component being edited.
 * @param[in,out] fields     Custom parameter fields for the compander.
 * @param[in,out] schematic  Marked modified when model, mode or parameters change.
 */
void DrawCompander(Core::Compander &compander, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(compander,
                        Core::GetCompanderModels(),
                        Core::CUSTOM_COMPANDER_MODEL_NAME,
                        COMPANDER_FIELDS,
                        fields.Compander)) {
        schematic.MarkModified();
    }
    DrawCompanderMode(compander, schematic);
    ImGui::TextDisabled("Nodalys simulates the compander; ngspice refuses it");
}

/**
 * @brief   An OTA runs on Nodalys only; lets the user pick LM13700/CA3080/CA3094, toggle linearizing diodes, or edit
 *          custom fields.
 * @param[in,out] ota        OTA component being edited.
 * @param[in,out] fields     Custom parameter fields for the OTA.
 * @param[in,out] schematic  Marked modified when model, linearizing diodes, or parameters change.
 */
void DrawOta(Core::Ota &ota, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(ota, Core::GetOtaModels(), Core::CUSTOM_OTA_MODEL_NAME, OTA_FIELDS, fields.Ota)) {
        schematic.MarkModified();
    }
    const bool has_explicit_diode_bias = ota.GetParameters().DiodeBiasCurrent > 0.0;
    if (has_explicit_diode_bias && ota.HasLinearizingDiodes()) {
        ota.SetLinearizingDiodes(false);
        schematic.MarkModified();
    }
    bool has_diodes = ota.HasLinearizingDiodes();
    ImGui::BeginDisabled(has_explicit_diode_bias);
    if (ImGui::Checkbox("Linearizing diodes (~3x input range)", &has_diodes)) {
        ota.SetLinearizingDiodes(has_diodes);
        schematic.MarkModified();
    }
    ImGui::EndDisabled();
    if (has_explicit_diode_bias) {
        ImGui::TextDisabled("Explicit LM13700 diode bias active (I_D = %.3g mA); legacy /3 disabled",
                            ota.GetParameters().DiodeBiasCurrent * 1.0e3);
    }
    ImGui::TextDisabled("gm = %.1f * Iabc (or /3 with linearizing diodes); Nodalys only",
                        ota.GetParameters().TransconductancePerAmp);
}

/**
 * @brief   An OTA Darlington buffer runs on Nodalys and ngspice; lets the user pick a preset or edit custom NPN fields.
 * @param[in,out] buffer     OTA Darlington buffer component being edited.
 * @param[in,out] fields     Custom parameter fields for the buffer.
 * @param[in,out] schematic  Marked modified when model or parameters change.
 */
void DrawOtaBuffer(Core::OtaBuffer &buffer, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(buffer,
                        Core::GetOtaBufferModels(),
                        Core::CUSTOM_OTA_BUFFER_MODEL_NAME,
                        OTA_BUFFER_FIELDS,
                        fields.OtaBuffer)) {
        schematic.MarkModified();
    }
    ImGui::TextDisabled("Open-emitter NPN Darlington (V+ only); add external pull-down or sink");
}

/**
 * @brief   A comparator runs on Nodalys only; lets the user pick LM311/LM393/TLV3501, output stage, or custom fields.
 * @param[in,out] comparator  Comparator component being edited.
 * @param[in,out] fields      Custom parameter fields for the comparator.
 * @param[in,out] schematic   Marked modified when model, output stage, or parameters change.
 */
void DrawComparator(Core::Comparator &comparator, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(comparator,
                        Core::GetComparatorModels(),
                        Core::CUSTOM_COMPARATOR_MODEL_NAME,
                        COMPARATOR_FIELDS,
                        fields.Comparator)) {
        schematic.MarkModified();
    }
    DrawComparatorOutputStage(comparator, schematic);
    ImGui::TextDisabled("Nodalys simulates the comparator; ngspice refuses it");
}

/**
 * @brief   A linear voltage regulator runs on Nodalys only; lets the user pick a built-in IC or custom fields.
 * @param[in,out] regulator  Linear regulator component being edited.
 * @param[in,out] fields     Custom parameter fields for the regulator.
 * @param[in,out] schematic  Marked modified when model or parameters change.
 */
void DrawLinearRegulator(Core::LinearRegulator &regulator, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(regulator,
                        Core::GetLinearRegulatorModels(),
                        Core::CUSTOM_LINEAR_REGULATOR_MODEL_NAME,
                        LINEAR_REGULATOR_FIELDS,
                        fields.LinearRegulator)) {
        schematic.MarkModified();
    }
    if (regulator.IsCustom()) {
        Core::LinearRegulatorParameters parameters = regulator.GetParameters();
        if (ImGui::Checkbox("Adjustable (ADJ pin)", &parameters.IsAdjustable)) {
            regulator.SetCustomParameters(parameters);
            schematic.MarkModified();
        }
        ImGui::TextDisabled("Negative Vreg models a negative regulator (79xx)");
    }
    ImGui::TextDisabled("Nodalys simulates the regulator; ngspice refuses it");
}

/**
 * @brief   A charge pump runs on Nodalys only; lets the user pick a built-in IC, topology, simulation mode, or custom
 *          parameters.
 * @param[in,out] pump       Charge pump component being edited.
 * @param[in,out] fields     Custom parameter fields for the charge pump.
 * @param[in,out] schematic  Marked modified when model, topology, simulation mode or parameters change.
 */
void DrawChargePump(Core::ChargePump &pump, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(pump,
                        Core::GetChargePumpModels(),
                        Core::CUSTOM_CHARGE_PUMP_MODEL_NAME,
                        CHARGE_PUMP_FIELDS,
                        fields.ChargePump)) {
        schematic.MarkModified();
    }
    DrawChargePumpTopology(pump, schematic);
    DrawChargePumpSimulationMode(pump, schematic);
    DrawChargePumpBoost(pump, schematic);
    ImGui::TextDisabled("Nodalys simulates the charge pump; ngspice refuses it");
}

/**
 * @brief   A dual-rail charge pump runs on Nodalys only; lets the user pick a built-in IC, simulation mode, BOOST pin,
 *          or custom parameters.
 * @param[in,out] pump       Dual-rail charge pump component being edited.
 * @param[in,out] fields     Custom parameter fields for the dual-rail charge pump.
 * @param[in,out] schematic  Marked modified when model, simulation mode, boost flag, or parameters change.
 */
void DrawDualRailChargePump(Core::DualRailChargePump &pump, ModelFields &fields, Schematic &schematic) {
    if (DrawModelChoice(pump,
                        Core::GetDualRailChargePumpModels(),
                        Core::CUSTOM_DUAL_RAIL_CHARGE_PUMP_MODEL_NAME,
                        DUAL_RAIL_CHARGE_PUMP_FIELDS,
                        fields.DualRailChargePump)) {
        schematic.MarkModified();
    }
    DrawChargePumpSimulationMode(pump, schematic);
    DrawChargePumpBoost(pump, schematic);
    ImGui::TextDisabled("Nodalys simulates the dual-rail charge pump; ngspice refuses it");
}

/**
 * @brief   The ideal op-amp has only its gain-bandwidth product to set; a macromodel shows its specifications when
 *          custom.
 * @param[in,out] op_amp      Op-amp component being edited.
 * @param[in,out] fields      Custom macromodel specification fields for the op-amp.
 * @param[in,out] main_value  Value field editing the ideal gain-bandwidth product.
 * @param[in,out] schematic   Marked modified when model or parameters change.
 */
void DrawOpAmp(Core::OpAmp &op_amp, ModelFields &fields, ValueField &main_value, Schematic &schematic) {
    if (DrawFidelityChoice(op_amp)) {
        if (op_amp.IsCustom()) {
            LoadParameterFields(OP_AMP_FIELDS, fields.OpAmp, op_amp.GetParameters());
        } else if (op_amp.IsIdeal()) {
            main_value.Load(op_amp.GetIdealBandwidth());
        }
        schematic.MarkModified();
    }
    if (DrawModelChoice(op_amp,
                        Core::GetOpAmpModels(op_amp.GetType()),
                        Core::CUSTOM_OP_AMP_MODEL_NAME,
                        OP_AMP_FIELDS,
                        fields.OpAmp)) {
        if (op_amp.IsIdeal()) {
            main_value.Load(op_amp.GetIdealBandwidth());
        }
        schematic.MarkModified();
    }
    if (op_amp.IsIdeal()) {
        if (const std::optional<double> bandwidth = main_value.Draw("GBW", "Hz", Core::IsValidIdealBandwidth)) {
            op_amp.SetIdealBandwidth(*bandwidth);
            schematic.MarkModified();
        }
        ImGui::TextDisabled("The open-loop gain falls to 1 at the GBW");
    } else if (op_amp.IsCustom()) {
        DrawOpAmpInputStage(op_amp, schematic);
        ImGui::TextDisabled("Headrooms: how close the output gets to V+ and V-");
        ImGui::TextDisabled("VOS adds to the + input; PNP and JFET inputs reach V-");
        ImGui::TextDisabled("Built as a Boyle macromodel from these specs");
    }
}

} // namespace GUI
