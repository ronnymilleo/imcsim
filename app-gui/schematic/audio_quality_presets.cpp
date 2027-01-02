/**
 * @file    audio_quality_presets.cpp
 * @brief   Named starting points for transient audio quality.
 */

#include "schematic/audio_quality_presets.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace GUI {

namespace {

constexpr std::array<AudioQualityPreset, 3> PRESETS{{
    {.Label = "Draft", .TimeStep = 20e-6, .Quality = {}},
    {.Label = "High Quality", .TimeStep = 5e-6, .Quality = {.IsInputBandLimited = true, .IsOutputAntiAliased = true}},
    {.Label = "Reference", .TimeStep = 1.25e-6, .Quality = {.IsInputBandLimited = true, .IsOutputAntiAliased = true}},
}};

// SPICE text entry can round-trip a preset step with a small floating-point difference
constexpr double STEP_RELATIVE_TOLERANCE = 1e-12;

} // namespace

/**
 * @brief   Returns the available presets from coarsest to finest.
 * @return  Stable view of the preset definitions.
 */
std::span<const AudioQualityPreset> GetAudioQualityPresets() {
    return PRESETS;
}

/**
 * @brief   Finds the preset that matches all three current settings.
 * @param[in] settings  Current schematic settings.
 * @return  The matching preset, or null for a custom combination.
 */
const AudioQualityPreset *FindAudioQualityPreset(const SimulationSettings &settings) {
    const auto preset = std::ranges::find_if(PRESETS, [&settings](const AudioQualityPreset &candidate) {
        return std::abs(settings.Transient.TimeStep - candidate.TimeStep)
                <= candidate.TimeStep * STEP_RELATIVE_TOLERANCE
            && settings.AudioQuality == candidate.Quality;
    });
    return preset == PRESETS.end() ? nullptr : &*preset;
}

/**
 * @brief   Applies the preset to transient settings and defaults for audio import and output.
 * @param[in,out] settings  Schematic settings to update.
 * @param[in]     preset    Combination selected by the user.
 */
void ApplyAudioQualityPreset(SimulationSettings &settings, const AudioQualityPreset &preset) {
    settings.Transient.TimeStep = preset.TimeStep;
    settings.AudioQuality = preset.Quality;
}

} // namespace GUI
