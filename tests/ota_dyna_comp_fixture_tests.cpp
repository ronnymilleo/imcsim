/**
 * @file    ota_dyna_comp_fixture_tests.cpp
 * @brief   Smoke and repeatable long-window simulation tests for the synthetic 9 V OTA compressor fixture comparing
 *          CA3080 and LM13700 under identical external bias networks.
 */

#include "dyna_comp_fixture.h"
#include "nodalys_in_use.h"
#include "simulation/simulator.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>

using Catch::Matchers::WithinAbs;

namespace {

/**
 * @brief   Checks that every reported statistic in a trace is finite.
 */
void CheckStatsFinite(const TestSupport::SignalStats &stats, const char *label) {
    INFO(label);
    CHECK(std::isfinite(stats.Dc));
    CHECK(std::isfinite(stats.Min));
    CHECK(std::isfinite(stats.Max));
    CHECK(std::isfinite(stats.PeakToPeak));
    CHECK(std::isfinite(stats.WindowMean));
    CHECK(std::isfinite(stats.AcRms));
    CHECK(stats.Max >= stats.Min);
    CHECK(stats.AcRms >= 0.0);
}

/**
 * @brief   Runs OP and transient simulation for one synthetic compressor configuration using Nodalys.
 */
TestSupport::DynaCompMeasurementReport RunFixture(const TestSupport::DynaCompFixtureConfig &config) {
    const TestSupport::NodalysInUse nodalys_in_use;
    const TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(config);

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(fixture.Circuit);
    if (!op_run.Result.has_value()) {
        FAIL("Operating point failed for " << config.OtaModel << ": " << op_run.Result.error());
    }

    const Core::TransientSettings settings{.StopTime = config.StopTime, .TimeStep = config.TimeStep};
    const Core::TransientRun tran_run = Core::RunTransient(fixture.Circuit, settings);
    if (!tran_run.Result.has_value()) {
        FAIL("Transient failed for " << config.OtaModel << ": " << tran_run.Result.error());
    }
    REQUIRE(tran_run.Result->IsComplete);

    return TestSupport::BuildMeasurementReport(config, *op_run.Result, *tran_run.Result);
}

/**
 * @brief   Prints a structured simulation observation summary for one fixture run.
 */
void PrintReport(const TestSupport::DynaCompMeasurementReport &report) {
    const TestSupport::DynaCompFixtureConfig &cfg = report.Config;
    std::cout << std::fixed << std::setprecision(6);
    std::cout << "=== Synthetic 9 V OTA Compressor Simulation Observation (" << cfg.OtaModel
              << ", lin_diodes=" << (cfg.LinearizingDiodes ? "true" : "false") << ") ===\n"
              << "Note: simulation observations only, not hardware calibration.\n"
              << "Backend: " << cfg.BackendName << " | IC: " << cfg.InitialConditionMode
              << " | StopTime=" << cfg.StopTime << " s | TimeStep=" << cfg.TimeStep << " s | Window=["
              << cfg.WindowStart << ", " << cfg.WindowEnd << "] s | Samples=" << report.SampleCount
              << " (window=" << report.WindowSampleCount << ")\n"
              << "Stimulus: " << cfg.InputFrequencyHz << " Hz, " << cfg.InputAmplitudeVolts
              << " V pk | Vsupply=" << cfg.SupplyVoltage << " V | Rload=" << report.LoadResistanceOhms << " Ohm\n"
              << "Controls: RV1=" << cfg.SustainWiper << " RV2=" << cfg.LevelWiper << " RV3=" << cfg.TrimWiper
              << " RV4=" << cfg.AttackWiper << " RV5=" << cfg.ReleaseWiper << " RV6=" << cfg.ToneWiper
              << " RV7=" << cfg.BlendWiper << " SW1_throwB=" << cfg.IsAttackSwitchThrowB
              << " SW2_closed=" << cfg.IsBrightSwitchClosed << " SW3_bypass=" << cfg.IsBypassed << "\n"
              << "Rails: VDD=" << report.Vdd << " V | VREF=" << report.Vref << " V | VMID=" << report.Vmid << " V\n"
              << "Q1 bias: Vb=" << report.Q1Bias.Vb << " V | Ve=" << report.Q1Bias.Ve << " V | Vc=" << report.Q1Bias.Vc
              << " V | Vbe=" << report.Q1Bias.Vbe << " V | Vce=" << report.Q1Bias.Vce
              << " V | Ic=" << report.Q1Bias.Ic * 1.0e6 << " uA\n"
              << "OTA OP: Vin+=" << report.OtaOp.VinPos << " V | Vin-=" << report.OtaOp.VinNeg
              << " V | Vd=" << report.OtaOp.Vd << " V | V_IABC=" << report.OtaOp.Viabc
              << " V | Vout=" << report.OtaOp.Vout << " V | I_IABC=" << report.OtaOp.Iiabc * 1.0e6
              << " uA | KCL_sum=" << std::scientific << report.OtaOp.KclSum << std::fixed << " A\n";

    auto print_row = [](const char *name, const char *unit, const double scale, const TestSupport::SignalStats &s) {
        std::cout << "  " << std::setw(8) << std::left << name << std::right << " dc=" << std::setw(11) << s.Dc * scale
                  << " " << unit << " min=" << std::setw(11) << s.Min * scale << " max=" << std::setw(11)
                  << s.Max * scale << " pkpk=" << std::setw(11) << s.PeakToPeak * scale << " mean=" << std::setw(11)
                  << s.WindowMean * scale << " ac_rms=" << std::setw(11) << s.AcRms * scale << "\n";
    };

    print_row("IABC_I", "uA", 1.0e6, report.IabcCurrent);
    print_row("IABC_V", "V", 1.0, report.IabcNodeVoltage);
    print_row("ENV", "V", 1.0, report.EnvVoltage);
    print_row("RECT", "V", 1.0, report.RectVoltage);
    print_row("DRY", "V", 1.0, report.DryVoltage);
    print_row("WET", "V", 1.0, report.WetVoltage);
    print_row("FX_OUT", "V", 1.0, report.FxOutVoltage);
}

} // namespace

