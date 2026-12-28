/**
 * @file    easy_control_window.cpp
 * @brief   Dockable Easy Control panel exposing potentiometers, switches, push buttons and logic inputs.
 */

#include "windows/easy_control_window.h"

#include "base/knob_widget.h"
#include "base/theme.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/switch.h"
#include "imgui.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <vector>

namespace GUI {

namespace {

constexpr float DEFAULT_WIPER = 0.5f;
constexpr double WIPER_EPSILON = 1e-4;
constexpr float KNOB_RADIUS = 30.0f;
constexpr float VERTICAL_FADER_WIDTH = 28.0f;
constexpr float VERTICAL_FADER_HEIGHT = 112.0f;
constexpr float KNOB_CARD_WIDTH = 152.0f;
constexpr float VERTICAL_CARD_WIDTH = 116.0f;
constexpr float HORIZONTAL_CARD_WIDTH = 224.0f;
constexpr float SWITCH_CARD_WIDTH = 176.0f;
constexpr float CUSTOMIZE_MIN_CARD_WIDTH = 196.0f;
constexpr float CARD_PADDING = 8.0f;
constexpr std::size_t TEXT_BUFFER_SIZE = 64;

struct GroupBucket {
    std::string Title;
    std::vector<EasyControlItem> Items;
};

struct StyleButton {
    EasyControlStyle Style;
    const char *Label;
};

constexpr auto STYLE_BUTTONS = std::to_array<StyleButton>({
    {EasyControlStyle::KNOB, "Knobs"},
    {EasyControlStyle::VERTICAL_FADER, "Vertical"},
    {EasyControlStyle::HORIZONTAL_SLIDER, "Horizontal"},
});

void CopyToBuffer(const std::string_view text, std::array<char, TEXT_BUFFER_SIZE> &buffer) {
    buffer.fill('\0');
    const std::size_t count = std::min(text.size(), buffer.size() - 1);
    std::ranges::copy(text.substr(0, count), buffer.begin());
}

void DrawCenteredText(const char *text) {
    const float avail = ImGui::GetContentRegionAvail().x;
    const float width = ImGui::CalcTextSize(text).x;
    if (width < avail) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - width) * 0.5f);
    }
    ImGui::TextUnformatted(text);
}

void DrawCenteredDisabled(const char *text) {
    const float avail = ImGui::GetContentRegionAvail().x;
    const float width = ImGui::CalcTextSize(text).x;
    if (width < avail) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - width) * 0.5f);
    }
    ImGui::TextDisabled("%s", text);
}

const char *GetShortTaperCode(const Core::PotentiometerTaper taper) {
    switch (taper) {
    case Core::PotentiometerTaper::LINEAR:
        return "B";
    case Core::PotentiometerTaper::LOGARITHMIC:
        return "A";
    case Core::PotentiometerTaper::REVERSE_LOG:
        return "C";
    case Core::PotentiometerTaper::W_TAPER:
        return "W";
    default:
        return "B";
    }
}

