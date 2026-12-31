/**
 * @file    ota_nonidealities_study_tests.cpp
 * @brief   Synthetic feasibility study tests for OTA input offset, noise floor, temperature drift, and part-to-part
 *          variation on the 9 V CA3080 Dyna Comp fixture.
 * @details The study is hidden from the default and CI runs; run it with imcsim-tests "[.study]".
 */

#include "circuit/components/ota.h"
#include "circuit/components/voltage_source.h"
#include "dyna_comp_fixture.h"
#include "nodalys_in_use.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

/// Extra node inserted strictly between the external bias network (`OTA_P`) and `U1.IN+` for synthetic offset tests.
constexpr int OTA_P_OFFSET_NODE = 48;
/// Reference Kelvin offset matching Nodalys `CELSIUS_TO_KELVIN`.
constexpr double CELSIUS_TO_KELVIN = 273.15;
/// Nominal SPICE temperature in degrees Celsius.
constexpr double NOMINAL_TEMP_C = 27.0;
/// Nominal SPICE temperature in Kelvin.
constexpr double NOMINAL_TEMP_K = NOMINAL_TEMP_C + CELSIUS_TO_KELVIN;
/// Typical silicon Vbe temperature coefficient used as a sensitivity estimate for the CA3080 1-Vbe bias pin (V/K).
constexpr double BIAS_DROP_TEMPCO_V_PER_K = -2.0e-3;
/// Reference bias current in Amperes for datasheet-level input noise density quotes.
constexpr double NOISE_REF_IABC_AMPS = 500.0e-6;
/// Audio-band lower integration limit in Hertz.
constexpr double NOISE_START_HZ = 20.0;
/// Audio-band upper integration limit in Hertz.
constexpr double NOISE_STOP_HZ = 20.0e3;
/// Logarithmic sweep density for noise and AC sensitivity sweeps.
constexpr int NOISE_POINTS_PER_DECADE = 20;
/// Probe frequency for single-tone gain comparisons across temperature and spread corners.
constexpr double GAIN_PROBE_HZ = 1000.0;
/// Maximum number of top noise contributors printed in the summary table.
constexpr std::size_t MAX_TOP_CONTRIBUTORS = 10;

/**
 * @struct  OffsetFixture
 * @brief   Owns the base compressor fixture plus a series input-offset source driving `U1.IN+`.
 */
struct OffsetFixture {
    TestSupport::DynaCompFixtureCircuit Base;
    std::unique_ptr<Core::VoltageSource> OffsetSource;
    std::unique_ptr<Core::VoltageSource> AcVinOverride;
    Core::Circuit Circuit;
};

/**
 * @struct  OffsetRow
 * @brief   Captured DC operating-point response for one `(RV3 wiper, Vos)` combination.
 */
struct OffsetRow {
    double TrimWiper = 0.0;
    double OffsetMv = 0.0;
    double VdMv = 0.0;
    double IabcUa = 0.0;
    double OtaOutV = 0.0;
    double Q2VbV = 0.0;
    double Q2VcV = 0.0;
    double Q2VeV = 0.0;
    double Q2VbeV = 0.0;
    double Q2IcUa = 0.0;
};

/**
 * @struct  TempRow
 * @brief   Captured DC operating-point and 1 kHz gain response for one temperature sensitivity point.
 */
struct TempRow {
    double TempC = 0.0;
    bool IncludeOtaDrift = false;
    double VddV = 0.0;
    double VrefV = 0.0;
    double Q1VbeV = 0.0;
    double Q2IcUa = 0.0;
    double IabcV = 0.0;
    double IabcUa = 0.0;
    double VdMv = 0.0;
    double OtaOutV = 0.0;
    double KgmPerV = 0.0;
    double GmMs = 0.0;
    double Gain1kDb = 0.0;
};

/**
 * @struct  SpreadCorner
 * @brief   One named parameter perturbation around the nominal CA3080 model.
 */
struct SpreadCorner {
    std::string_view Label;
    double KgmScale = 1.0;
    double BiasDropDeltaV = 0.0;
    double OutputResistanceOhms = 50.0e6;
};

/**
 * @struct  SpreadRow
 * @brief   Quiescent DC, small-signal 1 kHz gain, and closed-loop transient RMS for one OTA spread corner.
 */
