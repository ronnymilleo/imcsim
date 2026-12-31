/**
 * @file    ota_parasitic_capacitance_tests.cpp
 * @brief   Tests for optional default-zero OTA parasitic capacitances (InputCapacitance, OutputCapacitance) across
 *          validation, DC/AC KCL, pole placement without double-fitting, Pole-Zero, transient convergence, and
 *          Harmonic Balance.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <nodalys/nodalys.h>
#include <numbers>
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double TWO_PI = 2.0 * std::numbers::pi;
constexpr double RAD_TO_DEG = 180.0 / std::numbers::pi;
constexpr double SUPPLY_VOLTS = 15.0;
constexpr double CA3080_CIN_F = 3.6e-12;
constexpr double CA3080_COUT_F = 5.6e-12;
constexpr double LM13700_CIN_F = 4.0e-12;
constexpr double LM13700_COUT_F = 5.0e-12;

/**
 * @struct  ParasiticBenchCase
 * @brief   Named OTA preset, load, and bias combination tested for parasitic pole accuracy.
 */
struct ParasiticBenchCase {
    const char *Label;
    Nodalys::OtaParameters Params;
    double LoadOhms;
    double ExternalCapF;
    double BiasCurrentA;
};

Nodalys::OtaParameters MakeCa3080(const double c_in_f, const double c_out_f) {
    return {
        .TransconductancePerAmp = 19.2,
        .BiasPinDrop = 0.65,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = 100.0e3,
        .OutputResistance = 50.0e6,
        .Headroom = 1.0,
        .SupplyCurrent = 0.8e-3,
        .BiasPinDropTempco = -2.0e-3,
        .InputCapacitance = c_in_f,
        .OutputCapacitance = c_out_f,
        .LinearizingDiodes = false,
    };
}

Nodalys::OtaParameters MakeLm13700(const double c_in_f, const double c_out_f) {
    return {
        .TransconductancePerAmp = 19.2,
        .BiasPinDrop = 1.2,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = 100.0e3,
        .OutputResistance = 50.0e6,
        .Headroom = 1.2,
        .SupplyCurrent = 1.3e-3,
        .BiasPinDropTempco = -4.0e-3,
        .InputCapacitance = c_in_f,
        .OutputCapacitance = c_out_f,
        .LinearizingDiodes = false,
    };
}

double FindOpCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

std::complex<double> FindAcCurrent(const Nodalys::AcSweepResult &ac, const std::string &name, const std::size_t idx) {
    for (std::size_t i = 0; i < ac.CurrentMagnitudesDecibels.size(); ++i) {
        if (ac.CurrentMagnitudesDecibels[i].Name == name) {
            const double mag = std::pow(10.0, ac.CurrentMagnitudesDecibels[i].Values[idx] / 20.0);
            const double phase_rad = ac.CurrentPhasesDegrees[i].Values[idx] * (std::numbers::pi / 180.0);
            return std::polar(mag, phase_rad);
        }
    }
    REQUIRE(false);
    return {0.0, 0.0};
}

double OpKclSum(const Nodalys::OperatingPointResult &op, const std::string &name) {
    return FindOpCurrent(op, name + ".INP") + FindOpCurrent(op, name + ".INN") + FindOpCurrent(op, name + ".IABC")
         + FindOpCurrent(op, name + ".VDD") + FindOpCurrent(op, name + ".VEE") + FindOpCurrent(op, name + ".OUT");
}

std::complex<double> AcKclSum(const Nodalys::AcSweepResult &ac, const std::string &name, const std::size_t idx) {
    return FindAcCurrent(ac, name + ".INP", idx) + FindAcCurrent(ac, name + ".INN", idx)
         + FindAcCurrent(ac, name + ".IABC", idx) + FindAcCurrent(ac, name + ".VDD", idx)
         + FindAcCurrent(ac, name + ".VEE", idx) + FindAcCurrent(ac, name + ".OUT", idx);
}

Nodalys::Circuit BuildBench(const Nodalys::OtaParameters &params,
                            const double r_load,
                            const double c_load,
                            const double i_bias,
                            const double r_source = 0.0,
                            const bool is_transient = false,
                            const double sine_freq_hz = 1.0e6) {
    Nodalys::CircuitBuilder builder(7);
    builder.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS);
    builder.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS);
    builder.AddIdc("Ibias", 0, 3, i_bias);
    builder.AddVdc("Vinn", 2, 0, 0.0);
    const int src_node = r_source > 0.0 ? 7 : 1;
    if (is_transient) {
        builder.AddVsine("Vinp",
                         src_node,
                         0,
                         {.Amplitude = 100.0e-6, .Frequency = sine_freq_hz, .Offset = 0.0, .Magnitude = 1.0},
                         1.0,
                         0.0);
    } else {
        builder.AddVdc("Vinp", src_node, 0, 0.0, 1.0, 0.0);
    }
    if (r_source > 0.0) {
        builder.AddResistor("Rs", 7, 1, r_source);
    }
    builder.AddResistor("Rload", 6, 0, r_load);
    if (c_load > 0.0) {
        builder.AddCapacitor("Cload", 6, 0, c_load, 0.0);
    }
    builder.AddOta("U1", 1, 2, 3, 4, 5, 6, params);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

} // namespace