void DrawPotentiometerControl(Core::Potentiometer &pot,
                              const EasyControlItem &item,
                              const EasyControlLayout &layout,
                              Schematic &schematic) {
    auto value = static_cast<float>(pot.GetWiper());
    bool changed = false;
    const std::string id = std::format("##ec_pot_{}", item.ComponentName);

    if (layout.Style == EasyControlStyle::KNOB) {
        const float diameter = (KNOB_RADIUS + 6.0f) * 2.0f;
        const float avail = ImGui::GetContentRegionAvail().x;
        if (diameter < avail) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - diameter) * 0.5f);
        }
        changed = DrawRotaryKnob(id.c_str(),
                                 value,
                                 {.Radius = KNOB_RADIUS,
                                  .DefaultValue = DEFAULT_WIPER,
                                  .WheelStep = static_cast<float>(WIPER_STEP),
                                  .IsBipolar = item.IsBipolar,
                                  .Tooltip = "Drag vertically (Shift: fine), wheel: 5%, double-click: reset"});
    } else if (layout.Style == EasyControlStyle::VERTICAL_FADER) {
        const float avail = ImGui::GetContentRegionAvail().x;
        if (VERTICAL_FADER_WIDTH < avail) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - VERTICAL_FADER_WIDTH) * 0.5f);
        }
        changed = DrawVerticalFader(id.c_str(),
                                    value,
                                    {VERTICAL_FADER_WIDTH, VERTICAL_FADER_HEIGHT},
                                    DEFAULT_WIPER,
                                    static_cast<float>(WIPER_STEP));
    } else {
        changed = DrawHorizontalFader(id.c_str(),
                                      value,
                                      ImGui::GetContentRegionAvail().x,
                                      DEFAULT_WIPER,
                                      static_cast<float>(WIPER_STEP));
    }

    if (changed) {
        pot.SetWiper(static_cast<double>(value));
        schematic.MarkLiveChanged(pot);
    }

    const int percent = static_cast<int>(std::lround(pot.GetWiper() * 100.0));
    const std::string readout = item.IsBipolar ? std::format("{:+}%", percent * 2 - 100) : std::format("{}%", percent);
    DrawCenteredText(readout.c_str());

    const std::string suffix = Core::IsDualPotentiometer(pot.GetType()) ? " Dual" : "";
    const std::string meta = std::format("{} · {} {}{}",
                                         item.ComponentName,
                                         Core::FormatValue(pot.GetValue()),
                                         GetShortTaperCode(pot.GetTaper()),
                                         suffix);
    DrawCenteredDisabled(meta.c_str());
}

void DrawSwitchControl(Core::Switch &contact, const EasyControlItem &item, Schematic &schematic) {
    const bool is_closed = contact.IsClosed();
    const char *label = is_closed ? "Closed" : "Open";
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 0.0f);
    const bool pressed = is_closed ? PrimaryButton(label, size) : ImGui::Button(label, size);
    if (pressed) {
        contact.SetClosed(!is_closed);
        schematic.MarkLiveChanged(contact);
    }
    ImGui::TextDisabled("%s · Switch", item.ComponentName.c_str());
}

void DrawChangeoverControl(Core::ChangeoverSwitch &changeover, const EasyControlItem &item, Schematic &schematic) {
    const Core::ChangeoverPosition position = changeover.GetPosition();
    const float avail = ImGui::GetContentRegionAvail().x;
    if (changeover.IsCenterOff()) {
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float third = std::max(36.0f, (avail - spacing * 2.0f) / 3.0f);
        const std::array<std::pair<Core::ChangeoverPosition, const char *>, 3> choices = {{
            {Core::ChangeoverPosition::THROW_A, "A"},
            {Core::ChangeoverPosition::OFF, "Off"},
            {Core::ChangeoverPosition::THROW_B, "B"},
        }};
        for (std::size_t idx = 0; idx < choices.size(); ++idx) {
            if (idx > 0) {
                ImGui::SameLine();
            }
            const auto [target, text] = choices[idx];
            const bool active = position == target;
            const bool clicked = active ? PrimaryButton(text, {third, 0.0f}) : ImGui::Button(text, {third, 0.0f});
            if (clicked && !active) {
                changeover.SetPosition(target);
                schematic.MarkLiveChanged(changeover);
            }
        }
        ImGui::TextDisabled("%s · On-Off-On", item.ComponentName.c_str());
        return;
    }

    const char *label = position == Core::ChangeoverPosition::THROW_B ? "Throw B" : "Throw A";
    const bool is_b = position == Core::ChangeoverPosition::THROW_B;
    const bool clicked = is_b ? PrimaryButton(label, {avail, 0.0f}) : ImGui::Button(label, {avail, 0.0f});
    if (clicked) {
        changeover.Toggle();
        schematic.MarkLiveChanged(changeover);
    }
    ImGui::TextDisabled("%s · %s", item.ComponentName.c_str(), Core::GetTypeName(item.Type));
}

