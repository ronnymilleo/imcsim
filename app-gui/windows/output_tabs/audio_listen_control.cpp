/**
 * @file    audio_listen_control.cpp
 * @brief   Compact Transient tab audio audition strip for playing resampled traces via SDL3.
 */

#include "windows/output_tabs/audio_listen_control.h"

#include "base/theme.h"
#include "imgui.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace GUI {

namespace {

constexpr int AUDIO_SAMPLE_RATE_HZ = 44'100;
constexpr double AUDIO_TARGET_HEADROOM_DB = -1.0;
constexpr double DECIBELS_PER_AMPLITUDE_DECADE = 20.0;
constexpr float TRACE_COMBO_WIDTH = 8.5f;
constexpr float SPAN_COMBO_WIDTH = 8.0f;
constexpr float VOLUME_SLIDER_WIDTH = 5.0f;
constexpr float PERCENT_SCALE = 100.0f;
constexpr std::array<SDL_DialogFileFilter, 1> IR_WAV_FILTERS = {{{"WAV audio", "wav"}}};

const char *GetSpanLabel(const bool is_whole_run) {
    return is_whole_run ? "Whole run" : "Visible / cursor";
}

double RecoverResampledPeak(const double scale_factor, const double headroom_db) {
    if (!std::isfinite(scale_factor) || scale_factor <= 0.0) {
        return 0.0;
    }
    const double target_peak = std::pow(10.0, headroom_db / DECIBELS_PER_AMPLITUDE_DECADE);
    return target_peak / scale_factor;
}

std::string BuildListenDisabledTooltip(const bool is_available,
                                       const std::string &unavailable_reason,
                                       const bool is_sim_running,
                                       const bool has_traces) {
    if (!is_available) {
        return unavailable_reason.empty() ? "Audio playback is unavailable on this system" : unavailable_reason;
    }
    if (is_sim_running) {
        return "Stop the simulation before listening";
    }
    if (!has_traces) {
        return "Measure a voltage, current, or math channel to listen";
    }
    return {};
}

} // namespace

/**
 * @brief   Advances active audio playback, stops automatically when the transient changes or a run starts, and
 *          synchronizes the shared transient playhead to the audio cursor.
 * @param[in]     is_sim_running          True while a simulation run is executing on the worker thread.
 * @param[in]     transient_version       Version counter incremented whenever a new transient result replaces the old.
 * @param[in]     transient_data_version  Version counter incremented whenever transient samples change or grow.
 * @param[in,out] playback                Shared schematic/plot playhead state updated while audio plays.
 */
void AudioListenControl::Update(const bool is_sim_running,
                                const std::size_t transient_version,
                                const std::size_t transient_data_version,
                                TransientPlayback &playback) {
    if (!m_Player.IsPlaying()) {
        return;
    }
    const AudioStopContext stop_context{
        .IsPlaying = true,
        .IsSimulationRunning = is_sim_running,
        .TransientVersion = transient_version,
        .PlayingTransientVersion = m_PlayingTransientVersion,
        .TransientDataVersion = transient_data_version,
        .PlayingDataVersion = m_PlayingDataVersion,
        .TraceCount = 1,
        .SelectedTrace = 0,
    };
    if (ShouldStopAudio(stop_context)) {
        Stop();
        return;
    }
    m_Player.Update();
    if (m_Player.IsPlaying()) {
        playback.Playing = false;
        playback.Time = m_Player.GetCurrentTime();
    }
}

/**
 * @brief   Draws the single-row audio audition strip beneath the transient playback bar.
 * @param[in]     transient               Full transient result whose raw timestamps and traces are resampled.
 * @param[in]     transient_version       Version counter identifying the active transient result.
 * @param[in]     transient_data_version  Version counter identifying the current data revision.
 * @param[in]     math_traces             Whole-run math channels aligned with `transient.Times`.
 * @param[in]     measured_span           Visible or cursor span reported by the Transient tab.
 * @param[in]     is_sim_running          True while a simulation is running.
 * @param[in,out] schematic               Schematic supplying measurement flags and net labels.
 * @param[in,out] playback                Shared playhead state updated when starting audio playback.
 */