struct SpreadRow {
    std::string_view Label;
    double IabcUa = 0.0;
    double OtaOutV = 0.0;
    double Q2IcUa = 0.0;
    double QuiescentGainDb = 0.0;
    double WetRmsV = 0.0;
    double FxOutRmsV = 0.0;
};

/**
 * @struct  OtaNoiseEstimate
 * @brief   Analytical output noise projection for one reference density and bias current.
 */
struct OtaNoiseEstimate {
    double IabcUa = 0.0;
    double RefDensityNvRtHz = 0.0;
    double ScaledDensityNvRtHz = 0.0;
    double AddedOutUvRms = 0.0;
    double TotalOutUvRms = 0.0;
    double DeltaDb = 0.0;
};

Core::Ota *FindOtaPart(const TestSupport::DynaCompFixtureCircuit &fixture) {
    for (const std::unique_ptr<Core::Component> &part : fixture.Components) {
        if (part->GetName() == "U1") {
            return static_cast<Core::Ota *>(part.get());
        }
    }
    return nullptr;
}

Core::OtaParameters NominalCa3080Parameters() {
    const Core::OtaModel *model = Core::FindOtaModel(Core::ComponentType::OTA, "CA3080");
    REQUIRE(model != nullptr);
    return model->Parameters;
}

OffsetFixture BuildOffsetFixture(const TestSupport::DynaCompFixtureConfig &config,
                                 const double offset_volts,
                                 const bool drive_from_offset_source) {
    using N = TestSupport::DynaCompNodes;
    OffsetFixture built;
    built.Base = TestSupport::BuildDynaCompFixture(config);

    built.OffsetSource = std::make_unique<Core::VoltageSource>();
    built.OffsetSource->SetName("Vos");
    if (drive_from_offset_source) {
        built.OffsetSource->SetSourceType(Core::Source::SourceType::AC);
        built.OffsetSource->SetAC(
            {.Amplitude = 0.0, .Frequency = GAIN_PROBE_HZ, .Offset = offset_volts, .Magnitude = 1.0});
    } else {
        built.OffsetSource->SetSourceType(Core::Source::SourceType::DC);
        built.OffsetSource->SetValue(offset_volts);
    }

    if (drive_from_offset_source) {
        built.AcVinOverride = std::make_unique<Core::VoltageSource>();
        built.AcVinOverride->SetName("Vin1");
        built.AcVinOverride->SetSourceType(Core::Source::SourceType::DC);
        built.AcVinOverride->SetValue(0.0);
    }

    for (const Core::CircuitEntry &entry : built.Base.Circuit.GetEntries()) {
        std::vector<int> nodes = entry.Nodes;
        const Core::Component *part = entry.Part;
        if (part->GetName() == "U1") {
            nodes[0] = OTA_P_OFFSET_NODE;
        } else if (drive_from_offset_source && part->GetName() == "Vin1") {
            part = built.AcVinOverride.get();
        }
        built.Circuit.Add(*part, nodes);
    }
    // Positive offset raises U1.IN+ above external node OTA_P: V(IN+) - V(OTA_P) = +offset_volts.
    built.Circuit.Add(*built.OffsetSource, {OTA_P_OFFSET_NODE, N::OTA_P});
    return built;
}

double FindLastNodeMagnitudeDb(const Core::ACSweep &sweep, const int node) {
    const auto idx = static_cast<std::size_t>(node);
    REQUIRE(idx < sweep.NodeMagnitudesDecibels.size());
    REQUIRE_FALSE(sweep.NodeMagnitudesDecibels[idx].empty());
    return sweep.NodeMagnitudesDecibels[idx].back();
}

double MeasureGain1kDb(const Core::Circuit &circuit, const int output_node) {
    const Core::ACSweepSettings settings{.StartFrequency = 100.0, .StopFrequency = GAIN_PROBE_HZ, .PointsPerDecade = 1};
    const Core::ACSweepRun run = Core::RunACSweep(circuit, settings);
    REQUIRE(run.Result.has_value());
    const double mag_db = FindLastNodeMagnitudeDb(*run.Result, output_node);
    REQUIRE(std::isfinite(mag_db));
    return mag_db;
}

