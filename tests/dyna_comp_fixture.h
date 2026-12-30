/**
 * @file    dyna_comp_fixture.h
 * @brief   Reusable purely synthetic 9 V OTA compressor fixture and structured measurement report for Nodalys tests.
 */

#ifndef IMCSIM_DYNA_COMP_FIXTURE_H
#define IMCSIM_DYNA_COMP_FIXTURE_H

#include "circuit/circuit.h"
#include "circuit/components/bjt.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/ota.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/resistor.h"
#include "circuit/components/source.h"
#include "circuit/components/switch.h"
#include "circuit/components/voltage_source.h"
#include "simulation/simulation_results.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace TestSupport {

/**
 * @struct  DynaCompFixtureConfig
 * @brief   Complete control, supply, stimulus, load, and solver configuration for the synthetic 9 V OTA compressor.
 */
struct DynaCompFixtureConfig {
    std::string OtaModel = "CA3080";
    bool LinearizingDiodes = false;

    double SustainWiper = 0.5; ///< RV1 (500 kOhm, linear, rheostat between Q5 emitter and R17).
    double LevelWiper = 0.5;   ///< RV2 (50 kOhm, log, between VMID and blend wiper).
    double TrimWiper = 0.5;    ///< RV3 (2 kOhm, linear, between OTA_N and OTA_P, wiper fed by R5).
    double AttackWiper = 0.3;  ///< RV4 (10 kOhm, linear, rheostat between RECT and ENV).
    double ReleaseWiper = 0.5; ///< RV5 (200 kOhm, linear, rheostat between VDD and R13).
    double ToneWiper = 0.5;    ///< RV6 (100 kOhm, linear, tone control across U2A).
    double BlendWiper = 0.75;  ///< RV7 (50 kOhm, linear, DRY to WET).

    bool IsAttackSwitchThrowB = false; ///< SW1 DPDT: throw A adds 887 kOhm pull-downs; throw B grounds DET_C/DET_E.
    bool IsBrightSwitchClosed = false; ///< SW2 SPST: closed adds C15/R27 parallel path.
    bool IsBypassed = false;           ///< SW3 DPDT: throw A engages effect; throw B bypasses input to output.

    double SupplyVoltage = 9.0;
    double InputAmplitudeVolts = 0.15;
    double InputFrequencyHz = 440.0;
    /// Optional piecewise-linear input replacing the analytic sine source when set.
    std::optional<Core::PWLParameters> InputPwl;
    double LoadResistanceOhms = 1.0e6; ///< Explicit load resistor from FX_OUT to ground.

    std::string InitialConditionMode = "dc_operating_point";
    std::string BackendName = "Nodalys";
    double StopTime = 0.02;
    double TimeStep = 20.0e-6;
    double WindowStart = 0.01;
    double WindowEnd = 0.02;
};

/**
 * @struct  DynaCompNodes
 * @brief   Named integer node map for the synthetic 9 V OTA compressor fixture.
 */
struct DynaCompNodes {
    static constexpr int GND = 0;
    static constexpr int IN = 1;
    static constexpr int V1_OUT = 2;
    static constexpr int VDD = 3;
    static constexpr int VREF = 4;
    static constexpr int VMID = 5;
    static constexpr int FX_IN = 6;
    static constexpr int C1_R1 = 7;
    static constexpr int Q1_B = 8;
    static constexpr int DRY_RAW = 9;
    static constexpr int OTA_N = 10;
    static constexpr int OTA_P = 11;
    static constexpr int RV3_W = 12;
    static constexpr int C3_TOP = 13;
    static constexpr int IABC = 14;
    static constexpr int OTA_OUT = 15;
    static constexpr int PHASE_C = 16;
    static constexpr int PHASE_E = 17;
    static constexpr int Q3_B = 18;
    static constexpr int DET_C = 19;
    static constexpr int SW1_A1 = 20;
    static constexpr int Q4_B = 21;
    static constexpr int DET_E = 22;
    static constexpr int SW1_A2 = 23;
    static constexpr int RECT = 24;
    static constexpr int ENV = 25;
    static constexpr int RV5_B = 26;
    static constexpr int Q5_E = 27;
    static constexpr int RV1_B = 28;
    static constexpr int Q6_C = 29;
    static constexpr int Q6_B = 30;
    static constexpr int Q6_E = 31;
    static constexpr int TONE_IN = 32;
    static constexpr int U2A_NEG = 33;
    static constexpr int WET = 34;
    static constexpr int RV6_B = 35;
    static constexpr int RV6_A = 36;
    static constexpr int RV6_W = 37;
    static constexpr int SW2_OUT = 38;
    static constexpr int C15_OUT = 39;
    static constexpr int DRY = 40;
    static constexpr int RV7_W = 41;
    static constexpr int RV2_W = 42;
    static constexpr int U2B_OUT = 43;
    static constexpr int C17_OUT = 44;
    static constexpr int FX_OUT = 45;
    static constexpr int BYPASS = 46;
    static constexpr int BYPASS_OUT = 47;
};

