/**
 * @file    stb_analysis_tests.cpp
 * @brief   Tests for bilateral dual-injection loop stability (.stb) analysis, probe orientation invariance,
 *          stability margins, SPICE `.stb` parsing, CLI `--analysis stb`, and RAW/CSV/JSON exports.
 */

#include "cli/cli.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <nodalys/nodalys.h>

#include <cmath>
#include <complex>
#include <cstdlib>
#include <format>
#include <numbers>
#include <sstream>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double TWO_PI = 2.0 * std::numbers::pi;
constexpr double RAD_TO_DEG = 180.0 / std::numbers::pi;

std::expected<Nodalys::LoopStabilityResult, std::string> RunStbDeck(const std::string &body, const std::string &card) {
    const auto parsed = Nodalys::ParseNetlist(std::format("* stb test\n{}{}\n.end\n", body, card));
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->Analyses.size() == 1);
    REQUIRE(parsed->Analyses[0].Kind == Nodalys::AnalysisKind::LOOP_STABILITY);
    return Nodalys::ComputeLoopStability(parsed->CircuitInstance,
                                         std::get<Nodalys::LoopStabilityConfig>(parsed->Analyses[0].Config));
}

/**
 * @brief   Builds a 3-identical-pole negative-feedback loop `T(s) = gain / (1 + s / w0)^3` with `f0 = 1 kHz`.
 */
std::string MakeThreePoleLoopBody(const double dc_gain, const bool reverse_probe = false) {
    constexpr double CAPACITANCE_FARADS = 1.0 / (TWO_PI * 1000.0 * 1000.0);
    const std::string probe_line = reverse_probe ? "Vprobe 6 7 0\n" : "Vprobe 7 6 0\n";
    return std::format("E1 1 0 0 6 {:.12g}\n"
                       "R1 1 2 1k\n"
                       "C1 2 0 {:.12g}\n"
                       "E2 3 0 2 0 1\n"
                       "R2 3 4 1k\n"
                       "C2 4 0 {:.12g}\n"
                       "E3 5 0 4 0 1\n"
                       "R3 5 7 1k\n"
                       "C3 7 0 {:.12g}\n"
                       "Rin 6 0 1Meg\n"
                       "{}",
                       dc_gain,
                       CAPACITANCE_FARADS,
                       CAPACITANCE_FARADS,
                       CAPACITANCE_FARADS,
                       probe_line);
}

} // namespace

TEST_CASE("Bilateral dual-injection recovers exact loaded return ratio and is invariant to probe reversal",
          "[nodalys][stb]") {
    // Inverting stage with gain A = 100, finite output resistance Ro = 500 Ohm, driving Zi = Ri || (1 / s*Cl)
    // where Ri = 1500 Ohm and Cl = 100 nF, plus bilateral resistive feedback Rf = 4.5 kOhm across the stage.
    const auto make_bilateral_deck = [](const bool reverse_probe) {
        const std::string probe = reverse_probe ? "Vprobe 3 2 0\n" : "Vprobe 2 3 0\n";
        return "* bilateral loaded loop\n"
               "Eamp 1 0 0 3 100\n"
               "Ro 1 2 500\n"
             + probe
             + "Ri 3 0 1500\n"
               "Cl 3 0 100n\n";
    };

    const auto forward = RunStbDeck(make_bilateral_deck(false), ".stb Vprobe dec 20 10 1Meg");
    const auto reversed = RunStbDeck(make_bilateral_deck(true), ".stb dec 20 10 1Meg Vprobe");
    REQUIRE(forward.has_value());
    REQUIRE(reversed.has_value());
    REQUIRE(forward->Frequencies.size() == reversed->Frequencies.size());

    // Exact analytical return ratio: T(jw) = A * Zi(jw) / (Ro + Zi(jw))
    constexpr double GAIN_A = 100.0;
    constexpr double R_OUT = 500.0;
    constexpr double R_IN = 1500.0;
    constexpr double C_LOAD = 100e-9;

    for (std::size_t i = 0; i < forward->Frequencies.size(); ++i) {
        const double omega = TWO_PI * forward->Frequencies[i];
        const std::complex<double> y_in{1.0 / R_IN, omega * C_LOAD};
        const std::complex<double> z_in = 1.0 / y_in;
        const std::complex<double> expected = GAIN_A * z_in / (R_OUT + z_in);

        // Matches exact closed form up to the 1e-12 S Gmin conductance stamped on circuit nodes
        CHECK_THAT(forward->LoopGain[i].real(), WithinAbs(expected.real(), 1e-7));
        CHECK_THAT(forward->LoopGain[i].imag(), WithinAbs(expected.imag(), 1e-7));

        // 180-degree reversal of the 2-terminal probe produces identical T(jw), dB, and phase
        CHECK_THAT(reversed->LoopGain[i].real(), WithinAbs(forward->LoopGain[i].real(), 1e-9));
        CHECK_THAT(reversed->LoopGain[i].imag(), WithinAbs(forward->LoopGain[i].imag(), 1e-9));
        CHECK_THAT(reversed->MagnitudesDecibels[i], WithinAbs(forward->MagnitudesDecibels[i], 1e-9));
        CHECK_THAT(reversed->PhasesDegrees[i], WithinAbs(forward->PhasesDegrees[i], 1e-9));
    }

    REQUIRE(forward->UnityGainFrequency.has_value());
    REQUIRE(reversed->UnityGainFrequency.has_value());
    CHECK_THAT(*reversed->UnityGainFrequency, WithinRel(*forward->UnityGainFrequency, 1e-9));
    CHECK_THAT(*reversed->PhaseMarginDegrees, WithinAbs(*forward->PhaseMarginDegrees, 1e-9));
}

