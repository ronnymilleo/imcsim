/**
 * @file    value_field.h
 * @brief   Text input for a value typed with SPICE suffixes, such as "4.7k" or "10m".
 */

#ifndef IMCSIM_VALUE_FIELD_H
#define IMCSIM_VALUE_FIELD_H

#include "spice/standard_values.h"
#include <array>
#include <functional>
#include <optional>
#include <string>

namespace GUI {

/**
 * @struct  OptionalValueEdit
 * @brief   Outcome of editing a field that may be left empty, such as an initial condition.
 * @details An empty field means the value is not set; editing the field to empty clears it.
 */
struct OptionalValueEdit {
    std::optional<double> Value; ///< New value; empty when the field was cleared.
    bool Changed = false;        ///< Whether the user edited the field this frame.
};

/**
 * @class   ValueField
 * @brief   Keeps the text being typed for one value and reports the value once the text is valid.
 * @details Values are applied as soon as they are valid instead of when the field loses focus, because a click
 *          elsewhere may change what the field edits before a deferred edit was applied. With a standard series the
 *          value is the nearest one of the series, and the field steps through the series.
 */
class ValueField {
public:
    void Load(double value);
    void LoadOptional(const std::optional<double> &value);
    void StartTyping(char first);
    std::optional<double> Draw(const char *label,
                               const std::string &unit,
                               const std::function<bool(double)> &is_valid,
                               Core::ValueSeries series = Core::ValueSeries::FREE);
    OptionalValueEdit
    DrawOptional(const char *label, const std::string &unit, const std::function<bool(double)> &is_valid);

private:
    std::optional<char> FocusInput();
    bool DrawInput();
    std::optional<double>
    ApplyStep(const std::string &unit, const std::function<bool(double)> &is_valid, Core::ValueSeries series, int step);

    std::array<char, 32> m_Text{};
    bool m_Invalid = false;
    std::optional<char> m_TypingStart; ///< A character typed elsewhere that the next Draw() focuses the input with.
    /// Whether the cursor still has to move after the typed character once the input is active.
    bool m_CursorToEnd = false;
    bool m_RefocusInput = false; ///< Whether the next Draw() focuses the input again, after a step rewrote its text.
};

void DrawFieldLabel(const char *label);

// Validity
bool AnyValue(double value);
bool IsNonZero(double value);
bool IsPositive(double value);

} // namespace GUI

#endif // IMCSIM_VALUE_FIELD_H
