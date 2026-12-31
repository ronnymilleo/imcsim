/**
 * @file    opamp_supply_psrr_study_tests.cpp
 * @brief   Synthetic study measuring Boyle op-amp supply currents, rail droop, power balance, and PSRR+/PSRR-
 *          for TL072 and OPA2134 stages under symmetric/asymmetric audio loads and finite-impedance supplies.
 * @details The study is hidden from the default and CI runs; run it with imcsim-tests "[.study]".
 */

#include "circuit/circuit.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr double RIPPLE_AMP_VOLTS = 0.1;

/**
 * @struct  RailConfig
 * @brief   Positive and negative supply rail voltages for one test bench configuration.
 */
struct RailConfig {
    const char *Label;
    double Vpos;
    double Vneg;
};

/**
 * @struct  LoadCase
 * @brief   Output load resistance and DC input voltage for a rail-current measurement.
 */
struct LoadCase {
    const char *Label;
    double LoadOhms;
    double InputVolts;
};

/**
 * @struct  RailMeasurement
 * @brief   Captured supply currents, ground-return KCL mismatch, and rail/load power.
 */
struct RailMeasurement {
    std::string_view Model;
    std::string_view Rail;
    std::string_view Load;
    double Vout = 0.0;
    double IvposMa = 0.0;
    double IvnegMa = 0.0;
    double IoutMa = 0.0;
    double KclLeakMa = 0.0;
    double PowerRailsMw = 0.0;
    double PowerLoadMw = 0.0;
};

/**
 * @struct  DroopMeasurement
 * @brief   Measured finite-impedance rail droop and ripple compared with expected load-current droop.
 */
struct DroopMeasurement {
    std::string_view Model;
    double BulkCapUf = 0.0;
    double VposMean = 0.0;
    double VnegMean = 0.0;
    double VposDroopMv = 0.0;
    double VnegDroopMv = 0.0;
    double ExpectedLoadDroopMv = 0.0;
    double VposRippleMvpp = 0.0;
};

/**
 * @struct  PsrrPoint
 * @brief   Small-signal positive and negative power-supply rejection ratios at one frequency.
 */
struct PsrrPoint {
    double FreqHz = 0.0;
    double PsrrPosDb = 0.0;
    double PsrrNegDb = 0.0;
};