TEST_CASE("OTA compiler rejects negative and non-finite parasitic capacitances", "[ota][bandwidth][parasitics]") {
    for (const double bad :
         {-1.0e-12, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        Nodalys::OtaParameters p = MakeCa3080(bad, 0.0);
        Nodalys::CircuitBuilder b1(6);
        b1.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS);
        b1.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS);
        b1.AddOta("U1", 1, 2, 3, 4, 5, 6, p);
        const auto c1 = b1.Build();
        REQUIRE_FALSE(c1.has_value());
        CHECK_THAT(c1.error(), ContainsSubstring("capacitances"));

        p = MakeCa3080(0.0, bad);
        Nodalys::CircuitBuilder b2(6);
        b2.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS);
        b2.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS);
        b2.AddOta("U1", 1, 2, 3, 4, 5, 6, p);
        const auto c2 = b2.Build();
        REQUIRE_FALSE(c2.has_value());
        CHECK_THAT(c2.error(), ContainsSubstring("capacitances"));
    }
}

TEST_CASE("OTA parasitic capacitances preserve DC transfer and KCL across OP and 1 MHz AC",
          "[ota][bandwidth][parasitics]") {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-9};
    const Nodalys::Circuit base = BuildBench(MakeCa3080(0.0, 0.0), 10.0e3, 0.0, 100.0e-6);
    const Nodalys::Circuit cap = BuildBench(MakeCa3080(CA3080_CIN_F, CA3080_COUT_F), 10.0e3, 0.0, 100.0e-6);

    const auto op_base = Nodalys::ComputeOperatingPoint(base, options);
    const auto op_cap = Nodalys::ComputeOperatingPoint(cap, options);
    REQUIRE(op_base.has_value());
    REQUIRE(op_cap.has_value());
    CHECK_THAT(op_cap->NodeVoltages[6], WithinAbs(op_base->NodeVoltages[6], 1.0e-12));
    CHECK_THAT(OpKclSum(*op_cap, "U1"), WithinAbs(0.0, 1.0e-12));

    const auto ac_cap =
        Nodalys::ComputeACSweep(cap, {.StartFrequency = 1.0e6, .StopFrequency = 1.0e6, .PointsPerDecade = 1}, options);
    REQUIRE(ac_cap.has_value());
    CHECK_THAT(std::abs(AcKclSum(*ac_cap, "U1", 0)), WithinAbs(0.0, 1.0e-9));
}

TEST_CASE("OTA output and input parasitic capacitances combine cleanly with external RC loads",
          "[ota][bandwidth][parasitics]") {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-9};
    const std::array cases = {
        ParasiticBenchCase{"CA3080 10k", MakeCa3080(CA3080_CIN_F, CA3080_COUT_F), 10.0e3, 0.0, 100.0e-6},
        ParasiticBenchCase{"CA3080 150k", MakeCa3080(CA3080_CIN_F, CA3080_COUT_F), 150.0e3, 0.0, 10.0e-6},
        ParasiticBenchCase{"CA3080 10k||10pF", MakeCa3080(CA3080_CIN_F, CA3080_COUT_F), 10.0e3, 10.0e-12, 500.0e-6},
        ParasiticBenchCase{"LM13700 10k||10pF", MakeLm13700(LM13700_CIN_F, LM13700_COUT_F), 10.0e3, 10.0e-12, 100.0e-6},
    };

    for (const ParasiticBenchCase &c : cases) {
        const double r_eff = 1.0 / (1.0 / c.LoadOhms + 1.0 / c.Params.OutputResistance);
        const double c_tot = c.ExternalCapF + c.Params.OutputCapacitance;
        const double fc_hz = 1.0 / (TWO_PI * r_eff * c_tot);
        const double dc_gain_db = 20.0 * std::log10(c.Params.TransconductancePerAmp * c.BiasCurrentA * r_eff);

        const Nodalys::Circuit circuit = BuildBench(c.Params, c.LoadOhms, c.ExternalCapF, c.BiasCurrentA);
        const auto ac = Nodalys::ComputeACSweep(circuit,
                                                {.StartFrequency = fc_hz, .StopFrequency = fc_hz, .PointsPerDecade = 1},
                                                options);
        REQUIRE(ac.has_value());
        CAPTURE(c.Label, fc_hz);
        CHECK_THAT(ac->NodeMagnitudesDecibels[6][0] - dc_gain_db, WithinAbs(-3.0103, 1.0e-2));
        CHECK_THAT(ac->NodePhasesDegrees[6][0], WithinAbs(-45.0, 0.05));
    }

    // Verify input pole from Cin combined with finite source resistance Rs.
    constexpr double R_SOURCE = 100.0e3;
    const Nodalys::OtaParameters lm = MakeLm13700(LM13700_CIN_F, 0.0);
    const double r_in_eff = 1.0 / (1.0 / R_SOURCE + 1.0 / lm.InputResistance);
    const double fc_in_hz = 1.0 / (TWO_PI * r_in_eff * LM13700_CIN_F);
    const double midband_gain_db = 20.0 * std::log10(0.5 * lm.TransconductancePerAmp * 100.0e-6 * 10.0e3);
    const Nodalys::Circuit in_circuit = BuildBench(lm, 10.0e3, 0.0, 100.0e-6, R_SOURCE);
    const auto ac_in =
        Nodalys::ComputeACSweep(in_circuit,
                                {.StartFrequency = fc_in_hz, .StopFrequency = fc_in_hz, .PointsPerDecade = 1},
                                options);
    REQUIRE(ac_in.has_value());
    CHECK_THAT(ac_in->NodeMagnitudesDecibels[6][0] - midband_gain_db, WithinAbs(-3.0103, 1.0e-2));
    CHECK_THAT(ac_in->NodePhasesDegrees[6][0], WithinAbs(-45.0, 0.05));
}

