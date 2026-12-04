/**
 * @file    hb_multi_tone_tests.cpp
 * @brief   Tests for two-tone harmonic balance: single-tone parity, closed-form cubic IM3, diode mixer vs transient
 *          FFT, truncation-order convergence, pulsed LO isolation, and negative-frequency Hermitian stamps.
 */

#include "analyses/hb/hb_test_printers.h"
#include "linear/fft.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <nodalys/nodalys.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

std::optional<std::size_t> FindProductIndex(const Nodalys::HarmonicBalanceResult &result,
                                            const Nodalys::MixingProduct product) {
    for (std::size_t i = 0; i < result.Products.size(); ++i) {
        if (result.Products[i] == product) {
            return i;
        }
    }
    return std::nullopt;
}

std::complex<double> NodePhasorAt(const Nodalys::HarmonicBalanceResult &result,
                                  const std::size_t node,
                                  const Nodalys::MixingProduct product) {
    const std::optional<std::size_t> idx = FindProductIndex(result, product);
    REQUIRE(idx.has_value());
    return result.NodePhasors[node][*idx];
}

const Nodalys::ComponentPhasors *FindCurrentPhasors(const Nodalys::HarmonicBalanceResult &result,
                                                    const std::string_view name) {
    for (const Nodalys::ComponentPhasors &entry : result.CurrentPhasors) {
        if (entry.Name == name) {
            return &entry;
        }
    }
    return nullptr;
}

std::vector<double> InterpolateUniformPeriod(const std::vector<double> &times,
                                             const std::vector<double> &values,
                                             const double t_start,
                                             const double period,
                                             const std::size_t num_samples) {
    REQUIRE(times.size() == values.size());
    REQUIRE(times.size() >= 2);

    std::vector<double> samples(num_samples, 0.0);
    std::size_t cursor = 0;
    for (std::size_t m = 0; m < num_samples; ++m) {
        const double t = t_start + (static_cast<double>(m) / static_cast<double>(num_samples)) * period;
        while (cursor + 1 < times.size() && times[cursor + 1] < t) {
            ++cursor;
        }
        const double dt = times[cursor + 1] - times[cursor];
        const double alpha = (dt > 0.0) ? (t - times[cursor]) / dt : 0.0;
        samples[m] = values[cursor] + alpha * (values[cursor + 1] - values[cursor]);
    }
    return samples;
}

std::vector<std::complex<double>> ExtractTransientHarmonics(const std::vector<double> &times,
                                                            const std::vector<double> &values,
                                                            const double t_start,
                                                            const double period,
                                                            const std::size_t fft_samples,
                                                            const int max_harmonic) {
    const std::vector<double> uniform = InterpolateUniformPeriod(times, values, t_start, period, fft_samples);
    std::vector<double> coeffs;
    REQUIRE(Nodalys::RealToHarmonics(uniform, max_harmonic, coeffs));
    std::vector<std::complex<double>> phasors(static_cast<std::size_t>(max_harmonic) + 1U);
    phasors[0] = {coeffs[0], 0.0};
    for (int k = 1; k <= max_harmonic; ++k) {
        const auto idx = static_cast<std::size_t>(k);
        phasors[idx] = {coeffs[2U * idx - 1U], -coeffs[2U * idx]};
    }
    return phasors;
}

std::complex<double> PolarDeg(const double magnitude, const double degrees) {
    return std::polar(magnitude, degrees * std::numbers::pi / 180.0);
}

