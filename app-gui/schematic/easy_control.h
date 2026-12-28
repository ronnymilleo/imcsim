/**
 * @file    easy_control.h
 * @brief   Data model, auto-discovery and layout editing for the Easy Control panel.
 */

#ifndef IMCSIM_EASY_CONTROL_H
#define IMCSIM_EASY_CONTROL_H

#include "circuit/components/component.h"
#include "schematic/live_input.h"
#include "ui_elements/ui_element.h"
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @enum    EasyControlStyle
 * @brief   Visual presentation used for potentiometers inside the Easy Control panel.
 */
enum class EasyControlStyle {
    KNOB,
    VERTICAL_FADER,
    HORIZONTAL_SLIDER
};

/**
 * @struct  EasyControlEntry
 * @brief   Saved per-component display override and order entry in the Easy Control panel.
 */
struct EasyControlEntry {
    std::string ComponentName;
    std::string Label;      ///< Friendly display label; falls back to ComponentName when empty.
    std::string Group;      ///< Optional section heading; empty keeps the control ungrouped.
    bool IsHidden = false;  ///< Hidden controls (such as internal trimpots) are omitted unless shown in Customize.
    bool IsBipolar = false; ///< Draws a center-zero indicator, useful for cut/boost EQ bands.

    /**
     * @brief   Checks whether two EasyControlEntry instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const EasyControlEntry &) const = default;
};

/**
 * @struct  EasyControlLayout
 * @brief   Document-level presentation preferences and component overrides for Easy Control.
 */
struct EasyControlLayout {
    EasyControlStyle Style = EasyControlStyle::KNOB;
    bool ShowGroups = true;
    /// Explicit order and per-component overrides; unlisted interactive parts follow in schematic order.
    std::vector<EasyControlEntry> Entries;

    bool IsDefault() const;
    /**
     * @brief   Checks whether two EasyControlLayout instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const EasyControlLayout &) const = default;
};

/**
 * @struct  EasyControlItem
 * @brief   A live-controllable schematic component resolved with its Easy Control display settings.
 */
struct EasyControlItem {
    std::size_t ElementIndex = 0;
    std::string ComponentName;
    std::string DisplayLabel;
    std::string Group;
    bool IsHidden = false;
    bool IsBipolar = false;
    LiveAction Action = LiveAction::NONE;
    Core::ComponentType Type = Core::ComponentType::RESISTOR;

    /**
     * @brief   Checks whether two EasyControlItem instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const EasyControlItem &) const = default;
};

// Discovery
bool IsEasyControlComponent(Core::ComponentType type);
std::vector<EasyControlItem> BuildEasyControlItems(std::span<const std::unique_ptr<UIElement>> elements,
                                                   const EasyControlLayout &layout,
                                                   bool include_hidden = false);

// Editing
EasyControlEntry &EnsureEasyControlEntry(EasyControlLayout &layout, std::string_view component_name);
void SyncEasyControlOrder(EasyControlLayout &layout, std::span<const std::unique_ptr<UIElement>> elements);
bool MoveEasyControlEntry(EasyControlLayout &layout,
                          std::span<const std::unique_ptr<UIElement>> elements,
                          std::string_view component_name,
                          int delta);
bool RenameEasyControlPart(EasyControlLayout &layout, std::string_view old_name, std::string_view new_name);
void PruneEasyControlLayout(EasyControlLayout &layout, std::span<const std::unique_ptr<UIElement>> elements);

// Style names
std::string_view FormatEasyControlStyle(EasyControlStyle style);
[[nodiscard]] std::optional<EasyControlStyle> ParseEasyControlStyle(std::string_view text);

} // namespace GUI

#endif // IMCSIM_EASY_CONTROL_H