double FindOpCurrent(const Core::OperatingPoint &op, const std::string_view name) {
    const auto it = std::ranges::find(op.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(it != op.Currents.end());
    return it->Current;
}

const Core::OpAmpModel &RequireOpAmpModel(const std::string_view name) {
    const auto models = Core::GetOpAmpModels(Core::ComponentType::OP_AMP);
    const auto it = std::ranges::find(models, name, &Core::OpAmpModel::Name);
    REQUIRE(it != models.end());
    return *it;
}

/**
 * @brief   Measures DC rail currents, ground-return KCL mismatch, and power balance for a unity-gain buffer.
 */
RailMeasurement MeasureRailCurrents(const std::string_view model_name, const RailConfig &rail, const LoadCase &load) {
    Core::Circuit circuit;
    Core::VoltageSource vpos;
    vpos.SetName("Vp");
    vpos.SetValue(rail.Vpos);
    Core::VoltageSource vneg;
    vneg.SetName("Vn");
    vneg.SetValue(rail.Vneg);
    Core::VoltageSource vin;
    vin.SetName("Vin");
    vin.SetValue(load.InputVolts);
    Core::Resistor rload;
    rload.SetName("Rl");
    rload.SetValue(load.LoadOhms);
    Core::OpAmp opamp;
    opamp.SetName("U1");
    opamp.SetModel(RequireOpAmpModel(model_name));
    Core::Ground gnd;

    // Nodes: 1=IN+, 2=OUT, 3=V+, 4=V-
    circuit.Add(vpos, {3, 0});
    circuit.Add(vneg, {4, 0});
    circuit.Add(vin, {1, 0});
    circuit.Add(rload, {2, 0});
    circuit.Add(opamp, {2, 1, 2, 3, 4});
    circuit.Add(gnd, {0});

    const Core::OperatingPointRun run = Core::RunOperatingPoint(circuit);
    REQUIRE(run.Result.has_value());
    const Core::OperatingPoint &op = *run.Result;

    // Voltage source currents leave the positive node into the circuit when negated in SPICE convention.
    const double i_vpos = -FindOpCurrent(op, "Vp");
    const double i_vneg = -FindOpCurrent(op, "Vn");
    const double i_out = op.NodeVoltages[2] / load.LoadOhms;
    const double p_rails = i_vpos * rail.Vpos + i_vneg * rail.Vneg;
    const double p_load = (op.NodeVoltages[2] * op.NodeVoltages[2]) / load.LoadOhms;

    return {
        .Model = model_name,
        .Rail = rail.Label,
        .Load = load.Label,
        .Vout = op.NodeVoltages[2],
        .IvposMa = i_vpos * 1.0e3,
        .IvnegMa = i_vneg * 1.0e3,
        .IoutMa = i_out * 1.0e3,
        .KclLeakMa = (i_vpos + i_vneg - i_out) * 1.0e3,
        .PowerRailsMw = p_rails * 1.0e3,
        .PowerLoadMw = p_load * 1.0e3,
    };
}

/**
 * @brief   Measures rail droop from a finite-impedance supply (R_sup = 100 Ohm) under asymmetric audio load.
 */
DroopMeasurement MeasureFiniteSupplyDroop(const std::string_view model_name, const double bulk_cap_f) {
    constexpr double V_POS = 18.0;
    constexpr double V_NEG = -9.0;
    constexpr double R_SUP = 100.0;
    constexpr double R_LOAD = 600.0;
    constexpr double INPUT_DC = 3.0;
    constexpr double INPUT_AMP = 2.0;
    constexpr double FREQ_HZ = 1000.0;

    Core::Circuit circuit;
    Core::VoltageSource vpos_ideal;
    vpos_ideal.SetName("Vp0");
    vpos_ideal.SetValue(V_POS);
    Core::VoltageSource vneg_ideal;
    vneg_ideal.SetName("Vn0");
    vneg_ideal.SetValue(V_NEG);
    Core::Resistor rpos;
    rpos.SetName("Rp");
    rpos.SetValue(R_SUP);
    Core::Resistor rneg;
    rneg.SetName("Rn");
    rneg.SetValue(R_SUP);
    Core::Capacitor cpos;
    cpos.SetName("Cp");
    cpos.SetValue(bulk_cap_f);
    Core::Capacitor cneg;
    cneg.SetName("Cn");
    cneg.SetValue(bulk_cap_f);
    Core::VoltageSource vin;
    vin.SetName("Vin");
    vin.SetSourceType(Core::Source::SourceType::AC);
    vin.SetAC({.Amplitude = INPUT_AMP, .Frequency = FREQ_HZ, .Offset = INPUT_DC, .Magnitude = 0.0});
    Core::Resistor rload;
    rload.SetName("Rl");
    rload.SetValue(R_LOAD);
    Core::OpAmp opamp;
    opamp.SetName("U1");
    opamp.SetModel(RequireOpAmpModel(model_name));
    Core::Ground gnd;

    // Nodes: 1=IN+, 2=OUT, 3=V+_raw, 4=V+_rail, 5=V-_raw, 6=V-_rail
    circuit.Add(vpos_ideal, {3, 0});
    circuit.Add(vneg_ideal, {5, 0});
    circuit.Add(rpos, {3, 4});
    circuit.Add(rneg, {5, 6});
    circuit.Add(cpos, {4, 0});
    circuit.Add(cneg, {6, 0});
    circuit.Add(vin, {1, 0});
    circuit.Add(rload, {2, 0});
    circuit.Add(opamp, {2, 1, 2, 4, 6});
    circuit.Add(gnd, {0});

    const Core::TransientSettings settings{.StopTime = 10.0e-3, .TimeStep = 50.0e-6};
    const Core::TransientRun run = Core::RunTransient(circuit, settings);
    REQUIRE(run.Result.has_value());
    const Core::Transient &tr = *run.Result;

    double sum_vp = 0.0;
    double sum_vn = 0.0;
    double min_vp = 1.0e9;
    double max_vp = -1.0e9;
    std::size_t count = 0;
    for (std::size_t i = 0; i < tr.Times.size(); ++i) {
        if (tr.Times[i] < 5.0e-3) {
            continue;
        }
        const double vp = tr.NodeVoltages[4][i];
        const double vn = tr.NodeVoltages[6][i];
        sum_vp += vp;
        sum_vn += vn;
        min_vp = std::min(min_vp, vp);
        max_vp = std::max(max_vp, vp);
        ++count;
    }
    REQUIRE(count > 10);
    const double vp_mean = sum_vp / static_cast<double>(count);
    const double vn_mean = sum_vn / static_cast<double>(count);
    const double expected_load_droop_mv = (INPUT_DC / R_LOAD) * R_SUP * 1.0e3;

    return {
        .Model = model_name,
        .BulkCapUf = bulk_cap_f * 1.0e6,
        .VposMean = vp_mean,
        .VnegMean = vn_mean,
        .VposDroopMv = (V_POS - vp_mean) * 1.0e3,
        .VnegDroopMv = (vn_mean - V_NEG) * 1.0e3,
        .ExpectedLoadDroopMv = expected_load_droop_mv,
        .VposRippleMvpp = (max_vp - min_vp) * 1.0e3,
    };
}

std::vector<PsrrPoint> MeasureAcPsrr(const std::string_view model_name, const double feedback_ohms) {
    constexpr double R_IN = 1.0e3;
    constexpr double V_POS = 15.0;
    constexpr double V_NEG = -15.0;
    constexpr std::array<double, 5> FREQS = {20.0, 100.0, 1.0e3, 10.0e3, 100.0e3};

    std::vector<PsrrPoint> result;
    result.reserve(FREQS.size());
    std::vector<std::vector<double>> mag_pos;
    std::vector<std::vector<double>> mag_neg;

    for (const bool inject_positive : {true, false}) {
        Core::Circuit circuit;
        Core::VoltageSource vpos;
        vpos.SetName("Vp");
        vpos.SetValue(V_POS);
        Core::VoltageSource vneg;
        vneg.SetName("Vn");
        vneg.SetValue(V_NEG);
        if (inject_positive) {
            vpos.SetSourceType(Core::Source::SourceType::AC);
            vpos.SetAC({.Amplitude = 0.0, .Frequency = 1.0e3, .Offset = V_POS, .Magnitude = 1.0});
        } else {
            vneg.SetSourceType(Core::Source::SourceType::AC);
            vneg.SetAC({.Amplitude = 0.0, .Frequency = 1.0e3, .Offset = V_NEG, .Magnitude = 1.0});
        }
        Core::Resistor rload;
        rload.SetName("Rl");
        rload.SetValue(2.0e3);
        Core::Resistor rin;
        rin.SetName("Rin");
        rin.SetValue(R_IN);
        Core::Resistor rfb;
        rfb.SetName("Rfb");
        rfb.SetValue(feedback_ohms);
        Core::OpAmp opamp;
        opamp.SetName("U1");
        opamp.SetModel(RequireOpAmpModel(model_name));
        Core::Ground gnd;

        // Nodes: 1=OUT, 2=IN-, 3=V+, 4=V-
        circuit.Add(vpos, {3, 0});
        circuit.Add(vneg, {4, 0});
        circuit.Add(rload, {1, 0});
        if (feedback_ohms > 0.0) {
            circuit.Add(rin, {2, 0});
            circuit.Add(rfb, {1, 2});
            circuit.Add(opamp, {1, 0, 2, 3, 4});
        } else {
            circuit.Add(opamp, {1, 0, 1, 3, 4});
        }
        circuit.Add(gnd, {0});

        const Core::ACSweepRun run =
            Core::RunACSweep(circuit, {.StartFrequency = 20.0, .StopFrequency = 100.0e3, .PointsPerDecade = 10});
        if (!run.Result.has_value()) {
            FAIL("AC PSRR sweep failed: " << run.Result.error());
        }
        std::vector<double> mags;
        for (const double freq : FREQS) {
            std::size_t best = 0;
            double best_err = std::abs(run.Result->Frequencies[0] - freq);
            for (std::size_t i = 1; i < run.Result->Frequencies.size(); ++i) {
                const double err = std::abs(run.Result->Frequencies[i] - freq);
                if (err < best_err) {
                    best_err = err;
                    best = i;
                }
            }
            mags.push_back(run.Result->NodeMagnitudesDecibels[1][best]);
        }
        if (inject_positive) {
            mag_pos.push_back(std::move(mags));
        } else {
            mag_neg.push_back(std::move(mags));
        }
    }

    const double closed_loop_gain_db = feedback_ohms > 0.0 ? 20.0 * std::log10(1.0 + feedback_ohms / R_IN) : 0.0;
    for (std::size_t i = 0; i < FREQS.size(); ++i) {
        result.push_back({
            .FreqHz = FREQS[i],
            .PsrrPosDb = closed_loop_gain_db - mag_pos[0][i],
            .PsrrNegDb = closed_loop_gain_db - mag_neg[0][i],
        });
    }
    return result;
}

double MeasureTransientRippleUv(const std::string_view model_name, const double freq_hz, const bool on_positive) {
    Core::Circuit circuit;
    Core::VoltageSource vpos;
    vpos.SetName("Vp");
    Core::VoltageSource vneg;
    vneg.SetName("Vn");
    if (on_positive) {
        vpos.SetSourceType(Core::Source::SourceType::AC);
        vpos.SetAC({.Amplitude = RIPPLE_AMP_VOLTS, .Frequency = freq_hz, .Offset = 15.0, .Magnitude = 0.0});
        vneg.SetValue(-15.0);
    } else {
        vpos.SetValue(15.0);
        vneg.SetSourceType(Core::Source::SourceType::AC);
        vneg.SetAC({.Amplitude = RIPPLE_AMP_VOLTS, .Frequency = freq_hz, .Offset = -15.0, .Magnitude = 0.0});
    }
    Core::Resistor rload;
    rload.SetName("Rl");
    rload.SetValue(2.0e3);
    Core::OpAmp opamp;
    opamp.SetName("U1");
    opamp.SetModel(RequireOpAmpModel(model_name));
    Core::Ground gnd;

    circuit.Add(vpos, {2, 0});
    circuit.Add(vneg, {3, 0});
    circuit.Add(rload, {1, 0});
    circuit.Add(opamp, {1, 0, 1, 2, 3});
    circuit.Add(gnd, {0});

    const double period = 1.0 / freq_hz;
    const Core::TransientSettings settings{.StopTime = 10.0 * period, .TimeStep = period / 64.0};
    const Core::TransientRun run = Core::RunTransient(circuit, settings);
    REQUIRE(run.Result.has_value());
    double min_v = 1.0e9;
    double max_v = -1.0e9;
    for (std::size_t i = 0; i < run.Result->Times.size(); ++i) {
        if (run.Result->Times[i] < 5.0 * period) {
            continue;
        }
        min_v = std::min(min_v, run.Result->NodeVoltages[1][i]);
        max_v = std::max(max_v, run.Result->NodeVoltages[1][i]);
    }
    return 0.5 * (max_v - min_v) * 1.0e6;
}

} // namespace