TEST_CASE("A one-tone balance keeps Products empty and matches a two-tone run whose second tone is silent",
          "[nodalys][hb][multi_tone]") {
    Nodalys::CircuitBuilder one_builder;
    one_builder.AddVsine("V1", 1, 0, {.Amplitude = 0.7, .Frequency = 1e3});
    one_builder.AddResistor("R1", 1, 2, 500.0);
    one_builder.AddDiode("D1", 2, 0, {});
    one_builder.AddCapacitor("C1", 2, 0, 100e-9);
    const auto one_circuit = one_builder.Build();
    REQUIRE(one_circuit.has_value());

    constexpr int HARMONICS = 14;
    const auto one_tone =
        Nodalys::ComputeHarmonicBalance(*one_circuit, {.FundamentalFrequency = 1e3, .Harmonics = HARMONICS});
    REQUIRE(one_tone.has_value());
    CHECK(one_tone->Products.empty());
    REQUIRE(one_tone->Frequencies.size() == static_cast<std::size_t>(HARMONICS) + 1U);

    // Add a silent second tone at an incommensurate frequency and compare every harmonic of tone 1
    Nodalys::CircuitBuilder two_builder;
    two_builder.AddVsine("V1", 1, 3, {.Amplitude = 0.7, .Frequency = 1e3});
    two_builder.AddVsine("V2", 3, 0, {.Amplitude = 0.0, .Frequency = 1e3 * std::numbers::sqrt2});
    two_builder.AddResistor("R1", 1, 2, 500.0);
    two_builder.AddDiode("D1", 2, 0, {});
    two_builder.AddCapacitor("C1", 2, 0, 100e-9);
    const auto two_circuit = two_builder.Build();
    REQUIRE(two_circuit.has_value());

    const auto two_tone = Nodalys::ComputeHarmonicBalance(
        *two_circuit,
        {.FundamentalFrequency = 1e3,
         .Harmonics = HARMONICS,
         .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1e3 * std::numbers::sqrt2,
                                                    .Harmonics = 2,
                                                    .Truncation = Nodalys::MixingTruncation::BOX}});
    REQUIRE(two_tone.has_value());
    REQUIRE(two_tone->Products.size() == 73);

    for (int h = 0; h <= HARMONICS; ++h) {
        const std::complex<double> p_two = NodePhasorAt(*two_tone, 2, {h, 0});
        const std::complex<double> p_one = one_tone->NodePhasors[2][static_cast<std::size_t>(h)];
        CHECK_THAT(p_two.real(), WithinAbs(p_one.real(), 2e-5));
        CHECK_THAT(p_two.imag(), WithinAbs(p_one.imag(), 2e-5));
    }
}

TEST_CASE("A cubic conductance produces the exact closed-form fundamental, third-harmonic and IM3 currents",
          "[nodalys][hb][multi_tone]") {
    constexpr double F1 = 1e3 * std::numbers::sqrt2; // f1 > f2 exercises negative signed omega_k products as well
    constexpr double F2 = 1e3;
    constexpr double A1 = 0.8;
    constexpr double A2 = 0.5;
    constexpr double G1 = 2e-3;
    constexpr double G3 = 4e-3;
    constexpr double R_LOAD = 1.0;

    // Node 1 has v(t) = A1 cos(w1 t) + A2 cos(w2 t); B1 drives i(v) = G1 v + G3 v^3 into 1 Ohm at node 2
    Nodalys::CircuitBuilder builder;
    builder.AddVsine("V1", 1, 3, {.Amplitude = A1, .Frequency = F1, .PhaseDegrees = 90.0});
    builder.AddVsine("V2", 3, 0, {.Amplitude = A2, .Frequency = F2, .PhaseDegrees = 90.0});
    builder.AddResistor("RDUMMY", 1, 0, 1e6);
    builder.AddBehavioralCurrent("B1", 0, 2, std::format("{} * v(1) + {} * (v(1) ^ 3)", G1, G3));
    builder.AddResistor("RL", 2, 0, R_LOAD);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto hb = Nodalys::ComputeHarmonicBalance(
        *circuit,
        {.FundamentalFrequency = F1,
         .Harmonics = 3,
         .SecondTone =
             Nodalys::HarmonicBalanceTone{.Frequency = F2, .Truncation = Nodalys::MixingTruncation::DIAMOND}});
    REQUIRE(hb.has_value());
    REQUIRE(hb->Products.size() == 13);
    REQUIRE(hb->Frequencies.size() == 13);
    CHECK(std::ranges::is_sorted(hb->Frequencies));

    // Every product label satisfies m1 * f1 + m2 * f2 == Frequencies[i] >= 0
    for (std::size_t i = 0; i < hb->Products.size(); ++i) {
        const Nodalys::MixingProduct p = hb->Products[i];
        CHECK_THAT(static_cast<double>(p.Tone1Order) * F1 + static_cast<double>(p.Tone2Order) * F2,
                   WithinAbs(hb->Frequencies[i], 1e-10));
    }

    const double expected_f1 = G1 * A1 + G3 * (0.75 * A1 * A1 * A1 + 1.5 * A1 * A2 * A2);
    const double expected_f2 = G1 * A2 + G3 * (0.75 * A2 * A2 * A2 + 1.5 * A1 * A1 * A2);
    const double expected_im3_21 = 0.75 * G3 * A1 * A1 * A2;
    const double expected_im3_12 = 0.75 * G3 * A1 * A2 * A2;
    const double expected_3f1 = 0.25 * G3 * A1 * A1 * A1;
    const double expected_3f2 = 0.25 * G3 * A2 * A2 * A2;

    const auto check_real_phasor = [&](const Nodalys::MixingProduct p, const double expected) {
        const std::complex<double> v = NodePhasorAt(*hb, 2, p);
        CHECK_THAT(v.real(), WithinAbs(expected * R_LOAD, 1e-13));
        CHECK_THAT(v.imag(), WithinAbs(0.0, 1e-13));
    };

    // Odd-order carriers, IM3 tones and third harmonics match closed form to machine precision
    check_real_phasor({1, 0}, expected_f1);
    check_real_phasor({0, 1}, expected_f2);
    check_real_phasor({2, -1}, expected_im3_21); // 2*f1 - f2
    check_real_phasor({-1, 2}, expected_im3_12); // 2*f2 - f1 (positive since 2*1000 - 1414.21 > 0)
    check_real_phasor({2, 1}, expected_im3_21);
    check_real_phasor({1, 2}, expected_im3_12);
    check_real_phasor({3, 0}, expected_3f1);
    check_real_phasor({0, 3}, expected_3f2);

    // DC and all second-order products vanish identically for an odd nonlinearity
    check_real_phasor({0, 0}, 0.0);
    check_real_phasor({1, -1}, 0.0);
    check_real_phasor({1, 1}, 0.0);
    check_real_phasor({2, 0}, 0.0);
    check_real_phasor({0, 2}, 0.0);
}