void AudioListenControl::Draw(const Core::Transient &transient,
                              const std::size_t transient_version,
                              const std::size_t transient_data_version,
                              const std::span<const MathTrace> math_traces,
                              const PlotSpan measured_span,
                              const bool is_sim_running,
                              Schematic &schematic,
                              TransientPlayback &playback) {
    const std::vector<WavTraceRef> traces = BuildWavTraceChoices(transient, schematic, math_traces);
    if (!traces.empty()) {
        m_SelectedTrace = std::min(m_SelectedTrace, traces.size() - 1);
    } else if (m_Player.IsPlaying()) {
        Stop();
    }

    const std::string disabled_tooltip = BuildListenDisabledTooltip(m_Player.IsAvailable(),
                                                                    m_Player.GetUnavailableReason(),
                                                                    is_sim_running,
                                                                    !traces.empty());
    const bool is_disabled = !disabled_tooltip.empty();

    bool should_toggle = false;
    DrawListenButton(is_disabled, disabled_tooltip, should_toggle);
    ImGui::SameLine();

    const bool trace_changed = DrawTraceCombo(traces);
    ImGui::SameLine();

    const bool span_changed = DrawSpanCombo();
    ImGui::SameLine();

    DrawPlaybackOptions();
    ImGui::SameLine();
    DrawStatusText();

    DrawAntiAliasCheckbox(schematic);
    const bool is_output_anti_aliased = schematic.GetSimulationSettings().AudioQuality.IsOutputAntiAliased;
    const bool anti_alias_changed = is_output_anti_aliased != m_IsPlayingAntiAliased;
    ImGui::SameLine();
    const bool ir_changed = DrawIrControls(schematic);

    if (should_toggle) {
        if (m_Player.IsPlaying()) {
            Stop();
        } else if (!is_disabled) {
            const PlotSpan span = ResolveWavSpan(transient, measured_span, m_IsWholeRun);
            StartTrace(transient,
                       traces[m_SelectedTrace],
                       is_output_anti_aliased,
                       span,
                       transient_version,
                       transient_data_version,
                       playback);
        }
        return;
    }

    if (m_Player.IsPlaying() && (trace_changed || span_changed || anti_alias_changed || ir_changed) && !is_disabled) {
        const PlotSpan span = ResolveWavSpan(transient, measured_span, m_IsWholeRun);
        StartTrace(transient,
                   traces[m_SelectedTrace],
                   is_output_anti_aliased,
                   span,
                   transient_version,
                   transient_data_version,
                   playback);
    }
}

/**
 * @brief   Stops active audio playback and clears the playing metadata. Safe to call repeatedly or before init.
 */
void AudioListenControl::Stop() {
    m_Player.Stop();
    m_PlayingTransientVersion = 0;
    m_PlayingDataVersion = 0;
}

/**
 * @brief   Reports whether audio playback is currently active.
 * @return  True while the audio stream is playing.
 */
bool AudioListenControl::IsPlaying() const {
    return m_Player.IsPlaying();
}

/**
 * @brief   Returns the session cabinet IR state shared with WAV export (read-only).
 * @return  Const reference to the owned CabinetIrState.
 */
const CabinetIrState &AudioListenControl::GetCabinetIr() const {
    return m_CabinetIr;
}

/**
 * @brief   Returns the session cabinet IR state for direct manipulation.
 * @return  Mutable reference to the owned CabinetIrState.
 */
CabinetIrState &AudioListenControl::GetCabinetIr() {
    return m_CabinetIr;
}

void AudioListenControl::DrawListenButton(const bool is_disabled,
                                          const std::string &disabled_tooltip,
                                          bool &should_toggle) {
    const ImGuiStyle &style = ImGui::GetStyle();
    const float button_width =
        std::max(ImGui::CalcTextSize("Listen").x, ImGui::CalcTextSize("Stop").x) + style.FramePadding.x * 2.0f;
    const bool is_playing = m_Player.IsPlaying();
    ImGui::BeginDisabled(is_disabled && !is_playing);
    if (ImGui::Button(is_playing ? "Stop##audio_listen" : "Listen##audio_listen", ImVec2(button_width, 0.0f))) {
        should_toggle = true;
    }
    ImGui::EndDisabled();
    if (is_disabled && !is_playing) {
        ImGui::SetItemTooltip("%s", disabled_tooltip.c_str());
    } else {
        ImGui::SetItemTooltip("Audition the selected transient trace at 1x real-time speed");
    }
}

