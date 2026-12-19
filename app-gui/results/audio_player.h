/**
 * @file    audio_player.h
 * @brief   Chunked SDL3 audio stream playback and synchronized playhead scheduling for resampled transient traces.
 */

#ifndef IMCSIM_AUDIO_PLAYER_H
#define IMCSIM_AUDIO_PLAYER_H

#include "simulation/wav_export.h"
#include <cstddef>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

struct SDL_AudioStream;

namespace GUI {

/// Target audio queue depth ahead of the playback cursor, in milliseconds.
inline constexpr std::size_t AUDIO_LOOKAHEAD_MS = 200;

/**
 * @struct  AudioStreamDeleter
 * @brief   Releases an owned SDL audio stream through SDL_DestroyAudioStream().
 */
struct AudioStreamDeleter {
    void operator()(SDL_AudioStream *stream) const;
};

/**
 * @struct  AudioChunk
 * @brief   Contiguous slice of float32 mono samples to queue into the audio stream next.
 */
struct AudioChunk {
    std::span<const float> Samples;
    bool ShouldFlush = false; ///< True when this chunk ends a non-looping playback and the stream should be flushed.
};

/**
 * @struct  AudioPlaybackSchedule
 * @brief   Pure, deterministic frame scheduler and playhead calculator for mono float32 transient playback.
 * @details Tracks how many frames have been queued to the audio stream so the playhead advances strictly at 1x
 *          real-time speed from the frames already consumed by the output device.
 */
struct AudioPlaybackSchedule {
    std::vector<float> Samples;
    int SampleRateHz = 44'100;
    double StartTime = 0.0;
    double EndTime = 0.0;
    bool Loop = false;
    std::size_t TotalFramesQueued = 0;
    std::size_t NextFrameIndex = 0;
    bool EndReached = false; ///< True once the final sample of a non-looping playback has been queued.

    void Reset(std::vector<float> samples, int sample_rate_hz, double start_time, double end_time, bool loop);
    AudioChunk NextChunk(std::size_t queued_frames, std::size_t target_lookahead_frames) const;
    void AdvanceAfterQueue(std::size_t frames_queued);
    void SetLoop(bool loop);
    std::size_t GetPlayedFrames(std::size_t queued_frames) const;
    double GetCurrentTime(std::size_t queued_frames) const;
    bool IsFinished(std::size_t queued_frames) const;
};

/**
 * @class   AudioPlayer
 * @brief   RAII wrapper around an SDL3 playback audio stream with lazy subsystem initialization and graceful fallback.
 * @details Audio initialization is deferred until the first Start() call so launching the application or running
 *          unrelated tests never touches sound hardware. Call Stop() before SDL_Quit() so no stream outlives SDL.
 */
class AudioPlayer {
public:
    AudioPlayer() = default;
    ~AudioPlayer();
    AudioPlayer(const AudioPlayer &) = delete;
    AudioPlayer &operator=(const AudioPlayer &) = delete;

    // Availability
    bool IsAvailable() const;
    const std::string &GetUnavailableReason() const;

    // Playback
    [[nodiscard]] std::expected<void, std::string>
    Start(Core::AudioBuffer buffer, double start_time, double end_time, bool loop, float gain);
    void Update();
    void Stop();
    bool IsPlaying() const;
    double GetCurrentTime() const;
    void SetLoop(bool loop);
    void SetGain(float gain);

private:
    std::unique_ptr<SDL_AudioStream, AudioStreamDeleter> m_Stream;
    AudioPlaybackSchedule m_Schedule;
    std::size_t m_TargetLookaheadFrames = 0;
    float m_Gain = 1.0f;
    bool m_InitAttempted = false;
    bool m_IsAvailable = true;
    bool m_IsPlaying = false;
    std::string m_UnavailableReason;
    std::string m_LastError;

    bool EnsureInitialized();
    std::size_t GetQueuedFrames() const;
    void FeedLookahead();
};

} // namespace GUI

#endif // IMCSIM_AUDIO_PLAYER_H