TEST_CASE("A single-ended diode mixer in box truncation matches steady-state transient followed by an FFT",
          "[nodalys][hb][multi_tone]") {
    constexpr double F_LO = 10e3;
    constexpr double F_RF = 11e3;
    constexpr double F_IF = F_RF - F_LO; // 1 kHz beat period: 10 LO cycles and 11 RF cycles per 1 ms
    constexpr double BEAT_PERIOD = 1.0 / F_IF;
    constexpr double LO_PERIOD = 1.0 / F_LO;

    // Single-diode mixer: LO (0.8 V) + RF (0.08 V) -> series diode -> parallel RC IF filter/load (tau = 100 us)
    const auto make_mixer = []() {
        Nodalys::CircuitBuilder b;
        b.AddVsine("VLO", 1, 2, {.Amplitude = 0.8, .Frequency = F_LO});
        b.AddVsine("VRF", 2, 0, {.Amplitude = 0.08, .Frequency = F_RF});
        b.AddResistor("RS", 1, 3, 50.0);
        b.AddDiode("D1", 3, 4, {.SeriesResistance = 1.0});
        b.AddResistor("RL", 4, 0, 500.0);
        b.AddCapacitor("CL", 4, 0, 200e-9);
        auto built = b.Build();
        REQUIRE(built.has_value());
        return std::move(*built);
    };

    std::vector<Nodalys::DiagnosticMessage> messages;
    const Nodalys::Circuit hb_circuit = make_mixer();
    const auto hb = Nodalys::ComputeHarmonicBalance(
        hb_circuit,
        {.FundamentalFrequency = F_LO,
         .Harmonics = 15,
         .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = F_RF,
                                                    .Harmonics = 4,
                                                    .Truncation = Nodalys::MixingTruncation::BOX}},
        {},
        &messages);
    REQUIRE(hb.has_value());
    REQUIRE_FALSE(messages.empty());
    CHECK(messages.front().Text.contains("two-tone harmonic balance"));

    const Nodalys::Circuit tran_circuit = make_mixer();
    Nodalys::ConvergenceOptions tran_options;
    tran_options.RelTol = 1e-6;
    tran_options.VoltageAbsTol = 1e-9;
    tran_options.CurrentAbsTol = 1e-12;
    const auto tran = Nodalys::ComputeTransient(
        tran_circuit,
        {.StopTime = 8.0 * BEAT_PERIOD, .TimeStep = LO_PERIOD / 512.0, .MaxStep = LO_PERIOD / 512.0},
        false,
        {},
        tran_options);
    REQUIRE(tran.has_value());

    // Sample the final settled 1 ms beat period and extract harmonics of 1 kHz up to 35 kHz
    const std::vector<std::complex<double>> tran_phasors =
        ExtractTransientHarmonics(tran->Times, tran->NodeVoltages[4], 7.0 * BEAT_PERIOD, BEAT_PERIOD, 4096, 35);

    const auto compare_bin = [&](const Nodalys::MixingProduct product, const std::size_t beat_harmonic) {
        const std::complex<double> hb_p = NodePhasorAt(*hb, 4, product);
        const std::complex<double> tr_p = tran_phasors[beat_harmonic];
        CHECK_THAT(hb_p.real(), WithinAbs(tr_p.real(), 2e-4));
        CHECK_THAT(hb_p.imag(), WithinAbs(tr_p.imag(), 2e-4));
    };

    compare_bin({0, 0}, 0);   // DC
    compare_bin({-1, 1}, 1);  // IF = f_RF - f_LO = 1 kHz
    compare_bin({2, -1}, 9);  // 2*f_LO - f_RF = 9 kHz
    compare_bin({1, 0}, 10);  // LO feedthrough = 10 kHz
    compare_bin({0, 1}, 11);  // RF feedthrough = 11 kHz
    compare_bin({-1, 2}, 12); // 2*f_RF - f_LO = 12 kHz
    compare_bin({1, 1}, 21);  // Sum = f_LO + f_RF = 21 kHz
    compare_bin({2, 1}, 31);  // 2*f_LO + f_RF = 31 kHz

    // Reconstructed beat-period waveform matches the steady-state transient waveform over [0, 1 / |f1 - f2|)
    REQUIRE(hb->Times.size() >= 256);
    const std::vector<double> tran_waveform =
        InterpolateUniformPeriod(tran->Times, tran->NodeVoltages[4], 7.0 * BEAT_PERIOD, BEAT_PERIOD, hb->Times.size());
    double max_diff = 0.0;
    for (std::size_t m = 0; m < hb->Times.size(); ++m) {
        max_diff = std::max(max_diff, std::abs(hb->NodeWaveforms[4][m] - tran_waveform[m]));
    }
    CHECK(max_diff < 1e-3);
}