OffsetRow MeasureOffsetPoint(const double trim_wiper, const double offset_volts) {
    using N = TestSupport::DynaCompNodes;
    TestSupport::DynaCompFixtureConfig config{};
    config.OtaModel = "CA3080";
    config.TrimWiper = trim_wiper;

    const OffsetFixture fixture = BuildOffsetFixture(config, offset_volts, false);
    const Core::OperatingPointRun run = Core::RunOperatingPoint(fixture.Circuit);
    REQUIRE(run.Result.has_value());

    const Core::OperatingPoint &op = *run.Result;
    const double v_in_p = op.NodeVoltages[OTA_P_OFFSET_NODE];
    const double v_in_n = op.NodeVoltages[N::OTA_N];
    const double q2_vb = op.NodeVoltages[N::OTA_OUT];
    const double q2_vc = op.NodeVoltages[N::PHASE_C];
    const double q2_ve = op.NodeVoltages[N::PHASE_E];
    return {
        .TrimWiper = trim_wiper,
        .OffsetMv = offset_volts * 1.0e3,
        .VdMv = (v_in_p - v_in_n) * 1.0e3,
        .IabcUa = TestSupport::FindOpCurrent(op, "U1.IABC").value_or(0.0) * 1.0e6,
        .OtaOutV = q2_vb,
        .Q2VbV = q2_vb,
        .Q2VcV = q2_vc,
        .Q2VeV = q2_ve,
        .Q2VbeV = q2_vb - q2_ve,
        .Q2IcUa = TestSupport::FindOpCurrent(op, "Q2.C").value_or(0.0) * 1.0e6,
    };
}

void PrintOffsetTable(const std::vector<OffsetRow> &rows) {
    std::cout << "\n=== Study 1: CA3080 Input Offset & RV3 Trim Authority (9 V Dyna Comp) ===\n"
              << std::left << std::setw(7) << "RV3" << std::right << std::setw(10) << "Vos_mV" << std::setw(10)
              << "Vd_mV" << std::setw(11) << "Iabc_uA" << std::setw(11) << "OTA_OUT_V" << std::setw(10) << "Q2_Vc_V"
              << std::setw(10) << "Q2_Ve_V" << std::setw(10) << "Q2_Vbe_V" << std::setw(11) << "Q2_Ic_uA" << "\n";
    std::cout << std::fixed << std::setprecision(4);
    for (const OffsetRow &r : rows) {
        std::cout << std::left << std::setw(7) << std::setprecision(2) << r.TrimWiper << std::right
                  << std::setprecision(3) << std::setw(10) << r.OffsetMv << std::setw(10) << r.VdMv << std::setw(11)
                  << r.IabcUa << std::setprecision(4) << std::setw(11) << r.OtaOutV << std::setw(10) << r.Q2VcV
                  << std::setw(10) << r.Q2VeV << std::setw(10) << r.Q2VbeV << std::setprecision(3) << std::setw(11)
                  << r.Q2IcUa << "\n";
    }
}

double IntegrateTransferSquared(const std::vector<double> &freqs, const std::vector<double> &mags) {
    double integral = 0.0;
    for (std::size_t i = 1; i < freqs.size(); ++i) {
        const double df = freqs[i] - freqs[i - 1];
        const double y0 = mags[i - 1] * mags[i - 1];
        const double y1 = mags[i] * mags[i];
        integral += 0.5 * (y0 + y1) * df;
    }
    return integral;
}

std::vector<double> ExtractNodeMagnitudes(const Core::ACSweep &sweep, const int node) {
    const auto idx = static_cast<std::size_t>(node);
    REQUIRE(idx < sweep.NodeMagnitudesDecibels.size());
    std::vector<double> mags;
    mags.reserve(sweep.NodeMagnitudesDecibels[idx].size());
    for (const double db : sweep.NodeMagnitudesDecibels[idx]) {
        mags.push_back(std::pow(10.0, db / 20.0));
    }
    return mags;
}