bool AudioListenControl::DrawTraceCombo(const std::span<const WavTraceRef> traces) {
    bool changed = false;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * TRACE_COMBO_WIDTH);
    ImGui::BeginDisabled(traces.empty());
    const char *preview = traces.empty() ? "No trace" : traces[m_SelectedTrace].Label.c_str();
    if (ImGui::BeginCombo("##audio_trace", preview)) {
        for (std::size_t index = 0; index < traces.size(); ++index) {
            const bool is_selected = index == m_SelectedTrace;
            if (ImGui::Selectable(traces[index].Label.c_str(), is_selected)) {
                changed = (m_SelectedTrace != index);
                m_SelectedTrace = index;
                m_Error.clear();
            }
            if (is_selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Trace to audition; switching while playing restarts for A/B comparison");
    return changed;
}

bool AudioListenControl::DrawSpanCombo() {
    bool changed = false;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * SPAN_COMBO_WIDTH);
    if (ImGui::BeginCombo("##audio_span", GetSpanLabel(m_IsWholeRun))) {
        for (const bool option : {true, false}) {
            const bool is_selected = (m_IsWholeRun == option);
            if (ImGui::Selectable(GetSpanLabel(option), is_selected)) {
                changed = (m_IsWholeRun != option);
                m_IsWholeRun = option;
                m_Error.clear();
            }
            if (is_selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Play the entire transient run or the current visible / cursor span");
    return changed;
}

void AudioListenControl::DrawPlaybackOptions() {
    if (ImGui::Checkbox("Loop##audio_loop", &m_Loop)) {
        m_Player.SetLoop(m_Loop);
    }
    ImGui::SetItemTooltip("Repeat the selected audio span continuously");
    ImGui::SameLine();

    if (ImGui::Checkbox("Mute##audio_mute", &m_IsMuted)) {
        m_Player.SetGain(ComputeEffectiveAudioGain(m_Volume, m_IsMuted));
    }
    ImGui::SetItemTooltip("Mute audio output without stopping playback");
    ImGui::SameLine();

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * VOLUME_SLIDER_WIDTH);
    float volume_percent = m_Volume * PERCENT_SCALE;
    if (ImGui::SliderFloat("##audio_volume", &volume_percent, 0.0f, PERCENT_SCALE, "%.0f%%")) {
        m_Volume = std::clamp(volume_percent / PERCENT_SCALE, 0.0f, 1.0f);
        m_Player.SetGain(ComputeEffectiveAudioGain(m_Volume, m_IsMuted));
    }
    ImGui::SetItemTooltip("Audio playback volume");
}

void AudioListenControl::DrawStatusText() const {
    if (!m_Error.empty()) {
        ImGui::TextColored(GetErrorTextColor(), "%s", m_Error.c_str());
        return;
    }
    if (!m_LevelSummary.empty()) {
        ImGui::TextDisabled("%s", m_LevelSummary.c_str());
    }
}

void AudioListenControl::DrawAntiAliasCheckbox(Schematic &schematic) {
    bool is_enabled = schematic.GetSimulationSettings().AudioQuality.IsOutputAntiAliased;
    if (ImGui::Checkbox("Anti-alias##audio_anti_alias", &is_enabled)) {
        SimulationSettings settings = schematic.GetSimulationSettings();
        settings.AudioQuality.IsOutputAntiAliased = is_enabled;
        schematic.SetSimulationSettings(settings);
    }
    ImGui::SetItemTooltip("Filter before resampling the trace for playback at 44.1 kHz. "
                          "This is also the starting setting for WAV export.");
}

bool AudioListenControl::DrawIrControls(const Schematic &schematic) {
    bool changed = false;
    if (const auto result = m_IrDialog.TakeResult(); result && *result) {
        if (const auto loaded = m_CabinetIr.LoadFromFile(**result); !loaded) {
            m_IrError = loaded.error();
        } else {
            m_IrError.clear();
            changed = true;
        }
    }

    const bool has_ir = m_CabinetIr.HasIr();
    bool is_enabled = m_CabinetIr.IsEnabled();
    ImGui::BeginDisabled(!has_ir);
    if (ImGui::Checkbox("Cab IR##audio_ir_enable", &is_enabled)) {
        m_CabinetIr.SetEnabled(is_enabled);
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Convolve the auditioned trace with the loaded cabinet/amp impulse response");
    ImGui::SameLine();

    ImGui::BeginDisabled(m_IrDialog.IsPending());
    if (ImGui::Button("Load IR...##audio_ir_load")) {
        const auto &schematic_path = schematic.GetFilePath();
        const std::string location = schematic_path ? schematic_path->parent_path().string() : std::string{};
        m_IrDialog.ShowOpen(IR_WAV_FILTERS, location);
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Load a mono or stereo uncompressed WAV impulse response (up to 2 s)");
    ImGui::SameLine();

    ImGui::BeginDisabled(m_CabinetIr.IsBuiltIn());
    if (ImGui::Button("Default##audio_ir_default")) {
        if (const auto loaded = m_CabinetIr.LoadDefault(); !loaded) {
            m_IrError = loaded.error();
        } else {
            m_IrError.clear();
            changed = true;
        }
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Restore the bundled CC0 4x12 British guitar cabinet impulse response");
    ImGui::SameLine();

    ImGui::BeginDisabled(!has_ir);
    if (ImGui::Button("Clear##audio_ir_clear")) {
        m_CabinetIr.Clear();
        m_IrError.clear();
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Unload the cabinet impulse response and play dry");
    ImGui::SameLine();

    if (!m_IrError.empty()) {
        ImGui::TextColored(GetErrorTextColor(), "%s", m_IrError.c_str());
    } else if (const Core::ImpulseResponse *ir = m_CabinetIr.GetIr(); ir != nullptr) {
        ImGui::TextDisabled("%s", FormatCabinetIrSummary(*ir).c_str());
    } else {
        ImGui::TextDisabled("No IR loaded");
    }
    return changed;
}

void AudioListenControl::StartTrace(const Core::Transient &transient,
                                    const WavTraceRef &trace,
                                    const bool is_output_anti_aliased,
                                    const PlotSpan span,
                                    const std::size_t transient_version,
                                    const std::size_t transient_data_version,
                                    TransientPlayback &playback) {
    const Core::WavExportOptions options = BuildListenOptions(is_output_anti_aliased);
    auto buffer = Core::ResampleTraceToAudio(transient.Times,
                                             *trace.Values,
                                             span.From,
                                             span.To,
                                             options,
                                             m_CabinetIr.GetActiveIr());
    if (!buffer) {
        m_Error = buffer.error();
        Stop();
        return;
    }

    const double peak = RecoverResampledPeak(buffer->ScaleFactor, AUDIO_TARGET_HEADROOM_DB);
    m_LevelSummary = FormatAudioLevelSummary(peak, trace.Unit, AUDIO_TARGET_HEADROOM_DB);
    const float gain = ComputeEffectiveAudioGain(m_Volume, m_IsMuted);
    if (const auto started = m_Player.Start(std::move(*buffer), span.From, span.To, m_Loop, gain); !started) {
        m_Error = started.error();
        Stop();
        return;
    }

    m_Error.clear();
    m_IsPlayingAntiAliased = options.AntiAliasFilter;
    m_PlayingTransientVersion = transient_version;
    m_PlayingDataVersion = transient_data_version;
    playback.Playing = false;
    playback.Time = span.From;
}

/**
 * @brief   Builds the actual resampling options for transient audition.
 * @param[in] is_output_anti_aliased  Whether to filter before resampling.
 * @return  Listen options, with peak normalization and a 44.1 kHz output rate.
 */
Core::WavExportOptions BuildListenOptions(const bool is_output_anti_aliased) {
    return {
        .SampleRateHz = AUDIO_SAMPLE_RATE_HZ,
        .BitDepth = Core::WavBitDepth::FLOAT_32,
        .Interpolation = Core::WavInterpolation::LINEAR,
        .RemoveDcOffset = true,
        .AntiAliasFilter = is_output_anti_aliased,
        .ScalingMode = Core::WavScalingMode::PEAK_NORMALIZE,
        .TargetHeadroomDb = AUDIO_TARGET_HEADROOM_DB,
    };
}

/**
 * @brief   Computes the effective linear gain from a normalized volume slider value and mute flag.
 * @param[in] volume    Volume level in `[0, 1]`.
 * @param[in] is_muted  True to silence output while keeping playback running.
 * @return  Linear gain clamped to `[0, 1]`, or `0` when muted or non-finite.
 */
float ComputeEffectiveAudioGain(const float volume, const bool is_muted) {
    if (is_muted || !std::isfinite(volume)) {
        return 0.0f;
    }
    return std::clamp(volume, 0.0f, 1.0f);
}

/**
 * @brief   Decides whether active audio playback must stop due to a new run or changed transient data.
 * @param[in] context  Current simulation, version, and trace selection state.
 * @return  True when playback is active and any auto-stop condition holds.
 */
bool ShouldStopAudio(const AudioStopContext &context) {
    if (!context.IsPlaying) {
        return false;
    }
    return context.IsSimulationRunning || context.TransientVersion != context.PlayingTransientVersion
        || context.TransientDataVersion != context.PlayingDataVersion || context.TraceCount == 0
        || context.SelectedTrace >= context.TraceCount;
}

/**
 * @brief   Formats the peak magnitude and normalization headroom readout displayed beside the audio controls.
 * @param[in] peak_magnitude  Largest absolute AC magnitude of the trace before scaling.
 * @param[in] unit            Trace unit such as "V" or "A".
 * @param[in] headroom_db     Target normalization peak in dBFS.
 * @return  `"Silent"` when peak is non-positive or non-finite, otherwise text such as `"Peak 1.2V -> -1 dBFS"`.
 */
std::string
FormatAudioLevelSummary(const double peak_magnitude, const std::string_view unit, const double headroom_db) {
    if (!std::isfinite(peak_magnitude) || peak_magnitude <= 0.0) {
        return "Silent";
    }
    return std::format("Peak {}{} -> {:.0f} dBFS", Core::FormatValue(peak_magnitude), unit, headroom_db);
}

} // namespace GUI