/**
 * @struct  DynaCompFixtureCircuit
 * @brief   Owns component instances referenced by the fixture `Core::Circuit`.
 */
struct DynaCompFixtureCircuit {
    std::vector<std::unique_ptr<Core::Component>> Components;
    Core::Circuit Circuit;
};

/**
 * @struct  SignalStats
 * @brief   Raw pre-IR/pre-normalization DC and measurement-window statistics for a single voltage or current trace.
 */
struct SignalStats {
    double Dc = 0.0;
    double Min = 0.0;
    double Max = 0.0;
    double PeakToPeak = 0.0;
    double WindowMean = 0.0;
    double AcRms = 0.0;
};

/**
 * @struct  BjtBiasReport
 * @brief   Operating-point terminal voltages and collector current for a bipolar transistor.
 */
struct BjtBiasReport {
    double Vb = 0.0;
    double Ve = 0.0;
    double Vc = 0.0;
    double Vbe = 0.0;
    double Vce = 0.0;
    double Ic = 0.0;
};

/**
 * @struct  OtaOperatingPointReport
 * @brief   Operating-point terminal voltages, currents, and six-terminal KCL sum for U1.
 */
struct OtaOperatingPointReport {
    double VinPos = 0.0;
    double VinNeg = 0.0;
    double Vd = 0.0;
    double Viabc = 0.0;
    double Vdd = 0.0;
    double Vee = 0.0;
    double Vout = 0.0;
    double Iinp = 0.0;
    double Iinn = 0.0;
    double Iiabc = 0.0;
    double Ivdd = 0.0;
    double Ivee = 0.0;
    double Iout = 0.0;
    double KclSum = 0.0;
};

/**
 * @struct  DynaCompMeasurementReport
 * @brief   Structured simulation observation report for one fixture configuration.
 */
struct DynaCompMeasurementReport {
    DynaCompFixtureConfig Config;
    double Vdd = 0.0;
    double Vref = 0.0;
    double Vmid = 0.0;
    double LoadResistanceOhms = 0.0;
    BjtBiasReport Q1Bias;
    OtaOperatingPointReport OtaOp;
    SignalStats IabcCurrent;
    SignalStats IabcNodeVoltage;
    SignalStats EnvVoltage;
    SignalStats RectVoltage;
    SignalStats DryVoltage;
    SignalStats WetVoltage;
    SignalStats FxOutVoltage;
    std::size_t SampleCount = 0;
    std::size_t WindowSampleCount = 0;
};

/**
 * @brief   Adds an owned component to the fixture circuit and returns a mutable reference for configuration.
 */
template <typename T, typename... Args>
T &AddFixturePart(DynaCompFixtureCircuit &fixture, std::vector<int> nodes, Args &&...args) {
    std::unique_ptr<T> part = std::make_unique<T>(std::forward<Args>(args)...);
    T &ref = *part;
    fixture.Circuit.Add(ref, std::move(nodes));
    fixture.Components.push_back(std::move(part));
    return ref;
}

/**
 * @brief   Adds a named resistor between two nodes.
 */
inline void AddFixtureResistor(DynaCompFixtureCircuit &fixture,
                               const std::string &name,
                               const double ohms,
                               const int node_a,
                               const int node_b) {
    Core::Resistor &part = AddFixturePart<Core::Resistor>(fixture, {node_a, node_b});
    part.SetName(name);
    part.SetValue(ohms);
}

/**
 * @brief   Adds a named capacitor between two nodes.
 */
inline void AddFixtureCapacitor(DynaCompFixtureCircuit &fixture,
                                const std::string &name,
                                const double farads,
                                const int node_a,
                                const int node_b) {
    Core::Capacitor &part = AddFixturePart<Core::Capacitor>(fixture, {node_a, node_b});
    part.SetName(name);
    part.SetValue(farads);
}

