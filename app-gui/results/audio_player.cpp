/**
 * @file    audio_player.cpp
 * @brief   Chunked SDL3 audio stream playback and synchronized playhead scheduling for resampled transient traces.
 */

#include "results/audio_player.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace GUI {

namespace {

constexpr std::size_t MILLISECONDS_PER_SECOND = 1000;

struct SdlFreeDeleter {
    void operator()(void *ptr) const { SDL_free(ptr); }
};

float ClampGain(const float gain) {
    if (!std::isfinite(gain)) {
        return 0.0f;
    }
    return std::max(0.0f, gain);
}

std::size_t ComputeLookaheadFrames(const int sample_rate_hz) {
    return std::max<std::size_t>(1,
                                 static_cast<std::size_t>(sample_rate_hz) * AUDIO_LOOKAHEAD_MS
                                     / MILLISECONDS_PER_SECOND);
}

std::expected<void, std::string>
ValidateStartRequest(const Core::AudioBuffer &buffer, const double start_time, const double end_time) {
    if (buffer.Samples.empty()) {
        return std::unexpected("The audio buffer has no samples to play");
    }
    if (buffer.SampleRateHz <= 0) {
        return std::unexpected("The audio sample rate must be positive");
    }
    if (!std::isfinite(start_time) || !std::isfinite(end_time) || end_time <= start_time) {
        return std::unexpected("The playback time span must have finite endpoints with end > start");
    }
    return {};
}

} // namespace

/**
 * @brief   Destroys the owned SDL audio stream when present.
 * @param[in] stream  Stream handle to destroy, or null when empty.
 */
void AudioStreamDeleter::operator()(SDL_AudioStream *stream) const {
    if (stream != nullptr) {
        SDL_DestroyAudioStream(stream);
    }
}

/**
 * @brief   Replaces the scheduled waveform and resets queue counters to the beginning of the span.
 * @param[in] samples         Mono float32 samples covering `[start_time, end_time]`.
 * @param[in] sample_rate_hz  Uniform sample rate of `samples`, in hertz.
 * @param[in] start_time      Transient timestamp corresponding to sample index 0, in seconds.
 * @param[in] end_time        End timestamp of the played transient span, in seconds.
 * @param[in] loop            True to wrap seamlessly back to sample 0 at the end of the buffer.
 */
void AudioPlaybackSchedule::Reset(std::vector<float> samples,
                                  const int sample_rate_hz,
                                  const double start_time,
                                  const double end_time,
                                  const bool loop) {
    Samples = std::move(samples);
    SampleRateHz = sample_rate_hz;
    StartTime = start_time;
    EndTime = end_time;
    Loop = loop;
    TotalFramesQueued = 0;
    NextFrameIndex = 0;
    EndReached = false;
}

/**
 * @brief   Returns the next contiguous slice of samples needed to top up the stream toward `target_lookahead_frames`.
 * @param[in] queued_frames            Frames currently buffered inside the SDL audio stream.
 * @param[in] target_lookahead_frames  Desired queue depth in frames.
 * @return  A chunk slice (possibly ending at the buffer boundary on wrap-around), or an empty chunk when full or done.
 */
AudioChunk AudioPlaybackSchedule::NextChunk(const std::size_t queued_frames,
                                            const std::size_t target_lookahead_frames) const {
    if (Samples.empty() || queued_frames >= target_lookahead_frames) {
        return {};
    }
    if (!Loop && EndReached) {
        return {};
    }
    const std::size_t index = NextFrameIndex < Samples.size() ? NextFrameIndex : 0;
    const std::size_t needed = target_lookahead_frames - queued_frames;
    const std::size_t available = Samples.size() - index;
    const std::size_t count = std::min(needed, available);
    const bool ends_buffer = (index + count) == Samples.size();
    return {
        .Samples = std::span<const float>(Samples.data() + index, count),
        .ShouldFlush = !Loop && ends_buffer,
    };
}

/**
 * @brief   Advances queue accounting after `frames_queued` samples have been handed to the audio stream.
 * @param[in] frames_queued  Number of frames actually queued from the last NextChunk() call.
 */
void AudioPlaybackSchedule::AdvanceAfterQueue(const std::size_t frames_queued) {
    if (frames_queued == 0 || Samples.empty()) {
        return;
    }
    TotalFramesQueued += frames_queued;
    const std::size_t next = NextFrameIndex + frames_queued;
    if (next >= Samples.size()) {
        if (Loop) {
            NextFrameIndex = next % Samples.size();
            EndReached = false;
        } else {
            NextFrameIndex = Samples.size();
            EndReached = true;
        }
        return;
    }
    NextFrameIndex = next;
}