void DrawPushButtonControl(Core::Switch &contact, const EasyControlItem &item, Schematic &schematic) {
    if (contact.HasTimedWindow()) {
        ImGui::BeginDisabled();
        ImGui::Button("Timed", {ImGui::GetContentRegionAvail().x, 0.0f});
        ImGui::EndDisabled();
        ImGui::TextDisabled("%s · Timed button", item.ComponentName.c_str());
        return;
    }
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 0.0f);
    if (schematic.IsLiveRun()) {
        const bool was_pressed = contact.IsClosed();
        const char *label = was_pressed ? "Active (holding)" : "Hold";
        if (was_pressed) {
            PrimaryButton(label, size);
        } else {
            ImGui::Button(label, size);
        }
        const bool is_pressed = ImGui::IsItemActive();
        if (is_pressed != was_pressed) {
            contact.SetClosed(is_pressed);
            schematic.MarkLiveChanged(contact);
        }
        ImGui::TextDisabled("%s · Momentary", item.ComponentName.c_str());
        return;
    }

    const bool is_pressed = contact.IsClosed();
    const char *label = is_pressed ? "Pressed" : "Released";
    const bool clicked = is_pressed ? PrimaryButton(label, size) : ImGui::Button(label, size);
    if (clicked) {
        contact.SetClosed(!is_pressed);
        schematic.MarkLiveChanged(contact);
    }
    ImGui::TextDisabled("%s · %s", item.ComponentName.c_str(), contact.IsNormallyClosed() ? "NC" : "NO");
}

void DrawLogicInputControl(Core::LogicInput &input, const EasyControlItem &item, Schematic &schematic) {
    const bool is_high = input.IsHigh();
    const std::string label =
        is_high ? std::format("High (1) · {}V", Core::FormatValue(input.GetParameters().LogicLevel)) : "Low (0) · 0V";
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 0.0f);
    const bool clicked = is_high ? PrimaryButton(label.c_str(), size) : ImGui::Button(label.c_str(), size);
    if (clicked) {
        input.SetHigh(!is_high);
        schematic.MarkLiveChanged(input);
    }
    ImGui::TextDisabled("%s · Logic input", item.ComponentName.c_str());
}

void DrawControlCardBody(Core::Component &component,
                         const EasyControlItem &item,
                         const EasyControlLayout &layout,
                         Schematic &schematic) {
    if (Core::IsPotentiometer(item.Type)) {
        DrawPotentiometerControl(static_cast<Core::Potentiometer &>(component), item, layout, schematic);
    } else if (item.Type == Core::ComponentType::SWITCH) {
        DrawSwitchControl(static_cast<Core::Switch &>(component), item, schematic);
    } else if (Core::IsChangeoverSwitch(item.Type)) {
        DrawChangeoverControl(static_cast<Core::ChangeoverSwitch &>(component), item, schematic);
    } else if (item.Type == Core::ComponentType::PUSH_BUTTON) {
        DrawPushButtonControl(static_cast<Core::Switch &>(component), item, schematic);
    } else if (item.Type == Core::ComponentType::LOGIC_INPUT) {
        DrawLogicInputControl(static_cast<Core::LogicInput &>(component), item, schematic);
    }
}

std::vector<GroupBucket> GroupItems(const std::vector<EasyControlItem> &items, const bool show_groups) {
    std::vector<GroupBucket> buckets;
    if (!show_groups) {
        buckets.push_back({.Title = {}, .Items = items});
        return buckets;
    }
    for (const EasyControlItem &item : items) {
        const std::string title = item.Group.empty() ? "Controls" : item.Group;
        const auto existing = std::ranges::find(buckets, title, &GroupBucket::Title);
        if (existing != buckets.end()) {
            existing->Items.push_back(item);
        } else {
            buckets.push_back({.Title = title, .Items = {item}});
        }
    }
    return buckets;
}

float GetCardWidth(const std::vector<EasyControlItem> &items, const EasyControlStyle style, const bool is_customizing) {
    const bool has_pot =
        std::ranges::any_of(items, [](const EasyControlItem &item) { return Core::IsPotentiometer(item.Type); });
    const bool all_pot =
        std::ranges::all_of(items, [](const EasyControlItem &item) { return Core::IsPotentiometer(item.Type); });
    float width = SWITCH_CARD_WIDTH;
    if (all_pot && style == EasyControlStyle::VERTICAL_FADER) {
        width = VERTICAL_CARD_WIDTH;
    } else if (all_pot && style == EasyControlStyle::HORIZONTAL_SLIDER) {
        width = HORIZONTAL_CARD_WIDTH;
    } else if (has_pot && style == EasyControlStyle::KNOB) {
        width = KNOB_CARD_WIDTH;
    }
    return is_customizing ? std::max(width, CUSTOMIZE_MIN_CARD_WIDTH) : width;
}

