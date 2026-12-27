/**
 * @file    pwl_presets.cpp
 * @brief   Generates built-in piecewise linear (PWL) test signal presets for audio and transient workflows.
 */

#include "circuit/pwl_presets.h"

#include "circuit/wav_decode.h"
#include "sample_files.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>

namespace Core {

namespace {

constexpr double PRESET_SAMPLE_RATE_HZ = 16000.0;
constexpr double GUITAR_CHORD_DURATION_SECONDS = 0.25;
constexpr double GUITAR_NOTE_DURATION_SECONDS = 3.0;
constexpr double LOG_CHIRP_DURATION_SECONDS = 0.20;

constexpr double CHIRP_START_FREQUENCY_HZ = 80.0;
constexpr double CHIRP_STOP_FREQUENCY_HZ = 8000.0;
constexpr double CHIRP_FADE_SECONDS = 0.01;

constexpr double PLUCK_ATTACK_TAU_SECONDS = 0.003;
constexpr double FUNDAMENTAL_DECAY_TAU_SECONDS = 0.14;
constexpr double HARMONIC_DECAY_TAU_SECONDS = 0.08;

struct ChordPartial {
    double FrequencyHz = 0.0;
    double Weight = 1.0;
};

constexpr auto GUITAR_CHORD_NOTES = std::to_array<ChordPartial>({
    {.FrequencyHz = 110.00, .Weight = 1.00}, // A2
    {.FrequencyHz = 164.81, .Weight = 0.85}, // E3
    {.FrequencyHz = 220.00, .Weight = 0.90}, // A3
    {.FrequencyHz = 277.18, .Weight = 0.75}, // C#4
    {.FrequencyHz = 329.63, .Weight = 0.70}, // E4
});

constexpr auto PWL_PRESETS = std::to_array<PwlPresetInfo>({
    {
        .Kind = PwlPresetKind::GUITAR_CHORD,
        .Name = "Guitar chord (A major)",
        .Description = "Short damped multi-note guitar chord (A2-E4 with harmonics, 0.25 s at 16 kHz) for testing "
                       "overdrive and tone stacks.",
        .DurationSeconds = GUITAR_CHORD_DURATION_SECONDS,
    },
    {
        .Kind = PwlPresetKind::GUITAR_NOTE,
        .Name = "Guitar note (A3, 3 s)",
        .Description = "Recorded clean electric guitar note (A3 / 220 Hz, 3.0 s at 44.1 kHz, CC0) for chorus, "
                       "delay, and distortion listening tests.",
        .DurationSeconds = GUITAR_NOTE_DURATION_SECONDS,
    },
    {
        .Kind = PwlPresetKind::LOG_CHIRP,
        .Name = "Log chirp (80 Hz - 8 kHz)",
        .Description =
            "Logarithmic sine sweep from 80 Hz to 8 kHz (0.20 s at 16 kHz) with smooth Hann fade-in and fade-out.",
        .DurationSeconds = LOG_CHIRP_DURATION_SECONDS,
    },
});

double HannFadeEnvelope(const double time, const double duration, const double fade_seconds) {
    if (fade_seconds <= 0.0) {
        return 1.0;
    }
    if (time < fade_seconds) {
        return 0.5 * (1.0 - std::cos(std::numbers::pi * time / fade_seconds));
    }
    const double remaining = duration - time;
    if (remaining < fade_seconds) {
        if (remaining <= 0.0) {
            return 0.0;
        }
        return 0.5 * (1.0 - std::cos(std::numbers::pi * remaining / fade_seconds));
    }
    return 1.0;
}

std::vector<PWLPoint> SampleWaveform(const double duration_seconds, const auto &evaluate) {
    const auto sample_count = static_cast<std::size_t>(std::llround(duration_seconds * PRESET_SAMPLE_RATE_HZ));
    const double sample_period = 1.0 / PRESET_SAMPLE_RATE_HZ;
    std::vector<PWLPoint> points;
    points.reserve(sample_count);
    for (std::size_t index = 0; index < sample_count; ++index) {
        const double time = static_cast<double>(index) * sample_period;
        const double value = index == 0 ? 0.0 : evaluate(time);
        points.push_back({.Time = time, .Value = value});
    }
    return points;
}

std::expected<std::vector<PWLPoint>, std::string> NormalizePeak(std::vector<PWLPoint> points,
                                                                const double peak_amplitude) {
    double max_abs = 0.0;
    for (const PWLPoint &point : points) {
        max_abs = std::max(max_abs, std::abs(point.Value));
    }
    if (max_abs <= 0.0 || !std::isfinite(max_abs)) {
        return std::unexpected("Generated preset waveform has no finite non-zero amplitude");
    }
    const double scale = peak_amplitude / max_abs;
    for (std::size_t index = 0; index < points.size(); ++index) {
        if (index == 0) {
            points[index].Value = 0.0;
            continue;
        }
        points[index].Value = std::clamp(points[index].Value * scale, -peak_amplitude, peak_amplitude);
    }
    return points;
}

std::vector<PWLPoint> GenerateGuitarChord() {
    return SampleWaveform(GUITAR_CHORD_DURATION_SECONDS, [](const double time) {
        const double attack = 1.0 - std::exp(-time / PLUCK_ATTACK_TAU_SECONDS);
        const double fundamental_decay = std::exp(-time / FUNDAMENTAL_DECAY_TAU_SECONDS);
        const double harmonic_decay = std::exp(-time / HARMONIC_DECAY_TAU_SECONDS);
        const double two_pi_t = 2.0 * std::numbers::pi * time;
        double sum = 0.0;
        for (const ChordPartial &note : GUITAR_CHORD_NOTES) {
            const double omega_t = two_pi_t * note.FrequencyHz;
            const double partial = std::sin(omega_t) * fundamental_decay
                                 + (0.45 * std::sin(2.0 * omega_t) + 0.20 * std::sin(3.0 * omega_t)) * harmonic_decay;
            sum += note.Weight * partial;
        }
        return attack * sum;
    });
}

std::vector<PWLPoint> GenerateLogChirp() {
    const double sweep_span = LOG_CHIRP_DURATION_SECONDS - (1.0 / PRESET_SAMPLE_RATE_HZ);
    const double frequency_ratio = CHIRP_STOP_FREQUENCY_HZ / CHIRP_START_FREQUENCY_HZ;
    const double log_ratio = std::log(frequency_ratio);
    const double phase_scale = 2.0 * std::numbers::pi * CHIRP_START_FREQUENCY_HZ * sweep_span / log_ratio;
    return SampleWaveform(LOG_CHIRP_DURATION_SECONDS, [&](const double time) {
        const double phase = phase_scale * (std::pow(frequency_ratio, time / sweep_span) - 1.0);
        const double envelope = HannFadeEnvelope(time, sweep_span, CHIRP_FADE_SECONDS);
        return envelope * std::sin(phase);
    });
}

std::expected<std::vector<PWLPoint>, std::string> GenerateGuitarNote(const double peak_amplitude) {
    const auto decoded = DecodeWavBytes(std::as_bytes(std::span(GUITAR_NOTE_A3_WAV)), MAX_WAV_SAMPLES, 2);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    const double sample_period = 1.0 / static_cast<double>(decoded->SampleRateHz);
    std::vector<PWLPoint> points;
    points.reserve(decoded->Samples.size());
    for (std::size_t index = 0; index < decoded->Samples.size(); ++index) {
        points.push_back({
            .Time = static_cast<double>(index) * sample_period,
            .Value = index == 0 ? 0.0 : decoded->Samples[index],
        });
    }
    return NormalizePeak(std::move(points), peak_amplitude);
}

} // namespace

/**
 * @brief   Lists the built-in PWL test signal presets available to voltage and current sources.
 * @return  Metadata for each preset in UI display order.
 */
std::span<const PwlPresetInfo> GetPwlPresets() {
    return PWL_PRESETS;
}

/**
 * @brief   Synthesizes a built-in PWL test signal scaled to the requested peak amplitude.
 * @param[in] kind            Preset waveform to generate.
 * @param[in] peak_amplitude  Target peak magnitude; must be finite and strictly positive.
 * @return  Increasing PWL points starting at `(0, 0)` within `[-peak_amplitude, peak_amplitude]`, or an error message.
 */
std::expected<std::vector<PWLPoint>, std::string> GeneratePwlPreset(const PwlPresetKind kind,
                                                                    const double peak_amplitude) {
    if (!std::isfinite(peak_amplitude) || peak_amplitude <= 0.0) {
        return std::unexpected("The preset peak amplitude must be positive");
    }

    std::vector<PWLPoint> raw;
    switch (kind) {
    case PwlPresetKind::GUITAR_CHORD:
        raw = GenerateGuitarChord();
        break;
    case PwlPresetKind::GUITAR_NOTE:
        return GenerateGuitarNote(peak_amplitude);
    case PwlPresetKind::LOG_CHIRP:
        raw = GenerateLogChirp();
        break;
    default:
        return std::unexpected("Unknown PWL preset");
    }
    return NormalizePeak(std::move(raw), peak_amplitude);
}

} // namespace Core