TEST_CASE("A square-wave LO on tone 1 in box truncation does not leak its 15th harmonic onto the RF tone",
          "[nodalys][hb][multi_tone]") {
    // In Box(N1=7, N2=3), lambda = (1, 15): 15 * f1 shares artificial index 15 with (0, 1) = f2 unless sampled per tone
    constexpr double F_LO = 1e3;
    constexpr double F_RF = 1.37e3;
    constexpr double V_RF = 1e-3;

    Nodalys::CircuitBuilder builder;
    builder.AddVpulse("VLO",
                      1,
                      0,
                      {.Low = -5.0,
                       .High = 5.0,
                       .Delay = 0.0,
                       .RiseTime = 1e-6,
                       .FallTime = 1e-6,
                       .Width = 0.5e-3 - 1e-6,
                       .Period = 1e-3});
    builder.AddVsine("VRF", 2, 0, {.Amplitude = V_RF, .Frequency = F_RF});
    builder.AddResistor("R1", 1, 0, 1e3);
    builder.AddResistor("R2", 2, 0, 1e3);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto hb = Nodalys::ComputeHarmonicBalance(
        *circuit,
        {.FundamentalFrequency = F_LO,
         .Harmonics = 7,
         .SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = F_RF,
                                                    .Harmonics = 3,
                                                    .Truncation = Nodalys::MixingTruncation::BOX}});
    REQUIRE(hb.has_value());

    // Node 1 carries the pulsed LO only and must have zero voltage at f_RF; node 2 carries the 1 mV RF sine only
    CHECK_THAT(std::abs(NodePhasorAt(*hb, 1, {0, 1})), WithinAbs(0.0, 1e-14));
    CHECK_THAT(std::abs(NodePhasorAt(*hb, 2, {0, 1})), WithinRel(V_RF, 1e-12));
}

