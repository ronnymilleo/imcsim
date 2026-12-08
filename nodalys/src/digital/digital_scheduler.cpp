/**
 * @file    digital_scheduler.cpp
 * @brief   Event-driven simulation queue with inertial delay cancellation, delta cycles, and state rollback.
 */

#include "digital/digital_scheduler.h"

#include <algorithm>
#include <cmath>

namespace Nodalys {

namespace {

constexpr double EVENT_TIME_EPS = 1e-15;
constexpr int MAX_DELTA_CYCLES = 1000;

bool IsSameTimestamp(const double lhs, const double rhs) {
    return std::fabs(lhs - rhs) <= EVENT_TIME_EPS * std::max({1.0, std::fabs(lhs), std::fabs(rhs)});
}

} // namespace

/**
 * @brief   Clears pending events and initializes all `net_count` digital nets to `initial_level`.
 * @param[in] net_count      Total number of discrete digital nets.
 * @param[in] initial_level  Starting four-value state assigned to every net.
 */
void DigitalScheduler::Reset(const std::size_t net_count, const DigitalLevel initial_level) {
    m_NetLevels.assign(net_count, initial_level);
    m_PendingEvents.clear();
    m_NextSequence = 1;
    m_CurrentTime = 0.0;
    m_HasHitLoopGuard = false;
}

/**
 * @brief   Updates `net` immediately without scheduling or dispatching downstream events (used at DC operating point).
 * @param[in] net    Target net handle.
 * @param[in] value  New four-value level.
 */
void DigitalScheduler::SetLevelDirect(const DigitalNetId net, const DigitalLevel value) {
    if (net < m_NetLevels.size()) {
        m_NetLevels[net] = value;
    }
}

/**
 * @brief   Schedules `net` to transition to `value` at `delivery_time` using inertial delay cancellation.
 * @param[in] net            Target net handle.
 * @param[in] value          New four-value logic level.
 * @param[in] delivery_time  Event delivery timestamp in seconds (clamped to at least `CurrentTime()`).
 */
void DigitalScheduler::Schedule(const DigitalNetId net, const DigitalLevel value, const double delivery_time) {
    if (net >= m_NetLevels.size()) {
        return;
    }
    const double clamped_time = std::max(delivery_time, m_CurrentTime);
    CancelPendingOnNet(net);
    if (value == m_NetLevels[net]) {
        return;
    }
    InsertOrderedEvent({.Time = clamped_time, .Sequence = m_NextSequence++, .Net = net, .Value = value});
}

/**
 * @brief   Processes all scheduled events up to `target_time` in chronological and delta-cycle sequence order.
 * @param[in] target_time    Upper simulation time bound in seconds.
 * @param[in] on_net_change  Callback invoked whenever a processed event alters a net's discrete level.
 */
void DigitalScheduler::AdvanceTo(const double target_time, const NetChangeCallback &on_net_change) {
    double cluster_time = -std::numeric_limits<double>::infinity();
    int delta_count = 0;
    const double cutoff = target_time + EVENT_TIME_EPS * std::max(1.0, std::fabs(target_time));
    while (!m_PendingEvents.empty() && m_PendingEvents.front().Time <= cutoff) {
        const DigitalEvent event = m_PendingEvents.front();
        m_PendingEvents.erase(m_PendingEvents.begin());
        if (IsSameTimestamp(event.Time, cluster_time)) {
            ++delta_count;
            if (delta_count >= MAX_DELTA_CYCLES) {
                m_HasHitLoopGuard = true;
                break;
            }
        } else {
            cluster_time = event.Time;
            delta_count = 1;
        }
        m_CurrentTime = std::max(m_CurrentTime, event.Time);
        if (event.Net < m_NetLevels.size() && event.Value != m_NetLevels[event.Net]) {
            m_NetLevels[event.Net] = event.Value;
            if (on_net_change) {
                on_net_change(event.Net, m_CurrentTime, event.Value);
            }
        }
    }
    m_CurrentTime = std::max(m_CurrentTime, target_time);
}

/**
 * @brief   Returns the current discrete four-value level on `net`.
 * @param[in] net  Digital net handle.
 * @return  Current net level, or `DigitalLevel::UNKNOWN` when out of range.
 */
DigitalLevel DigitalScheduler::GetLevel(const DigitalNetId net) const {
    return net < m_NetLevels.size() ? m_NetLevels[net] : DigitalLevel::UNKNOWN;
}

/**
 * @brief   Returns the timestamp of the earliest pending event strictly after `after_time`, or `+inf`.
 * @param[in] after_time  Reference simulation time in seconds.
 * @return  Next queued event time strictly after `after_time`, or positive infinity.
 */
double DigitalScheduler::NextEventTime(const double after_time) const {
    const double cutoff = after_time + EVENT_TIME_EPS * std::max(1.0, std::fabs(after_time));
    for (const DigitalEvent &event : m_PendingEvents) {
        if (event.Time > cutoff) {
            return event.Time;
        }
    }
    return std::numeric_limits<double>::infinity();
}

/**
 * @brief   Returns the current simulation timestamp reached by the discrete scheduler.
 * @return  Current scheduler time in seconds.
 */
double DigitalScheduler::CurrentTime() const {
    return m_CurrentTime;
}

/**
 * @brief   Reports whether a zero-delay delta-cycle oscillation tripped the safety guard.
 * @return  True when delta iterations at one timestamp reached `MAX_DELTA_CYCLES`.
 */
bool DigitalScheduler::HasHitLoopGuard() const {
    return m_HasHitLoopGuard;
}

/**
 * @brief   Returns the number of digital nets tracked by the scheduler.
 * @return  Total discrete net count.
 */
std::size_t DigitalScheduler::NetCount() const {
    return m_NetLevels.size();
}

/**
 * @brief   Captures a value snapshot of levels and pending events for transient rollback.
 * @return  Copy of the current scheduler state.
 */
DigitalSchedulerSnapshot DigitalScheduler::CaptureSnapshot() const {
    return {.NetLevels = m_NetLevels,
            .PendingEvents = m_PendingEvents,
            .NextSequence = m_NextSequence,
            .CurrentTime = m_CurrentTime,
            .HasHitLoopGuard = m_HasHitLoopGuard};
}

/**
 * @brief   Restores a previously captured scheduler snapshot after a rejected transient step.
 * @param[in] snapshot  Snapshot returned earlier by `CaptureSnapshot()`.
 */
void DigitalScheduler::RestoreSnapshot(const DigitalSchedulerSnapshot &snapshot) {
    m_NetLevels = snapshot.NetLevels;
    m_PendingEvents = snapshot.PendingEvents;
    m_NextSequence = snapshot.NextSequence;
    m_CurrentTime = snapshot.CurrentTime;
    m_HasHitLoopGuard = snapshot.HasHitLoopGuard;
}

void DigitalScheduler::CancelPendingOnNet(const DigitalNetId net) {
    std::erase_if(m_PendingEvents, [net](const DigitalEvent &event) { return event.Net == net; });
}

void DigitalScheduler::InsertOrderedEvent(const DigitalEvent &event) {
    const auto pos = std::ranges::upper_bound(m_PendingEvents, event, [](const DigitalEvent &a, const DigitalEvent &b) {
        return a.Time != b.Time ? a.Time < b.Time : a.Sequence < b.Sequence;
    });
    m_PendingEvents.insert(pos, event);
}

} // namespace Nodalys