TEST_CASE("Op-amp study quantifies Boyle supply current return mismatch under audio loads", "[op_amp][psrr][.study]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    constexpr std::array<std::string_view, 2> MODELS = {"TL072", "OPA2134"};
    constexpr std::array<RailConfig, 3> RAILS = {{
        {"+/-9V", 9.0, -9.0},
        {"+/-15V", 15.0, -15.0},
        {"+18/-9V", 18.0, -9.0},
    }};
    constexpr std::array<LoadCase, 3> LOADS = {{
        {"2k/0V", 2.0e3, 0.0},
        {"2k/+4V", 2.0e3, 4.0},
        {"600/+3V", 600.0, 3.0},
    }};

    std::cout << "\n=== Boyle Op-Amp Rail Current & Power Balance Study ===\n"
              << std::left << std::setw(9) << "Model" << std::setw(9) << "Rail" << std::setw(9) << "Load" << std::right
              << std::setw(9) << "I+_mA" << std::setw(9) << "I-_mA" << std::setw(10) << "Iout_mA" << std::setw(10)
              << "KCL_mA" << std::setw(10) << "Prail_mW" << std::setw(10) << "Pload_mW" << "\n";

    for (const std::string_view model : MODELS) {
        for (const RailConfig &rail : RAILS) {
            for (const LoadCase &load : LOADS) {
                const RailMeasurement m = MeasureRailCurrents(model, rail, load);
                CHECK(std::isfinite(m.IvposMa));
                CHECK(std::isfinite(m.IvnegMa));
                CHECK(std::isfinite(m.KclLeakMa));
                if (load.InputVolts > 0.0) {
                    // Boyle returns output load current to ground rather than V+/V-.
                    CHECK(std::abs(m.KclLeakMa) > 1.0);
                }
                std::cout << std::left << std::setw(9) << m.Model << std::setw(9) << m.Rail << std::setw(9) << m.Load
                          << std::right << std::fixed << std::setprecision(3) << std::setw(9) << m.IvposMa
                          << std::setw(9) << m.IvnegMa << std::setw(10) << m.IoutMa << std::setw(10) << m.KclLeakMa
                          << std::setw(10) << m.PowerRailsMw << std::setw(10) << m.PowerLoadMw << "\n";
            }
        }
    }
}

