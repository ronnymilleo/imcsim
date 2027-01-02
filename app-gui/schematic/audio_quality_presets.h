/**
 * @file    audio_quality_presets.h
 * @brief   Named starting points for transient audio quality.
 */

#ifndef IMCSIM_AUDIO_QUALITY_PRESETS_H
#define IMCSIM_AUDIO_QUALITY_PRESETS_H

#include "schematic/simulation_settings.h"
#include <span>

namespace GUI {

/**
 * @struct  AudioQualityPreset
 * @brief   A named combination of maximum solver step, WAV reconstruction and output filtering.
 */
struct AudioQualityPreset {
    const char *Label;
    double TimeStep;
    AudioQualitySettings Quality;
};

std::span<const AudioQualityPreset> GetAudioQualityPresets();
const AudioQualityPreset *FindAudioQualityPreset(const SimulationSettings &settings);
void ApplyAudioQualityPreset(SimulationSettings &settings, const AudioQualityPreset &preset);

} // namespace GUI

#endif // IMCSIM_AUDIO_QUALITY_PRESETS_H