/**
 * @brief   Adds a named potentiometer with terminal order `(A, B, W)`.
 */
inline void AddFixturePotentiometer(DynaCompFixtureCircuit &fixture,
                                    const std::string &name,
                                    const double ohms,
                                    const double wiper,
                                    const Core::PotentiometerTaper taper,
                                    const int node_a,
                                    const int node_b,
                                    const int node_w) {
    Core::Potentiometer &part = AddFixturePart<Core::Potentiometer>(fixture, {node_a, node_b, node_w});
    part.SetName(name);
    part.SetValue(ohms);
    part.SetWiper(wiper);
    part.SetTaper(taper);
}

/**
 * @brief   Adds a named NPN or PNP BJT with terminal order `(C, B, E)`.
 */
inline void AddFixtureBjt(DynaCompFixtureCircuit &fixture,
                          const std::string &name,
                          const Core::ComponentType type,
                          const std::string_view model_name,
                          const int node_c,
                          const int node_b,
                          const int node_e) {
    Core::BJT &part = AddFixturePart<Core::BJT>(fixture, {node_c, node_b, node_e}, type);
    part.SetName(name);
    const Core::BJTModel *model = Core::FindBJTModel(type, model_name);
    if (model == nullptr) {
        throw std::invalid_argument("Unknown BJT model in fixture");
    }
    part.SetModel(*model);
}

/**
 * @brief   Adds a named diode or LED with terminal order `(Anode, Cathode)`.
 */
inline void AddFixtureDiode(DynaCompFixtureCircuit &fixture,
                            const std::string &name,
                            const Core::ComponentType type,
                            const std::string_view model_name,
                            const int anode,
                            const int cathode) {
    Core::Diode &part = AddFixturePart<Core::Diode>(fixture, {anode, cathode}, type);
    part.SetName(name);
    const Core::DiodeModel *model = Core::FindDiodeModel(type, model_name);
    if (model == nullptr) {
        throw std::invalid_argument("Unknown diode model in fixture");
    }
    part.SetModel(*model);
}

/**
 * @brief   Adds a named op-amp with terminal order `(OUT, +, -, V+, V-)`.
 */
inline void AddFixtureOpAmp(DynaCompFixtureCircuit &fixture,
                            const std::string &name,
                            const std::string_view model_name,
                            const int out_node,
                            const int in_pos,
                            const int in_neg,
                            const int v_pos,
                            const int v_neg) {
    Core::OpAmp &part = AddFixturePart<Core::OpAmp>(fixture, {out_node, in_pos, in_neg, v_pos, v_neg});
    part.SetName(name);
    const Core::OpAmpModel *model = Core::FindOpAmpModel(Core::ComponentType::OP_AMP, model_name);
    if (model == nullptr) {
        throw std::invalid_argument("Unknown op-amp model in fixture");
    }
    part.SetModel(*model);
}

/**
 * @brief   Builds the purely synthetic 9 V OTA compressor circuit matching the given configuration.
 * @param[in] config  Controls, OTA model, supply, stimulus, and load settings.
 * @return  Fixture bundle owning all components alongside the populated `Core::Circuit`.
 */
