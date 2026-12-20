/**
 * @file    audio_playback_tests.cpp
 * @brief   Tests for chunked transient audio scheduling, listen-control helpers, and SDL3 dummy-driver playback.
 */

#include "results/audio_player.h"
#include "results/cabinet_ir_state.h"
#include "windows/output_tabs/audio_listen_control.h"
#include <bit>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <vector>

namespace {

using Catch::Approx;

Core::AudioBuffer MakeSineBuffer(const int sample_rate_hz, const std::size_t frame_count, const double frequency_hz) {
    Core::AudioBuffer buffer;
    buffer.SampleRateHz = sample_rate_hz;
    buffer.Samples.resize(frame_count);
    for (std::size_t index = 0; index < frame_count; ++index) {
        const double time = static_cast<double>(index) / static_cast<double>(sample_rate_hz);
        buffer.Samples[index] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * frequency_hz * time));
    }
    return buffer;
}

} // namespace

TEST_CASE("AudioPlaybackSchedule chunks a non-looping buffer, flushes at end, and tracks 1x playhead time",
          "[audio][results]") {
    GUI::AudioPlaybackSchedule schedule;
    schedule.Reset(std::vector<float>(1000, 0.25f), 1000, 1.0, 2.0, false);

    // First request pulls up to the 400-frame lookahead without flushing
    const GUI::AudioChunk first = schedule.NextChunk(0, 400);
    REQUIRE(first.Samples.size() == 400);
    CHECK_FALSE(first.ShouldFlush);
    schedule.AdvanceAfterQueue(first.Samples.size());
    CHECK(schedule.TotalFramesQueued == 400);
    CHECK(schedule.NextFrameIndex == 400);
    CHECK_FALSE(schedule.EndReached);
    CHECK(schedule.GetPlayedFrames(400) == 0);
    CHECK(schedule.GetCurrentTime(400) == Approx(1.0));

    // When the queue is already full, no more samples are requested
    const GUI::AudioChunk full = schedule.NextChunk(400, 400);
    CHECK(full.Samples.empty());
    CHECK_FALSE(full.ShouldFlush);

    // After 250 frames play out, 250 more frames are requested (frames 400..650)
    const GUI::AudioChunk second = schedule.NextChunk(150, 400);
    REQUIRE(second.Samples.size() == 250);
    CHECK_FALSE(second.ShouldFlush);
    schedule.AdvanceAfterQueue(second.Samples.size());
    CHECK(schedule.GetPlayedFrames(150) == 500);
    CHECK(schedule.GetCurrentTime(150) == Approx(1.5));

    // Requesting past the end stops at frame 1000 and asks to flush the stream
    const GUI::AudioChunk final_chunk = schedule.NextChunk(0, 600);
    REQUIRE(final_chunk.Samples.size() == 350);
    CHECK(final_chunk.ShouldFlush);
    schedule.AdvanceAfterQueue(final_chunk.Samples.size());
    CHECK(schedule.EndReached);
    CHECK_FALSE(schedule.IsFinished(100));
    CHECK(schedule.GetCurrentTime(100) == Approx(1.9));

    // No further chunks are emitted after EndReached, and completion waits for drain
    const GUI::AudioChunk after_end = schedule.NextChunk(0, 400);
    CHECK(after_end.Samples.empty());
    CHECK_FALSE(after_end.ShouldFlush);
    CHECK(schedule.IsFinished(0));
    CHECK(schedule.GetCurrentTime(0) == Approx(2.0));
}

