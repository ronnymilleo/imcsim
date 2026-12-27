/**
 * @file    wav_export_tests.cpp
 * @brief   Tests for transient-to-WAV resampling, RIFF/WAVE encoding, round-trip import, and GUI export helpers.
 */

#include "circuit/pwl_import.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "simulation/wav_export.h"
#include "windows/output_tabs/wav_export_control.h"
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <span>
#include <string_view>
#include <vector>

namespace {

using Catch::Approx;

std::uint16_t ReadU16LE(const std::span<const std::byte> data, const std::size_t offset) {
    const auto b0 = std::to_integer<std::uint16_t>(data[offset]);
    const auto b1 = std::to_integer<std::uint16_t>(data[offset + 1]);
    return static_cast<std::uint16_t>(b0 | (b1 << 8U));
}

std::uint32_t ReadU32LE(const std::span<const std::byte> data, const std::size_t offset) {
    const auto b0 = std::to_integer<std::uint32_t>(data[offset]);
    const auto b1 = std::to_integer<std::uint32_t>(data[offset + 1]);
    const auto b2 = std::to_integer<std::uint32_t>(data[offset + 2]);
    const auto b3 = std::to_integer<std::uint32_t>(data[offset + 3]);
    return b0 | (b1 << 8U) | (b2 << 16U) | (b3 << 24U);
}

std::string_view ReadFourCC(const std::span<const std::byte> data, const std::size_t offset) {
    return {reinterpret_cast<const char *>(data.data() + offset), 4};
}

double
MaxAbsError(const std::vector<float> &actual, const double from_time, const int sample_rate_hz, const double freq_hz) {
    double max_error = 0.0;
    for (std::size_t index = 0; index < actual.size(); ++index) {
        const double t = from_time + static_cast<double>(index) / static_cast<double>(sample_rate_hz);
        const double expected = std::sin(2.0 * std::numbers::pi * freq_hz * t);
        max_error = std::max(max_error, std::abs(static_cast<double>(actual[index]) - expected));
    }
    return max_error;
}

double
RmsError(const std::vector<float> &actual, const double from_time, const int sample_rate_hz, const double freq_hz) {
    double sum_sq = 0.0;
    for (std::size_t index = 0; index < actual.size(); ++index) {
        const double t = from_time + static_cast<double>(index) / static_cast<double>(sample_rate_hz);
        const double expected = std::sin(2.0 * std::numbers::pi * freq_hz * t);
        const double diff = static_cast<double>(actual[index]) - expected;
        sum_sq += diff * diff;
    }
    return std::sqrt(sum_sq / static_cast<double>(actual.size()));
}

} // namespace