inline DynaCompFixtureCircuit BuildDynaCompFixture(const DynaCompFixtureConfig &config) {
    using N = DynaCompNodes;
    DynaCompFixtureCircuit fixture;

    AddFixturePart<Core::Ground>(fixture, {N::GND});

    // Supply, polarity protection, and bias rails
    Core::VoltageSource &supply = AddFixturePart<Core::VoltageSource>(fixture, {N::V1_OUT, N::GND});
    supply.SetName("V1");
    supply.SetValue(config.SupplyVoltage);

    AddFixtureDiode(fixture, "D3", Core::ComponentType::DIODE, "1N5817", N::V1_OUT, N::VDD);
    AddFixtureCapacitor(fixture, "C10", 100.0e-6, N::VDD, N::GND);
    AddFixtureCapacitor(fixture, "C12", 100.0e-9, N::VDD, N::GND);

    AddFixtureResistor(fixture, "R15", 56.0e3, N::VDD, N::VREF);
    AddFixtureResistor(fixture, "R16", 22.0e3, N::VREF, N::GND);
    AddFixtureCapacitor(fixture, "C11", 47.0e-6, N::VREF, N::GND);

    AddFixtureResistor(fixture, "R18", 10.0e3, N::VDD, N::VMID);
    AddFixtureResistor(fixture, "R19", 10.0e3, N::VMID, N::GND);
    AddFixtureCapacitor(fixture, "C13", 47.0e-6, N::VMID, N::GND);

    // Input stimulus and bypass switch
    Core::VoltageSource &vin = AddFixturePart<Core::VoltageSource>(fixture, {N::IN, N::GND});
    vin.SetName("Vin1");
    if (config.InputPwl.has_value()) {
        vin.SetSourceType(Core::Source::SourceType::PWL);
        vin.SetPWL(*config.InputPwl);
    } else {
        vin.SetSourceType(Core::Source::SourceType::AC);
        vin.SetAC({.Amplitude = config.InputAmplitudeVolts,
                   .Frequency = config.InputFrequencyHz,
                   .Offset = 0.0,
                   .Magnitude = 1.0});
    }

    AddFixtureResistor(fixture, "R31", 2.2e6, N::FX_IN, N::GND);
    Core::ChangeoverSwitch &sw3 =
        AddFixturePart<Core::ChangeoverSwitch>(fixture,
                                               {N::IN, N::FX_IN, N::BYPASS, N::BYPASS_OUT, N::FX_OUT, N::BYPASS},
                                               Core::ComponentType::DPDT);
    sw3.SetName("SW3");
    sw3.SetThrowB(config.IsBypassed);

    // Input emitter-follower buffer (Q1)
    AddFixtureCapacitor(fixture, "C1", 10.0e-9, N::FX_IN, N::C1_R1);
    AddFixtureResistor(fixture, "R1", 10.0e3, N::C1_R1, N::Q1_B);
    AddFixtureResistor(fixture, "R2", 1.0e6, N::Q1_B, N::VREF);
    AddFixtureBjt(fixture, "Q1", Core::ComponentType::NPN, "2N5088", N::VDD, N::Q1_B, N::DRY_RAW);
    AddFixtureResistor(fixture, "R3", 10.0e3, N::DRY_RAW, N::GND);

    // OTA input coupling and differential bias/trim network
    AddFixtureCapacitor(fixture, "C2", 1.0e-6, N::DRY_RAW, N::OTA_N);
    AddFixtureResistor(fixture, "R4", 1.0e6, N::OTA_N, N::GND);
    AddFixturePotentiometer(fixture,
                            "RV3",
                            2.0e3,
                            config.TrimWiper,
                            Core::PotentiometerTaper::LINEAR,
                            N::OTA_N,
                            N::OTA_P,
                            N::RV3_W);
    AddFixtureResistor(fixture, "R5", 470.0e3, N::VDD, N::RV3_W);
    AddFixtureResistor(fixture, "R6", 1.0e6, N::OTA_P, N::GND);
    AddFixtureResistor(fixture, "R7", 15.0e3, N::OTA_P, N::C3_TOP);
    AddFixtureCapacitor(fixture, "C4", 10.0e-9, N::OTA_P, N::C3_TOP);
    AddFixtureCapacitor(fixture, "C3", 1.0e-6, N::C3_TOP, N::GND);

    // Swappable OTA core (U1)
    Core::Ota &ota = AddFixturePart<Core::Ota>(fixture, {N::OTA_P, N::OTA_N, N::IABC, N::VDD, N::GND, N::OTA_OUT});
    ota.SetName("U1");
    const Core::OtaModel *ota_model = Core::FindOtaModel(Core::ComponentType::OTA, config.OtaModel);
    if (ota_model == nullptr) {
        throw std::invalid_argument("Unknown OTA model in fixture");
    }
    ota.SetModel(*ota_model);
    ota.SetLinearizingDiodes(config.LinearizingDiodes);

    // OTA load and phase splitter (Q2)
    AddFixtureResistor(fixture, "R8", 150.0e3, N::VREF, N::OTA_OUT);
    AddFixtureCapacitor(fixture, "C5", 1.0e-9, N::VREF, N::OTA_OUT);
    AddFixtureBjt(fixture, "Q2", Core::ComponentType::NPN, "2N5088", N::PHASE_C, N::OTA_OUT, N::PHASE_E);
    AddFixtureResistor(fixture, "R9", 10.0e3, N::VDD, N::PHASE_C);
    AddFixtureResistor(fixture, "R10", 10.0e3, N::PHASE_E, N::GND);

    // Full-wave rectifier detector and envelope feedback loop
    AddFixtureCapacitor(fixture, "C6", 10.0e-9, N::PHASE_C, N::Q3_B);
    AddFixtureResistor(fixture, "R11", 120.0e3, N::Q3_B, N::DET_C);
    AddFixtureDiode(fixture, "D1", Core::ComponentType::DIODE, "1N4148", N::GND, N::Q3_B);
    AddFixtureBjt(fixture, "Q3", Core::ComponentType::NPN, "2N5088", N::RECT, N::Q3_B, N::GND);

    AddFixtureCapacitor(fixture, "C7", 10.0e-9, N::PHASE_E, N::Q4_B);
    AddFixtureResistor(fixture, "R12", 120.0e3, N::Q4_B, N::DET_E);
    AddFixtureDiode(fixture, "D2", Core::ComponentType::DIODE, "1N4148", N::GND, N::Q4_B);
    AddFixtureBjt(fixture, "Q4", Core::ComponentType::NPN, "2N5088", N::RECT, N::Q4_B, N::GND);

    Core::ChangeoverSwitch &sw1 =
        AddFixturePart<Core::ChangeoverSwitch>(fixture,
                                               {N::DET_C, N::SW1_A1, N::GND, N::DET_E, N::SW1_A2, N::GND},
                                               Core::ComponentType::DPDT);
    sw1.SetName("SW1");
    sw1.SetThrowB(config.IsAttackSwitchThrowB);
    AddFixtureResistor(fixture, "R20", 887.0e3, N::SW1_A1, N::GND);
    AddFixtureResistor(fixture, "R21", 887.0e3, N::SW1_A2, N::GND);

    AddFixturePotentiometer(fixture,
                            "RV4",
                            10.0e3,
                            config.AttackWiper,
                            Core::PotentiometerTaper::LINEAR,
                            N::RECT,
                            N::ENV,
                            N::ENV);
    AddFixtureCapacitor(fixture, "C8", 10.0e-6, N::ENV, N::GND);
    AddFixtureResistor(fixture, "R13", 51.0e3, N::RV5_B, N::ENV);
    AddFixturePotentiometer(fixture,
                            "RV5",
                            200.0e3,
                            config.ReleaseWiper,
                            Core::PotentiometerTaper::LINEAR,
                            N::VDD,
                            N::RV5_B,
                            N::RV5_B);

    AddFixtureBjt(fixture, "Q5", Core::ComponentType::NPN, "2N5088", N::VDD, N::ENV, N::Q5_E);
    AddFixturePotentiometer(fixture,
                            "RV1",
                            500.0e3,
                            config.SustainWiper,
                            Core::PotentiometerTaper::LINEAR,
                            N::Q5_E,
                            N::RV1_B,
                            N::Q5_E);
    AddFixtureResistor(fixture, "R17", 27.0e3, N::RV1_B, N::IABC);

    // Compression indicator LED driver (Q6, D4)
    AddFixtureBjt(fixture, "Q6", Core::ComponentType::PNP, "2N5087", N::Q6_C, N::Q6_B, N::Q6_E);
    AddFixtureResistor(fixture, "R22", 2.2e6, N::Q6_B, N::ENV);
    AddFixtureResistor(fixture, "R23", 4.7e3, N::VDD, N::Q6_E);
    AddFixtureDiode(fixture, "D4", Core::ComponentType::LED, "Red", N::Q6_C, N::GND);

    // Wet recovery amplifier and tone network (U2A)
    AddFixtureCapacitor(fixture, "C9", 1.0e-6, N::PHASE_E, N::TONE_IN);
    AddFixtureResistor(fixture, "R14", 100.0e3, N::TONE_IN, N::U2A_NEG);
    AddFixtureOpAmp(fixture, "U2A", "OPA2134", N::WET, N::VMID, N::U2A_NEG, N::VDD, N::GND);
    AddFixtureResistor(fixture, "R24", 100.0e3, N::U2A_NEG, N::WET);
    AddFixtureResistor(fixture, "R25", 15.0e3, N::TONE_IN, N::RV6_B);
    AddFixturePotentiometer(fixture,
                            "RV6",
                            100.0e3,
                            config.ToneWiper,
                            Core::PotentiometerTaper::LINEAR,
                            N::RV6_A,
                            N::RV6_B,
                            N::RV6_W);
    AddFixtureResistor(fixture, "R26", 15.0e3, N::RV6_A, N::WET);
    AddFixtureCapacitor(fixture, "C14", 2.2e-9, N::RV6_W, N::U2A_NEG);

    Core::Switch &sw2 = AddFixturePart<Core::Switch>(fixture, {N::TONE_IN, N::SW2_OUT}, Core::ComponentType::SWITCH);
    sw2.SetName("SW2");
    sw2.SetClosed(config.IsBrightSwitchClosed);
    AddFixtureCapacitor(fixture, "C15", 1.2e-9, N::SW2_OUT, N::C15_OUT);
    AddFixtureResistor(fixture, "R27", 100.0e3, N::C15_OUT, N::U2A_NEG);

    // Dry path, blend, level, output buffer (U2B), and explicit load resistor
    AddFixtureCapacitor(fixture, "C16", 1.0e-6, N::DRY_RAW, N::DRY);
    AddFixtureResistor(fixture, "R28", 470.0e3, N::DRY, N::VMID);
    AddFixturePotentiometer(fixture,
                            "RV7",
                            50.0e3,
                            config.BlendWiper,
                            Core::PotentiometerTaper::LINEAR,
                            N::DRY,
                            N::WET,
                            N::RV7_W);
    AddFixturePotentiometer(fixture,
                            "RV2",
                            50.0e3,
                            config.LevelWiper,
                            Core::PotentiometerTaper::LOGARITHMIC,
                            N::VMID,
                            N::RV7_W,
                            N::RV2_W);
    AddFixtureOpAmp(fixture, "U2B", "OPA2134", N::U2B_OUT, N::RV2_W, N::U2B_OUT, N::VDD, N::GND);
    AddFixtureCapacitor(fixture, "C17", 2.2e-6, N::U2B_OUT, N::C17_OUT);
    AddFixtureResistor(fixture, "R29", 470.0, N::C17_OUT, N::FX_OUT);
    AddFixtureResistor(fixture, "R30", 1.0e6, N::FX_OUT, N::GND);
    AddFixtureResistor(fixture, "Rload", config.LoadResistanceOhms, N::FX_OUT, N::GND);

    return fixture;
}

