/**
 * @file    bbd_delay_line.h
 * @brief   Pure state and math for a bucket-brigade delay line: ring buffer, VCO phase integration, and CTE filter.
 */

#ifndef NODALYS_BBD_DELAY_LINE_H
#define NODALYS_BBD_DELAY_LINE_H

#include "nodalys/bbd_types.h"
#include <complex>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace Nodalys {

/**
 * @struct  BbdTransferPlan
 * @brief   Transfer count and linear input ramp parameters across a transient step `[t_prev, t_now]`.
 */
struct BbdTransferPlan {
    std::uint64_t TransferCount = 0;
    double NewPhase = 0.0;
    double DeltaHalfCycles = 0.0;
    double FirstInput = 0.0;
    double InputSlope = 0.0;
};

/**
 * @class   BbdDelayLine
 * @brief   Encapsulates committed discrete/continuous BBD state and non-mutating previews for rollback-safe stepping.
 */
class BbdDelayLine {
public:
    explicit BbdDelayLine(const BbdParameters &params);

    // State lifecycle
    void Reset();
    void Initialize(double v_in, double v_ctrl, bool from_uic);
    void AdvanceInternalVco(const BbdTransferPlan &plan, double v_in_now, double v_ctrl_now, double t_now);
    void AdvanceExternalEdge(double v_in_now, double v_ctrl_now, double t_now, bool next_clock_high);

    // Queries and non-mutating previews
    [[nodiscard]] double ComputeClockFrequency(double v_ctrl) const;
    [[nodiscard]] BbdTransferPlan BuildTransferPlan(double v_in_now, double v_ctrl_now, double t_now) const;
    [[nodiscard]] std::pair<double, double> PreviewInternalVcoOutputs(const BbdTransferPlan &plan) const;
    [[nodiscard]] std::pair<double, double> PreviewExternalOutputs(double v_in_now, bool pending_clock_high) const;
    [[nodiscard]] std::pair<std::complex<double>, std::complex<double>> EvaluateAcTransfers(double omega,
                                                                                            double clock_hz) const;

    // Committed state accessors
    [[nodiscard]] double GetTime() const;
    [[nodiscard]] std::uint64_t GetTransferCount() const;
    [[nodiscard]] double GetOut1Held() const;
    [[nodiscard]] double GetOut2Held() const;
    [[nodiscard]] bool IsClockHigh() const;

private:
    std::size_t m_StageCount = 1;
    double m_MinClockHz = 10e3;
    double m_MaxClockHz = 100e3;
    double m_ControlMinVoltage = 0.0;
    double m_ControlMaxVoltage = 5.0;
    double m_ClockThresholdVoltage = 2.5;
    double m_CteAlpha = 0.0;
    double m_CteOneMinusAlpha = 1.0;

    // Committed state (mutated only by Reset, Initialize, and Advance*)
    double m_Time = 0.0;
    double m_InputVoltage = 0.0;
    double m_ControlVoltage = 0.0;
    double m_ClockHz = 0.0;
    /// Fractional half-clock transfer phase in `[0, 1)`; every integer crossing triggers one bucket transfer.
    double m_HalfClockPhase = 0.0;
    double m_CteState = 0.0;
    std::size_t m_WriteIndex = 0;
    std::uint64_t m_TransferCount = 0;
    double m_Out1Held = 0.0;
    double m_Out2Held = 0.0;
    bool m_IsClockHigh = false;
    std::vector<double> m_Ring;

    [[nodiscard]] double EvaluateSampleAtOffset(const BbdTransferPlan &plan, std::uint64_t transfer_index) const;
    void AdvanceFullWrap(const BbdTransferPlan &plan);
    void PushSingleBucket(double sample);
};

} // namespace Nodalys

#endif // NODALYS_BBD_DELAY_LINE_H