const char *GetRunButtonLabel(const RunAction action) {
    switch (action) {
    case RunAction::RUN:
        return "Run";
    case RunAction::STOP:
        return "Stop";
    case RunAction::CONTINUE:
        return "Continue";
    default:
        return "Run";
    }
}

bool ResetOneComponent(Core::Component &component) {
    const Core::ComponentType type = component.GetType();
    if (Core::IsPotentiometer(type)) {
        auto &pot = static_cast<Core::Potentiometer &>(component);
        if (std::fabs(pot.GetWiper() - static_cast<double>(DEFAULT_WIPER)) <= WIPER_EPSILON) {
            return false;
        }
        pot.SetWiper(static_cast<double>(DEFAULT_WIPER));
        return true;
    }
    if (type == Core::ComponentType::SWITCH) {
        auto &contact = static_cast<Core::Switch &>(component);
        if (!contact.IsClosed()) {
            return false;
        }
        contact.SetClosed(false);
        return true;
    }
    if (Core::IsChangeoverSwitch(type)) {
        auto &changeover = static_cast<Core::ChangeoverSwitch &>(component);
        if (changeover.GetPosition() == Core::ChangeoverPosition::THROW_A) {
            return false;
        }
        changeover.SetPosition(Core::ChangeoverPosition::THROW_A);
        return true;
    }
    if (type == Core::ComponentType::PUSH_BUTTON) {
        auto &contact = static_cast<Core::Switch &>(component);
        if (contact.HasTimedWindow() || !contact.IsClosed()) {
            return false;
        }
        contact.SetClosed(false);
        return true;
    }
    if (type == Core::ComponentType::LOGIC_INPUT) {
        auto &input = static_cast<Core::LogicInput &>(component);
        if (!input.IsHigh()) {
            return false;
        }
        input.SetHigh(false);
        return true;
    }
    return false;
}

} // namespace

/**
 * @brief   Builds the Easy Control panel for the active schematic.
 * @param[in] schematic  Document whose interactive parts are displayed and modified.
 * @param[in] controls   Shared analysis controls used by the Run/Stop/Continue button.
 * @param[in] on_locate  Optional callback invoked with an element index when the user clicks Locate.
 */
EasyControlWindow::EasyControlWindow(Schematic &schematic,
                                     AnalysisControls &controls,
                                     std::function<void(std::size_t)> on_locate)
    : AppWindow("Easy Control", true), m_Schematic(schematic), m_Controls(controls), m_OnLocate(std::move(on_locate)) {
}

/**
 * @brief   Reports whether Customize mode (inline label, group, order and visibility editing) is active.
 * @return  True when Customize controls are shown on each card.
 */
bool EasyControlWindow::IsCustomizing() const {
    return m_IsCustomizing;
}

/**
 * @brief   Enables or disables Customize mode.
 * @param[in] is_customizing  True to reveal editing controls on every card.
 */
void EasyControlWindow::SetCustomizing(const bool is_customizing) {
    m_IsCustomizing = is_customizing;
}

/**
 * @brief   Resets every visible interactive component to its default value without touching hidden trimpots.
 * @note    Applies through Schematic::MarkLiveChanged() so Live runs update in place and stopped edits are undoable.
 */
void EasyControlWindow::ResetVisibleControls() {
    const std::vector<EasyControlItem> visible =
        BuildEasyControlItems(m_Schematic.GetElements(), m_Schematic.GetEasyControl(), false);
    for (const EasyControlItem &item : visible) {
        if (item.ElementIndex >= m_Schematic.GetElements().size()) {
            continue;
        }
        Core::Component &component = m_Schematic.GetElement(item.ElementIndex).GetComponent();
        if (ResetOneComponent(component)) {
            m_Schematic.MarkLiveChanged(component);
        }
    }
}

