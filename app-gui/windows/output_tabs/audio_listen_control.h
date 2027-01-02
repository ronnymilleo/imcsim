/**
 * @file    audio_listen_control.h
 * @brief   Compact Transient tab audio audition strip for playing resampled traces via SDL3.
 */

#ifndef IMCSIM_AUDIO_LISTEN_CONTROL_H
#define IMCSIM_AUDIO_LISTEN_CONTROL_H

#include "base/file_dialog.h"
#include "plots/math_channels.h"
#include "plots/plot_types.h"
#include "results/audio_player.h"
#include "results/cabinet_ir_state.h"
#include "results/playback.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include "windows/output_tabs/wav_export_control.h"
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace GUI {

/**
 * @struct  AudioStopContext
 * @brief   Simulation and selection state checked each frame to decide whether active audio should stop cleanly.
 */
struct AudioStopContext {
    bool IsPlaying = false;
    bool IsSimulationRunning = false;
    std::size_t TransientVersion = 0;
    std::size_t PlayingTransientVersion = 0;
    std::size_t TransientDataVersion = 0;
    std::size_t PlayingDataVersion = 0;
    std::size_t TraceCount = 0;
    std::size_t SelectedTrace = 0;
};

/**
 * @class   AudioListenControl
 * @brief   Draws the Transient tab audio audition strip and keeps SDL3 playback synchronized with the plot playhead.
 * @details Reuses BuildWavTraceChoices(), ResolveWavSpan(), and Core::ResampleTraceToAudio() so listening matches the
 *          WAV export pipeline (44.1 kHz, DC-offset removed, peak-normalized to -1.0 dBFS). Switching traces while
 *          listening restarts immediately for quick A/B comparison.
 */
class AudioListenControl {
public:
    // Playback lifecycle
    void Update(bool is_sim_running,
                std::size_t transient_version,
                std::size_t transient_data_version,
                TransientPlayback &playback);
    void Draw(const Core::Transient &transient,
              std::size_t transient_version,
              std::size_t transient_data_version,
              std::span<const MathTrace> math_traces,
              PlotSpan measured_span,
              bool is_sim_running,
              Schematic &schematic,
              TransientPlayback &playback);
    void Stop();
    bool IsPlaying() const;

    // Cabinet IR
    const CabinetIrState &GetCabinetIr() const;
    CabinetIrState &GetCabinetIr();

private:
    AudioPlayer m_Player;
    CabinetIrState m_CabinetIr;
    FileDialog m_IrDialog;
    std::string m_IrError;
    std::size_t m_SelectedTrace = 0;
    bool m_IsWholeRun = true;
    bool m_IsPlayingAntiAliased = false;
    bool m_Loop = false;
    bool m_IsMuted = false;
    float m_Volume = 0.8f;
    std::size_t m_PlayingTransientVersion = 0;
    std::size_t m_PlayingDataVersion = 0;
    std::string m_Error;
    std::string m_LevelSummary;

    void DrawListenButton(bool is_disabled, const std::string &disabled_tooltip, bool &should_toggle);
    bool DrawTraceCombo(std::span<const WavTraceRef> traces);
    bool DrawSpanCombo();
    void DrawPlaybackOptions();
    void DrawStatusText() const;
    void DrawAntiAliasCheckbox(Schematic &schematic);
    bool DrawIrControls(const Schematic &schematic);
    void StartTrace(const Core::Transient &transient,
                    const WavTraceRef &trace,
                    bool is_output_anti_aliased,
                    PlotSpan span,
                    std::size_t transient_version,
                    std::size_t transient_data_version,
                    TransientPlayback &playback);
};

// Pure helpers
Core::WavExportOptions BuildListenOptions(bool is_output_anti_aliased);
float ComputeEffectiveAudioGain(float volume, bool is_muted);
bool ShouldStopAudio(const AudioStopContext &context);
std::string FormatAudioLevelSummary(double peak_magnitude, std::string_view unit, double headroom_db);

} // namespace GUI

#endif // IMCSIM_AUDIO_LISTEN_CONTROL_H