TEST_CASE("Three-pole feedback loop matches analytical unity-gain and -180 deg crossovers and margins",
          "[nodalys][stb]") {
    // T(s) = T0 / (1 + s/w0)^3 with f0 = 1 kHz crosses -180 deg at sqrt(3) kHz where |1 + j*sqrt(3)|^3 = 8
    const double expected_pcf = 1000.0 * std::sqrt(3.0);

    SECTION("Stable loop (T0 = 4 < 8) has +6.02 dB gain margin and +27.2 deg phase margin") {
        const auto res = RunStbDeck(MakeThreePoleLoopBody(4.0), ".stb Vprobe dec 200 10 100k");
        REQUIRE(res.has_value());
        REQUIRE(res->UnityGainFrequency.has_value());
        REQUIRE(res->PhaseMarginDegrees.has_value());
        REQUIRE(res->PhaseCrossoverFrequency.has_value());
        REQUIRE(res->GainMarginDecibels.has_value());

        const double x_ugf = std::sqrt(std::pow(4.0, 2.0 / 3.0) - 1.0);
        const double expected_ugf = 1000.0 * x_ugf;
        const double expected_pm = 180.0 - 3.0 * std::atan(x_ugf) * RAD_TO_DEG;
        const double expected_gm = 20.0 * std::log10(8.0 / 4.0);

        CHECK_THAT(*res->UnityGainFrequency, WithinRel(expected_ugf, 2e-3));
        CHECK_THAT(*res->PhaseMarginDegrees, WithinAbs(expected_pm, 0.15));
        CHECK_THAT(*res->PhaseCrossoverFrequency, WithinRel(expected_pcf, 2e-3));
        CHECK_THAT(*res->GainMarginDecibels, WithinAbs(expected_gm, 0.05));
    }

    SECTION("Unstable loop (T0 = 16 > 8) has -6.02 dB gain margin and negative phase margin") {
        const auto res = RunStbDeck(MakeThreePoleLoopBody(16.0, true), ".stb Vprobe dec 200 10 100k");
        REQUIRE(res.has_value());
        REQUIRE(res->UnityGainFrequency.has_value());
        REQUIRE(res->PhaseMarginDegrees.has_value());
        REQUIRE(res->PhaseCrossoverFrequency.has_value());
        REQUIRE(res->GainMarginDecibels.has_value());

        const double x_ugf = std::sqrt(std::pow(16.0, 2.0 / 3.0) - 1.0);
        const double expected_ugf = 1000.0 * x_ugf;
        const double expected_pm = 180.0 - 3.0 * std::atan(x_ugf) * RAD_TO_DEG;
        const double expected_gm = 20.0 * std::log10(8.0 / 16.0);

        CHECK_THAT(*res->UnityGainFrequency, WithinRel(expected_ugf, 2e-3));
        CHECK_THAT(*res->PhaseMarginDegrees, WithinAbs(expected_pm, 0.15));
        CHECK_THAT(*res->PhaseCrossoverFrequency, WithinRel(expected_pcf, 2e-3));
        CHECK_THAT(*res->GainMarginDecibels, WithinAbs(expected_gm, 0.05));
    }
}