void EasyControlWindow::Draw() {
    const EasyControlLayout &layout = m_Schematic.GetEasyControl();
    const bool include_hidden = m_IsCustomizing && m_ShowHidden;
    const std::vector<EasyControlItem> all_items = BuildEasyControlItems(m_Schematic.GetElements(), layout, true);
    if (all_items.empty()) {
        ImGui::TextDisabled("No interactive parts in this schematic yet.");
        ImGui::TextDisabled("Add a potentiometer, switch, push button or logic input to control it here.");
        return;
    }

    DrawToolbar(layout);
    if (m_IsCustomizing) {
        DrawCustomizeBar(layout);
    }
    ImGui::Separator();

    const std::vector<EasyControlItem> shown =
        include_hidden ? all_items : BuildEasyControlItems(m_Schematic.GetElements(), layout, false);
    const std::vector<GroupBucket> buckets = GroupItems(shown, layout.ShowGroups);
    std::size_t position_offset = 0;
    for (const GroupBucket &bucket : buckets) {
        DrawGroupSection(bucket.Title, bucket.Items, layout, shown.size(), position_offset);
    }

    if (!include_hidden && shown.size() < all_items.size()) {
        ImGui::Spacing();
        ImGui::TextDisabled("%zu hidden control(s) — enable Customize and Show hidden to edit.",
                            all_items.size() - shown.size());
    }
}

void EasyControlWindow::DrawToolbar(const EasyControlLayout &layout) {
    for (std::size_t index = 0; index < STYLE_BUTTONS.size(); ++index) {
        if (index > 0) {
            ImGui::SameLine();
        }
        const StyleButton &button = STYLE_BUTTONS[index];
        const bool selected = layout.Style == button.Style;
        const bool clicked = selected ? PrimaryButton(button.Label) : ImGui::Button(button.Label);
        if (clicked && !selected) {
            EasyControlLayout updated = layout;
            updated.Style = button.Style;
            m_Schematic.SetEasyControl(std::move(updated));
        }
    }

    ImGui::SameLine();
    const bool toggled_customize = m_IsCustomizing ? PrimaryButton("Customize") : ImGui::Button("Customize");
    if (toggled_customize) {
        m_IsCustomizing = !m_IsCustomizing;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset all")) {
        ResetVisibleControls();
    }

    const RunAction action = m_Controls.GetRunAction();
    const char *run_label = GetRunButtonLabel(action);
    const float button_width = ImGui::CalcTextSize(run_label).x + ImGui::GetStyle().FramePadding.x * 2.0f + 12.0f;
    const float right_edge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    if (right_edge - button_width > ImGui::GetItemRectMax().x) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(right_edge - button_width);
    } else {
        ImGui::SameLine();
    }
    const bool clicked_run = action == RunAction::RUN ? PrimaryButton(run_label, {button_width, 0.0f})
                                                      : ImGui::Button(run_label, {button_width, 0.0f});
    if (clicked_run) {
        m_Controls.PressRun();
    }
}

void EasyControlWindow::DrawCustomizeBar(const EasyControlLayout &layout) {
    bool show_groups = layout.ShowGroups;
    if (ImGui::Checkbox("Show groups", &show_groups)) {
        EasyControlLayout updated = layout;
        updated.ShowGroups = show_groups;
        m_Schematic.SetEasyControl(std::move(updated));
    }
    ImGui::SameLine();
    ImGui::Checkbox("Show hidden", &m_ShowHidden);
    ImGui::SameLine();
    ImGui::TextDisabled("Edit labels, groups, order and visibility.");
}

void EasyControlWindow::DrawGroupSection(const std::string_view title,
                                         const std::vector<EasyControlItem> &items,
                                         const EasyControlLayout &layout,
                                         const std::size_t total_count,
                                         std::size_t &position_offset) {
    if (!title.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("%.*s", static_cast<int>(title.size()), title.data());
        ImGui::Separator();
    }
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float card_width = GetCardWidth(items, layout.Style, m_IsCustomizing);
    const float avail_width = std::max(card_width, ImGui::GetContentRegionAvail().x);
    const std::size_t columns =
        std::max<std::size_t>(1, static_cast<std::size_t>((avail_width + spacing) / (card_width + spacing)));

    for (std::size_t idx = 0; idx < items.size(); ++idx) {
        if (idx % columns != 0) {
            ImGui::SameLine();
        }
        DrawControlCard(items[idx], layout, position_offset + idx, total_count);
    }
    position_offset += items.size();
}

