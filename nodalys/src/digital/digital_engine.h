/**
 * @file    digital_engine.h
 * @brief   Event-driven digital simulation device with A2D hysteresis bridges, D2A Thevenin drivers, and rollback.
 */

#ifndef NODALYS_DIGITAL_ENGINE_H
#define NODALYS_DIGITAL_ENGINE_H

#include "devices/device.h"
#include "digital/digital_bridges.h"
#include "digital/digital_elements.h"
#include "digital/digital_scheduler.h"
#include "nodalys/types.h"
#include <cstddef>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace Nodalys {

/**
 * @struct  CompiledDigitalElementSpec
 * @brief   Compiler-lowered specification for one event-driven gate, latch, or flip-flop referencing MNA unknowns.
 */
struct CompiledDigitalElementSpec {
    DigitalElementKind Kind = DigitalElementKind::GATE;
    LogicGateType GateType = LogicGateType::AND;
    bool ActiveLowEnable = false;
    bool ActiveLowClear = true;
    bool InvertParallelOutputs = false;
    double CascadeOutputResistance = 50.0;
    std::vector<int> InputUnknowns;
    std::vector<int> OutputUnknowns;
    DigitalGateParameters Params;
    std::string Name;
    DigitalElement::EvalCallback Callback;
};

/**
 * @class   DigitalEngineDevice
 * @brief   Circuit-wide event-driven digital simulation engine synchronized with the MNA solver through A2D and D2A
 *          bridges.
 */
class DigitalEngineDevice final : public Device, public NonlinearDevice, public TransientDevice, public EventDevice {
public:
    explicit DigitalEngineDevice(const std::vector<CompiledDigitalElementSpec> &specs);

    // Device interface
    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    [[nodiscard]] DeviceRoles GetRoles() override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

    // NonlinearDevice interface
    bool SupportsHarmonicBalance() const override;

    // TransientDevice interface
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;
    bool HasSwitched() const override;
    double NextBreakpoint(double time) const override;
    void NoteCorner(double time, double max_step) override;
    [[nodiscard]] double MissedBreakpoint(double step_start, double step_end) const override;
    [[nodiscard]] std::size_t EventCount() const override;
    [[nodiscard]] double EvaluateEvent(std::size_t index, const std::vector<double> &x) const override;

    // Diagnostics
    [[nodiscard]] bool HasHitLoopGuard() const;
    [[nodiscard]] int FindElementOutputTerminal(std::size_t element_index, std::size_t output_index = 0) const;

private:
    std::vector<DigitalElement> m_Elements;
    std::vector<std::vector<std::size_t>> m_NetConsumers;
    std::vector<int> m_NetD2AIndex;

    // Initial topology & uncommitted DC/initial templates
    std::size_t m_NetCount = 1;
    std::vector<AnalogToDigitalBridge> m_InitialA2D;
    std::vector<DigitalToAnalogBridge> m_InitialD2A;
    std::vector<DigitalElementState> m_InitialElementStates;

    // Committed transient state at `m_CommittedTime`
    bool m_HasCommittedStart = false;
    double m_CommittedTime = 0.0;
    double m_LastEvalTime = 0.0;
    DigitalScheduler m_CommittedScheduler;
    std::vector<AnalogToDigitalBridge> m_CommittedA2D;
    std::vector<DigitalToAnalogBridge> m_CommittedD2A;
    std::vector<DigitalElementState> m_CommittedElements;

    // Trial state evaluated during Newton iterations of the current step
    DigitalScheduler m_TrialScheduler;
    std::vector<AnalogToDigitalBridge> m_TrialA2D;
    std::vector<DigitalToAnalogBridge> m_TrialD2A;
    std::vector<DigitalElementState> m_TrialElements;
    bool m_TrialHasSwitched = false;
    double m_TrialFirstCrossingTime = std::numeric_limits<double>::infinity();
    double m_TrialMinEdgeDuration = 1e-9;

    void BuildBridges(const std::vector<CompiledDigitalElementSpec> &specs,
                      const std::vector<int> &net_to_unknown,
                      const std::vector<bool> &net_is_driven);
    void CommitTrialState(double committed_time);
    void RestoreTrialFromCommitted();
    void InitializeState();
    void EvaluateDcState(const std::vector<double> &x);
    void EvaluateTransientTrial(const std::vector<double> &x, double target_time);
    void ProcessNetTransition(DigitalNetId net, double event_time, DigitalLevel new_value);
};

} // namespace Nodalys

#endif // NODALYS_DIGITAL_ENGINE_H
