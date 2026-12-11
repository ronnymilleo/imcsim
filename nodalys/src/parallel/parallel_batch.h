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
 * @brief   Runs items `0` to `count - 1` once each, in parallel across a static partition when the team is larger
 *          than one.
 * @details Each worker owns the contiguous range `GetBatchRange(count, team, w)` for its index `w`, so the partition
 *          depends only on `count` and the team size, not on scheduling. The calling thread is worker
 *          0. `run_item(index)` returns true to keep going or false to stop scheduling further items on every worker;
 *          `monitor.ShouldStop` is asked before each item and also stops the team. Results must be written by index
 *          into storage the caller pre-sized, since workers complete out of order. `monitor.OnProgress` receives the
 *          completed count, strictly increasing and never called concurrently. A team of one runs serially on the
 *          calling thread.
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
        return;
    }

    std::atomic<bool> should_stop = false;
    std::atomic<std::size_t> finished_count = 0;
    std::mutex progress_mutex;
    std::size_t last_reported = 0;

    // Every worker waits until the whole team is running before taking its range, so the calling thread cannot finish
    // its own chunk before the threads it spawned have started, which on a loaded machine would serialize the batch.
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

} // namespace Nodalys

#endif // NODALYS_PARALLEL_BATCH_H