void PrintNoiseContributors(const Core::Noise &noise) {
    std::cout << "\n=== Study 2: AC Noise Floor (20 Hz..20 kHz, Vin1 -> FX_OUT) ===\n"
              << std::fixed << std::setprecision(3) << "Integrated output noise: " << noise.OutputTotal * 1.0e6
              << " uV rms | Input-referred noise: " << noise.InputTotal * 1.0e6 << " uV rms\n"
              << "Top noise contributors:\n"
              << std::left << std::setw(10) << "Part" << std::right << std::setw(14) << "Out_uVrms" << std::setw(10)
              << "Share_%" << "\n";
    const double total_var = noise.OutputTotal * noise.OutputTotal;
    const std::size_t limit = std::min(MAX_TOP_CONTRIBUTORS, noise.Contributions.size());
    for (std::size_t i = 0; i < limit; ++i) {
        const Core::NoiseContribution &c = noise.Contributions[i];
        const double share_pct = total_var > 0.0 ? 100.0 * (c.OutputTotal * c.OutputTotal) / total_var : 0.0;
        std::cout << std::left << std::setw(10) << c.Name << std::right << std::setw(14) << c.OutputTotal * 1.0e6
                  << std::setw(10) << std::setprecision(2) << share_pct << std::setprecision(3) << "\n";
    }
}

double ComputePassiveAndBjtNoiseUvRms(const Core::Noise &noise) {
    double var_sum = 0.0;
    for (const Core::NoiseContribution &c : noise.Contributions) {
        if (c.Name == "U2A" || c.Name == "U2B") {
            continue;
        }
        var_sum += c.OutputTotal * c.OutputTotal;
    }
    return std::sqrt(var_sum) * 1.0e6;
}

void PrintOtaNoiseProjections(const std::vector<OtaNoiseEstimate> &rows,
                              const double rms_transfer_gain,
                              const double non_opamp_floor_uv,
                              const char *label) {
    std::cout << "\nAnalytical OTA input-referred noise projection [" << label
              << "] (sqrt(integral |H_ota(f)|^2 df) = " << std::setprecision(2) << rms_transfer_gain << " sqrt(Hz)):\n"
              << std::right << std::setw(9) << "Iabc_uA" << std::setw(15) << "Ref500uA_nV" << std::setw(15)
              << "Scaled_nV/rtHz" << std::setw(14) << "OTA_uVrms" << std::setw(14) << "RSS_uVrms" << std::setw(10)
              << "Delta_dB" << std::setw(14) << "NoOp_dB" << "\n";
    for (const OtaNoiseEstimate &r : rows) {
        const double non_opamp_total_uv = std::hypot(non_opamp_floor_uv, r.AddedOutUvRms);
        const double no_op_db =
            non_opamp_floor_uv > 0.0 ? 20.0 * std::log10(non_opamp_total_uv / non_opamp_floor_uv) : 0.0;
        std::cout << std::fixed << std::right << std::setprecision(2) << std::setw(9) << r.IabcUa
                  << std::setprecision(1) << std::setw(15) << r.RefDensityNvRtHz << std::setprecision(2)
                  << std::setw(15) << r.ScaledDensityNvRtHz << std::setw(14) << r.AddedOutUvRms << std::setw(14)
                  << r.TotalOutUvRms << std::setprecision(3) << std::setw(10) << r.DeltaDb << std::setw(14) << no_op_db
                  << "\n";
    }
}

TempRow MeasureTemperaturePoint(const double temp_c, const bool include_ota_drift) {
    using N = TestSupport::DynaCompNodes;
    TestSupport::DynaCompFixtureConfig config{};
    config.OtaModel = "CA3080";
    const TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(config);
    REQUIRE(fixture.Circuit.GetSolverOptions().NominalTemperatureCelsius == NOMINAL_TEMP_C);

    Core::Ota *ota = FindOtaPart(fixture);
    REQUIRE(ota != nullptr);
    Core::OtaParameters params = NominalCa3080Parameters();
    if (!include_ota_drift) {
        params.BiasPinDropTempco = 0.0;
        ota->SetCustomParameters(params);
    }

    const Core::ParameterValue temp_param{.Part = "", .Value = temp_c};
    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(fixture.Circuit, temp_param);
    REQUIRE(op_run.Result.has_value());
    const Core::OperatingPoint &op = *op_run.Result;

    const Core::ACSweepSettings ac_settings{.StartFrequency = 100.0,
                                            .StopFrequency = GAIN_PROBE_HZ,
                                            .PointsPerDecade = 1};
    const Core::ACSweepRun ac_run = Core::RunACSweep(fixture.Circuit, ac_settings, temp_param);
    REQUIRE(ac_run.Result.has_value());
    const double gain_db = FindLastNodeMagnitudeDb(*ac_run.Result, N::FX_OUT);

    const double temp_k = temp_c + CELSIUS_TO_KELVIN;
    const double eff_kgm = params.TransconductancePerAmp * (NOMINAL_TEMP_K / temp_k);
    const double iabc_a = TestSupport::FindOpCurrent(op, "U1.IABC").value_or(0.0);
    return {
        .TempC = temp_c,
        .IncludeOtaDrift = include_ota_drift,
        .VddV = op.NodeVoltages[N::VDD],
        .VrefV = op.NodeVoltages[N::VREF],
        .Q1VbeV = op.NodeVoltages[N::Q1_B] - op.NodeVoltages[N::DRY_RAW],
        .Q2IcUa = TestSupport::FindOpCurrent(*op_run.Result, "Q2.C").value_or(0.0) * 1.0e6,
        .IabcV = op.NodeVoltages[N::IABC],
        .IabcUa = iabc_a * 1.0e6,
        .VdMv = (op.NodeVoltages[N::OTA_P] - op.NodeVoltages[N::OTA_N]) * 1.0e3,
        .OtaOutV = op.NodeVoltages[N::OTA_OUT],
        .KgmPerV = eff_kgm,
        .GmMs = eff_kgm * iabc_a * 1.0e3,
        .Gain1kDb = gain_db,
    };
}