TEST_CASE("Synthetic 9 V OTA compressor smoke test checks OP, rails, KCL, traces, and matched OTA swap",
          "[ota][dyna_comp]") {
    TestSupport::DynaCompFixtureConfig ca_config{};
    ca_config.OtaModel = "CA3080";
    ca_config.StopTime = 10.0e-3;
    ca_config.TimeStep = 50.0e-6;
    ca_config.WindowStart = 5.0e-3;
    ca_config.WindowEnd = 10.0e-3;

    TestSupport::DynaCompFixtureConfig lm_config = ca_config;
    lm_config.OtaModel = "LM13700";

    const TestSupport::DynaCompMeasurementReport ca_report = RunFixture(ca_config);
    const TestSupport::DynaCompMeasurementReport lm_report = RunFixture(lm_config);

    for (const TestSupport::DynaCompMeasurementReport *report : {&ca_report, &lm_report}) {
        // Supply after Schottky protection diode stays below 9 V and above 8 V.
        CHECK(report->Vdd > 8.0);
        CHECK(report->Vdd < ca_config.SupplyVoltage);
        CHECK(report->Vref > 2.0);
        CHECK(report->Vref < 3.0);
        CHECK_THAT(report->Vmid, WithinAbs(0.5 * report->Vdd, 0.05));

        // Q1 emitter follower sits in forward active bias.
        CHECK(report->Q1Bias.Vbe > 0.45);
        CHECK(report->Q1Bias.Vbe < 0.85);
        CHECK(report->Q1Bias.Vce > 4.0);
        CHECK(report->Q1Bias.Ic > 50.0e-6);

        // Exact six-terminal OTA KCL holds at the operating point.
        CHECK_THAT(report->OtaOp.KclSum, WithinAbs(0.0, 1.0e-12));

        // All required traces remain finite across the measurement window.
        CHECK(report->SampleCount > 10);
        CHECK(report->WindowSampleCount > 10);
        CheckStatsFinite(report->IabcCurrent, "IABC current");
        CheckStatsFinite(report->IabcNodeVoltage, "IABC voltage");
        CheckStatsFinite(report->EnvVoltage, "ENV");
        CheckStatsFinite(report->RectVoltage, "RECT");
        CheckStatsFinite(report->DryVoltage, "DRY");
        CheckStatsFinite(report->WetVoltage, "WET");
        CheckStatsFinite(report->FxOutVoltage, "FX_OUT");
    }

    // With identical external bias networks, LM13700 has the higher I_ABC pin voltage drop and lower bias current.
    CHECK(lm_report.OtaOp.Viabc > ca_report.OtaOp.Viabc + 0.35);
    CHECK(ca_report.OtaOp.Iiabc > lm_report.OtaOp.Iiabc);
    CHECK(ca_report.IabcCurrent.WindowMean > lm_report.IabcCurrent.WindowMean);
}