TEST_CASE("AudioPlaybackSchedule wraps seamlessly in loop mode and supports enabling loop while draining",
          "[audio][results]") {
    GUI::AudioPlaybackSchedule schedule;
    schedule.Reset(std::vector<float>(100, 0.5f), 100, 0.5, 1.5, true);

    const GUI::AudioChunk part_a = schedule.NextChunk(0, 150);
    REQUIRE(part_a.Samples.size() == 100);
    CHECK_FALSE(part_a.ShouldFlush);
    schedule.AdvanceAfterQueue(part_a.Samples.size());
    CHECK(schedule.NextFrameIndex == 0);
    CHECK_FALSE(schedule.EndReached);

    const GUI::AudioChunk part_b = schedule.NextChunk(100, 150);
    REQUIRE(part_b.Samples.size() == 50);
    CHECK_FALSE(part_b.ShouldFlush);
    schedule.AdvanceAfterQueue(part_b.Samples.size());
    CHECK(schedule.TotalFramesQueued == 150);
    CHECK(schedule.NextFrameIndex == 50);

    // 125 played frames wraps to frame 25 (0.25 s into the 0.5..1.5 s span)
    CHECK(schedule.GetCurrentTime(25) == Approx(0.75));
    CHECK_FALSE(schedule.IsFinished(0));

    // Turning loop off and finishing the pass reaches EndReached; turning it back on reopens at frame 0
    schedule.SetLoop(false);
    const GUI::AudioChunk tail = schedule.NextChunk(0, 100);
    REQUIRE(tail.Samples.size() == 50);
    CHECK(tail.ShouldFlush);
    schedule.AdvanceAfterQueue(tail.Samples.size());
    CHECK(schedule.EndReached);

    schedule.SetLoop(true);
    CHECK_FALSE(schedule.EndReached);
    CHECK(schedule.NextFrameIndex == 0);
    const GUI::AudioChunk restarted = schedule.NextChunk(0, 40);
    REQUIRE(restarted.Samples.size() == 40);
    CHECK_FALSE(restarted.ShouldFlush);
}