void PrintTemperatureTable(const std::vector<TempRow> &rows) {
    std::cout << "\n=== Study 3: Temperature Drift (0, 27, 50 C; TNOM = 27 C) ===\n"
              << std::left << std::setw(14) << "Mode" << std::right << std::setw(7) << "T_C" << std::setw(9) << "VDD_V"
              << std::setw(9) << "Q1_Vbe" << std::setw(10) << "Q2_Ic_uA" << std::setw(9) << "Iabc_V" << std::setw(10)
              << "Iabc_uA" << std::setw(9) << "Vd_mV" << std::setw(10) << "OTA_OUT" << std::setw(8) << "k_gm"
              << std::setw(9) << "gm_mS" << std::setw(10) << "Gain1k_dB" << "\n";
    // Avoid unused constant warning now that CA3080 uses the model's native BiasPinDropTempco.
    (void)BIAS_DROP_TEMPCO_V_PER_K;
    for (const TempRow &r : rows) {
        std::cout << std::left << std::setw(14) << (r.IncludeOtaDrift ? "BJT+OTA_TC" : "BJT+OTA_noTC") << std::right
                  << std::fixed << std::setprecision(1) << std::setw(7) << r.TempC << std::setprecision(4)
                  << std::setw(9) << r.VddV << std::setw(9) << r.Q1VbeV << std::setprecision(2) << std::setw(10)
                  << r.Q2IcUa << std::setprecision(4) << std::setw(9) << r.IabcV << std::setprecision(3)
                  << std::setw(10) << r.IabcUa << std::setw(9) << r.VdMv << std::setprecision(4) << std::setw(10)
                  << r.OtaOutV << std::setprecision(2) << std::setw(8) << r.KgmPerV << std::setprecision(4)
                  << std::setw(9) << r.GmMs << std::setprecision(3) << std::setw(10) << r.Gain1kDb << "\n";
    }
}

SpreadRow MeasureSpreadCorner(const SpreadCorner &corner) {
    using N = TestSupport::DynaCompNodes;
    TestSupport::DynaCompFixtureConfig config{};
    config.OtaModel = "CA3080";
    config.StopTime = 10.0e-3;
    config.TimeStep = 100.0e-6;
    config.WindowStart = 5.0e-3;
    config.WindowEnd = 10.0e-3;

    const TestSupport::DynaCompFixtureCircuit fixture = TestSupport::BuildDynaCompFixture(config);
    Core::Ota *ota = FindOtaPart(fixture);
    REQUIRE(ota != nullptr);
    Core::OtaParameters params = NominalCa3080Parameters();
    params.TransconductancePerAmp *= corner.KgmScale;
    params.BiasPinDrop += corner.BiasDropDeltaV;
    params.OutputResistance = corner.OutputResistanceOhms;
    ota->SetCustomParameters(params);

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(fixture.Circuit);
    REQUIRE(op_run.Result.has_value());
    const double gain_db = MeasureGain1kDb(fixture.Circuit, N::FX_OUT);

    const Core::TransientSettings tran_settings{.StopTime = config.StopTime, .TimeStep = config.TimeStep};
    const Core::TransientRun tran_run = Core::RunTransient(fixture.Circuit, tran_settings);
    REQUIRE(tran_run.Result.has_value());
    REQUIRE(tran_run.Result->IsComplete);

    const TestSupport::DynaCompMeasurementReport report =
        TestSupport::BuildMeasurementReport(config, *op_run.Result, *tran_run.Result);
    return {
        .Label = corner.Label,
        .IabcUa = report.OtaOp.Iiabc * 1.0e6,
        .OtaOutV = report.OtaOp.Vout,
        .Q2IcUa = TestSupport::FindOpCurrent(*op_run.Result, "Q2.C").value_or(0.0) * 1.0e6,
        .QuiescentGainDb = gain_db,
        .WetRmsV = report.WetVoltage.AcRms,
        .FxOutRmsV = report.FxOutVoltage.AcRms,
    };
}

