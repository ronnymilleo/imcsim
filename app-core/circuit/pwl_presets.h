/**
 * @file    pwl_presets.h
 * @brief   Generates built-in piecewise linear (PWL) test signal presets for audio and transient workflows.
 */

#ifndef IMCSIM_PWL_PRESETS_H
#define IMCSIM_PWL_PRESETS_H

#include "circuit/components/source.h"
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Core {

/**
 * @enum    PwlPresetKind
 * @brief   Built-in test waveforms available for piecewise linear sources.
 */
enum class PwlPresetKind {
    GUITAR_CHORD,
    GUITAR_NOTE,
    LOG_CHIRP
};

/**
 * @struct  PwlPresetInfo
 * @brief   Metadata describing one built-in PWL test signal preset.
 */
struct PwlPresetInfo {
    PwlPresetKind Kind = PwlPresetKind::GUITAR_CHORD;
    std::string_view Name;
    std::string_view Description;
    double DurationSeconds = 0.0;
};

// Preset catalog and synthesis
std::span<const PwlPresetInfo> GetPwlPresets();
[[nodiscard]] std::expected<std::vector<PWLPoint>, std::string> GeneratePwlPreset(PwlPresetKind kind,
                                                                                  double peak_amplitude);

} // namespace Core

#endif // IMCSIM_PWL_PRESETS_H
