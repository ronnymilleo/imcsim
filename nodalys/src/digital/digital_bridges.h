/**
 * @file    digital_bridges.h
 * @brief   Analog-to-digital threshold bridges and digital-to-analog Thevenin output drivers.
 */

#ifndef NODALYS_DIGITAL_BRIDGES_H
#define NODALYS_DIGITAL_BRIDGES_H

#include "digital/digital_scheduler.h"
#include "mna/mna_system.h"
#include "nodalys/logic_bridge.h"
#include "nodalys/types.h"
#include <complex>
#include <vector>

namespace Nodalys {

/**
 * @struct  AnalogToDigitalBridge
 * @brief   Analog input threshold sampler with hysteresis and linearized pull-down conductance.
 */
struct AnalogToDigitalBridge {
    DigitalNetId Net = 0;
    int Unknown = -1;
    double VThresholdLow = 1.5;
    double VThresholdHigh = 3.5;
    double InputConductance = 1e-9;
    double LastVoltage = 0.0;
};

/**
 * @struct  DigitalToAnalogBridge
 * @brief   Linear Norton output driver converting discrete level and Hi-Z transitions into smooth `C^inf` conductances
 *          and current sources.
 */
struct DigitalToAnalogBridge {
    DigitalNetId Net = 0;
    int Unknown = -1;
    double VLow = 0.0;
    double VHigh = 5.0;
    double RiseTime = 1e-9;
    double FallTime = 1e-9;
    double OutputResistance = 50.0;
    double HighZResistance = 1e9;
    SmoothTransition ConductanceTransition;
    SmoothTransition CurrentTransition;
};

// Bridge construction & voltage conversions
[[nodiscard]] double ReadUnknownVoltage(const std::vector<double> &x, int unknown);
[[nodiscard]] DigitalLevel ClassifyDcBridgeVoltage(double voltage, const AnalogToDigitalBridge &bridge);
void AddInputBridgePin(DigitalNetId net,
                       int unknown,
                       const DigitalGateParameters &params,
                       std::vector<int> &net_a2d_index,
                       std::vector<AnalogToDigitalBridge> &a2d);
void AddOutputBridgePin(DigitalNetId net,
                        int unknown,
                        const DigitalGateParameters &params,
                        std::vector<int> &net_d2a_index,
                        std::vector<DigitalToAnalogBridge> &d2a);

// Transient bridge sampling, edge updates, & MNA stamping
void SampleA2DBridges(std::vector<AnalogToDigitalBridge> &a2d,
                      const std::vector<double> &x,
                      double t0,
                      double t1,
                      DigitalScheduler &scheduler,
                      double &first_crossing);
void SetD2ADcLevel(DigitalToAnalogBridge &bridge, DigitalLevel level);
void UpdateD2ATransition(DigitalToAnalogBridge &bridge, DigitalLevel new_value, double event_time);
void ConsiderTransitionBreakpoint(const DigitalToAnalogBridge &bridge, double cutoff, double &earliest);
void ConsiderSingleTransition(const SmoothTransition &transition, double cutoff, double &earliest);
void StampDigitalBridges(MnaSystem &sys,
                         const std::vector<AnalogToDigitalBridge> &a2d,
                         const std::vector<DigitalToAnalogBridge> &d2a,
                         double time);
[[nodiscard]] double
EvaluateD2ATerminalCurrent(const DigitalToAnalogBridge &bridge, const std::vector<double> &x, double time);
[[nodiscard]] std::complex<double>
EvaluateD2AAcCurrent(const DigitalToAnalogBridge &bridge, const std::vector<std::complex<double>> &x_ac, double time);
[[nodiscard]] double
EvaluateA2DBridgeEvent(const AnalogToDigitalBridge &bridge, DigitalLevel current_level, const std::vector<double> &x);

} // namespace Nodalys

#endif // NODALYS_DIGITAL_BRIDGES_H
