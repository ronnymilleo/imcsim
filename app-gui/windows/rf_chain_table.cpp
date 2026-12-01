/**
 * @file    rf_chain_table.cpp
 * @brief   The tables of the link budget window: the stages of the RF chain as typed in, and their cascade.
 */

#include "windows/rf_chain_table.h"

#include "base/theme.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "spice/spice_value.h"
#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace GUI {

namespace {

/// Decimals of the figures in dB and dBm, a hundredth of a dB being finer than any datasheet.
constexpr int DECIBEL_DECIMALS = 2;
/// The IP3 a stage starts from when the user gives it one, in dBm, a common figure for a small amplifier.
constexpr double DEFAULT_INTERCEPT_DBM = 20.0;
/// The P1dB a stage starts from when the user gives it one, in dBm, about 10 dB under the default IP3.
constexpr double DEFAULT_COMPRESSION_DBM = 10.0;
/// Text of a figure that no stage limits.
constexpr const char *NO_LIMIT = "none";

// Widths, in font sizes, so the layout follows the DPI scale
constexpr float NUMBER_COLUMN_WIDTH = 5.0f;
constexpr float POWER_COLUMN_WIDTH = 8.0f;
constexpr float KIND_COLUMN_WIDTH = 7.0f;
constexpr float REFERENCE_WIDTH = 3.0f;
constexpr float ACTIONS_COLUMN_WIDTH = 5.0f;
/// Opacity of the highlight behind the stage that sets most of a figure, over the table background.
constexpr float LARGEST_SHARE_ALPHA = 0.35f;

constexpr ImGuiTableFlags TABLE_FLAGS =
    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;

/**
 * @brief   One choice of the port a datasheet power is given at, or none for a stage that has no such figure.
 */
struct ReferenceChoice {
    const char *Label;
    std::optional<Core::PowerReference> Reference;
};

constexpr std::array REFERENCE_CHOICES = {
    ReferenceChoice{"-", std::nullopt},
    ReferenceChoice{"In", Core::PowerReference::INPUT},
    ReferenceChoice{"Out", Core::PowerReference::OUTPUT},
};

/**
 * @brief   One choice of what a stage is.
 */
struct KindChoice {
    const char *Label;
    Core::RfStageKind Kind;
};

constexpr std::array KIND_CHOICES = {
    KindChoice{"Amplifier", Core::RfStageKind::AMPLIFIER},
    KindChoice{"Passive loss", Core::RfStageKind::PASSIVE_LOSS},
};

constexpr std::array STAGE_COLUMNS = {"Stage", "Kind", "Gain (dB)", "NF (dB)", "IP3 (dBm)", "P1dB (dBm)", ""};
constexpr std::array CASCADE_COLUMNS = {"Up to",
                                        "Gain (dB)",
                                        "NF (dB)",
                                        "IIP3 (dBm)",
                                        "OIP3 (dBm)",
                                        "IP1dB (dBm)",
                                        "OP1dB (dBm)",
                                        "Noise share",
                                        "IP3 share"};

std::string FormatDecibels(const double decibels) {
    return Core::FormatFixed(decibels, DECIBEL_DECIMALS);
}

std::string FormatLimit(const std::optional<double> power_dbm) {
    return power_dbm ? FormatDecibels(*power_dbm) : NO_LIMIT;
}

std::string FormatShare(const double share) {
    return std::format("{:.0f} %", share * 100.0);
}

bool IsReferenceChosen(const ReferenceChoice &choice, const std::optional<Core::ReferredPower> &power) {
    return power.has_value() ? choice.Reference == power->Reference : !choice.Reference.has_value();
}

const char *GetReferenceLabel(const std::optional<Core::ReferredPower> &power) {
    for (const ReferenceChoice &choice : REFERENCE_CHOICES) {
        if (IsReferenceChosen(choice, power)) {
            return choice.Label;
        }
    }
    return REFERENCE_CHOICES.front().Label;
}

const char *GetKindLabel(const Core::RfStageKind kind) {
    for (const KindChoice &choice : KIND_CHOICES) {
        if (choice.Kind == kind) {
            return choice.Label;
        }
    }
    return KIND_CHOICES.front().Label;
}

/**
 * @brief   The index of the row that holds the largest share of a figure, or none when every share is zero.
 */
template <typename Projection>
std::optional<std::size_t> FindLargestShare(const std::span<const Core::CascadeRow> rows, Projection share_of) {
    std::optional<std::size_t> largest;
    double largest_share = 0.0;
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const double share = share_of(rows[index].Shares);
        if (share > largest_share) {
            largest_share = share;
            largest = index;
        }
    }
    return largest;
}

void DrawNumberInput(const char *id, double &value) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputDouble(id, &value, 0.0, 0.0, "%.2f");
}

