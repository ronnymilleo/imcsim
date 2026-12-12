/**
 * @file    sweep_stream.h
 * @brief   Wall-clock throttling of the partial results an AC or DC sweep streams to its monitor.
 */

#ifndef NODALYS_SWEEP_STREAM_H
#define NODALYS_SWEEP_STREAM_H

#include <chrono>
#include <cstddef>

namespace Nodalys {

/// Shortest wall-clock gap between two streamed partial results of a sweep.
inline constexpr std::chrono::duration<double> SWEEP_CHUNK_INTERVAL{0.03};
/// Most unsent points a sweep lets accumulate before it streams regardless of the clock.
inline constexpr std::size_t SWEEP_CHUNK_POINT_LIMIT = 4096;

/**
 * @struct  SweepStream
 * @brief   How many points of a sweep were streamed last and when, so chunks go out at a pace a plot can follow.
 */
struct SweepStream {
    std::size_t Sent = 0; ///< Points the last streamed partial result contained.
    std::chrono::steady_clock::time_point LastSend = std::chrono::steady_clock::now();

    /**
     * @brief   Tells whether the points made since the last chunk are due to go to the monitor.
     * @param[in] point_count  Points the sweep has made so far.
     * @return  True when a chunk should be published now; the caller marks the points sent after posting it.
     */
    [[nodiscard]] bool IsDue(const std::size_t point_count) const {
        return point_count > Sent
            && (std::chrono::steady_clock::now() - LastSend > SWEEP_CHUNK_INTERVAL
                || point_count - Sent > SWEEP_CHUNK_POINT_LIMIT);
    }
};

} // namespace Nodalys

#endif // NODALYS_SWEEP_STREAM_H