/**
 * @brief   Updates loop mode live, reopening the wrap position if non-looping had just reached the end while draining.
 * @param[in] loop  True to loop continuously, false to stop after the end of the current pass.
 */
void AudioPlaybackSchedule::SetLoop(const bool loop) {
    Loop = loop;
    if (loop && EndReached && !Samples.empty() && NextFrameIndex >= Samples.size()) {
        NextFrameIndex = 0;
        EndReached = false;
    }
}

/**
 * @brief   Computes how many frames the output device has already consumed from the total queued so far.
 * @param[in] queued_frames  Frames still waiting inside the audio stream.
 * @return  Monotonic count of played frames, clamped to zero if `queued_frames` exceeds `TotalFramesQueued`.
 */
std::size_t AudioPlaybackSchedule::GetPlayedFrames(const std::size_t queued_frames) const {
    return TotalFramesQueued - std::min(TotalFramesQueued, queued_frames);
}

/**
 * @brief   Computes the transient timestamp corresponding to the audio frame currently leaving the speaker.
 * @param[in] queued_frames  Frames still waiting inside the audio stream.
 * @return  Playhead timestamp in `[StartTime, EndTime]`, advancing at 1x real-time acoustic speed.
 */
double AudioPlaybackSchedule::GetCurrentTime(const std::size_t queued_frames) const {
    if (Samples.empty() || SampleRateHz <= 0 || EndTime <= StartTime) {
        return StartTime;
    }
    const std::size_t played = GetPlayedFrames(queued_frames);
    if (Loop) {
        const std::size_t wrapped_frames = played % Samples.size();
        const double wrapped_time = StartTime + static_cast<double>(wrapped_frames) / static_cast<double>(SampleRateHz);
        return std::clamp(wrapped_time, StartTime, EndTime);
    }
    const double elapsed = static_cast<double>(played) / static_cast<double>(SampleRateHz);
    return std::clamp(StartTime + elapsed, StartTime, EndTime);
}

/**
 * @brief   Reports whether a non-looping playback has queued every sample and drained the audio stream.
 * @param[in] queued_frames  Frames still waiting inside the audio stream.
 * @return  True once playback is completely finished.
 */
bool AudioPlaybackSchedule::IsFinished(const std::size_t queued_frames) const {
    return !Loop && EndReached && queued_frames == 0;
}

/**
 * @brief   Releases any active audio stream if Stop() was not already called before destruction.
 */
AudioPlayer::~AudioPlayer() {
    Stop();
}

/**
 * @brief   Reports whether audio playback is available on this system.
 * @return  True before initialization fails or once an audio playback device is available; false after a failed init.
 */
bool AudioPlayer::IsAvailable() const {
    return m_IsAvailable;
}

/**
 * @brief   Returns the human-readable reason audio playback is unavailable, or an empty string when available.
 * @return  Explanation suitable for a disabled control tooltip.
 */
const std::string &AudioPlayer::GetUnavailableReason() const {
    return m_UnavailableReason;
}

/**
 * @brief   Initializes SDL audio lazily if needed, opens the default playback device stream, queues lookahead audio,
 *          and begins playback at 1x real-time speed.
 * @param[in] buffer      Uniformly sampled mono float32 audio buffer to play.
 * @param[in] start_time  Transient start timestamp matching sample 0, in seconds.
 * @param[in] end_time    Transient end timestamp matching the end of `buffer`, in seconds.
 * @param[in] loop        True to loop continuously until Stop() is called.
 * @param[in] gain        Initial linear stream gain (clamped to `>= 0`).
 * @return  Empty on success, or an error message if the input is invalid or the audio device cannot be opened.
 */
std::expected<void, std::string> AudioPlayer::Start(Core::AudioBuffer buffer,
                                                    const double start_time,
                                                    const double end_time,
                                                    const bool loop,
                                                    const float gain) {
    if (const auto valid = ValidateStartRequest(buffer, start_time, end_time); !valid) {
        return std::unexpected(valid.error());
    }
    Stop();
    if (!EnsureInitialized()) {
        return std::unexpected(m_UnavailableReason);
    }

    const SDL_AudioSpec spec{
        .format = SDL_AUDIO_F32,
        .channels = 1,
        .freq = buffer.SampleRateHz,
    };
    m_Stream.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr));
    if (!m_Stream) {
        m_LastError = std::string("Unable to open audio playback device: ") + SDL_GetError();
        return std::unexpected(m_LastError);
    }

    m_Gain = ClampGain(gain);
    if (!SDL_SetAudioStreamGain(m_Stream.get(), m_Gain)) {
        m_LastError = std::string("Unable to set audio playback gain: ") + SDL_GetError();
        Stop();
        return std::unexpected(m_LastError);
    }

    m_TargetLookaheadFrames = ComputeLookaheadFrames(buffer.SampleRateHz);
    m_Schedule.Reset(std::move(buffer.Samples), buffer.SampleRateHz, start_time, end_time, loop);
    m_IsPlaying = true;
    FeedLookahead();
    if (!m_IsPlaying) {
        return std::unexpected(m_LastError);
    }
    if (!SDL_ResumeAudioStreamDevice(m_Stream.get())) {
        m_LastError = std::string("Unable to start audio playback: ") + SDL_GetError();
        Stop();
        return std::unexpected(m_LastError);
    }
    return {};
}

