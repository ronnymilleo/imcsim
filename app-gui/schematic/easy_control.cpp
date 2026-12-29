/**
 * @file    easy_control.cpp
 * @brief   Data model, auto-discovery and layout editing for the Easy Control panel.
 */

#include "schematic/easy_control.h"

#include <algorithm>
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace GUI {

namespace {

struct StyleName {
    EasyControlStyle Style;
    std::string_view Name;
};

constexpr auto STYLE_NAMES = std::to_array<StyleName>({
    {EasyControlStyle::KNOB, "knob"},
    {EasyControlStyle::VERTICAL_FADER, "vertical_fader"},
    {EasyControlStyle::HORIZONTAL_SLIDER, "horizontal_slider"},
});

std::unordered_map<std::string_view, std::size_t>
CollectInteractiveIndices(const std::span<const std::unique_ptr<UIElement>> elements) {
    std::unordered_map<std::string_view, std::size_t> indices;
    for (std::size_t index = 0; index < elements.size(); ++index) {
        if (!elements[index]) {
            continue;
        }
        const Core::Component &component = elements[index]->GetComponent();
        if (!IsEasyControlComponent(component.GetType())) {
            continue;
        }
        indices.emplace(component.GetName(), index);
    }
    return indices;
}

EasyControlItem MakeItem(const std::size_t index, const Core::Component &component, const EasyControlEntry *entry) {
    const std::string &name = component.GetName();
    EasyControlItem item;
    item.ElementIndex = index;
    item.ComponentName = name;
    item.DisplayLabel = (entry != nullptr && !entry->Label.empty()) ? entry->Label : name;
    if (entry != nullptr) {
        item.Group = entry->Group;
        item.IsHidden = entry->IsHidden;
        item.IsBipolar = entry->IsBipolar;
    }
    item.Type = component.GetType();
    item.Action = GetLiveAction(item.Type);
    return item;
}

} // namespace

/**
 * @brief   Reports whether this layout carries no custom style, flag or entry overrides.
 * @return  True when the layout equals the default Easy Control state and can be omitted from saved files.
 */
bool EasyControlLayout::IsDefault() const {
    return Style == EasyControlStyle::KNOB && ShowGroups && Entries.empty();
}

/**
 * @brief   Reports whether a component type is surfaced by Easy Control auto-discovery.
 * @param[in] type  Component type to inspect.
 * @return  True for parts that support live control (potentiometers, switches, push buttons and logic inputs).
 */
bool IsEasyControlComponent(const Core::ComponentType type) {
    return GetLiveAction(type) != LiveAction::NONE;
}

/**
 * @brief   Resolves the ordered list of Easy Control items for a schematic.
 * @details Entries in the layout come first in their saved order, skipping stale or duplicate component names;
 *          interactive components not listed in the layout follow in schematic order.
 * @param[in] elements        Elements of the active schematic.
 * @param[in] layout          Saved Easy Control presentation preferences and overrides.
 * @param[in] include_hidden  True to keep entries marked hidden (for example while customizing).
 * @return  Resolved items ready for rendering.
 */
std::vector<EasyControlItem> BuildEasyControlItems(const std::span<const std::unique_ptr<UIElement>> elements,
                                                   const EasyControlLayout &layout,
                                                   const bool include_hidden) {
    const std::unordered_map<std::string_view, std::size_t> interactive = CollectInteractiveIndices(elements);
    std::vector<EasyControlItem> items;
    std::unordered_set<std::string_view> seen;

    for (const EasyControlEntry &entry : layout.Entries) {
        const auto found = interactive.find(entry.ComponentName);
        if (found == interactive.end() || !seen.insert(entry.ComponentName).second) {
            continue;
        }
        if (entry.IsHidden && !include_hidden) {
            continue;
        }
        items.push_back(MakeItem(found->second, elements[found->second]->GetComponent(), &entry));
    }

    for (std::size_t index = 0; index < elements.size(); ++index) {
        if (!elements[index]) {
            continue;
        }
        const Core::Component &component = elements[index]->GetComponent();
        if (!IsEasyControlComponent(component.GetType())) {
            continue;
        }
        if (!seen.insert(component.GetName()).second) {
            continue;
        }
        items.push_back(MakeItem(index, component, nullptr));
    }
    return items;
}

/**
 * @brief   Finds the override entry for a component, appending a default entry if none exists yet.
 * @param[in,out] layout          Layout whose entries are inspected or extended.
 * @param[in]     component_name  Name of the target component.
 * @return  Reference to the matching entry inside layout.Entries.
 */
EasyControlEntry &EnsureEasyControlEntry(EasyControlLayout &layout, const std::string_view component_name) {
    for (EasyControlEntry &entry : layout.Entries) {
        if (entry.ComponentName == component_name) {
            return entry;
        }
    }
    layout.Entries.push_back({.ComponentName = std::string(component_name)});
    return layout.Entries.back();
}

/**
 * @brief   Rebuilds layout entries in the resolved order of the schematic, including hidden parts.
 * @details Preserves overrides of existing interactive components, appends unlisted interactive parts in schematic
 *          order, and drops stale or duplicate entries so reordering operates on a complete list.
 * @param[in,out] layout    Layout to normalize in place.
 * @param[in]     elements  Elements of the active schematic.
 */
void SyncEasyControlOrder(EasyControlLayout &layout, const std::span<const std::unique_ptr<UIElement>> elements) {
    const std::unordered_map<std::string_view, std::size_t> interactive = CollectInteractiveIndices(elements);
    std::vector<EasyControlEntry> ordered;
    ordered.reserve(interactive.size());
    std::unordered_set<std::string> seen;

    for (EasyControlEntry &entry : layout.Entries) {
        if (!interactive.contains(entry.ComponentName) || !seen.insert(entry.ComponentName).second) {
            continue;
        }
        ordered.push_back(std::move(entry));
    }

    for (const std::unique_ptr<UIElement> &element : elements) {
        if (!element) {
            continue;
        }
        const Core::Component &component = element->GetComponent();
        if (!IsEasyControlComponent(component.GetType())) {
            continue;
        }
        const std::string &name = component.GetName();
        if (!seen.insert(name).second) {
            continue;
        }
        ordered.push_back({.ComponentName = name});
    }
    layout.Entries = std::move(ordered);
}

/**
 * @brief   Moves a component's entry within the resolved Easy Control order.
 * @param[in,out] layout          Layout whose order is updated.
 * @param[in]     elements        Elements of the active schematic.
 * @param[in]     component_name  Component to move.
 * @param[in]     delta           Signed offset to shift by (for example -1 for earlier or +1 for later).
 * @return  True when the entry changed position; false when missing, delta is zero or already at the boundary.
 */
bool MoveEasyControlEntry(EasyControlLayout &layout,
                          const std::span<const std::unique_ptr<UIElement>> elements,
                          const std::string_view component_name,
                          const int delta) {
    if (delta == 0) {
        return false;
    }
    SyncEasyControlOrder(layout, elements);
    const auto iter = std::ranges::find(layout.Entries, component_name, &EasyControlEntry::ComponentName);
    if (iter == layout.Entries.end()) {
        return false;
    }
    const std::ptrdiff_t size = static_cast<std::ptrdiff_t>(layout.Entries.size());
    const std::ptrdiff_t current = std::distance(layout.Entries.begin(), iter);
    const std::ptrdiff_t target = std::clamp(current + static_cast<std::ptrdiff_t>(delta), std::ptrdiff_t{0}, size - 1);
    if (target == current) {
        return false;
    }
    EasyControlEntry moved = std::move(layout.Entries[static_cast<std::size_t>(current)]);
    layout.Entries.erase(layout.Entries.begin() + current);
    layout.Entries.insert(layout.Entries.begin() + target, std::move(moved));
    return true;
}

/**
 * @brief   Updates any Easy Control entry referencing a renamed component.
 * @param[in,out] layout    Layout to update.
 * @param[in]     old_name  Previous component name.
 * @param[in]     new_name  New component name.
 * @return  True when a matching entry was updated.
 */
bool RenameEasyControlPart(EasyControlLayout &layout,
                           const std::string_view old_name,
                           const std::string_view new_name) {
    if (old_name == new_name) {
        return false;
    }
    bool changed = false;
    for (EasyControlEntry &entry : layout.Entries) {
        if (entry.ComponentName == old_name) {
            entry.ComponentName = std::string(new_name);
            changed = true;
        }
    }
    return changed;
}

/**
 * @brief   Removes stale or duplicate entries that no longer match an interactive element in the schematic.
 * @param[in,out] layout    Layout to clean in place.
 * @param[in]     elements  Elements of the active schematic.
 */
void PruneEasyControlLayout(EasyControlLayout &layout, const std::span<const std::unique_ptr<UIElement>> elements) {
    const std::unordered_map<std::string_view, std::size_t> interactive = CollectInteractiveIndices(elements);
    std::unordered_set<std::string> seen;
    std::erase_if(layout.Entries, [&interactive, &seen](const EasyControlEntry &entry) {
        return !interactive.contains(entry.ComponentName) || !seen.insert(entry.ComponentName).second;
    });
}

/**
 * @brief   Formats a potentiometer presentation style as its JSON key name.
 * @param[in] style  Style enum value.
 * @return  Persistent name such as "knob", "vertical_fader" or "horizontal_slider".
 */
std::string_view FormatEasyControlStyle(const EasyControlStyle style) {
    switch (style) {
    case EasyControlStyle::KNOB:
        return "knob";
    case EasyControlStyle::VERTICAL_FADER:
        return "vertical_fader";
    case EasyControlStyle::HORIZONTAL_SLIDER:
        return "horizontal_slider";
    default:
        return "knob";
    }
}

/**
 * @brief   Parses a JSON style name into an EasyControlStyle enum value.
 * @param[in] text  Raw style string read from disk.
 * @return  Matching style, or no value when text is unrecognized.
 */
std::optional<EasyControlStyle> ParseEasyControlStyle(const std::string_view text) {
    for (const StyleName &entry : STYLE_NAMES) {
        if (entry.Name == text) {
            return entry.Style;
        }
    }
    return std::nullopt;
}

} // namespace GUI