TEST_CASE("AudioPlaybackSchedule handles empty and degenerate inputs safely", "[audio][results]") {
    GUI::AudioPlaybackSchedule schedule;
    schedule.Reset({}, 44'100, 0.0, 1.0, false);
    CHECK(schedule.NextChunk(0, 256).Samples.empty());
    schedule.AdvanceAfterQueue(64);
    CHECK(schedule.TotalFramesQueued == 0);
    CHECK(schedule.GetCurrentTime(10) == Approx(0.0));

    schedule.Reset(std::vector<float>(10, 0.1f), 0, 2.0, 2.0, false);
    CHECK(schedule.GetCurrentTime(0) == Approx(2.0));
}

TEST_CASE("Audio listen-control helpers clamp gain, format peak readouts, and detect auto-stop conditions",
          "[audio][gui]") {
    CHECK(GUI::ComputeEffectiveAudioGain(0.75f, false) == Approx(0.75f));
    CHECK(GUI::ComputeEffectiveAudioGain(0.75f, true) == Approx(0.0f));
    CHECK(GUI::ComputeEffectiveAudioGain(-0.5f, false) == Approx(0.0f));
    CHECK(GUI::ComputeEffectiveAudioGain(1.5f, false) == Approx(1.0f));
    CHECK(GUI::ComputeEffectiveAudioGain(std::numeric_limits<float>::quiet_NaN(), false) == Approx(0.0f));

    CHECK(GUI::FormatAudioLevelSummary(0.0, "V", -1.0) == "Silent");
    CHECK(GUI::FormatAudioLevelSummary(-2.0, "V", -1.0) == "Silent");
    CHECK(GUI::FormatAudioLevelSummary(std::numeric_limits<double>::quiet_NaN(), "V", -1.0) == "Silent");
    CHECK(GUI::FormatAudioLevelSummary(2.5, "V", -1.0) == "Peak 2.5V -> -1 dBFS");

    const GUI::AudioStopContext base{
        .IsPlaying = true,
        .IsSimulationRunning = false,
        .TransientVersion = 3,
        .PlayingTransientVersion = 3,
        .TransientDataVersion = 7,
        .PlayingDataVersion = 7,
        .TraceCount = 2,
        .SelectedTrace = 1,
    };
    CHECK_FALSE(GUI::ShouldStopAudio(base));

    GUI::AudioStopContext stopped = base;
    stopped.IsPlaying = false;
    stopped.IsSimulationRunning = true;
    CHECK_FALSE(GUI::ShouldStopAudio(stopped));

    GUI::AudioStopContext running = base;
    running.IsSimulationRunning = true;
    CHECK(GUI::ShouldStopAudio(running));

    GUI::AudioStopContext new_version = base;
    new_version.TransientVersion = 4;
    CHECK(GUI::ShouldStopAudio(new_version));

    GUI::AudioStopContext new_data = base;
    new_data.TransientDataVersion = 8;
    CHECK(GUI::ShouldStopAudio(new_data));

    GUI::AudioStopContext missing_trace = base;
    missing_trace.TraceCount = 1;
    CHECK(GUI::ShouldStopAudio(missing_trace));
}

TEST_CASE("AudioPlayer plays, updates, restarts, and refuses invalid buffers under SDL dummy audio", "[audio][gui]") {
    GUI::AudioPlayer player;
    player.Stop();
    CHECK_FALSE(player.IsPlaying());

    // Invalid inputs are refused before touching the audio subsystem
    CHECK_FALSE(player.Start({.SampleRateHz = 44'100, .Samples = {}}, 0.0, 1.0, false, 1.0f).has_value());
    CHECK_FALSE(player.Start(MakeSineBuffer(0, 16, 440.0), 0.0, 1.0, false, 1.0f).has_value());
    CHECK_FALSE(player.Start(MakeSineBuffer(44'100, 16, 440.0), 1.0, 1.0, false, 1.0f).has_value());
    CHECK_FALSE(player.Start(MakeSineBuffer(44'100, 16, 440.0), 2.0, 1.0, false, 1.0f).has_value());

    // Under SDL_AUDIO_DRIVER=dummy (configured by ctest and run_test_suite.py), playback opens and drains cleanly
    const auto started = player.Start(MakeSineBuffer(44'100, 44'100, 440.0), 0.5, 1.5, true, 0.5f);
    REQUIRE(started.has_value());
    CHECK(player.IsAvailable());
    CHECK(player.GetUnavailableReason().empty());
    CHECK(player.IsPlaying());

    player.SetGain(0.25f);
    player.SetGain(-1.0f);
    player.SetLoop(false);
    player.Update();
    const double current_time = player.GetCurrentTime();
    CHECK(current_time >= 0.5);
    CHECK(current_time <= 1.5);

    // Restarting with a short buffer replaces the active stream cleanly
    const auto restarted = player.Start(MakeSineBuffer(44'100, 2205, 880.0), 0.0, 0.05, false, 0.8f);
    REQUIRE(restarted.has_value());
    CHECK(player.IsPlaying());
    player.Update();
    CHECK(player.GetCurrentTime() >= 0.0);
    CHECK(player.GetCurrentTime() <= 0.05);

    player.Stop();
    CHECK_FALSE(player.IsPlaying());
    player.Stop();
    CHECK_FALSE(player.IsPlaying());
}

TEST_CASE("CabinetIrState manages default IR, bypass, loading, error preservation, and summary formatting",
          "[audio][ir][gui]") {
    GUI::CabinetIrState state;
    REQUIRE(state.HasIr());
    CHECK(state.IsBuiltIn());
    CHECK_FALSE(state.IsEnabled());
    CHECK(state.GetIr() != nullptr);
    CHECK(state.GetActiveIr() == nullptr);
    CHECK(state.GetDisplayName() == Core::DEFAULT_CABINET_IR_NAME);
    const std::size_t initial_revision = state.GetRevision();

    // Enabling makes the active IR visible; disabling bypasses it
    state.SetEnabled(true);
    CHECK(state.IsEnabled());
    CHECK(state.GetActiveIr() == state.GetIr());
    CHECK(GUI::FormatCabinetIrSummary(*state.GetIr()) == "4x12 British (Greenback SM57) (48 kHz, 199 ms)");

    const Core::ImpulseResponse rate_44k{
        .Name = "cab.wav",
        .SampleRateHz = 44'100,
        .Samples = std::vector<double>(4410, 0.5),
    };
    CHECK(GUI::FormatCabinetIrSummary(rate_44k) == "cab.wav (44.1 kHz, 100 ms)");

    // Loading a non-existent or invalid file preserves the previous IR and enabled state
    const auto missing = state.LoadFromFile(std::filesystem::temp_directory_path() / "does_not_exist_ir_xyz.wav");
    CHECK_FALSE(missing.has_value());
    CHECK(state.IsBuiltIn());
    CHECK(state.IsEnabled());
    CHECK(state.GetRevision() == initial_revision);

    // Loading a valid temporary WAV replaces the IR, enables it, and increments the revision
    const std::filesystem::path temp_path = std::filesystem::temp_directory_path() / "imcsim_cabinet_state_test.wav";
    {
        auto push_u16 = [](std::vector<std::byte> &out, const std::uint16_t v) {
            out.push_back(static_cast<std::byte>(v & 0xFFU));
            out.push_back(static_cast<std::byte>((v >> 8U) & 0xFFU));
        };
        auto push_u32 = [](std::vector<std::byte> &out, const std::uint32_t v) {
            out.push_back(static_cast<std::byte>(v & 0xFFU));
            out.push_back(static_cast<std::byte>((v >> 8U) & 0xFFU));
            out.push_back(static_cast<std::byte>((v >> 16U) & 0xFFU));
            out.push_back(static_cast<std::byte>((v >> 24U) & 0xFFU));
        };
        auto push_cc = [](std::vector<std::byte> &out, const char (&id)[5]) {
            for (int i = 0; i < 4; ++i) {
                out.push_back(static_cast<std::byte>(id[i]));
            }
        };
        std::vector<std::byte> wav;
        push_cc(wav, "RIFF");
        push_u32(wav, 40);
        push_cc(wav, "WAVE");
        push_cc(wav, "fmt ");
        push_u32(wav, 16);
        push_u16(wav, 3);
        push_u16(wav, 1);
        push_u32(wav, 48'000);
        push_u32(wav, 192'000);
        push_u16(wav, 4);
        push_u16(wav, 32);
        push_cc(wav, "data");
        push_u32(wav, 4);
        push_u32(wav, std::bit_cast<std::uint32_t>(1.0f));
        std::ofstream out(temp_path, std::ios::binary);
        out.write(reinterpret_cast<const char *>(wav.data()), static_cast<std::streamsize>(wav.size()));
    }
    const auto loaded = state.LoadFromFile(temp_path);
    std::error_code ec;
    std::filesystem::remove(temp_path, ec);
    REQUIRE(loaded.has_value());
    CHECK(state.HasIr());
    CHECK_FALSE(state.IsBuiltIn());
    CHECK(state.IsEnabled());
    CHECK(state.GetDisplayName() == "imcsim_cabinet_state_test.wav");
    CHECK(state.GetRevision() == initial_revision + 1);

    // Clear unloads and disables; SetEnabled(true) stays false while empty
    state.Clear();
    CHECK_FALSE(state.HasIr());
    CHECK_FALSE(state.IsBuiltIn());
    CHECK_FALSE(state.IsEnabled());
    CHECK(state.GetActiveIr() == nullptr);
    CHECK(state.GetDisplayName().empty());
    const std::size_t cleared_revision = state.GetRevision();
    CHECK(cleared_revision == initial_revision + 2);
    state.SetEnabled(true);
    CHECK_FALSE(state.IsEnabled());

    // LoadDefault restores the bundled cabinet IR and enables it
    const auto restored = state.LoadDefault();
    REQUIRE(restored.has_value());
    CHECK(state.HasIr());
    CHECK(state.IsBuiltIn());
    CHECK(state.IsEnabled());
    CHECK(state.GetRevision() == cleared_revision + 1);
}