void PrintSpreadTable(const std::vector<SpreadRow> &rows) {
    std::cout << "\n=== Study 4: CA3080 Part-to-Part Parameter Spread ===\n"
              << std::left << std::setw(16) << "Corner" << std::right << std::setw(10) << "Iabc_uA" << std::setw(11)
              << "OTA_OUT_V" << std::setw(10) << "Q2_Ic_uA" << std::setw(12) << "Q_Gain1k_dB" << std::setw(11)
              << "Wet_RMS_V" << std::setw(11) << "Out_RMS_V" << "\n";
    for (const SpreadRow &r : rows) {
        std::cout << std::left << std::setw(16) << r.Label << std::right << std::fixed << std::setprecision(3)
                  << std::setw(10) << r.IabcUa << std::setprecision(4) << std::setw(11) << r.OtaOutV
                  << std::setprecision(2) << std::setw(10) << r.Q2IcUa << std::setprecision(3) << std::setw(12)
                  << r.QuiescentGainDb << std::setprecision(4) << std::setw(11) << r.WetRmsV << std::setw(11)
                  << r.FxOutRmsV << "\n";
    }
}

void CheckOffsetRowFinite(const OffsetRow &r) {
    CHECK(std::isfinite(r.VdMv));
    CHECK(std::isfinite(r.IabcUa));
    CHECK(std::isfinite(r.OtaOutV));
    CHECK(std::isfinite(r.Q2VcV));
    CHECK(std::isfinite(r.Q2VeV));
    CHECK(std::isfinite(r.Q2IcUa));
}

} // namespace

TEST_CASE("OTA study assesses input offset voltage and RV3 trim authority", "[ota][nonidealities][.study]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    constexpr std::array<double, 3> WIPERS = {0.0, 0.5, 1.0};
    constexpr std::array<double, 5> OFFSETS_V = {-5.0e-3, -0.4e-3, 0.0, 0.4e-3, 5.0e-3};

    std::vector<OffsetRow> rows;
    rows.reserve(WIPERS.size() * OFFSETS_V.size());
    for (const double wiper : WIPERS) {
        for (const double offset_v : OFFSETS_V) {
            const OffsetRow row = MeasureOffsetPoint(wiper, offset_v);
            CheckOffsetRowFinite(row);
            rows.push_back(row);
        }
    }

    PrintOffsetTable(rows);
    const OffsetRow repeat = MeasureOffsetPoint(0.5, 0.0);
    // Mid-wiper zero-offset row sits at index 7 (wiper index 1 * 5 + offset index 2).
    const OffsetRow &nom = rows[7];
    CHECK(repeat.OtaOutV == nom.OtaOutV);
    CHECK(repeat.Q2IcUa == nom.Q2IcUa);

    // Trim authority: moving RV3 from 0.0 to 1.0 shifts Vd monotonically.
    const double trim_span_mv = rows[12].VdMv - rows[2].VdMv;
    std::cout << std::fixed << std::setprecision(3) << "RV3 trim span (0.0 -> 1.0 at Vos=0): " << trim_span_mv
              << " mV | OTA_OUT shift for +/-0.4 mV: " << (rows[8].OtaOutV - rows[6].OtaOutV)
              << " V | for +/-5.0 mV: " << (rows[9].OtaOutV - rows[5].OtaOutV) << " V\n";
    CHECK(std::abs(trim_span_mv) > 0.5);
    CHECK(rows[9].OtaOutV > rows[5].OtaOutV);
    CHECK(rows[8].OtaOutV > rows[6].OtaOutV);
}