TEST_CASE("Encoded RIFF/WAVE header matches PCM16 and IEEE float32 specifications", "[wav]") {
    const Core::AudioBuffer buffer{
        .SampleRateHz = 44'100,
        .Samples = {0.0f, 0.5f, -0.5f, 1.0f, -1.0f},
    };

    SECTION("16-bit mono PCM at 44100 Hz") {
        const auto bytes = Core::EncodeWav(buffer, Core::WavBitDepth::PCM_16);
        REQUIRE(bytes.has_value());
        const std::uint32_t expected_data = 5U * 2U;
        REQUIRE(bytes->size() == 44U + expected_data);
        CHECK(ReadFourCC(*bytes, 0) == "RIFF");
        CHECK(ReadU32LE(*bytes, 4) == 36U + expected_data);
        CHECK(ReadFourCC(*bytes, 8) == "WAVE");
        CHECK(ReadFourCC(*bytes, 12) == "fmt ");
        CHECK(ReadU32LE(*bytes, 16) == 16U);
        CHECK(ReadU16LE(*bytes, 20) == 1U);
        CHECK(ReadU16LE(*bytes, 22) == 1U);
        CHECK(ReadU32LE(*bytes, 24) == 44'100U);
        CHECK(ReadU32LE(*bytes, 28) == 44'100U * 2U);
        CHECK(ReadU16LE(*bytes, 32) == 2U);
        CHECK(ReadU16LE(*bytes, 34) == 16U);
        CHECK(ReadFourCC(*bytes, 36) == "data");
        CHECK(ReadU32LE(*bytes, 40) == expected_data);
    }

    SECTION("32-bit mono IEEE float at 48000 Hz") {
        Core::AudioBuffer float_buffer = buffer;
        float_buffer.SampleRateHz = 48'000;
        const auto bytes = Core::EncodeWav(float_buffer, Core::WavBitDepth::FLOAT_32);
        REQUIRE(bytes.has_value());
        const std::uint32_t expected_data = 5U * 4U;
        REQUIRE(bytes->size() == 44U + expected_data);
        CHECK(ReadFourCC(*bytes, 0) == "RIFF");
        CHECK(ReadU32LE(*bytes, 4) == 36U + expected_data);
        CHECK(ReadFourCC(*bytes, 8) == "WAVE");
        CHECK(ReadFourCC(*bytes, 12) == "fmt ");
        CHECK(ReadU32LE(*bytes, 16) == 16U);
        CHECK(ReadU16LE(*bytes, 20) == 3U);
        CHECK(ReadU16LE(*bytes, 22) == 1U);
        CHECK(ReadU32LE(*bytes, 24) == 48'000U);
        CHECK(ReadU32LE(*bytes, 28) == 48'000U * 4U);
        CHECK(ReadU16LE(*bytes, 32) == 4U);
        CHECK(ReadU16LE(*bytes, 34) == 32U);
        CHECK(ReadFourCC(*bytes, 36) == "data");
        CHECK(ReadU32LE(*bytes, 40) == expected_data);
    }
}

TEST_CASE("Cubic PCHIP resampling beats linear interpolation on uniform and non-uniform sine grids", "[wav]") {
    constexpr double FREQ_HZ = 1000.0;
    constexpr double DURATION = 0.01;
    constexpr int SAMPLE_RATE = 44'100;

    const auto make_options = [](const Core::WavInterpolation interpolation) {
        return Core::WavExportOptions{
            .SampleRateHz = SAMPLE_RATE,
            .BitDepth = Core::WavBitDepth::FLOAT_32,
            .Interpolation = interpolation,
            .RemoveDcOffset = false,
            .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
            .FullScaleVoltage = 1.0,
        };
    };

    SECTION("Uniform grid") {
        std::vector<double> times;
        std::vector<double> values;
        constexpr int KNOT_COUNT = 120;
        for (int index = 0; index <= KNOT_COUNT; ++index) {
            const double t = DURATION * static_cast<double>(index) / static_cast<double>(KNOT_COUNT);
            times.push_back(t);
            values.push_back(std::sin(2.0 * std::numbers::pi * FREQ_HZ * t));
        }
        const auto linear =
            Core::ResampleTraceToAudio(times, values, 0.0, DURATION, make_options(Core::WavInterpolation::LINEAR));
        const auto cubic =
            Core::ResampleTraceToAudio(times, values, 0.0, DURATION, make_options(Core::WavInterpolation::CUBIC));
        REQUIRE(linear.has_value());
        REQUIRE(cubic.has_value());
        // Compare RMS error because monotone PCHIP caps flat-bracketed extrema at the neighboring knot values
        CHECK(RmsError(cubic->Samples, 0.0, SAMPLE_RATE, FREQ_HZ)
              < RmsError(linear->Samples, 0.0, SAMPLE_RATE, FREQ_HZ));
        CHECK(MaxAbsError(cubic->Samples, 0.0, SAMPLE_RATE, FREQ_HZ) < 0.05);
    }

    SECTION("Irregular non-uniform grid") {
        std::vector<double> times;
        std::vector<double> values;
        double t = 0.0;
        int step = 0;
        while (t < DURATION) {
            times.push_back(t);
            values.push_back(std::sin(2.0 * std::numbers::pi * FREQ_HZ * t));
            // Alternate short and long step sizes to mimic adaptive transient stepping
            const double dt = (step % 3 == 0) ? 0.00003 : (step % 3 == 1 ? 0.00009 : 0.00005);
            t += dt;
            ++step;
        }
        times.push_back(DURATION);
        values.push_back(std::sin(2.0 * std::numbers::pi * FREQ_HZ * DURATION));

        const auto linear =
            Core::ResampleTraceToAudio(times, values, 0.0, DURATION, make_options(Core::WavInterpolation::LINEAR));
        const auto cubic =
            Core::ResampleTraceToAudio(times, values, 0.0, DURATION, make_options(Core::WavInterpolation::CUBIC));
        REQUIRE(linear.has_value());
        REQUIRE(cubic.has_value());
        CHECK(RmsError(cubic->Samples, 0.0, SAMPLE_RATE, FREQ_HZ)
              < RmsError(linear->Samples, 0.0, SAMPLE_RATE, FREQ_HZ));
        CHECK(MaxAbsError(cubic->Samples, 0.0, SAMPLE_RATE, FREQ_HZ) < 0.05);
    }

    SECTION("Monotone step avoids overshoot") {
        const std::vector<double> times = {0.0, 0.001, 0.002, 0.003, 0.004};
        const std::vector<double> values = {0.0, 0.0, 1.0, 1.0, 1.0};
        const auto cubic =
            Core::ResampleTraceToAudio(times, values, 0.0, 0.004, make_options(Core::WavInterpolation::CUBIC));
        REQUIRE(cubic.has_value());
        for (const float sample : cubic->Samples) {
            CHECK(sample >= 0.0f);
            CHECK(sample <= 1.0f);
        }
    }
}

TEST_CASE("DC offset removal subtracts the signal mean and records it", "[wav]") {
    constexpr int SAMPLE_RATE = 1000;
    std::vector<double> times;
    std::vector<double> values;
    for (int index = 0; index <= 100; ++index) {
        const double t = static_cast<double>(index) / static_cast<double>(SAMPLE_RATE);
        times.push_back(t);
        values.push_back(2.5 + std::sin(2.0 * std::numbers::pi * 100.0 * t));
    }

    const Core::WavExportOptions options{
        .SampleRateHz = SAMPLE_RATE,
        .RemoveDcOffset = true,
        .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
        .FullScaleVoltage = 2.0,
    };
    const auto buffer = Core::ResampleTraceToAudio(times, values, 0.0, 0.1, options);
    REQUIRE(buffer.has_value());
    double sum = 0.0;
    for (const float sample : buffer->Samples) {
        sum += sample;
    }
    CHECK(buffer->DcOffsetRemoved == Approx(2.5).margin(0.02));
    CHECK(sum / static_cast<double>(buffer->Samples.size()) == Approx(0.0).margin(1e-5));
}

TEST_CASE("Peak normalization scales to target headroom and preserves silent traces", "[wav]") {
    const std::vector<double> times = {0.0, 0.001, 0.002, 0.003, 0.004};

    SECTION("Non-zero signal hits requested dBFS headroom") {
        const std::vector<double> values = {0.0, 4.0, 0.0, -4.0, 0.0};
        const Core::WavExportOptions options{
            .SampleRateHz = 1000,
            .RemoveDcOffset = false,
            .ScalingMode = Core::WavScalingMode::PEAK_NORMALIZE,
            .TargetHeadroomDb = -1.0,
        };
        const auto buffer = Core::ResampleTraceToAudio(times, values, 0.0, 0.004, options);
        REQUIRE(buffer.has_value());
        const double expected_peak = std::pow(10.0, -1.0 / 20.0);
        float max_abs = 0.0f;
        for (const float sample : buffer->Samples) {
            max_abs = std::max(max_abs, std::abs(sample));
        }
        CHECK(max_abs == Approx(expected_peak).margin(1e-5));
        CHECK(buffer->ScaleFactor == Approx(expected_peak / 4.0).margin(1e-6));
        CHECK(buffer->ClippedSamples == 0U);
    }

    SECTION("Silent all-zero trace stays zero with zero scale factor") {
        const std::vector<double> zeros = {0.0, 0.0, 0.0, 0.0, 0.0};
        const Core::WavExportOptions options{
            .SampleRateHz = 1000,
            .RemoveDcOffset = true,
            .ScalingMode = Core::WavScalingMode::PEAK_NORMALIZE,
            .TargetHeadroomDb = -1.0,
        };
        const auto buffer = Core::ResampleTraceToAudio(times, zeros, 0.0, 0.004, options);
        REQUIRE(buffer.has_value());
        CHECK(buffer->ScaleFactor == 0.0);
        CHECK(buffer->ClippedSamples == 0U);
        CHECK(std::ranges::all_of(buffer->Samples, [](const float s) { return s == 0.0f; }));
    }
}

TEST_CASE("Fixed full-scale scaling counts clipped samples and clamps output to [-1, 1]", "[wav]") {
    const std::vector<double> times = {0.0, 0.001, 0.002, 0.003, 0.004};
    const std::vector<double> values = {0.5, 1.5, -2.0, 1.0, -1.0};
    const Core::WavExportOptions options{
        .SampleRateHz = 1000,
        .RemoveDcOffset = false,
        .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
        .FullScaleVoltage = 1.0,
    };
    const auto buffer = Core::ResampleTraceToAudio(times, values, 0.0, 0.004, options);
    REQUIRE(buffer.has_value());
    REQUIRE(buffer->Samples.size() == 5U);
    CHECK(buffer->ClippedSamples == 2U);
    CHECK(buffer->Samples[0] == Approx(0.5));
    CHECK(buffer->Samples[1] == Approx(1.0));
    CHECK(buffer->Samples[2] == Approx(-1.0));
    CHECK(buffer->Samples[3] == Approx(1.0));
    CHECK(buffer->Samples[4] == Approx(-1.0));
}

TEST_CASE("Exported PCM16 and float32 WAV files round-trip through ParsePWLWAV", "[wav]") {
    constexpr int SAMPLE_RATE = 48'000;
    constexpr int COUNT = 240;
    std::vector<double> times;
    std::vector<double> values;
    times.reserve(COUNT);
    values.reserve(COUNT);
    for (int index = 0; index < COUNT; ++index) {
        const double t = static_cast<double>(index) / static_cast<double>(SAMPLE_RATE);
        times.push_back(t);
        values.push_back(0.8 * std::sin(2.0 * std::numbers::pi * 1000.0 * t));
    }

    SECTION("PCM16 round-trip") {
        const Core::WavExportOptions options{
            .SampleRateHz = SAMPLE_RATE,
            .BitDepth = Core::WavBitDepth::PCM_16,
            .RemoveDcOffset = false,
            .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
            .FullScaleVoltage = 1.0,
        };
        const auto exported = Core::ExportTraceToWav(times, values, times.front(), times.back(), options);
        REQUIRE(exported.has_value());
        const auto imported = Core::ParsePWLWAV(exported->Bytes, 1.0);
        REQUIRE(imported.has_value());
        REQUIRE(imported->size() == exported->SampleCount);
        for (std::size_t index = 0; index < values.size(); ++index) {
            CHECK((*imported)[index].Time == Approx(times[index]).margin(1e-9));
            CHECK((*imported)[index].Value == Approx(values[index]).margin(1e-4));
        }
    }

    SECTION("FLOAT32 round-trip") {
        const Core::WavExportOptions options{
            .SampleRateHz = SAMPLE_RATE,
            .BitDepth = Core::WavBitDepth::FLOAT_32,
            .RemoveDcOffset = false,
            .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
            .FullScaleVoltage = 1.0,
        };
        const auto exported = Core::ExportTraceToWav(times, values, times.front(), times.back(), options);
        REQUIRE(exported.has_value());
        const auto imported = Core::ParsePWLWAV(exported->Bytes, 1.0);
        REQUIRE(imported.has_value());
        REQUIRE(imported->size() == exported->SampleCount);
        for (std::size_t index = 0; index < values.size(); ++index) {
            CHECK((*imported)[index].Time == Approx(times[index]).margin(1e-9));
            CHECK((*imported)[index].Value == Approx(values[index]).margin(1e-6));
        }
    }
}

TEST_CASE("Duplicate timestamps are collapsed cleanly without dividing by zero", "[wav]") {
    const std::vector<double> times = {0.0, 0.001, 0.001, 0.002, 0.003};
    const std::vector<double> values = {0.0, 0.0, 1.0, 1.0, 0.0};
    const Core::WavExportOptions options{
        .SampleRateHz = 1000,
        .Interpolation = Core::WavInterpolation::CUBIC,
        .RemoveDcOffset = false,
        .ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE,
        .FullScaleVoltage = 1.0,
    };
    const auto buffer = Core::ResampleTraceToAudio(times, values, 0.0, 0.003, options);
    REQUIRE(buffer.has_value());
    REQUIRE(buffer->Samples.size() == 4U);
    for (const float sample : buffer->Samples) {
        CHECK(std::isfinite(sample));
    }
    CHECK(buffer->Samples[1] == Approx(0.5).margin(1e-6));
}

TEST_CASE("WAV export rejects invalid traces, spans, and options", "[wav]") {
    const std::vector<double> times = {0.0, 0.001, 0.002};
    const std::vector<double> values = {0.0, 1.0, 0.0};
    const Core::WavExportOptions defaults{};

    CHECK_FALSE(Core::ResampleTraceToAudio({}, {}, 0.0, 0.001, defaults).has_value());
    const std::vector<double> one_time = {0.0};
    const std::vector<double> one_value = {1.0};
    CHECK_FALSE(Core::ResampleTraceToAudio(one_time, one_value, 0.0, 0.001, defaults).has_value());
    const std::vector<double> two_times = {0.0, 0.001};
    CHECK_FALSE(Core::ResampleTraceToAudio(two_times, one_value, 0.0, 0.001, defaults).has_value());
    const std::vector<double> non_monotonic_times = {0.0, 0.002, 0.001};
    CHECK_FALSE(Core::ResampleTraceToAudio(non_monotonic_times, values, 0.0, 0.002, defaults).has_value());
    const std::vector<double> nan_values = {0.0, std::numeric_limits<double>::quiet_NaN(), 0.0};
    CHECK_FALSE(Core::ResampleTraceToAudio(times, nan_values, 0.0, 0.002, defaults).has_value());
    CHECK_FALSE(Core::ResampleTraceToAudio(times, values, 0.002, 0.001, defaults).has_value());
    CHECK_FALSE(
        Core::ResampleTraceToAudio(times, values, 0.0, std::numeric_limits<double>::infinity(), defaults).has_value());

    Core::WavExportOptions bad_rate = defaults;
    bad_rate.SampleRateHz = 0;
    CHECK_FALSE(Core::ResampleTraceToAudio(times, values, 0.0, 0.002, bad_rate).has_value());

    Core::WavExportOptions bad_headroom = defaults;
    bad_headroom.TargetHeadroomDb = 0.5;
    CHECK_FALSE(Core::ResampleTraceToAudio(times, values, 0.0, 0.002, bad_headroom).has_value());

    Core::WavExportOptions bad_scale = defaults;
    bad_scale.ScalingMode = Core::WavScalingMode::FIXED_FULL_SCALE;
    bad_scale.FullScaleVoltage = 0.0;
    CHECK_FALSE(Core::ResampleTraceToAudio(times, values, 0.0, 0.002, bad_scale).has_value());

    // 300 seconds at 44100 Hz exceeds MAX_WAV_EXPORT_SAMPLES (10,000,000)
    const std::vector<double> long_times = {0.0, 300.0};
    const std::vector<double> long_values = {0.0, 1.0};
    CHECK_FALSE(Core::ResampleTraceToAudio(long_times, long_values, 0.0, 300.0, defaults).has_value());
}

TEST_CASE("WAV trace listing and span resolution cover voltages, currents, and math channels", "[wav]") {
    GUI::Schematic schematic;
    Core::Transient transient;
    transient.Times = {0.0, 0.001, 0.002, 0.003};
    transient.NodeVoltages = {
        {0.0, 0.0, 0.0, 0.0},
        {0.0, 1.0, 0.0, -1.0},
        {0.0, 0.5, 0.5, 0.5},
    };
    transient.Currents = {
        {.Name = "R1", .Values = {0.0, 0.01, 0.0, -0.01}},
        {.Name = "R2", .Values = {0.0, 0.02, 0.0, -0.02}},
    };
    schematic.SetVoltageMeasured(1, true);
    schematic.GetMeasurements().SetCurrentMeasured("R1", true);

    const std::vector<GUI::MathTrace> math = {
        {.Label = "M1", .Values = {0.0, 0.5, -0.5, -1.5}, .Unit = "V"},
    };
    const std::vector<GUI::WavTraceRef> choices = GUI::BuildWavTraceChoices(transient, schematic, math);
    REQUIRE(choices.size() == 3U);
    CHECK(choices[0].Label == "V(1)");
    CHECK(choices[0].Unit == "V");
    CHECK(choices[1].Label == "I(R1)");
    CHECK(choices[1].Unit == "A");
    CHECK(choices[2].Label == "M1");
    CHECK(choices[2].Unit == "V");

    const GUI::PlotSpan whole = GUI::ResolveWavSpan(transient, {.From = 0.001, .To = 0.002}, true);
    CHECK(whole.From == Approx(0.0));
    CHECK(whole.To == Approx(0.003));

    const GUI::PlotSpan clipped = GUI::ResolveWavSpan(transient, {.From = -1.0, .To = 0.002}, false);
    CHECK(clipped.From == Approx(0.0));
    CHECK(clipped.To == Approx(0.002));

    CHECK(GUI::SanitizeWavSuffix("V(out)") == "v-out");
    CHECK(GUI::SanitizeWavSuffix("I(R1)") == "i-r1");
    CHECK(GUI::SanitizeWavSuffix("!!!") == "trace");
}

TEST_CASE("WriteBinaryFile persists exact bytes to disk", "[wav]") {
    const std::filesystem::path temp_path = std::filesystem::temp_directory_path() / "imcsim_wav_binary_test.bin";
    const std::vector<std::byte> expected = {std::byte{0x00}, std::byte{0x52}, std::byte{0x49}, std::byte{0xFF}};
    const auto written = GUI::WriteBinaryFile(temp_path, expected);
    REQUIRE(written.has_value());

    std::ifstream file(temp_path, std::ios::binary | std::ios::ate);
    REQUIRE(file.good());
    const std::streamsize size = file.tellg();
    REQUIRE(size == static_cast<std::streamsize>(expected.size()));
    std::vector<std::byte> actual(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char *>(actual.data()), size);
    CHECK(actual == expected);
    file.close();
    std::filesystem::remove(temp_path);
}
