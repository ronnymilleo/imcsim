/**
 * @file    ir_convolution_tests.cpp
 * @brief   Tests for radix-2 FFT, WAV IR decoding, bundled cabinet IR, sinc resampling, convolution, and WAV pipeline.
 */

#include "circuit/wav_decode.h"
#include "simulation/fft.h"
#include "simulation/impulse_response.h"
#include "simulation/wav_export.h"
#include <algorithm>
#include <array>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

void PushU16LE(std::vector<std::byte> &out, const std::uint16_t value) {
    out.push_back(static_cast<std::byte>(value & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
}

void PushU32LE(std::vector<std::byte> &out, const std::uint32_t value) {
    out.push_back(static_cast<std::byte>(value & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 24U) & 0xFFU));
}

void PushFourCC(std::vector<std::byte> &out, const char (&id)[5]) {
    for (int index = 0; index < 4; ++index) {
        out.push_back(static_cast<std::byte>(id[index]));
    }
}

void PushChunk(std::vector<std::byte> &out, const char (&id)[5], const std::vector<std::byte> &payload) {
    PushFourCC(out, id);
    PushU32LE(out, static_cast<std::uint32_t>(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    if (payload.size() % 2U != 0U) {
        out.push_back(std::byte{0});
    }
}

std::vector<std::byte> BuildWav(const std::uint16_t format_code,
                                const std::uint16_t channels,
                                const std::uint32_t sample_rate,
                                const std::uint16_t bits_per_sample,
                                const std::vector<std::byte> &data_payload) {
    std::vector<std::byte> fmt;
    PushU16LE(fmt, format_code);
    PushU16LE(fmt, channels);
    PushU32LE(fmt, sample_rate);
    const auto block_align = static_cast<std::uint16_t>(channels * (bits_per_sample / 8U));
    PushU32LE(fmt, sample_rate * block_align);
    PushU16LE(fmt, block_align);
    PushU16LE(fmt, bits_per_sample);

    std::vector<std::byte> body;
    PushFourCC(body, "WAVE");
    PushChunk(body, "fmt ", fmt);
    PushChunk(body, "data", data_payload);

    std::vector<std::byte> wav;
    PushFourCC(wav, "RIFF");
    PushU32LE(wav, static_cast<std::uint32_t>(body.size()));
    wav.insert(wav.end(), body.begin(), body.end());
    return wav;
}

std::vector<double> NaiveConvolve(const std::span<const double> signal, const std::span<const double> kernel) {
    std::vector<double> output(signal.size() + kernel.size() - 1, 0.0);
    for (std::size_t i = 0; i < signal.size(); ++i) {
        for (std::size_t j = 0; j < kernel.size(); ++j) {
            output[i + j] += signal[i] * kernel[j];
        }
    }
    return output;
}

double
ComputeToneMagnitudeAt(const std::span<const double> samples, const int sample_rate_hz, const double frequency_hz) {
    // Skip the initial transient so steady-state Goertzel-style projection measures |H(f)| accurately
    const std::size_t start = samples.size() / 4;
    const std::size_t count = samples.size() - start;
    double real = 0.0;
    double imag = 0.0;
    for (std::size_t index = 0; index < count; ++index) {
        const double time = static_cast<double>(start + index) / static_cast<double>(sample_rate_hz);
        const double angle = 2.0 * std::numbers::pi * frequency_hz * time;
        real += samples[start + index] * std::cos(angle);
        imag -= samples[start + index] * std::sin(angle);
    }
    return 2.0 * std::hypot(real, imag) / static_cast<double>(count);
}

/**
 * @class   TempFile
 * @brief   Path in the system temporary folder that removes its file when the scope ends.
 */
class TempFile {
public:
    explicit TempFile(const std::string &filename) : m_Path(std::filesystem::temp_directory_path() / filename) {}

    ~TempFile() {
        std::error_code error;
        std::filesystem::remove(m_Path, error);
    }

    const std::filesystem::path &Path() const { return m_Path; }

private:
    std::filesystem::path m_Path;
};

} // namespace

TEST_CASE("ForwardFft and InverseFft round-trip, satisfy Parseval, and reject invalid sizes", "[ir][audio]") {
    CHECK(Core::NextPowerOfTwo(0) == 1);
    CHECK(Core::NextPowerOfTwo(1) == 1);
    CHECK(Core::NextPowerOfTwo(5) == 8);
    CHECK(Core::NextPowerOfTwo(16) == 16);

    // Invalid empty and non-power-of-two lengths are rejected
    std::vector<std::complex<double>> empty;
    CHECK_FALSE(Core::ForwardFft(empty).has_value());
    CHECK_FALSE(Core::InverseFft(empty).has_value());
    std::vector<std::complex<double>> odd_size(6, {1.0, 0.0});
    CHECK_FALSE(Core::ForwardFft(odd_size).has_value());
    CHECK_FALSE(Core::InverseFft(odd_size).has_value());

    // Length 1 is a valid no-op
    std::vector<std::complex<double>> single = {{3.5, -1.25}};
    REQUIRE(Core::ForwardFft(single).has_value());
    CHECK_THAT(single[0].real(), WithinAbs(3.5, 1e-12));
    CHECK_THAT(single[0].imag(), WithinAbs(-1.25, 1e-12));
    REQUIRE(Core::InverseFft(single).has_value());
    CHECK_THAT(single[0].real(), WithinAbs(3.5, 1e-12));
    CHECK_THAT(single[0].imag(), WithinAbs(-1.25, 1e-12));

    // Coherent sine places energy at its exact bin, obeys Parseval, and round-trips accurately
    constexpr std::size_t COUNT = 256;
    constexpr std::size_t TONE_BIN = 13;
    std::vector<std::complex<double>> original(COUNT);
    double time_energy = 0.0;
    for (std::size_t index = 0; index < COUNT; ++index) {
        const double angle =
            2.0 * std::numbers::pi * static_cast<double>(TONE_BIN * index) / static_cast<double>(COUNT);
        const double sample = 0.75 * std::sin(angle) + 0.25 * std::cos(3.0 * angle);
        original[index] = {sample, 0.0};
        time_energy += sample * sample;
    }

    std::vector<std::complex<double>> transformed = original;
    REQUIRE(Core::ForwardFft(transformed).has_value());
    CHECK_THAT(std::abs(transformed[TONE_BIN]), WithinAbs(0.75 * static_cast<double>(COUNT) * 0.5, 1e-9));
    CHECK_THAT(std::abs(transformed[3 * TONE_BIN]), WithinAbs(0.25 * static_cast<double>(COUNT) * 0.5, 1e-9));

    double freq_energy = 0.0;
    for (const std::complex<double> &bin : transformed) {
        freq_energy += std::norm(bin);
    }
    CHECK_THAT(freq_energy / static_cast<double>(COUNT), WithinAbs(time_energy, 1e-9));

    REQUIRE(Core::InverseFft(transformed).has_value());
    for (std::size_t index = 0; index < COUNT; ++index) {
        CHECK_THAT(transformed[index].real(), WithinAbs(original[index].real(), 1e-10));
        CHECK_THAT(transformed[index].imag(), WithinAbs(0.0, 1e-10));
    }
}

TEST_CASE("ConvolveLinear matches direct time-domain convolution across single and multi-block overlap-add",
          "[ir][audio]") {
    SECTION("Dirac delta is identity and delayed impulse shifts exactly") {
        const std::vector<double> signal = {1.0, -2.5, 0.75, 4.0, -0.5};
        const auto identity = Core::ConvolveLinear(signal, std::array<double, 1>{1.0});
        REQUIRE(identity.has_value());
        REQUIRE(identity->size() == signal.size());
        for (std::size_t index = 0; index < signal.size(); ++index) {
            CHECK_THAT((*identity)[index], WithinAbs(signal[index], 1e-12));
        }

        const auto shifted = Core::ConvolveLinear(signal, std::array<double, 3>{0.0, 0.0, 1.0});
        REQUIRE(shifted.has_value());
        REQUIRE(shifted->size() == signal.size() + 2);
        CHECK_THAT((*shifted)[0], WithinAbs(0.0, 1e-12));
        CHECK_THAT((*shifted)[1], WithinAbs(0.0, 1e-12));
        for (std::size_t index = 0; index < signal.size(); ++index) {
            CHECK_THAT((*shifted)[index + 2], WithinAbs(signal[index], 1e-12));
        }
    }

    SECTION("Short FIR kernels match naive convolution") {
        const std::vector<double> signal = {0.2, -1.0, 0.5, 0.8, -0.3, 1.2, -0.7};
        for (const std::vector<double> &kernel :
             {std::vector<double>{0.5, 0.5}, std::vector<double>{1.0, -0.5, 0.25}}) {
            const auto actual = Core::ConvolveLinear(signal, kernel);
            const std::vector<double> expected = NaiveConvolve(signal, kernel);
            REQUIRE(actual.has_value());
            REQUIRE(actual->size() == expected.size());
            for (std::size_t index = 0; index < expected.size(); ++index) {
                CHECK_THAT((*actual)[index], WithinAbs(expected[index], 1e-10));
            }
        }
    }

    SECTION("Multi-block overlap-add matches naive convolution for large signal and kernel") {
        std::vector<double> signal(5000);
        for (std::size_t index = 0; index < signal.size(); ++index) {
            signal[index] =
                std::sin(0.07 * static_cast<double>(index)) + 0.4 * std::cos(0.31 * static_cast<double>(index));
        }
        std::vector<double> kernel(2100);
        for (std::size_t index = 0; index < kernel.size(); ++index) {
            const double decay = std::exp(-static_cast<double>(index) / 400.0);
            kernel[index] = decay * std::cos(0.19 * static_cast<double>(index));
        }

        const auto actual = Core::ConvolveLinear(signal, kernel);
        const std::vector<double> expected = NaiveConvolve(signal, kernel);
        REQUIRE(actual.has_value());
        REQUIRE(actual->size() == expected.size());
        for (std::size_t index = 0; index < expected.size(); ++index) {
            CHECK_THAT((*actual)[index], WithinAbs(expected[index], 1e-9));
        }
    }

    SECTION("Rejects empty and non-finite inputs") {
        CHECK_FALSE(Core::ConvolveLinear({}, std::array<double, 1>{1.0}).has_value());
        CHECK_FALSE(Core::ConvolveLinear(std::array<double, 1>{1.0}, {}).has_value());
        CHECK_FALSE(Core::ConvolveLinear(std::array<double, 2>{1.0, std::numeric_limits<double>::quiet_NaN()},
                                         std::array<double, 1>{1.0})
                        .has_value());
        CHECK_FALSE(Core::ConvolveLinear(std::array<double, 1>{1.0},
                                         std::array<double, 2>{1.0, std::numeric_limits<double>::infinity()})
                        .has_value());
    }
}

TEST_CASE("ParseImpulseResponseWav and LoadImpulseResponseFile decode valid WAVs and reject invalid IRs",
          "[ir][audio]") {
    SECTION("16-bit PCM mono preserves file-native scale without L2 normalization") {
        std::vector<std::byte> pcm;
        PushU16LE(pcm, static_cast<std::uint16_t>(std::int16_t{16'384}));
        PushU16LE(pcm, static_cast<std::uint16_t>(std::int16_t{-8192}));
        const auto ir = Core::ParseImpulseResponseWav(BuildWav(1, 1, 48'000, 16, pcm), "test.wav");
        REQUIRE(ir.has_value());
        CHECK(ir->Name == "test.wav");
        CHECK(ir->SampleRateHz == 48'000);
        CHECK_FALSE(ir->IsBuiltIn);
        REQUIRE(ir->Samples.size() == 2);
        CHECK_THAT(ir->Samples[0], WithinAbs(0.5, 1e-6));
        CHECK_THAT(ir->Samples[1], WithinAbs(-0.25, 1e-6));
    }

    SECTION("24-bit PCM, 32-bit float, stereo downmix, and 1-sample Dirac WAV") {
        const std::vector<std::byte> pcm24 =
            {std::byte{0x00}, std::byte{0x00}, std::byte{0x40}, std::byte{0x00}, std::byte{0x00}, std::byte{0xC0}};
        const auto ir24 = Core::ParseImpulseResponseWav(BuildWav(1, 1, 44'100, 24, pcm24));
        REQUIRE(ir24.has_value());
        CHECK_THAT(ir24->Samples[0], WithinAbs(0.5, 1e-6));
        CHECK_THAT(ir24->Samples[1], WithinAbs(-0.5, 1e-6));

        std::vector<std::byte> stereo_float;
        PushU32LE(stereo_float, std::bit_cast<std::uint32_t>(0.8f));
        PushU32LE(stereo_float, std::bit_cast<std::uint32_t>(0.2f));
        const auto ir_stereo = Core::ParseImpulseResponseWav(BuildWav(3, 2, 48'000, 32, stereo_float));
        REQUIRE(ir_stereo.has_value());
        REQUIRE(ir_stereo->Samples.size() == 1);
        CHECK_THAT(ir_stereo->Samples[0], WithinAbs(0.5, 1e-6));
    }

    SECTION("Loads from disk using filename as display name") {
        const TempFile file("imcsim_test_ir.wav");
        std::vector<std::byte> data;
        PushU32LE(data, std::bit_cast<std::uint32_t>(1.0f));
        const std::vector<std::byte> wav = BuildWav(3, 1, 48'000, 32, data);
        {
            std::ofstream out(file.Path(), std::ios::binary);
            out.write(reinterpret_cast<const char *>(wav.data()), static_cast<std::streamsize>(wav.size()));
        }
        const auto ir = Core::LoadImpulseResponseFile(file.Path());
        REQUIRE(ir.has_value());
        CHECK(ir->Name == "imcsim_test_ir.wav");
        CHECK(ir->SampleRateHz == 48'000);
        REQUIRE(ir->Samples.size() == 1);
        CHECK_THAT(ir->Samples[0], WithinAbs(1.0, 1e-6));
    }

    SECTION("Rejects malformed, silent, and over-2-second impulse responses") {
        CHECK_FALSE(Core::ParseImpulseResponseWav({}).has_value());

        const std::vector<std::byte> silent_pcm(8, std::byte{0});
        CHECK_FALSE(Core::ParseImpulseResponseWav(BuildWav(1, 1, 48'000, 16, silent_pcm)).has_value());

        // 1001 samples at 500 Hz is 2.002 s, exceeding the 2.0 s limit
        std::vector<std::byte> long_pcm(std::size_t{1001} * 2, std::byte{0});
        long_pcm[0] = std::byte{0x01};
        CHECK_FALSE(Core::ParseImpulseResponseWav(BuildWav(1, 1, 500, 16, long_pcm)).has_value());
    }
}

TEST_CASE("LoadDefaultCabinetIr decodes the bundled CC0 4x12 British cabinet IR", "[ir][audio]") {
    const auto ir = Core::LoadDefaultCabinetIr();
    REQUIRE(ir.has_value());
    CHECK(ir->IsBuiltIn);
    CHECK(ir->Name == Core::DEFAULT_CABINET_IR_NAME);
    CHECK(ir->SampleRateHz == 48'000);
    CHECK(ir->Samples.size() == 9542);

    double peak = 0.0;
    for (const double sample : ir->Samples) {
        CHECK(std::isfinite(sample));
        peak = std::max(peak, std::abs(sample));
    }
    CHECK(peak > 0.01);

    // Real guitar cabinets roll off sharply above 8 kHz compared to the midrange (150 Hz - 2.5 kHz)
    const std::size_t fft_size = Core::NextPowerOfTwo(ir->Samples.size());
    std::vector<std::complex<double>> spectrum(fft_size, {0.0, 0.0});
    for (std::size_t index = 0; index < ir->Samples.size(); ++index) {
        spectrum[index] = ir->Samples[index];
    }
    REQUIRE(Core::ForwardFft(spectrum).has_value());

    const double bin_hz = static_cast<double>(ir->SampleRateHz) / static_cast<double>(fft_size);
    double mid_energy = 0.0;
    std::size_t mid_bins = 0;
    double high_energy = 0.0;
    std::size_t high_bins = 0;
    for (std::size_t bin = 1; bin <= fft_size / 2; ++bin) {
        const double freq = static_cast<double>(bin) * bin_hz;
        const double power = std::norm(spectrum[bin]);
        if (freq >= 150.0 && freq <= 2'500.0) {
            mid_energy += power;
            ++mid_bins;
        } else if (freq >= 8'000.0 && freq <= 20'000.0) {
            high_energy += power;
            ++high_bins;
        }
    }
    REQUIRE(mid_bins > 0);
    REQUIRE(high_bins > 0);
    const double mid_avg = mid_energy / static_cast<double>(mid_bins);
    const double high_avg = high_energy / static_cast<double>(high_bins);
    CHECK(high_avg < mid_avg * 0.1);
}

TEST_CASE("ResampleImpulseResponse preserves length, DC gain, and passband magnitude across sample rates",
          "[ir][audio]") {
    const auto default_ir = Core::LoadDefaultCabinetIr();
    REQUIRE(default_ir.has_value());

    const auto same_rate = Core::ResampleImpulseResponse(*default_ir, 48'000);
    REQUIRE(same_rate.has_value());
    CHECK(*same_rate == *default_ir);

    // Construct a smooth low-pass FIR at 48 kHz and compare 1 kHz gain across 48k -> 44.1k, 96k -> 44.1k, 24k -> 48k
    constexpr int BASE_RATE = 48'000;
    Core::ImpulseResponse synthetic;
    synthetic.Name = "synthetic.wav";
    synthetic.SampleRateHz = BASE_RATE;
    synthetic.IsBuiltIn = true;
    synthetic.Samples.resize(129);
    for (std::size_t index = 0; index < synthetic.Samples.size(); ++index) {
        const double x = static_cast<double>(index) - 64.0;
        const double sinc =
            std::abs(x) < 1e-12 ? 1.0 : std::sin(std::numbers::pi * 0.25 * x) / (std::numbers::pi * 0.25 * x);
        const double hann = 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * static_cast<double>(index) / 128.0));
        synthetic.Samples[index] = 0.25 * sinc * hann;
    }

    double base_dc = 0.0;
    for (const double s : synthetic.Samples) {
        base_dc += s;
    }

    for (const int target_rate : {44'100, 96'000, 24'000}) {
        const auto resampled = Core::ResampleImpulseResponse(synthetic, target_rate);
        REQUIRE(resampled.has_value());
        CHECK(resampled->Name == "synthetic.wav");
        CHECK(resampled->IsBuiltIn);
        CHECK(resampled->SampleRateHz == target_rate);
        const auto expected_len = static_cast<std::size_t>(
            std::llround(static_cast<double>(synthetic.Samples.size()) * target_rate / BASE_RATE));
        CHECK(resampled->Samples.size() == expected_len);

        double resampled_dc = 0.0;
        for (const double s : resampled->Samples) {
            resampled_dc += s;
        }
        CHECK_THAT(resampled_dc, WithinAbs(base_dc, 0.02));
    }

    // Verify 1 kHz tone magnitude matches closely when convolved at 48 kHz vs resampled cabinet IR at 44.1 kHz
    const auto ir_44k = Core::ResampleImpulseResponse(*default_ir, 44'100);
    REQUIRE(ir_44k.has_value());
    CHECK(ir_44k->Samples.size() == static_cast<std::size_t>(std::llround(9542.0 * 44'100.0 / 48'000.0)));

    auto make_sine = [](const int rate, const double seconds, const double freq) {
        const auto count = static_cast<std::size_t>(std::llround(seconds * rate));
        std::vector<double> sig(count);
        for (std::size_t i = 0; i < count; ++i) {
            sig[i] = std::sin(2.0 * std::numbers::pi * freq * static_cast<double>(i) / static_cast<double>(rate));
        }
        return sig;
    };
    const auto out_48k = Core::ConvolveLinear(make_sine(48'000, 0.5, 1000.0), default_ir->Samples);
    const auto out_44k = Core::ConvolveLinear(make_sine(44'100, 0.5, 1000.0), ir_44k->Samples);
    REQUIRE(out_48k.has_value());
    REQUIRE(out_44k.has_value());
    const double mag_48k = ComputeToneMagnitudeAt(std::span(*out_48k).first(24'000), 48'000, 1000.0);
    const double mag_44k = ComputeToneMagnitudeAt(std::span(*out_44k).first(22'050), 44'100, 1000.0);
    CHECK_THAT(mag_44k, WithinAbs(mag_48k, mag_48k * 0.05));
}

TEST_CASE("ResampleTraceToAudio and ExportTraceToWav apply optional cabinet IR cleanly", "[ir][audio][wav]") {
    constexpr int SAMPLE_RATE = 44'100;
    constexpr double DURATION = 0.25;
    const auto trace_points = static_cast<std::size_t>(std::llround(DURATION * SAMPLE_RATE)) + 1;
    std::vector<double> times(trace_points);
    std::vector<double> values(trace_points);
    constexpr double DC_OFFSET = 2.5;
    for (std::size_t index = 0; index < trace_points; ++index) {
        const double t = static_cast<double>(index) / static_cast<double>(SAMPLE_RATE);
        times[index] = t;
        values[index] =
            DC_OFFSET + std::sin(2.0 * std::numbers::pi * 1000.0 * t) + std::sin(2.0 * std::numbers::pi * 10'000.0 * t);
    }

    const Core::WavExportOptions options{
        .SampleRateHz = SAMPLE_RATE,
        .BitDepth = Core::WavBitDepth::FLOAT_32,
        .Interpolation = Core::WavInterpolation::LINEAR,
        .RemoveDcOffset = true,
        .ScalingMode = Core::WavScalingMode::PEAK_NORMALIZE,
        .TargetHeadroomDb = -1.0,
    };

    const auto dry = Core::ResampleTraceToAudio(times, values, 0.0, DURATION, options, nullptr);
    REQUIRE(dry.has_value());

    // 1-sample Dirac delta yields identical output to dry
    const Core::ImpulseResponse dirac{.Name = "dirac", .SampleRateHz = SAMPLE_RATE, .Samples = {1.0}};
    const auto with_dirac = Core::ResampleTraceToAudio(times, values, 0.0, DURATION, options, &dirac);
    REQUIRE(with_dirac.has_value());
    REQUIRE(with_dirac->Samples.size() == dry->Samples.size());
    for (std::size_t index = 0; index < dry->Samples.size(); ++index) {
        CHECK_THAT(with_dirac->Samples[index], WithinAbs(dry->Samples[index], 1e-6));
    }

    // Bundled 4x12 cabinet IR preserves length and DC removal order, peak-normalizes after convolution, and
    // strongly attenuates the 10 kHz component relative to 1 kHz
    const auto cabinet_ir = Core::LoadDefaultCabinetIr();
    REQUIRE(cabinet_ir.has_value());
    const auto wet = Core::ResampleTraceToAudio(times, values, 0.0, DURATION, options, &*cabinet_ir);
    REQUIRE(wet.has_value());
    CHECK(wet->Samples.size() == dry->Samples.size());
    CHECK_THAT(wet->DcOffsetRemoved, WithinAbs(DC_OFFSET, 0.05));

    float wet_peak = 0.0f;
    std::vector<double> dry_double(dry->Samples.begin(), dry->Samples.end());
    std::vector<double> wet_double(wet->Samples.begin(), wet->Samples.end());
    for (const float sample : wet->Samples) {
        wet_peak = std::max(wet_peak, std::abs(sample));
    }
    const double expected_peak = std::pow(10.0, -1.0 / 20.0);
    CHECK_THAT(static_cast<double>(wet_peak), WithinAbs(expected_peak, 1e-4));

    const double dry_ratio = ComputeToneMagnitudeAt(dry_double, SAMPLE_RATE, 10'000.0)
                           / ComputeToneMagnitudeAt(dry_double, SAMPLE_RATE, 1000.0);
    const double wet_ratio = ComputeToneMagnitudeAt(wet_double, SAMPLE_RATE, 10'000.0)
                           / ComputeToneMagnitudeAt(wet_double, SAMPLE_RATE, 1000.0);
    CHECK(wet_ratio < dry_ratio * 0.25);

    const auto exported = Core::ExportTraceToWav(times, values, 0.0, DURATION, options, &*cabinet_ir);
    REQUIRE(exported.has_value());
    CHECK(exported->SampleCount == dry->Samples.size());
    CHECK_THAT(exported->DcOffsetRemoved, WithinAbs(DC_OFFSET, 0.05));
    const auto decoded = Core::DecodeWavBytes(exported->Bytes, Core::MAX_WAV_SAMPLES, 1);
    REQUIRE(decoded.has_value());
    CHECK(decoded->Samples.size() == wet->Samples.size());
}