TEST_CASE("OTA study compares existing AC noise floor against analytical OTA noise", "[ota][nonidealities][.study]") {
    using N = TestSupport::DynaCompNodes;
    const TestSupport::NodalysInUse nodalys_in_use;
    TestSupport::DynaCompFixtureConfig config{};
    config.OtaModel = "CA3080";
    const TestSupport::DynaCompFixtureCircuit base = TestSupport::BuildDynaCompFixture(config);

    const Core::NoiseSettings noise_settings{.OutputNode = N::FX_OUT,
                                             .InputSource = "Vin1",
                                             .StartFrequency = NOISE_START_HZ,
                                             .StopFrequency = NOISE_STOP_HZ,
                                             .PointsPerDecade = NOISE_POINTS_PER_DECADE};
    const Core::NoiseRun noise_run = Core::RunNoise(base.Circuit, noise_settings);
    if (!noise_run.Result.has_value()) {
        FAIL("RunNoise failed on Dyna Comp fixture: " << noise_run.Result.error());
    }
    const Core::Noise &noise = *noise_run.Result;
    REQUIRE(std::isfinite(noise.OutputTotal));
    REQUIRE(noise.OutputTotal > 0.0);

    // Confirm OtaDevice currently contributes zero noise.
    const auto u1_it = std::ranges::find(noise.Contributions, "U1", &Core::NoiseContribution::Name);
    CHECK(u1_it == noise.Contributions.end());
    PrintNoiseContributors(noise);

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(base.Circuit);
    REQUIRE(op_run.Result.has_value());
    const double nominal_iabc_ua = TestSupport::FindOpCurrent(*op_run.Result, "U1.IABC").value_or(0.0) * 1.0e6;

    // Measure exact small-signal transfer |V(FX_OUT) / V(Vos)| for projecting input-referred OTA noise.
    const OffsetFixture probe = BuildOffsetFixture(config, 0.0, true);
    const Core::ACSweepSettings ac_settings{.StartFrequency = NOISE_START_HZ,
                                            .StopFrequency = NOISE_STOP_HZ,
                                            .PointsPerDecade = NOISE_POINTS_PER_DECADE};
    const Core::ACSweepRun ac_run = Core::RunACSweep(probe.Circuit, ac_settings);
    REQUIRE(ac_run.Result.has_value());
    const std::vector<double> mags = ExtractNodeMagnitudes(*ac_run.Result, N::FX_OUT);
    const double rms_transfer = std::sqrt(IntegrateTransferSquared(ac_run.Result->Frequencies, mags));
    REQUIRE(std::isfinite(rms_transfer));
    REQUIRE(rms_transfer > 0.0);

    const double floor_uv = noise.OutputTotal * 1.0e6;
    const double non_opamp_floor_uv = ComputePassiveAndBjtNoiseUvRms(noise);
    std::cout << std::fixed << std::setprecision(3)
              << "FX_OUT noise excluding U2A/U2B Boyle macromodels: " << non_opamp_floor_uv << " uV rms\n";

    // Also inspect noise at PHASE_E (OTA + Q2 stage, ahead of U2A/U2B macromodels).
    const Core::NoiseSettings phase_e_settings{.OutputNode = N::PHASE_E,
                                               .InputSource = "Vin1",
                                               .StartFrequency = NOISE_START_HZ,
                                               .StopFrequency = NOISE_STOP_HZ,
                                               .PointsPerDecade = NOISE_POINTS_PER_DECADE};
    const Core::NoiseRun phase_e_run = Core::RunNoise(base.Circuit, phase_e_settings);
    REQUIRE(phase_e_run.Result.has_value());
    std::cout << "PHASE_E total noise (before U2A/U2B): " << phase_e_run.Result->OutputTotal * 1.0e6
              << " uV rms | top contributor: " << phase_e_run.Result->Contributions.front().Name << " ("
              << phase_e_run.Result->Contributions.front().OutputTotal * 1.0e6 << " uV rms)\n";

    const std::array<double, 3> iabc_cases_ua = {8.0, nominal_iabc_ua, 28.0};
    const std::array<double, 3> ref_densities_nv = {10.0, 20.0, 30.0};
    std::vector<OtaNoiseEstimate> estimates;
    for (const double iabc_ua : iabc_cases_ua) {
        const double scale = std::sqrt((NOISE_REF_IABC_AMPS * 1.0e6) / iabc_ua);
        for (const double ref_nv : ref_densities_nv) {
            const double scaled_nv = ref_nv * scale;
            const double added_uv = scaled_nv * 1.0e-3 * rms_transfer;
            const double total_uv = std::hypot(floor_uv, added_uv);
            const double delta_db = 20.0 * std::log10(total_uv / floor_uv);
            estimates.push_back({iabc_ua, ref_nv, scaled_nv, added_uv, total_uv, delta_db});
        }
    }
    PrintOtaNoiseProjections(estimates, rms_transfer, non_opamp_floor_uv, "FX_OUT");
    CHECK(estimates.back().AddedOutUvRms > 0.0);
}