TEST_CASE("Synthetic 9 V OTA compressor 250 ms CA3080 vs LM13700 comparison", "[dyna_comp][.long]") {
    TestSupport::DynaCompFixtureConfig ca_config{};
    ca_config.OtaModel = "CA3080";
    ca_config.InputFrequencyHz = 440.0;
    ca_config.InputAmplitudeVolts = 0.15;
    ca_config.StopTime = 0.250;
    ca_config.TimeStep = 20.0e-6;
    ca_config.WindowStart = 0.200;
    ca_config.WindowEnd = 0.250;

    TestSupport::DynaCompFixtureConfig lm_config = ca_config;
    lm_config.OtaModel = "LM13700";

    const TestSupport::DynaCompMeasurementReport ca_report = RunFixture(ca_config);
    const TestSupport::DynaCompMeasurementReport lm_report = RunFixture(lm_config);

    PrintReport(ca_report);
    PrintReport(lm_report);

    CHECK_THAT(ca_report.OtaOp.KclSum, WithinAbs(0.0, 1.0e-12));
    CHECK_THAT(lm_report.OtaOp.KclSum, WithinAbs(0.0, 1.0e-12));
    CHECK(ca_report.WindowSampleCount > 100);
    CHECK(lm_report.WindowSampleCount > 100);
    CHECK(lm_report.OtaOp.Viabc > ca_report.OtaOp.Viabc);
    CHECK(ca_report.IabcCurrent.WindowMean > lm_report.IabcCurrent.WindowMean);
}

TEST_CASE("Dyna Comp fixture matches audio band with CA3080 parasitic capacitances enabled",
          "[ota][bandwidth][parasitics]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    TestSupport::DynaCompFixtureConfig config{};
    config.OtaModel = "CA3080";
    const TestSupport::DynaCompFixtureCircuit base = TestSupport::BuildDynaCompFixture(config);
    const TestSupport::DynaCompFixtureCircuit cap = TestSupport::BuildDynaCompFixture(config);

    for (const std::unique_ptr<Core::Component> &part : cap.Components) {
        if (part->GetName() == "U1") {
            auto &ota = static_cast<Core::Ota &>(*part);
            Core::OtaParameters params = ota.GetParameters();
            params.InputCapacitance = 3.6e-12;
            params.OutputCapacitance = 5.6e-12;
            ota.SetCustomParameters(params);
            break;
        }
    }

    const Core::OperatingPointRun op_base = Core::RunOperatingPoint(base.Circuit);
    const Core::OperatingPointRun op_cap = Core::RunOperatingPoint(cap.Circuit);
    REQUIRE(op_base.Result.has_value());
    REQUIRE(op_cap.Result.has_value());
    const double base_out = op_base.Result->NodeVoltages[TestSupport::DynaCompNodes::OTA_OUT];
    const double cap_out = op_cap.Result->NodeVoltages[TestSupport::DynaCompNodes::OTA_OUT];
    CHECK_THAT(cap_out, WithinAbs(base_out, 1.0e-9));

    const Core::ACSweepSettings ac_settings{.StartFrequency = 20.0, .StopFrequency = 20.0e3, .PointsPerDecade = 10};
    const Core::ACSweepRun ac_base = Core::RunACSweep(base.Circuit, ac_settings);
    const Core::ACSweepRun ac_cap = Core::RunACSweep(cap.Circuit, ac_settings);
    REQUIRE(ac_base.Result.has_value());
    REQUIRE(ac_cap.Result.has_value());
    const auto &base_mag = ac_base.Result->NodeMagnitudesDecibels[TestSupport::DynaCompNodes::FX_OUT];
    const auto &cap_mag = ac_cap.Result->NodeMagnitudesDecibels[TestSupport::DynaCompNodes::FX_OUT];
    REQUIRE(base_mag.size() == cap_mag.size());
    for (std::size_t i = 0; i < base_mag.size(); ++i) {
        CHECK_THAT(cap_mag[i] - base_mag[i], WithinAbs(0.0, 0.05));
    }
}