TEST_CASE("Out-of-band folding error on an exponential diode pair shrinks monotonically as diamond order grows",
          "[nodalys][hb][multi_tone]") {
    constexpr double F1 = 1e3;
    constexpr double F2 = 1e3 * std::numbers::sqrt2;

    Nodalys::CircuitBuilder builder;
    builder.AddVsine("V1", 1, 2, {.Amplitude = 0.45, .Frequency = F1, .PhaseDegrees = 90.0});
    builder.AddVsine("V2", 2, 0, {.Amplitude = 0.35, .Frequency = F2, .PhaseDegrees = 90.0});
    builder.AddResistor("RS", 1, 3, 100.0);
    builder.AddDiode("D1", 3, 0, {});
    builder.AddDiode("D2", 0, 3, {}); // Anti-parallel pair produces strong odd-order intermodulation to all orders
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto solve_order = [&](const int order) {
        const auto res = Nodalys::ComputeHarmonicBalance(
            *circuit,
            {.FundamentalFrequency = F1,
             .Harmonics = order,
             .SecondTone =
                 Nodalys::HarmonicBalanceTone{.Frequency = F2, .Truncation = Nodalys::MixingTruncation::DIAMOND}});
        REQUIRE(res.has_value());
        return *res;
    };

    const Nodalys::HarmonicBalanceResult ref = solve_order(13);
    const std::complex<double> ref_im3 = NodePhasorAt(ref, 3, {2, -1});
    REQUIRE(std::abs(ref_im3) > 1e-3);

    const double err3 = std::abs(NodePhasorAt(solve_order(3), 3, {2, -1}) - ref_im3);
    const double err5 = std::abs(NodePhasorAt(solve_order(5), 3, {2, -1}) - ref_im3);
    const double err7 = std::abs(NodePhasorAt(solve_order(7), 3, {2, -1}) - ref_im3);
    const double err9 = std::abs(NodePhasorAt(solve_order(9), 3, {2, -1}) - ref_im3);

    CHECK(err5 < err3);
    CHECK(err7 < err5);
    CHECK(err9 < err7);
    CHECK(err9 < 1e-5);
}

TEST_CASE("Two-tone harmonic balance applies Hermitian symmetry to S-parameter blocks at negative signed frequencies",
          "[nodalys][hb][multi_tone]") {
    constexpr double Z0 = 50.0;
    // f1 = 300 MHz, f2 = 200 MHz: in Diamond order 2 (lambda = 2, 3), difference product (-1, 1) sits at k = 1
    // with signed frequency -100 MHz < 0, which must evaluate S(100 MHz) conjugated
    const Nodalys::SParameterBlockParameters sp_params{
        .ReferenceOhms = Z0,
        .Points = {{.FrequencyHz = 100e6, .Matrix = {0.0, PolarDeg(0.8, -40.0), PolarDeg(0.8, -40.0), 0.0}},
                   {.FrequencyHz = 500e6, .Matrix = {0.0, PolarDeg(0.4, -110.0), PolarDeg(0.4, -110.0), 0.0}}},
    };

    Nodalys::CircuitBuilder builder(5);
    builder.AddVsine("V1", 1, 2, {.Amplitude = 1.0, .Frequency = 300e6});
    builder.AddVsine("V2", 2, 0, {.Amplitude = 0.6, .Frequency = 200e6});
    builder.AddResistor("RS", 1, 3, Z0);
    builder.AddDiode("D1", 3, 0, {}); // Nonlinear mixer generating both 100 MHz (f1 - f2) and 500 MHz (f1 + f2)
    builder.AddSParameterBlock("SP1", {3, 4}, 0, sp_params);
    builder.AddResistor("RL", 4, 0, Z0);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto hb = Nodalys::ComputeHarmonicBalance(
        *circuit,
        {.FundamentalFrequency = 300e6,
         .Harmonics = 2,
         .SecondTone =
             Nodalys::HarmonicBalanceTone{.Frequency = 200e6, .Truncation = Nodalys::MixingTruncation::DIAMOND}});
    REQUIRE(hb.has_value());

    const Nodalys::ComponentPhasors *p1_current = FindCurrentPhasors(*hb, "SP1.P1");
    REQUIRE(p1_current != nullptr);

    const std::optional<std::size_t> diff_idx = FindProductIndex(*hb, {1, -1}); // +100 MHz
    const std::optional<std::size_t> sum_idx = FindProductIndex(*hb, {1, 1});   // +500 MHz
    REQUIRE(diff_idx.has_value());
    REQUIRE(sum_idx.has_value());

    // Incident wave into matched 2-port is (V3 + Z0 * I_P1) / 2, so output voltage V4 must equal S21(f) * a1(f)
    const std::complex<double> a1_diff = 0.5 * (hb->NodePhasors[3][*diff_idx] + Z0 * p1_current->Phasors[*diff_idx]);
    const std::complex<double> a1_sum = 0.5 * (hb->NodePhasors[3][*sum_idx] + Z0 * p1_current->Phasors[*sum_idx]);
    REQUIRE(std::abs(a1_diff) > 1e-3);
    REQUIRE(std::abs(a1_sum) > 1e-3);

    CHECK(std::abs(hb->NodePhasors[4][*diff_idx] - PolarDeg(0.8, -40.0) * a1_diff) < 1e-7);
    CHECK(std::abs(hb->NodePhasors[4][*sum_idx] - PolarDeg(0.4, -110.0) * a1_sum) < 1e-7);
}

} // namespace