/**
 * @brief   Looks up a named component current from an operating-point result.
 */
inline std::optional<double> FindOpCurrent(const Core::OperatingPoint &op, const std::string_view name) {
    const auto it = std::ranges::find(op.Currents, name, &Core::ComponentCurrent::Name);
    if (it == op.Currents.end()) {
        return std::nullopt;
    }
    return it->Current;
}

/**
 * @brief   Looks up a named component current trace from a transient result.
 */
inline std::span<const double> FindTransientCurrent(const Core::Transient &tran, const std::string_view name) {
    const auto it = std::ranges::find(tran.Currents, name, &Core::ComponentTrace::Name);
    if (it == tran.Currents.end()) {
        return {};
    }
    return it->Values;
}

/**
 * @brief   Computes raw DC and `[window_start, window_end]` summary statistics for a sampled trace.
 */
inline SignalStats ComputeSignalStats(const double dc_value,
                                      const std::span<const double> times,
                                      const std::span<const double> values,
                                      const double window_start,
                                      const double window_end) {
    SignalStats stats{.Dc = dc_value};
    if (times.empty() || times.size() != values.size()) {
        return stats;
    }

    double min_val = std::numeric_limits<double>::infinity();
    double max_val = -std::numeric_limits<double>::infinity();
    double sum = 0.0;
    std::size_t count = 0;

    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] < window_start || times[i] > window_end) {
            continue;
        }
        const double sample = values[i];
        min_val = std::min(min_val, sample);
        max_val = std::max(max_val, sample);
        sum += sample;
        ++count;
    }
    if (count == 0) {
        return stats;
    }

    const double mean = sum / static_cast<double>(count);
    double sq_sum = 0.0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] < window_start || times[i] > window_end) {
            continue;
        }
        const double diff = values[i] - mean;
        sq_sum += diff * diff;
    }

    stats.Min = min_val;
    stats.Max = max_val;
    stats.PeakToPeak = max_val - min_val;
    stats.WindowMean = mean;
    stats.AcRms = std::sqrt(sq_sum / static_cast<double>(count));
    return stats;
}