TEST_CASE("Dyna Comp fixture converges with explicit LM13700 diode bias current", "[ota][linearization][diode_bias]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    TestSupport::DynaCompFixtureConfig config{};
    config.OtaModel = "LM13700";
    const TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(config);
    for (const std::unique_ptr<Core::Component> &part : fixture.Components) {
        if (part->GetName() == "U1") {
            auto &ota = static_cast<Core::Ota &>(*part);
            Core::OtaParameters params = ota.GetParameters();
            params.DiodeBiasCurrent = 500.0e-6;
            params.LinearizingDiodes = false;
            ota.SetCustomParameters(params);
            break;
        }
    }
    const Core::OperatingPointRun op = Core::RunOperatingPoint(fixture.Circuit);
    REQUIRE(op.Result.has_value());
    CHECK(std::isfinite(op.Result->NodeVoltages[TestSupport::DynaCompNodes::OTA_OUT]));

    const Core::ACSweepRun ac =
        Core::RunACSweep(fixture.Circuit, {.StartFrequency = 20.0, .StopFrequency = 20.0e3, .PointsPerDecade = 5});
    REQUIRE(ac.Result.has_value());
    for (const double mag : ac.Result->NodeMagnitudesDecibels[TestSupport::DynaCompNodes::FX_OUT]) {
        CHECK(std::isfinite(mag));
    }
}

TEST_CASE("Dyna Comp balance trim responds to native OTA input offset and bias currents", "[ota][offset][bias]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    auto run_with = [](const double trim_wiper, const double v_os, const double i_b, const double i_os) {
        TestSupport::DynaCompFixtureConfig config{};
        config.OtaModel = "CA3080";
        config.TrimWiper = trim_wiper;
        const TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(config);
        for (const std::unique_ptr<Core::Component> &part : fixture.Components) {
            if (part->GetName() == "U1") {
                auto &ota = static_cast<Core::Ota &>(*part);
                Core::OtaParameters params = ota.GetParameters();
                params.InputOffsetVoltage = v_os;
                params.InputBiasCurrent = i_b;
                params.InputOffsetCurrent = i_os;
                ota.SetCustomParameters(params);
                break;
            }
        }
        const Core::OperatingPointRun op = Core::RunOperatingPoint(fixture.Circuit);
        REQUIRE(op.Result.has_value());
        const double kcl = TestSupport::FindOpCurrent(*op.Result, "U1.INP").value_or(1.0)
                         + TestSupport::FindOpCurrent(*op.Result, "U1.INN").value_or(1.0)
                         + TestSupport::FindOpCurrent(*op.Result, "U1.IABC").value_or(1.0)
                         + TestSupport::FindOpCurrent(*op.Result, "U1.VDD").value_or(1.0)
                         + TestSupport::FindOpCurrent(*op.Result, "U1.VEE").value_or(1.0)
                         + TestSupport::FindOpCurrent(*op.Result, "U1.OUT").value_or(1.0);
        CHECK_THAT(kcl, WithinAbs(0.0, 1.0e-12));
        return op.Result->NodeVoltages[TestSupport::DynaCompNodes::OTA_OUT];
    };

    const double out_nom = run_with(0.5, 0.0, 0.0, 0.0);
    // CA3080 typical (0.4 mV, 2 uA, 0.1 uA) and max bound (5 mV, 5 uA, 0.6 uA) shift OTA_OUT cleanly.
    const double out_typ_pos = run_with(0.5, +0.4e-3, 2.0e-6, +0.1e-6);
    const double out_typ_neg = run_with(0.5, -0.4e-3, 2.0e-6, -0.1e-6);
    const double out_max_pos = run_with(0.5, +5.0e-3, 5.0e-6, +0.6e-6);
    const double out_max_neg = run_with(0.5, -5.0e-3, 5.0e-6, -0.6e-6);
    CHECK(out_typ_pos > out_nom);
    CHECK(out_typ_neg < out_nom);
    CHECK(out_max_pos > out_typ_pos);
    CHECK(out_max_neg < out_typ_neg);

    // RV3 trim spans above and below nominal even under worst-case +/-5 mV offset.
    const double out_trim_low = run_with(0.0, +5.0e-3, 5.0e-6, +0.6e-6);
    const double out_trim_high = run_with(1.0, -5.0e-3, 5.0e-6, -0.6e-6);
    CHECK(out_trim_low < out_nom);
    CHECK(out_trim_high > out_nom);
}