/**
 * @brief   Feeds additional lookahead chunks while playing and stops cleanly once a non-looping buffer drains.
 */
void AudioPlayer::Update() {
    if (!m_IsPlaying || !m_Stream) {
        return;
    }
    FeedLookahead();
    if (m_IsPlaying && m_Schedule.IsFinished(GetQueuedFrames())) {
        Stop();
    }
}

/**
 * @brief   Stops playback and destroys the active SDL audio stream. Safe to call repeatedly or before initialization.
 */
void AudioPlayer::Stop() {
    m_Stream.reset();
    m_IsPlaying = false;
    m_TargetLookaheadFrames = 0;
}

/**
 * @brief   Reports whether an audio stream is actively playing.
 * @return  True between a successful Start() and Stop() or end-of-stream completion.
 */
bool AudioPlayer::IsPlaying() const {
    return m_IsPlaying && m_Stream != nullptr;
}

/**
 * @brief   Returns the synchronized transient playhead timestamp corresponding to the audio currently playing.
 * @return  Current timestamp in `[StartTime, EndTime]`.
 */
double AudioPlayer::GetCurrentTime() const {
    if (!IsPlaying()) {
        return m_Schedule.GetCurrentTime(0);
    }
    return m_Schedule.GetCurrentTime(GetQueuedFrames());
}

/**
 * @brief   Updates loop mode for the active playback without restarting the stream.
 * @param[in] loop  True to loop continuously, false to stop after finishing the current pass.
 */
void AudioPlayer::SetLoop(const bool loop) {
    m_Schedule.SetLoop(loop);
}

/**
 * @brief   Sets the linear output gain live on the active audio stream.
 * @param[in] gain  Linear gain multiplier; negative or non-finite values are clamped to 0.
 */
void AudioPlayer::SetGain(const float gain) {
    m_Gain = ClampGain(gain);
    if (m_Stream) {
        SDL_SetAudioStreamGain(m_Stream.get(), m_Gain);
    }
}

bool AudioPlayer::EnsureInitialized() {
    if (m_InitAttempted) {
        return m_IsAvailable;
    }
    m_InitAttempted = true;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        m_IsAvailable = false;
        m_UnavailableReason = std::string("Audio unavailable: ") + SDL_GetError();
        return false;
    }
    int device_count = 0;
    const std::unique_ptr<SDL_AudioDeviceID[], SdlFreeDeleter> devices(SDL_GetAudioPlaybackDevices(&device_count));
    if (!devices || device_count <= 0) {
        m_IsAvailable = false;
        m_UnavailableReason = "No audio playback device available";
        return false;
    }
    m_IsAvailable = true;
    m_UnavailableReason.clear();
    return true;
}

std::size_t AudioPlayer::GetQueuedFrames() const {
    if (!m_Stream) {
        return 0;
    }
    const int queued_bytes = SDL_GetAudioStreamQueued(m_Stream.get());
    if (queued_bytes <= 0) {
        return 0;
    }
    return static_cast<std::size_t>(queued_bytes) / sizeof(float);
}

void AudioPlayer::FeedLookahead() {
    while (m_IsPlaying && m_Stream) {
        const std::size_t queued_before = GetQueuedFrames();
        const AudioChunk chunk = m_Schedule.NextChunk(queued_before, m_TargetLookaheadFrames);
        if (chunk.Samples.empty()) {
            return;
        }
        const std::size_t byte_count_size = chunk.Samples.size() * sizeof(float);
        if (byte_count_size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            m_LastError = "Audio chunk exceeds SDL stream buffer limit";
            Stop();
            return;
        }
        if (!SDL_PutAudioStreamData(m_Stream.get(), chunk.Samples.data(), static_cast<int>(byte_count_size))) {
            m_LastError = std::string("Unable to queue audio data: ") + SDL_GetError();
            Stop();
            return;
        }
        m_Schedule.AdvanceAfterQueue(chunk.Samples.size());
        if (chunk.ShouldFlush) {
            SDL_FlushAudioStream(m_Stream.get());
            return;
        }
        if (GetQueuedFrames() <= queued_before) {
            return;
        }
    }
}

} // namespace GUI
