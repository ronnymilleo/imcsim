/**
 * @file    link_budget_window.cpp
 * @brief   Window that works out an RF chain and a radio link in closed form while the user types, with no simulation.
 */

#include "windows/link_budget_window.h"

#include "base/theme.h"
#include "spice/spice_value.h"
#include "windows/rf_chain_table.h"
#include <array>
#include <optional>
#include <utility>
#include <variant>

namespace GUI {

namespace {

/// In font sizes, before imgui.ini remembers the size the user gave it; wide enough for the cascade table.
constexpr ImVec2 INITIAL_SIZE = {60.0f, 44.0f};
/// Decimals of the figures in dB and dBm.
constexpr int DECIBEL_DECIMALS = 2;

/**
 * @brief   The chain the window opens with, a receiver front end the user can edit into theirs: an LNA, a filter, a
 *          mixer and an IF amplifier.
 */
std::vector<Core::RfStage> MakeExampleChain() {
    using Core::PowerReference;
    using Core::ReferredPower;
    using Core::RfStageKind;
    return {
        {.Name = "LNA",
         .Kind = RfStageKind::AMPLIFIER,
         .GainDecibels = 15.0,
         .NoiseFigureDecibels = 1.5,
         .ThirdOrderIntercept = ReferredPower{.PowerDbm = 25.0, .Reference = PowerReference::OUTPUT},
         .CompressionPoint = ReferredPower{.PowerDbm = 15.0, .Reference = PowerReference::OUTPUT}},
        {.Name = "Filter",
         .Kind = RfStageKind::PASSIVE_LOSS,
         .GainDecibels = -2.0,
         .NoiseFigureDecibels = 2.0,
         .ThirdOrderIntercept = std::nullopt,
         .CompressionPoint = std::nullopt},
        {.Name = "Mixer",
         .Kind = RfStageKind::AMPLIFIER,
         .GainDecibels = 8.0,
         .NoiseFigureDecibels = 10.0,
         .ThirdOrderIntercept = ReferredPower{.PowerDbm = 10.0, .Reference = PowerReference::INPUT},
         .CompressionPoint = ReferredPower{.PowerDbm = 0.0, .Reference = PowerReference::INPUT}},
        {.Name = "IF amplifier",
         .Kind = RfStageKind::AMPLIFIER,
         .GainDecibels = 20.0,
         .NoiseFigureDecibels = 4.0,
         .ThirdOrderIntercept = ReferredPower{.PowerDbm = 35.0, .Reference = PowerReference::OUTPUT},
         .CompressionPoint = ReferredPower{.PowerDbm = 22.0, .Reference = PowerReference::OUTPUT}},
    };
}

/**
 * @brief   A number typed straight in, such as a power in dBm or a gain in dB, on a line of its own with its unit.
 */
void DrawNumberField(const char *label, double &value, const char *unit) {
    DrawFieldLabel(label);
    ImGui::PushID(label);
    ImGui::InputDouble("##value", &value, 0.0, 0.0, "%.2f");
    ImGui::PopID();
    ImGui::SameLine();
    ImGui::TextUnformatted(unit);
}

/**
 * @brief   The figures of the link as a table of two columns, the name of each figure and its value, from the
 *          transmitter to the margin.
 */
void DrawBudget(const Core::LinkBudget &budget) {
    struct Line {
        const char *Label;
        double Value;
        const char *Unit;
    };

    const std::array lines = {
        Line{"EIRP", budget.RadiatedPowerDbm, "dBm"},
        Line{"Path loss", budget.PathLossDecibels, "dB"},
        Line{"Received power", budget.ReceivedPowerDbm, "dBm"},
        Line{"Thermal noise (kTB)", budget.ThermalNoiseDbm, "dBm"},
        Line{"Noise floor", budget.NoiseFloorDbm, "dBm"},
        Line{"SNR", budget.SnrDecibels, "dB"},
        Line{"Sensitivity", budget.SensitivityDbm, "dBm"},
    };
    constexpr ImGuiTableFlags TABLE_FLAGS = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
    if (ImGui::BeginTable("budget", 2, TABLE_FLAGS)) {
        for (const Line &line : lines) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", line.Label);
            ImGui::TableNextColumn();
            ImGui::Text("%s %s", Core::FormatFixed(line.Value, DECIBEL_DECIMALS).c_str(), line.Unit);
        }
        ImGui::EndTable();
    }
    // The margin is the answer, so it stands apart, in the error color when the link fails
    const std::string margin = Core::FormatFixed(budget.MarginDecibels, DECIBEL_DECIMALS);
    if (budget.MarginDecibels < 0.0) {
        ImGui::TextColored(GetErrorTextColor(), "Margin %s dB: the link fails", margin.c_str());
    } else {
        ImGui::Text("Margin %s dB", margin.c_str());
    }
}

} // namespace

/**
 * @brief   Creates the window, closed, with an example receiver chain and a link at 2.4 GHz over 1 km.
 */
LinkBudgetWindow::LinkBudgetWindow() : AppWindow("Link Budget", true), m_Stages(MakeExampleChain()) {
    SetInitialSize(INITIAL_SIZE);
    SetOpen(false);
    LoadPathFields();
    m_Bandwidth.Load(m_Link.Receiver.Bandwidth);
}

/**
 * @brief   Gives the stages of the chain.
 * @return  The stages in signal order, from the input.
 */
std::span<const Core::RfStage> LinkBudgetWindow::GetStages() const {
    return m_Stages;
}

