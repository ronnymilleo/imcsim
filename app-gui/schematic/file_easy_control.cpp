/**
 * @file    file_easy_control.cpp
 * @brief   Writes Easy Control layout settings to JSON and reads them back, warning on invalid entries.
 */

#include "schematic/file_easy_control.h"

#include "nlohmann/json.hpp"
#include "schematic/file_json.h"
#include <format>
#include <optional>
#include <string>
#include <unordered_set>

namespace GUI {

namespace {

void ReadOptionalEntryString(const nlohmann::json &entry,
                             const char *key,
                             const std::size_t index,
                             std::string &target,
                             std::vector<std::string> &warnings) {
    if (!entry.contains(key)) {
        return;
    }
    const std::optional<std::string> value = ReadString(entry, key);
    if (!value) {
        warnings.push_back(std::format("Easy Control entry {} has an invalid {} and was ignored", index + 1, key));
        return;
    }
    target = *value;
}

void ReadOptionalEntryBool(const nlohmann::json &entry,
                           const char *key,
                           const std::size_t index,
                           bool &target,
                           std::vector<std::string> &warnings) {
    if (!entry.contains(key)) {
        return;
    }
    const std::optional<bool> value = ReadBool(entry, key);
    if (!value) {
        warnings.push_back(
            std::format("Easy Control entry {} has an invalid {} and was reset to false", index + 1, key));
        return;
    }
    target = *value;
}

} // namespace

/**
 * @brief   Writes an Easy Control layout as a JSON object.
 * @param[in] layout  Presentation preferences and per-component overrides.
 * @return  Object storing style, show_groups and non-empty entries, omitting default optional fields per entry.
 */
nlohmann::json WriteEasyControl(const EasyControlLayout &layout) {
    nlohmann::json object = {
        {"style", FormatEasyControlStyle(layout.Style)},
        {"show_groups", layout.ShowGroups},
    };
    if (layout.Entries.empty()) {
        return object;
    }
    nlohmann::json entries = nlohmann::json::array();
    for (const EasyControlEntry &entry : layout.Entries) {
        nlohmann::json item = {{"component", entry.ComponentName}};
        if (!entry.Label.empty()) {
            item["label"] = entry.Label;
        }
        if (!entry.Group.empty()) {
            item["group"] = entry.Group;
        }
        if (entry.IsHidden) {
            item["hidden"] = true;
        }
        if (entry.IsBipolar) {
            item["bipolar"] = true;
        }
        entries.push_back(std::move(item));
    }
    object["entries"] = std::move(entries);
    return object;
}

/**
 * @brief   Reads the optional "easy_control" object of a schematic document.
 * @details Missing keys load silently with default settings so older schematics trigger no warnings. Invalid values
 *          fall back to defaults with a warning; malformed or duplicate entries are skipped with a warning.
 * @param[in]     object    Document JSON object that may contain "easy_control".
 * @param[in,out] warnings  Receives one message for each skipped or adjusted setting.
 * @return  Parsed Easy Control layout, or defaults when absent or invalid.
 */
EasyControlLayout ReadEasyControl(const nlohmann::json &object, std::vector<std::string> &warnings) {
    EasyControlLayout layout;
    const auto found = object.find("easy_control");
    if (found == object.end()) {
        return layout;
    }
    if (!found->is_object()) {
        warnings.emplace_back("Easy Control settings are invalid and were reset to defaults");
        return layout;
    }
    if (found->contains("style")) {
        const std::optional<std::string> raw_style = ReadString(*found, "style");
        const std::optional<EasyControlStyle> parsed = raw_style ? ParseEasyControlStyle(*raw_style) : std::nullopt;
        if (!parsed) {
            warnings.emplace_back("Easy Control style is invalid and was reset to knob");
        } else {
            layout.Style = *parsed;
        }
    }
    if (found->contains("show_groups")) {
        const std::optional<bool> show_groups = ReadBool(*found, "show_groups");
        if (!show_groups) {
            warnings.emplace_back("Easy Control show_groups is invalid and was reset to true");
        } else {
            layout.ShowGroups = *show_groups;
        }
    }
    const auto entries = found->find("entries");
    if (entries == found->end()) {
        return layout;
    }
    if (!entries->is_array()) {
        warnings.emplace_back("Easy Control entries are not a list and were skipped");
        return layout;
    }
    std::unordered_set<std::string> seen;
    for (std::size_t index = 0; index < entries->size(); ++index) {
        const nlohmann::json &raw_entry = (*entries)[index];
        if (!raw_entry.is_object()) {
            warnings.push_back(std::format("Easy Control entry {} is invalid and was skipped", index + 1));
            continue;
        }
        const std::optional<std::string> name = ReadString(raw_entry, "component");
        if (!name || name->empty()) {
            warnings.push_back(
                std::format("Easy Control entry {} has no valid component name and was skipped", index + 1));
            continue;
        }
        if (!seen.insert(*name).second) {
            warnings.push_back(
                std::format("Easy Control entry {} repeats component '{}' and was skipped", index + 1, *name));
            continue;
        }
        EasyControlEntry entry{.ComponentName = *name};
        ReadOptionalEntryString(raw_entry, "label", index, entry.Label, warnings);
        ReadOptionalEntryString(raw_entry, "group", index, entry.Group, warnings);
        ReadOptionalEntryBool(raw_entry, "hidden", index, entry.IsHidden, warnings);
        ReadOptionalEntryBool(raw_entry, "bipolar", index, entry.IsBipolar, warnings);
        layout.Entries.push_back(std::move(entry));
    }
    return layout;
}

} // namespace GUI