TEST_CASE("Dyna Comp noise analysis reports calibrated CA3080 contribution without changing transient audio",
          "[ota][noise]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    auto build_with_noise = [](const double noise_density) {
        TestSupport::DynaCompFixtureConfig config{};
        config.OtaModel = "CA3080";
        config.StopTime = 2.0e-3;
        config.TimeStep = 50.0e-6;
        TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(config);
        for (const std::unique_ptr<Core::Component> &part : fixture.Components) {
            if (part->GetName() == "U1") {
                auto &ota = static_cast<Core::Ota &>(*part);
                Core::OtaParameters params = ota.GetParameters();
                params.NoiseDensityVPerSqrtHz = noise_density;
                ota.SetCustomParameters(params);
                break;
            }
        }
        return fixture;
    };

    const TestSupport::DynaCompFixtureCircuit base = build_with_noise(0.0);
    const TestSupport::DynaCompFixtureCircuit noisy = build_with_noise(20.0e-9);
    const Core::NoiseSettings noise_settings{
        .OutputNode = TestSupport::DynaCompNodes::FX_OUT,
        .InputSource = "Vin1",
        .StartFrequency = 20.0,
        .StopFrequency = 20.0e3,
        .PointsPerDecade = 20,
    };

    const Core::NoiseRun run_base = Core::RunNoise(base.Circuit, noise_settings);
    const Core::NoiseRun run_noisy = Core::RunNoise(noisy.Circuit, noise_settings);
    REQUIRE(run_base.Result.has_value());
    REQUIRE(run_noisy.Result.has_value());

    const auto find_u1 = [](const Core::Noise &n) -> const Core::NoiseContribution * {
        for (const Core::NoiseContribution &c : n.Contributions) {
            if (c.Name == "U1") {
                return &c;
            }
        }
        return nullptr;
    };
    CHECK(find_u1(*run_base.Result) == nullptr);
    const Core::NoiseContribution *u1 = find_u1(*run_noisy.Result);
    REQUIRE(u1 != nullptr);
    // Matches #414 Study 2 projection (~16.54 uV rms at FX_OUT for 20 nV/rtHz @ 500 uA, I_ABC ~ 27.6 uA).
    CHECK_THAT(u1->OutputTotal * 1.0e6, WithinAbs(16.54, 1.5));
    CHECK(run_noisy.Result->OutputTotal > run_base.Result->OutputTotal);

    const Core::TransientSettings tran_settings{.StopTime = 2.0e-3, .TimeStep = 50.0e-6};
    const Core::TransientRun tran_base = Core::RunTransient(base.Circuit, tran_settings);
    const Core::TransientRun tran_noisy = Core::RunTransient(noisy.Circuit, tran_settings);
    REQUIRE(tran_base.Result.has_value());
    REQUIRE(tran_noisy.Result.has_value());
    REQUIRE(tran_base.Result->NodeVoltages[TestSupport::DynaCompNodes::FX_OUT].size()
            == tran_noisy.Result->NodeVoltages[TestSupport::DynaCompNodes::FX_OUT].size());
    for (std::size_t i = 0; i < tran_base.Result->NodeVoltages[TestSupport::DynaCompNodes::FX_OUT].size(); ++i) {
        CHECK_THAT(tran_noisy.Result->NodeVoltages[TestSupport::DynaCompNodes::FX_OUT][i],
                   WithinAbs(tran_base.Result->NodeVoltages[TestSupport::DynaCompNodes::FX_OUT][i], 0.0));
    }
}