void EasyControlWindow::DrawControlCard(const EasyControlItem &item,
                                        const EasyControlLayout &layout,
                                        const std::size_t position,
                                        const std::size_t total_count) {
    const std::vector<EasyControlItem> single = {item};
    const float card_width = GetCardWidth(single, layout.Style, m_IsCustomizing);
    const std::string child_id = std::format("##ec_card_{}", item.ComponentName);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(CARD_PADDING, CARD_PADDING));
    const ImGuiChildFlags flags = ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY;
    if (ImGui::BeginChild(child_id.c_str(), ImVec2(card_width, 0.0f), flags)) {
        DrawCardHeader(item);
        if (item.ElementIndex < m_Schematic.GetElements().size()) {
            Core::Component &component = m_Schematic.GetElement(item.ElementIndex).GetComponent();
            DrawControlCardBody(component, item, layout, m_Schematic);
        }
        if (m_IsCustomizing) {
            ImGui::Separator();
            DrawCardCustomizeFields(item, layout, position, total_count);
        } else if (m_OnLocate) {
            const float button_width = ImGui::CalcTextSize("Locate").x + ImGui::GetStyle().FramePadding.x * 2.0f;
            const float avail = ImGui::GetContentRegionAvail().x;
            if (button_width < avail) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - button_width) * 0.5f);
            }
            const std::string locate_id = std::format("Locate##ec_loc_{}", item.ComponentName);
            if (ImGui::SmallButton(locate_id.c_str())) {
                m_OnLocate(item.ElementIndex);
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void EasyControlWindow::DrawCardHeader(const EasyControlItem &item) {
    DrawCenteredText(item.DisplayLabel.c_str());
}

void EasyControlWindow::DrawCardCustomizeFields(const EasyControlItem &item,
                                                const EasyControlLayout &layout,
                                                const std::size_t position,
                                                const std::size_t total_count) {
    std::array<char, TEXT_BUFFER_SIZE> label_buffer{};
    CopyToBuffer(item.DisplayLabel == item.ComponentName ? "" : item.DisplayLabel, label_buffer);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::InputTextWithHint("##ec_label", "Label", label_buffer.data(), label_buffer.size())) {
        EasyControlLayout updated = layout;
        EasyControlEntry &entry = EnsureEasyControlEntry(updated, item.ComponentName);
        entry.Label = label_buffer.data();
        m_Schematic.SetEasyControl(std::move(updated));
    }

    std::array<char, TEXT_BUFFER_SIZE> group_buffer{};
    CopyToBuffer(item.Group, group_buffer);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::InputTextWithHint("##ec_group", "Group", group_buffer.data(), group_buffer.size())) {
        EasyControlLayout updated = layout;
        EasyControlEntry &entry = EnsureEasyControlEntry(updated, item.ComponentName);
        entry.Group = group_buffer.data();
        m_Schematic.SetEasyControl(std::move(updated));
    }

    ImGui::BeginDisabled(position == 0);
    if (ImGui::SmallButton("<")) {
        EasyControlLayout updated = layout;
        if (MoveEasyControlEntry(updated, m_Schematic.GetElements(), item.ComponentName, -1)) {
            m_Schematic.SetEasyControl(std::move(updated));
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(position + 1 >= total_count);
    if (ImGui::SmallButton(">")) {
        EasyControlLayout updated = layout;
        if (MoveEasyControlEntry(updated, m_Schematic.GetElements(), item.ComponentName, 1)) {
            m_Schematic.SetEasyControl(std::move(updated));
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::SmallButton(item.IsHidden ? "Show" : "Hide")) {
        EasyControlLayout updated = layout;
        EasyControlEntry &entry = EnsureEasyControlEntry(updated, item.ComponentName);
        entry.IsHidden = !item.IsHidden;
        m_Schematic.SetEasyControl(std::move(updated));
    }
    if (Core::IsPotentiometer(item.Type)) {
        bool is_bipolar = item.IsBipolar;
        if (ImGui::Checkbox("Bipolar", &is_bipolar)) {
            EasyControlLayout updated = layout;
            EasyControlEntry &entry = EnsureEasyControlEntry(updated, item.ComponentName);
            entry.IsBipolar = is_bipolar;
            m_Schematic.SetEasyControl(std::move(updated));
        }
    }
}

} // namespace GUI