TEST_CASE("OTA study separates BJT thermal drift from unmodeled OTA temperature coefficients",
          "[ota][nonidealities][.study]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    constexpr std::array<double, 3> TEMPS_C = {0.0, 27.0, 50.0};

    std::vector<TempRow> rows;
    rows.reserve(TEMPS_C.size() * 2);
    for (const bool include_ota_drift : {false, true}) {
        for (const double temp_c : TEMPS_C) {
            const TempRow row = MeasureTemperaturePoint(temp_c, include_ota_drift);
            CHECK(std::isfinite(row.IabcUa));
            CHECK(std::isfinite(row.OtaOutV));
            CHECK(std::isfinite(row.Gain1kDb));
            rows.push_back(row);
        }
    }
    PrintTemperatureTable(rows);

    // At nominal 27 C, the unmodeled OTA drift offset is zero so both rows match identically.
    CHECK(rows[1].IabcUa == rows[4].IabcUa);
    CHECK(rows[1].Gain1kDb == rows[4].Gain1kDb);
    // Silicon Vbe decreases with rising temperature.
    CHECK(rows[2].Q1VbeV < rows[0].Q1VbeV);
    // Adding BiasPinDrop(T) ~ -2 mV/K increases I_ABC at 50 C relative to current simulator.
    CHECK(rows[5].IabcUa > rows[2].IabcUa);
    // Lower BiasPinDrop + 1/T transconductance law keeps k_gm strictly decreasing with T.
    CHECK(rows[5].KgmPerV < rows[3].KgmPerV);
}

TEST_CASE("OTA study sweeps CA3080 parameter spread across quiescent and compressed regimes",
          "[ota][nonidealities][.study]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    constexpr std::array<SpreadCorner, 7> CORNERS = {{
        {"Nominal", 1.0, 0.0, 50.0e6},
        {"k_gm -15%", 0.85, 0.0, 50.0e6},
        {"k_gm +15%", 1.15, 0.0, 50.0e6},
        {"Vbias -0.1V", 1.0, -0.1, 50.0e6},
        {"Vbias +0.1V", 1.0, 0.1, 50.0e6},
        {"Rout 25M", 1.0, 0.0, 25.0e6},
        {"Rout 100M", 1.0, 0.0, 100.0e6},
    }};

    std::vector<SpreadRow> rows;
    rows.reserve(CORNERS.size());
    for (const SpreadCorner &corner : CORNERS) {
        const SpreadRow row = MeasureSpreadCorner(corner);
        CHECK(std::isfinite(row.IabcUa));
        CHECK(std::isfinite(row.OtaOutV));
        CHECK(std::isfinite(row.QuiescentGainDb));
        CHECK(std::isfinite(row.FxOutRmsV));
        CHECK(row.FxOutRmsV > 0.0);
        rows.push_back(row);
    }
    PrintSpreadTable(rows);

    // Higher k_gm raises quiescent small-signal gain.
    CHECK(rows[2].QuiescentGainDb > rows[1].QuiescentGainDb);
    // Lower BiasPinDrop raises I_ABC and quiescent gain.
    CHECK(rows[3].IabcUa > rows[4].IabcUa);
    CHECK(rows[3].QuiescentGainDb > rows[4].QuiescentGainDb);
    // Larger OutputResistance increases open-loop stage gain slightly against R8 (150 kOhm).
    CHECK(rows[6].QuiescentGainDb > rows[5].QuiescentGainDb);
}