/**
 * @brief   Builds a structured measurement report from OP and transient simulation results.
 */
inline DynaCompMeasurementReport BuildMeasurementReport(const DynaCompFixtureConfig &config,
                                                        const Core::OperatingPoint &op,
                                                        const Core::Transient &tran) {
    using N = DynaCompNodes;
    DynaCompMeasurementReport report{};
    report.Config = config;
    report.Vdd = op.NodeVoltages[N::VDD];
    report.Vref = op.NodeVoltages[N::VREF];
    report.Vmid = op.NodeVoltages[N::VMID];
    report.LoadResistanceOhms = config.LoadResistanceOhms;

    report.Q1Bias = {
        .Vb = op.NodeVoltages[N::Q1_B],
        .Ve = op.NodeVoltages[N::DRY_RAW],
        .Vc = op.NodeVoltages[N::VDD],
        .Vbe = op.NodeVoltages[N::Q1_B] - op.NodeVoltages[N::DRY_RAW],
        .Vce = op.NodeVoltages[N::VDD] - op.NodeVoltages[N::DRY_RAW],
        .Ic = FindOpCurrent(op, "Q1.C").value_or(0.0),
    };

    const double i_inp = FindOpCurrent(op, "U1.INP").value_or(0.0);
    const double i_inn = FindOpCurrent(op, "U1.INN").value_or(0.0);
    const double i_iabc = FindOpCurrent(op, "U1.IABC").value_or(0.0);
    const double i_vdd = FindOpCurrent(op, "U1.VDD").value_or(0.0);
    const double i_vee = FindOpCurrent(op, "U1.VEE").value_or(0.0);
    const double i_out = FindOpCurrent(op, "U1.OUT").value_or(0.0);
    report.OtaOp = {
        .VinPos = op.NodeVoltages[N::OTA_P],
        .VinNeg = op.NodeVoltages[N::OTA_N],
        .Vd = op.NodeVoltages[N::OTA_P] - op.NodeVoltages[N::OTA_N],
        .Viabc = op.NodeVoltages[N::IABC],
        .Vdd = op.NodeVoltages[N::VDD],
        .Vee = op.NodeVoltages[N::GND],
        .Vout = op.NodeVoltages[N::OTA_OUT],
        .Iinp = i_inp,
        .Iinn = i_inn,
        .Iiabc = i_iabc,
        .Ivdd = i_vdd,
        .Ivee = i_vee,
        .Iout = i_out,
        .KclSum = i_inp + i_inn + i_iabc + i_vdd + i_vee + i_out,
    };

    const std::span<const double> times = tran.Times;
    report.SampleCount = times.size();
    report.WindowSampleCount = static_cast<std::size_t>(
        std::ranges::count_if(times, [&](const double t) { return t >= config.WindowStart && t <= config.WindowEnd; }));

    const std::span<const double> iabc_trace = FindTransientCurrent(tran, "U1.IABC");
    report.IabcCurrent = ComputeSignalStats(i_iabc, times, iabc_trace, config.WindowStart, config.WindowEnd);
    report.IabcNodeVoltage = ComputeSignalStats(op.NodeVoltages[N::IABC],
                                                times,
                                                tran.NodeVoltages[N::IABC],
                                                config.WindowStart,
                                                config.WindowEnd);
    report.EnvVoltage = ComputeSignalStats(op.NodeVoltages[N::ENV],
                                           times,
                                           tran.NodeVoltages[N::ENV],
                                           config.WindowStart,
                                           config.WindowEnd);
    report.RectVoltage = ComputeSignalStats(op.NodeVoltages[N::RECT],
                                            times,
                                            tran.NodeVoltages[N::RECT],
                                            config.WindowStart,
                                            config.WindowEnd);
    report.DryVoltage = ComputeSignalStats(op.NodeVoltages[N::DRY],
                                           times,
                                           tran.NodeVoltages[N::DRY],
                                           config.WindowStart,
                                           config.WindowEnd);
    report.WetVoltage = ComputeSignalStats(op.NodeVoltages[N::WET],
                                           times,
                                           tran.NodeVoltages[N::WET],
                                           config.WindowStart,
                                           config.WindowEnd);
    report.FxOutVoltage = ComputeSignalStats(op.NodeVoltages[N::FX_OUT],
                                             times,
                                             tran.NodeVoltages[N::FX_OUT],
                                             config.WindowStart,
                                             config.WindowEnd);
    return report;
}

} // namespace TestSupport

#endif // IMCSIM_DYNA_COMP_FIXTURE_H