/**
 * @brief   Replaces the chain, such as with the stages of a design.
 * @param[in] stages  The stages in signal order, from the input; any figures, since the window shows what is wrong.
 */
void LinkBudgetWindow::SetStages(std::vector<Core::RfStage> stages) {
    m_Stages = std::move(stages);
}

void LinkBudgetWindow::Draw() {
    ImGui::SeparatorText("RF chain");
    // The cascade is worked out after the edit, so the table never shows a stage that just left
    if (const std::optional<StageEdit> edit = DrawStageEditor(m_Stages)) {
        ApplyStageEdit(m_Stages, *edit);
    }
    const std::expected<Core::Cascade, std::string> cascade = Core::ComputeCascade(m_Stages);
    if (cascade) {
        DrawCascadeTable(m_Stages, *cascade);
    } else {
        ImGui::TextColored(GetErrorTextColor(), "%s", cascade.error().c_str());
    }
    ImGui::TextDisabled("Each row is the chain from its input up to that stage; the shares tell which stage sets the "
                        "noise and the IP3, the largest highlighted");
    DrawLink(cascade);
}

/**
 * @brief   Draws the settings of the link and its budget.
 * @param[in] cascade  The cascade of the chain, whose noise figure the receiver takes when the user asks for it.
 */
void LinkBudgetWindow::DrawLink(const std::expected<Core::Cascade, std::string> &cascade) {
    ImGui::SeparatorText("Transmitter");
    DrawTransmitter();
    ImGui::SeparatorText("Path");
    DrawPath();
    ImGui::SeparatorText("Receiver");
    DrawReceiver(cascade);
    ImGui::SeparatorText("Link budget");
    Core::LinkSettings settings = m_Link;
    if (m_IsNoiseFigureFromChain && cascade) {
        settings.Receiver.NoiseFigureDecibels = cascade->Total.NoiseFigureDecibels;
    }
    const std::expected<Core::LinkBudget, std::string> budget = Core::ComputeLinkBudget(settings);
    if (budget) {
        DrawBudget(*budget);
    } else {
        ImGui::TextColored(GetErrorTextColor(), "%s", budget.error().c_str());
    }
}

/**
 * @brief   Draws the choice of path and its fields: the distance and frequency of free space, or a loss typed in.
 * @note    Picking the other kind of path starts it from its defaults.
 */
void LinkBudgetWindow::DrawPath() {
    const bool is_free_space = std::holds_alternative<Core::FreeSpacePath>(m_Link.Path);
    if (ImGui::RadioButton("Free space", is_free_space) && !is_free_space) {
        m_Link.Path = Core::FreeSpacePath{};
        LoadPathFields();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Given loss", !is_free_space) && is_free_space) {
        m_Link.Path = Core::GivenPathLoss{};
    }
    if (auto *free_space = std::get_if<Core::FreeSpacePath>(&m_Link.Path)) {
        if (const std::optional<double> distance = m_Distance.Draw("Distance", "m", IsPositive)) {
            free_space->Distance = *distance;
        }
        if (const std::optional<double> frequency = m_Frequency.Draw("Frequency", "Hz", IsPositive)) {
            free_space->Frequency = *frequency;
        }
    } else if (auto *given = std::get_if<Core::GivenPathLoss>(&m_Link.Path)) {
        DrawNumberField("Path loss", given->LossDecibels, "dB");
    }
}

/**
 * @brief   Draws the fields of the receiver, with its noise figure taken from the chain or typed in.
 * @param[in] cascade  The cascade of the chain; while it cannot be worked out, the typed noise figure is used.
 */
void LinkBudgetWindow::DrawReceiver(const std::expected<Core::Cascade, std::string> &cascade) {
    Core::ReceiverSettings &receiver = m_Link.Receiver;
    DrawNumberField("Antenna gain", receiver.AntennaGainDbi, "dBi");
    ImGui::Checkbox("Noise figure of the RF chain", &m_IsNoiseFigureFromChain);
    if (m_IsNoiseFigureFromChain && cascade) {
        DrawFieldLabel("Noise figure");
        ImGui::TextDisabled("%s dB", Core::FormatFixed(cascade->Total.NoiseFigureDecibels, DECIBEL_DECIMALS).c_str());
    } else {
        DrawNumberField("Noise figure", receiver.NoiseFigureDecibels, "dB");
    }
    if (const std::optional<double> bandwidth = m_Bandwidth.Draw("Bandwidth", "Hz", IsPositive)) {
        receiver.Bandwidth = *bandwidth;
    }
    DrawNumberField("Temperature", receiver.SourceTemperature, "K");
    ImGui::SetItemTooltip("Noise temperature of the antenna: 290 K for one that sees the ground, less for the sky");
    DrawNumberField("Required SNR", receiver.RequiredSnrDecibels, "dB");
}

void LinkBudgetWindow::DrawTransmitter() {
    // The receiver has an antenna gain too, under the same label
    ImGui::PushID("transmitter");
    DrawNumberField("Power", m_Link.Transmitter.PowerDbm, "dBm");
    DrawNumberField("Antenna gain", m_Link.Transmitter.AntennaGainDbi, "dBi");
    ImGui::PopID();
}

/**
 * @brief   Loads the fields of a free-space path from it, after it was picked anew.
 */
void LinkBudgetWindow::LoadPathFields() {
    if (const auto *free_space = std::get_if<Core::FreeSpacePath>(&m_Link.Path)) {
        m_Distance.Load(free_space->Distance);
        m_Frequency.Load(free_space->Frequency);
    }
}

} // namespace GUI