TEST_CASE("Nonlinear transistor bias loop, positive feedback, and passive zero-gain loops are handled accurately",
          "[nodalys][stb]") {
    SECTION("Collector-to-base DC bias feedback transistor stage linearizes around its intact closed-loop bias") {
        const auto res = RunStbDeck("Vcc 1 0 12\n"
                                    "Rc 1 2 4.7k\n"
                                    "Vprobe 2 3 0\n"
                                    "Rfb 3 4 100k\n"
                                    "Ccomp 4 0 10n\n"
                                    "Q1 2 4 0 QMOD\n"
                                    ".model QMOD NPN(BF=150 IS=1e-14 VAF=100)\n",
                                    ".stb Vprobe dec 40 1 10Meg");
        REQUIRE(res.has_value());
        CHECK(res->MagnitudesDecibels.front() > 15.0);
        REQUIRE(res->UnityGainFrequency.has_value());
        REQUIRE(res->PhaseMarginDegrees.has_value());
        CHECK(*res->PhaseMarginDegrees > 45.0);
    }

    SECTION("Positive-feedback loop unwraps around -180 deg and reports negative phase margin") {
        const auto res = RunStbDeck("Epos 1 0 3 0 10\n"
                                    "Ro 1 2 1k\n"
                                    "Vprobe 2 3 0\n"
                                    "Cl 3 0 159.154943n\n",
                                    ".stb Vprobe dec 100 1 100k");
        REQUIRE(res.has_value());
        CHECK(res->PhasesDegrees.front() < -175.0);
        REQUIRE(res->PhaseMarginDegrees.has_value());
        CHECK(*res->PhaseMarginDegrees < -75.0);
    }

    SECTION("Passive reciprocal network yields zero loop gain and a diagnostic warning") {
        const auto res = RunStbDeck("Vin 1 0 dc 5 ac 1\n"
                                    "R1 1 2 1k\n"
                                    "Vprobe 2 3 0\n"
                                    "R2 3 0 1k\n",
                                    ".stb Vprobe dec 10 10 10k");
        REQUIRE(res.has_value());
        for (const std::complex<double> &gain : res->LoopGain) {
            CHECK_THAT(std::abs(gain), WithinAbs(0.0, 1e-12));
        }
        CHECK_FALSE(res->Warnings.empty());
    }
}

TEST_CASE("Invalid .stb probes and directives are rejected, and CLI and RAW/CSV/JSON exporters serialize results",
          "[nodalys][stb][cli][export]") {
    // Non-zero DC voltage on probe
    const auto nonzero_dc = RunStbDeck("Vprobe 1 2 1.5\nR1 1 0 1k\nR2 2 0 1k\n", ".stb Vprobe dec 10 10 1k");
    CHECK_FALSE(nonzero_dc.has_value());
    CHECK(nonzero_dc.error().contains("0 V"));

    // Grounded probe terminal
    const auto grounded = RunStbDeck("Vprobe 1 0 0\nR1 1 0 1k\n", ".stb Vprobe dec 10 10 1k");
    CHECK_FALSE(grounded.has_value());
    CHECK(grounded.error().contains("ground"));

    // Missing probe
    const auto missing = RunStbDeck("R1 1 0 1k\n", ".stb Vmissing dec 10 10 1k");
    CHECK_FALSE(missing.has_value());
    CHECK(missing.error().contains("not found"));

    // Malformed .stb directive
    CHECK_FALSE(Nodalys::ParseNetlist("* bad\nV1 1 2 0\n.stb V1 10\n.end\n").has_value());

    // Valid run exported to RAW, CSV, JSON, and through RunCli --analysis stb
    const std::string deck = "* cli stb\n" + MakeThreePoleLoopBody(4.0) + ".op\n.stb Vprobe dec 20 10 100k\n.end\n";
    std::istringstream input(deck);
    std::ostringstream output;
    std::ostringstream errors;
    const char *argv[] = {"nodalys", "-", "-b", "-a", "stb", "-f", "json"};
    REQUIRE(Nodalys::RunCli(7, const_cast<char **>(argv), input, output, errors) == EXIT_SUCCESS);
    CHECK(errors.str().empty());
    CHECK(output.str().contains("\"analysis\": \"loop_stability\""));
    CHECK(output.str().contains("\"phase_margin_deg\":"));
    CHECK(output.str().contains("\"gain_margin_db\":"));

    const auto res = RunStbDeck(MakeThreePoleLoopBody(4.0), ".stb Vprobe dec 10 10 100k");
    REQUIRE(res.has_value());
    const Nodalys::SimulationResult variant_result{*res};
    CHECK(Nodalys::ExportRaw(variant_result).contains("Plotname: Loop Stability Analysis"));
    CHECK(Nodalys::ExportCsv(variant_result).contains("Frequency_Hz,LoopGain_dB,LoopGain_deg,LoopGain_re,LoopGain_im"));
}