TEST_CASE("Op-amp study isolates finite-impedance rail droop from load return path", "[op_amp][psrr][.study]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    constexpr std::array<std::string_view, 2> MODELS = {"TL072", "OPA2134"};
    constexpr std::array<double, 2> BULK_CAPS_F = {10.0e-6, 100.0e-6};

    std::cout << "\n=== Finite-Impedance Supply Droop (R_sup = 100 Ohm, +18/-9 V, 600 Ohm, 3 Vdc + 2 Vpk) ===\n"
              << std::left << std::setw(9) << "Model" << std::right << std::setw(9) << "C_uF" << std::setw(11)
              << "V+_droop_mV" << std::setw(11) << "V-_droop_mV" << std::setw(12) << "ExpLoad_mV" << std::setw(12)
              << "V+rip_mVpp" << "\n";

    for (const std::string_view model : MODELS) {
        for (const double cap_f : BULK_CAPS_F) {
            const DroopMeasurement d = MeasureFiniteSupplyDroop(model, cap_f);
            CHECK(std::isfinite(d.VposMean));
            CHECK(std::isfinite(d.VnegMean));
            // Simulated droop reflects quiescent current only, omitting the ~500 mV load-current droop.
            CHECK(d.VposDroopMv < d.ExpectedLoadDroopMv);
            std::cout << std::left << std::setw(9) << d.Model << std::right << std::fixed << std::setprecision(1)
                      << std::setw(9) << d.BulkCapUf << std::setprecision(2) << std::setw(11) << d.VposDroopMv
                      << std::setw(11) << d.VnegDroopMv << std::setw(12) << d.ExpectedLoadDroopMv << std::setw(12)
                      << d.VposRippleMvpp << "\n";
        }
    }
}