void DrawKindCell(Core::RfStage &stage) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!ImGui::BeginCombo("##kind", GetKindLabel(stage.Kind))) {
        return;
    }
    for (const KindChoice &choice : KIND_CHOICES) {
        if (ImGui::Selectable(choice.Label, choice.Kind == stage.Kind)) {
            stage.Kind = choice.Kind;
        }
    }
    ImGui::EndCombo();
}

/**
 * @brief   A datasheet power: the port it is given at, or none, then its value in dBm.
 * @details Giving a power to a stage that had none starts it from a typical value, which the user then types over.
 */
void DrawReferredPowerCell(const char *id, std::optional<Core::ReferredPower> &power, const double default_dbm) {
    ImGui::PushID(id);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * REFERENCE_WIDTH);
    if (ImGui::BeginCombo("##reference", GetReferenceLabel(power), ImGuiComboFlags_NoArrowButton)) {
        for (const ReferenceChoice &choice : REFERENCE_CHOICES) {
            if (!ImGui::Selectable(choice.Label, IsReferenceChosen(choice, power))) {
                continue;
            }
            if (choice.Reference) {
                power = Core::ReferredPower{.PowerDbm = power ? power->PowerDbm : default_dbm,
                                            .Reference = *choice.Reference};
            } else {
                power.reset();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Given at the input (IIP3, IP1dB) or the output (OIP3, OP1dB), or not given");
    ImGui::SameLine();
    if (power) {
        DrawNumberInput("##power", power->PowerDbm);
    } else {
        ImGui::TextDisabled("%s", NO_LIMIT);
    }
    ImGui::PopID();
}

/**
 * @brief   The buttons that move a stage along the chain or remove it.
 * @return  The change asked for, or none.
 */
std::optional<StageEdit> DrawStageActions(const std::size_t index, const std::size_t count) {
    std::optional<StageEdit> edit;
    ImGui::BeginDisabled(index == 0);
    if (ImGui::ArrowButton("##up", ImGuiDir_Up)) {
        edit = StageEdit{.Kind = StageEditKind::MOVE_UP, .Index = index};
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Move towards the input");
    ImGui::SameLine();
    ImGui::BeginDisabled(index + 1 >= count);
    if (ImGui::ArrowButton("##down", ImGuiDir_Down)) {
        edit = StageEdit{.Kind = StageEditKind::MOVE_DOWN, .Index = index};
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Move towards the output");
    ImGui::SameLine();
    if (ImGui::SmallButton("x")) {
        edit = StageEdit{.Kind = StageEditKind::REMOVE, .Index = index};
    }
    ImGui::SetItemTooltip("Remove the stage");
    return edit;
}

/**
 * @brief   Draws the cells of one stage, which edit it in place.
 * @return  A change to the list of stages that one of its buttons asks for, or none.
 * @note    A passive loss shows the noise figure its loss gives it and no IP3 or P1dB, which it does not have.
 */
std::optional<StageEdit> DrawStageRow(Core::RfStage &stage, const std::size_t index, const std::size_t count) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##name", &stage.Name);
    ImGui::TableNextColumn();
    DrawKindCell(stage);
    ImGui::TableNextColumn();
    DrawNumberInput("##gain", stage.GainDecibels);
    const bool is_passive = stage.Kind == Core::RfStageKind::PASSIVE_LOSS;
    if (is_passive) {
        ImGui::SetItemTooltip("A loss is a negative gain, such as -3 dB");
    }
    ImGui::TableNextColumn();
    if (is_passive) {
        ImGui::TextDisabled("%s", FormatDecibels(std::abs(stage.GainDecibels)).c_str());
        ImGui::SetItemTooltip("A passive loss at 290 K has a noise figure equal to its loss");
    } else {
        DrawNumberInput("##noise_figure", stage.NoiseFigureDecibels);
    }
    ImGui::TableNextColumn();
    if (is_passive) {
        ImGui::TextDisabled("%s", NO_LIMIT);
    } else {
        DrawReferredPowerCell("intercept", stage.ThirdOrderIntercept, DEFAULT_INTERCEPT_DBM);
    }
    ImGui::TableNextColumn();
    if (is_passive) {
        ImGui::TextDisabled("%s", NO_LIMIT);
    } else {
        DrawReferredPowerCell("compression", stage.CompressionPoint, DEFAULT_COMPRESSION_DBM);
    }
    ImGui::TableNextColumn();
    return DrawStageActions(index, count);
}

void SetupStageColumns() {
    const float font_size = ImGui::GetFontSize();
    const std::array widths = {0.0f,
                               KIND_COLUMN_WIDTH,
                               NUMBER_COLUMN_WIDTH,
                               NUMBER_COLUMN_WIDTH,
                               POWER_COLUMN_WIDTH,
                               POWER_COLUMN_WIDTH,
                               ACTIONS_COLUMN_WIDTH};
    for (std::size_t column = 0; column < STAGE_COLUMNS.size(); ++column) {
        // The name takes what the figures leave
        const ImGuiTableColumnFlags flags =
            column == 0 ? ImGuiTableColumnFlags_WidthStretch : ImGuiTableColumnFlags_WidthFixed;
        ImGui::TableSetupColumn(STAGE_COLUMNS[column], flags, widths[column] * font_size);
    }
    ImGui::TableHeadersRow();
}

/**
 * @brief   A share of a figure, highlighted when its stage sets the largest part of it.
 */
void DrawShareCell(const double share, const bool is_largest) {
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(FormatShare(share).c_str());
    if (is_largest) {
        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, ScaleAlpha(GetHighlightColor(), LARGEST_SHARE_ALPHA));
    }
}

void DrawFigureCells(const Core::ChainFigures &figures) {
    const std::array texts = {FormatDecibels(figures.GainDecibels),
                              FormatDecibels(figures.NoiseFigureDecibels),
                              FormatLimit(figures.InputInterceptDbm),
                              FormatLimit(figures.OutputInterceptDbm),
                              FormatLimit(figures.InputCompressionDbm),
                              FormatLimit(figures.OutputCompressionDbm)};
    for (const std::string &text : texts) {
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(text.c_str());
    }
}

} // namespace

/**
 * @brief   Applies a change to the list of stages.
 * @param[in,out] stages  The chain, in signal order.
 * @param[in]     edit    The change; one whose index is out of the chain, or a move past its end, changes nothing.
 */
void ApplyStageEdit(std::vector<Core::RfStage> &stages, const StageEdit &edit) {
    switch (edit.Kind) {
    case StageEditKind::ADD: {
        Core::RfStage stage;
        stage.Name = std::format("Stage {}", stages.size() + 1);
        stages.push_back(std::move(stage));
        break;
    }
    case StageEditKind::REMOVE:
        if (edit.Index < stages.size()) {
            stages.erase(stages.begin() + static_cast<std::ptrdiff_t>(edit.Index));
        }
        break;
    case StageEditKind::MOVE_UP:
        if (edit.Index > 0 && edit.Index < stages.size()) {
            std::swap(stages[edit.Index - 1], stages[edit.Index]);
        }
        break;
    case StageEditKind::MOVE_DOWN:
        if (edit.Index + 1 < stages.size()) {
            std::swap(stages[edit.Index], stages[edit.Index + 1]);
        }
        break;
    default:
        break;
    }
}

/**
 * @brief   Draws the stages as a table whose cells edit them in place, and a button that adds one.
 * @param[in,out] stages  The chain, in signal order; the figures of its stages change as the user types.
 * @return  A change to the list of stages that a button asks for, which the caller applies after the frame's drawing,
 *          or none.
 */
std::optional<StageEdit> DrawStageEditor(std::vector<Core::RfStage> &stages) {
    std::optional<StageEdit> edit;
    if (ImGui::BeginTable("stages", static_cast<int>(STAGE_COLUMNS.size()), TABLE_FLAGS)) {
        SetupStageColumns();
        for (std::size_t index = 0; index < stages.size(); ++index) {
            ImGui::PushID(static_cast<int>(index));
            if (std::optional<StageEdit> row_edit = DrawStageRow(stages[index], index, stages.size())) {
                edit = row_edit;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (ImGui::Button("Add Stage")) {
        edit = StageEdit{.Kind = StageEditKind::ADD, .Index = stages.size()};
    }
    return edit;
}

/**
 * @brief   Draws the cascade as a table: the chain from its input up to each stage, each stage's shares of the noise
 *          and of the IP3 of the whole, and the total.
 * @param[in] stages   The chain, for the names of its stages.
 * @param[in] cascade  Its cascade, with a row per stage.
 * @note    The stage that sets most of the noise, and the one that sets most of the IP3, are highlighted.
 */
void DrawCascadeTable(const std::span<const Core::RfStage> stages, const Core::Cascade &cascade) {
    if (!ImGui::BeginTable("cascade", static_cast<int>(CASCADE_COLUMNS.size()), TABLE_FLAGS)) {
        return;
    }
    for (const char *column : CASCADE_COLUMNS) {
        ImGui::TableSetupColumn(column);
    }
    ImGui::TableHeadersRow();
    const std::optional<std::size_t> noisiest =
        FindLargestShare(cascade.Rows, [](const Core::StageShares &shares) { return shares.Noise; });
    const std::optional<std::size_t> least_linear =
        FindLargestShare(cascade.Rows, [](const Core::StageShares &shares) { return shares.Intercept; });
    for (std::size_t index = 0; index < cascade.Rows.size() && index < stages.size(); ++index) {
        const Core::CascadeRow &row = cascade.Rows[index];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(stages[index].Name.c_str());
        DrawFigureCells(row.UpToStage);
        DrawShareCell(row.Shares.Noise, noisiest == index);
        DrawShareCell(row.Shares.Intercept, least_linear == index);
    }
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextDisabled("Chain");
    DrawFigureCells(cascade.Total);
    ImGui::EndTable();
}

} // namespace GUI
