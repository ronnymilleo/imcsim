/**
 * @file    parallel_batch_tests.cpp
 * @brief   Tests of the per-batch worker team: the serial fallback, full index coverage, the static partition,
 *          cancellation, early stop and progress monotonicity.
 */

#include <catch2/catch_test_macros.hpp>

#include "parallel/parallel_batch.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace {

/// Records the indices each thread ran, so a test can check the static partition is contiguous per worker.
struct ThreadLog {
    std::mutex Mutex;
    std::map<std::thread::id, std::vector<std::size_t>> ByThread;

    void Add(const std::size_t index) {
        const std::lock_guard<std::mutex> lock(Mutex);
        ByThread[std::this_thread::get_id()].push_back(index);
    }
};

/**
 * @brief   The contiguous range the runner assigns to worker `w` of a team of `team` over `count` items, written
 *          independently of the implementation so the test checks the partition against a separate formula.
 */
std::vector<std::size_t> ExpectedRange(const std::size_t count, const std::size_t team, const std::size_t worker) {
    std::vector<std::size_t> range;
    for (std::size_t index = (count * worker) / team; index < (count * (worker + 1)) / team; ++index) {
        range.push_back(index);
    }
    return range;
}

} // namespace

TEST_CASE("The team size never exceeds the item count and falls to one for a trivial batch",
          "[nodalys][parallel_batch]") {
    CHECK(Nodalys::GetBatchThreadCount(0, 0) == 1);
    CHECK(Nodalys::GetBatchThreadCount(1, 0) == 1);
    CHECK(Nodalys::GetBatchThreadCount(100, 1) == 1);
    CHECK(Nodalys::GetBatchThreadCount(3, 8) == 3);
    CHECK(Nodalys::GetBatchThreadCount(100, 4) == 4);
    CHECK(Nodalys::GetBatchThreadCount(100, 0) >= 1);
    CHECK(Nodalys::GetBatchThreadCount(100, 0) <= 100);
}

TEST_CASE("An empty batch runs no items", "[nodalys][parallel_batch]") {
    std::atomic<std::size_t> runs = 0;
    Nodalys::RunBatch(0, 0, Nodalys::BatchMonitor{}, [&](const std::size_t) {
        runs.fetch_add(1);
        return true;
    });
    CHECK(runs.load() == 0);
}

TEST_CASE("A batch of one item runs on the calling thread", "[nodalys][parallel_batch]") {
    const std::thread::id caller = std::this_thread::get_id();
    std::thread::id ran_on;
    Nodalys::RunBatch(1, 0, Nodalys::BatchMonitor{}, [&](const std::size_t) {
        ran_on = std::this_thread::get_id();
        return true;
    });
    CHECK(ran_on == caller);
}

TEST_CASE("A team of one runs every item serially on the calling thread, each exactly once",
          "[nodalys][parallel_batch]") {
    const std::thread::id caller = std::this_thread::get_id();
    constexpr std::size_t COUNT = 64;
    std::vector<std::size_t> hits(COUNT, 0);
    bool all_on_caller = true;
    Nodalys::RunBatch(COUNT, 1, Nodalys::BatchMonitor{}, [&](const std::size_t index) {
        all_on_caller = all_on_caller && std::this_thread::get_id() == caller;
        hits[index] += 1;
        return true;
    });
    CHECK(all_on_caller);
    CHECK(std::all_of(hits.begin(), hits.end(), [](const std::size_t hit) { return hit == 1; }));
}

TEST_CASE("A parallel batch runs every index exactly once", "[nodalys][parallel_batch]") {
    constexpr std::size_t COUNT = 257;
    std::vector<std::atomic<std::size_t>> hits(COUNT);
    for (auto &hit : hits) {
        hit.store(0);
    }
    Nodalys::RunBatch(COUNT, 4, Nodalys::BatchMonitor{}, [&](const std::size_t index) {
        hits[index].fetch_add(1);
        return true;
    });
    CHECK(std::all_of(hits.begin(), hits.end(), [](const std::atomic<std::size_t> &hit) { return hit.load() == 1; }));
}

TEST_CASE("The static partition gives each worker one contiguous range of indices", "[nodalys][parallel_batch]") {
    constexpr std::size_t COUNT = 100;
    constexpr std::size_t TEAM = 4;
    ThreadLog log;
    Nodalys::RunBatch(COUNT, TEAM, Nodalys::BatchMonitor{}, [&](const std::size_t index) {
        log.Add(index);
        return true;
    });

    // Collect the observed per-thread ranges and compare them, as a sorted set, to the partition the runner promises
    std::vector<std::vector<std::size_t>> observed;
    for (auto &[thread, indices] : log.ByThread) {
        std::sort(indices.begin(), indices.end());
        observed.push_back(indices);
    }
    std::vector<std::vector<std::size_t>> expected;
    for (std::size_t worker = 0; worker < TEAM; ++worker) {
        expected.push_back(ExpectedRange(COUNT, TEAM, worker));
    }
    std::sort(observed.begin(), observed.end());
    std::sort(expected.begin(), expected.end());
    CHECK(observed == expected);
}

TEST_CASE("Cancellation asked before the first item runs nothing", "[nodalys][parallel_batch]") {
    std::atomic<std::size_t> runs = 0;
    Nodalys::BatchMonitor monitor;
    monitor.ShouldStop = []() { return true; };
    Nodalys::RunBatch(100, 4, monitor, [&](const std::size_t) {
        runs.fetch_add(1);
        return true;
    });
    CHECK(runs.load() == 0);
}

TEST_CASE("A run_item returning false stops the serial sweep at that item", "[nodalys][parallel_batch]") {
    std::size_t runs = 0;
    Nodalys::RunBatch(100, 1, Nodalys::BatchMonitor{}, [&](const std::size_t index) {
        runs += 1;
        return index < 10;
    });
    CHECK(runs == 11);
}

TEST_CASE("Progress reports strictly increasing completed counts up to the total", "[nodalys][parallel_batch]") {
    constexpr std::size_t COUNT = 200;
    std::mutex mutex;
    std::vector<std::size_t> reported;
    Nodalys::BatchMonitor monitor;
    monitor.OnProgress = [&](const std::size_t completed) {
        const std::lock_guard<std::mutex> lock(mutex);
        reported.push_back(completed);
    };
    Nodalys::RunBatch(COUNT, 4, monitor, [](const std::size_t) { return true; });

    CHECK_FALSE(reported.empty());
    CHECK(reported.back() == COUNT);
    for (std::size_t index = 0; index < reported.size(); ++index) {
        CHECK(reported[index] >= 1);
        CHECK(reported[index] <= COUNT);
        if (index > 0) {
            CHECK(reported[index] > reported[index - 1]);
        }
    }
}

TEST_CASE("A serial sweep reports progress one item at a time", "[nodalys][parallel_batch]") {
    std::vector<std::size_t> reported;
    Nodalys::BatchMonitor monitor;
    monitor.OnProgress = [&](const std::size_t completed) { reported.push_back(completed); };
    Nodalys::RunBatch(5, 1, monitor, [](const std::size_t) { return true; });
    CHECK(reported == std::vector<std::size_t>{1, 2, 3, 4, 5});
}
