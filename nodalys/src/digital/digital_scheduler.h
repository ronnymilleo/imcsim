/**
 * @file    digital_scheduler.h
 * @brief   Event-driven simulation queue with inertial delay cancellation, delta cycles, and state rollback.
 */

#ifndef NODALYS_DIGITAL_SCHEDULER_H
#define NODALYS_DIGITAL_SCHEDULER_H

#include "nodalys/types.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

namespace Nodalys {

/// Zero-based handle identifying a discrete digital signal net inside `DigitalEngineDevice`.
using DigitalNetId = std::uint32_t;
inline constexpr DigitalNetId INVALID_DIGITAL_NET = std::numeric_limits<DigitalNetId>::max();

/**
 * @struct  DigitalEvent
 * @brief   A scheduled discrete net transition ordered chronologically and by delta sequence.
 */
struct DigitalEvent {
    double Time = 0.0;
    std::uint64_t Sequence = 0;
    DigitalNetId Net = 0;
    DigitalLevel Value = DigitalLevel::UNKNOWN;
};

/**
 * @struct  DigitalSchedulerSnapshot
 * @brief   Captured discrete scheduler state used to commit or roll back rejected transient steps.
 */
struct DigitalSchedulerSnapshot {
    std::vector<DigitalLevel> NetLevels;
    std::vector<DigitalEvent> PendingEvents;
    std::uint64_t NextSequence = 1;
    double CurrentTime = 0.0;
    bool HasHitLoopGuard = false;
};

/**
 * @class   DigitalScheduler
 * @brief   Manages four-value discrete signal states and chronologically ordered inertial-delay events.
 */
class DigitalScheduler {
public:
    /// Callback invoked as `on_change(net, event_time, new_value)` when a scheduled transition updates a net level.
    using NetChangeCallback = std::function<void(DigitalNetId, double, DigitalLevel)>;

    void Reset(std::size_t net_count, DigitalLevel initial_level = DigitalLevel::UNKNOWN);
    void SetLevelDirect(DigitalNetId net, DigitalLevel value);
    void Schedule(DigitalNetId net, DigitalLevel value, double delivery_time);
    void AdvanceTo(double target_time, const NetChangeCallback &on_net_change);

    [[nodiscard]] DigitalLevel GetLevel(DigitalNetId net) const;
    [[nodiscard]] double NextEventTime(double after_time) const;
    [[nodiscard]] double CurrentTime() const;
    [[nodiscard]] bool HasHitLoopGuard() const;
    [[nodiscard]] std::size_t NetCount() const;
    [[nodiscard]] DigitalSchedulerSnapshot CaptureSnapshot() const;
    void RestoreSnapshot(const DigitalSchedulerSnapshot &snapshot);

private:
    std::vector<DigitalLevel> m_NetLevels;
    std::vector<DigitalEvent> m_PendingEvents;
    std::uint64_t m_NextSequence = 1;
    double m_CurrentTime = 0.0;
    bool m_HasHitLoopGuard = false;

    void CancelPendingOnNet(DigitalNetId net);
    void InsertOrderedEvent(const DigitalEvent &event);
};

} // namespace Nodalys

#endif // NODALYS_DIGITAL_SCHEDULER_H
