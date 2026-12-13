/**
 * @file    parallel_batch.h
 * @brief   Runs a batch of independent indexed items on a per-batch team of std::jthread workers.
 * @details The team splits the indices into contiguous static ranges, one per worker, so the partition is a pure
 *          function of the item count and the team size and never depends on thread timing. That is what lets a
 *          caller reproduce the same numbers on any core count (jay #91). A team of one, or a batch of at most one
 *          item, runs serially on the calling thread. Cancellation and progress are optional callbacks; the runner
 *          itself holds no state between calls, so there is no persistent pool to shut down.
 */

#ifndef NODALYS_PARALLEL_BATCH_H
#define NODALYS_PARALLEL_BATCH_H

#include <atomic>
#include <cstddef>
#include <functional>
#include <latch>
#include <mutex>
#include <thread>
#include <vector>

namespace Nodalys {

/**
 * @struct  BatchMonitor
 * @brief   Optional cancellation and progress hooks of a batch run.
 */
struct BatchMonitor {
    /// Asked before each item starts; returning true stops scheduling further items on every worker.
    std::function<bool()> ShouldStop = nullptr;
    /// Receives the number of items completed so far, strictly increasing, serialized across workers.
    std::function<void(std::size_t completed)> OnProgress = nullptr;
};

/**
 * @struct  BatchRange
 * @brief   The half-open contiguous index range `[Begin, End)` a single worker owns in a static partition.
 */
struct BatchRange {
    std::size_t Begin = 0;
    std::size_t End = 0;
};

std::size_t GetBatchThreadCount(std::size_t count, std::size_t max_threads);

BatchRange GetBatchRange(std::size_t count, std::size_t team, std::size_t worker);

/**
 * @brief   Runs a batch sequentially on the calling thread, reporting progress after each item completes.
 * @param[in] count     Number of items (`0` to `count - 1`).
 * @param[in] monitor   Optional cancellation and progress hooks.
 * @param[in] run_item  Callable `bool(std::size_t index)` executed once per item; returning false stops the sweep.
 */
template <typename RunItem>
void RunSerialBatch(const std::size_t count, const BatchMonitor &monitor, const RunItem &run_item) {
    for (std::size_t index = 0; index < count; ++index) {
        if (monitor.ShouldStop && monitor.ShouldStop()) {
            return;
        }
        if (!run_item(index)) {
            return;
        }
        if (monitor.OnProgress) {
            monitor.OnProgress(index + 1);
        }
    }
}

/**
 * @brief   Runs a batch concurrently across a team of worker threads, each owning a static contiguous range.
 * @details Each worker owns `GetBatchRange(count, team, w)` for its index `w`, and the calling thread is worker 0. A
 *          latch holds the team until every worker is running, so the calling thread cannot finish its own chunk
 *          before the threads it spawned have started. `run_item(index)` returning false or `monitor.ShouldStop`
 *          stops scheduling on every worker. `monitor.OnProgress` receives the completed count, strictly increasing
 *          and never called concurrently.
 * @param[in] count     Number of items (`0` to `count - 1`).
 * @param[in] team      Total threads in the team (including the calling thread), at least 2.
 * @param[in] monitor   Optional cancellation and progress hooks.
 * @param[in] run_item  Callable `bool(std::size_t index)` executed once per scheduled item.
 */
template <typename RunItem>
void RunConcurrentBatch(const std::size_t count,
                        const std::size_t team,
                        const BatchMonitor &monitor,
                        const RunItem &run_item) {
    std::atomic<bool> should_stop = false;
    std::atomic<std::size_t> finished_count = 0;
    std::mutex progress_mutex;
    std::size_t last_reported = 0;

    std::latch team_ready(static_cast<std::ptrdiff_t>(team));

    const auto worker = [&](const std::size_t worker_index) {
        team_ready.count_down();
        team_ready.wait();
        const BatchRange range = GetBatchRange(count, team, worker_index);
        for (std::size_t index = range.Begin; index < range.End; ++index) {
            if (should_stop.load(std::memory_order_relaxed)) {
                return;
            }
            if (monitor.ShouldStop && monitor.ShouldStop()) {
                should_stop.store(true, std::memory_order_relaxed);
                return;
            }
            if (!run_item(index)) {
                should_stop.store(true, std::memory_order_relaxed);
                return;
            }
            const std::size_t done = finished_count.fetch_add(1, std::memory_order_relaxed) + 1;
            if (monitor.OnProgress) {
                std::lock_guard<std::mutex> lock(progress_mutex);
                if (done > last_reported) {
                    last_reported = done;
                    monitor.OnProgress(done);
                }
            }
        }
    };

    std::vector<std::jthread> workers;
    workers.reserve(team - 1);
    for (std::size_t worker_index = 1; worker_index < team; ++worker_index) {
        workers.emplace_back(worker, worker_index);
    }
    worker(0);
    for (std::jthread &worker_thread : workers) {
        worker_thread.join();
    }
}

/**
 * @brief   Runs items `0` to `count - 1` once each, serially or across a static worker partition.
 * @details A team of one (or a batch of at most one item) runs serially on the calling thread via RunSerialBatch;
 *          otherwise RunConcurrentBatch splits the items into contiguous static ranges, one per worker, so the
 *          partition depends only on `count` and the team size, not on scheduling. Results must be written by index
 *          into storage the caller pre-sized, since workers complete out of order.
 * @param[in] count        Number of items (`0` to `count - 1`); an empty batch returns without calling `run_item`.
 * @param[in] max_threads  Upper bound on the team size, or 0 to use the hardware concurrency.
 * @param[in] monitor      Optional cancellation and progress hooks.
 * @param[in] run_item     Callable `bool(std::size_t index)` executed once per scheduled item.
 */
template <typename RunItem>
void RunBatch(const std::size_t count,
              const std::size_t max_threads,
              const BatchMonitor &monitor,
              const RunItem &run_item) {
    if (count == 0) {
        return;
    }
    const std::size_t team = GetBatchThreadCount(count, max_threads);
    if (team <= 1) {
        RunSerialBatch(count, monitor, run_item);
        return;
    }
    RunConcurrentBatch(count, team, monitor, run_item);
}

} // namespace Nodalys

#endif // NODALYS_PARALLEL_BATCH_H