TEST_CASE("Op-amp study measures AC PSRR and transient ripple feedthrough", "[op_amp][psrr][.study]") {
    const TestSupport::NodalysInUse nodalys_in_use;
    constexpr std::array<std::string_view, 2> MODELS = {"TL072", "OPA2134"};
    constexpr std::array<double, 2> FEEDBACKS = {0.0, 9.0e3};

    std::cout << "\n=== Boyle Op-Amp AC PSRR+ / PSRR- (dB, higher is better) ===\n"
              << std::left << std::setw(9) << "Model" << std::setw(7) << "Gain" << std::right << std::setw(10)
              << "Freq_Hz" << std::setw(11) << "PSRR+_dB" << std::setw(11) << "PSRR-_dB" << "\n";

    for (const std::string_view model : MODELS) {
        for (const double rfb : FEEDBACKS) {
            const std::vector<PsrrPoint> points = MeasureAcPsrr(model, rfb);
            const char *gain_label = rfb > 0.0 ? "10x" : "1x";
            for (const PsrrPoint &p : points) {
                CHECK(std::isfinite(p.PsrrPosDb));
                CHECK(std::isfinite(p.PsrrNegDb));
                std::cout << std::left << std::setw(9) << model << std::setw(7) << gain_label << std::right
                          << std::fixed << std::setprecision(0) << std::setw(10) << p.FreqHz << std::setprecision(2)
                          << std::setw(11) << p.PsrrPosDb << std::setw(11) << p.PsrrNegDb << "\n";
            }
        }
    }

    std::cout << "\n=== Transient Ripple Feedthrough (100 mVpk injected on one rail, unity gain) ===\n"
              << std::left << std::setw(9) << "Model" << std::right << std::setw(10) << "Freq_Hz" << std::setw(12)
              << "V+_uVpk" << std::setw(12) << "V-_uVpk" << "\n";
    for (const std::string_view model : MODELS) {
        for (const double freq_hz : {10.0e3, 35.0e3}) {
            const double pos_uv = MeasureTransientRippleUv(model, freq_hz, true);
            const double neg_uv = MeasureTransientRippleUv(model, freq_hz, false);
            CHECK(std::isfinite(pos_uv));
            CHECK(std::isfinite(neg_uv));
            std::cout << std::left << std::setw(9) << model << std::right << std::fixed << std::setprecision(0)
                      << std::setw(10) << freq_hz << std::setprecision(3) << std::setw(12) << pos_uv << std::setw(12)
                      << neg_uv << "\n";
        }
    }
}