TEST_CASE("OTA parasitic output capacitance produces the exact Pole-Zero pole and converges in transient and HB",
          "[ota][bandwidth][parasitics]") {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-9};
    constexpr double R_LOAD = 10.0e3;
    const Nodalys::OtaParameters ca = MakeCa3080(CA3080_CIN_F, CA3080_COUT_F);
    const double r_eff = 1.0 / (1.0 / R_LOAD + 1.0 / ca.OutputResistance);
    const double expected_pole_rad_s = -1.0 / (r_eff * CA3080_COUT_F);

    const Nodalys::Circuit circuit = BuildBench(ca, R_LOAD, 0.0, 100.0e-6);
    const auto pz = Nodalys::ComputePoleZero(circuit, {.OutputNode = 6, .InputSource = "Vinp"}, options);
    REQUIRE(pz.has_value());
    bool found_pole = false;
    for (const std::complex<double> &pole : pz->Poles) {
        if (std::abs(pole.real() - expected_pole_rad_s) / std::abs(expected_pole_rad_s) < 1.0e-2) {
            found_pole = true;
            break;
        }
    }
    CHECK(found_pole);

    // Transient settling at 1 MHz matches analytical pole attenuation within tight tolerance.
    constexpr double FREQ_HZ = 1.0e6;
    const double period = 1.0 / FREQ_HZ;
    const Nodalys::Circuit tran_circuit = BuildBench(ca, R_LOAD, 0.0, 100.0e-6, 0.0, true, FREQ_HZ);
    const auto tran = Nodalys::ComputeTransient(tran_circuit,
                                                {.StopTime = 4.0 * period,
                                                 .TimeStep = period / 64.0,
                                                 .MaxStep = period / 64.0,
                                                 .UseInitialConditions = false,
                                                 .Method = Nodalys::IntegrationMethod::TRAPEZOIDAL},
                                                false,
                                                {},
                                                options);
    REQUIRE(tran.has_value());
    CHECK(tran->Times.size() > 100);
    double peak = 0.0;
    for (std::size_t i = 0; i < tran->Times.size(); ++i) {
        if (tran->Times[i] >= 2.0 * period) {
            peak = std::max(peak, std::abs(tran->NodeVoltages[6][i]));
        }
    }
    const double ratio = FREQ_HZ * TWO_PI * r_eff * CA3080_COUT_F;
    const double expected_peak = (ca.TransconductancePerAmp * 100.0e-6 * 100.0e-6 * r_eff) / std::hypot(1.0, ratio);
    CHECK_THAT(peak, WithinRel(expected_peak, 0.02));
    CHECK(std::isfinite(peak));
    (void)RAD_TO_DEG;

    // Harmonic Balance converges with nonzero Cin/Cout.
    const auto hb =
        Nodalys::ComputeHarmonicBalance(tran_circuit, {.FundamentalFrequency = FREQ_HZ, .Harmonics = 5}, options);
    REQUIRE(hb.has_value());
    CHECK(hb->Frequencies.size() == 6);
}
