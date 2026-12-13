/**
 * @file    parallel_runs_tests.cpp
 * @brief   Tests of the app-core batch runner's thread-count bound: the truth table of GetBatchThreadCount, and that
 *          a bounded team runs every item exactly once, on the calling thread alone when the bound is one.
 */

#include "simulation/parallel_runs.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace {

/// Records which thread ran each index, so a test can check the team size and that every item ran exactly once.
struct RunRecord {
    std::mutex Mutex;
    std::set<std::thread::id> Threads;
    std::vector<std::size_t> CallsPerIndex;

    explicit RunRecord(const std::size_t count) : CallsPerIndex(count, 0) {}

    void Note(const std::size_t index) {
        const std::lock_guard lock(Mutex);
        Threads.insert(std::this_thread::get_id());
        ++CallsPerIndex[index];
    }
};

/**
 * @brief The team size the hardware concurrency gives when no bound is set, as GetBatchThreadCount falls back to it.
 */
std::size_t HardwareTeam(const std::size_t count) {
    const unsigned int cores = std::thread::hardware_concurrency();
    const std::size_t limit = cores > 1 ? static_cast<std::size_t>(cores) : std::size_t{2};
    return std::min(count, limit);
}

} // namespace

TEST_CASE("A single-threaded backend or a batch of at most one run uses one thread whatever the bound",
          "[parallel_runs]") {
    for (const std::size_t max_threads : {std::size_t{0}, std::size_t{1}, std::size_t{4}}) {
        CHECK(Core::GetBatchThreadCount(16, false, max_threads) == 1);
        CHECK(Core::GetBatchThreadCount(1, true, max_threads) == 1);
        CHECK(Core::GetBatchThreadCount(0, true, max_threads) == 1);
    }
}

TEST_CASE("A thread bound caps the team and zero falls back to the hardware concurrency", "[parallel_runs]") {
    CHECK(Core::GetBatchThreadCount(100, true, 1) == 1);
    CHECK(Core::GetBatchThreadCount(100, true, 2) == 2);
    CHECK(Core::GetBatchThreadCount(100, true, 4) == 4);
    CHECK(Core::GetBatchThreadCount(3, true, 4) == 3);
    CHECK(Core::GetBatchThreadCount(100, true, 0) == HardwareTeam(100));
    CHECK(Core::GetBatchThreadCount(100, true) == HardwareTeam(100));
}

TEST_CASE("A bound of one runs every item on the calling thread in index order", "[parallel_runs]") {
    constexpr std::size_t COUNT = 12;
    RunRecord record(COUNT);
    std::vector<std::size_t> order;
    const std::thread::id caller = std::this_thread::get_id();
    Core::RunBatch(
        COUNT,
        true,
        nullptr,
        [&](const std::size_t index) {
            record.Note(index);
            order.push_back(index);
            return true;
        },
        0,
        0,
        1);
    CHECK(record.Threads == std::set<std::thread::id>{caller});
    for (std::size_t index = 0; index < COUNT; ++index) {
        CHECK(record.CallsPerIndex[index] == 1);
        CHECK(order[index] == index);
    }
}

TEST_CASE("A bounded team runs every item exactly once and never exceeds its bound", "[parallel_runs]") {
    constexpr std::size_t COUNT = 16;
    for (const std::size_t max_threads : {std::size_t{2}, std::size_t{4}}) {
        RunRecord record(COUNT);
        Core::RunBatch(
            COUNT,
            true,
            nullptr,
            [&](const std::size_t index) {
                record.Note(index);
                return true;
            },
            0,
            0,
            max_threads);
        CHECK(record.Threads.size() <= max_threads);
        for (std::size_t index = 0; index < COUNT; ++index) {
            CHECK(record.CallsPerIndex[index] == 1);
        }
    }
}

TEST_CASE("A concurrent batch marks its threads, so an inner analysis knows to stay serial", "[parallel_runs]") {
    CHECK_FALSE(Core::IsInsideConcurrentBatch());

    std::mutex mutex;
    std::vector<bool> flags;
    Core::RunBatch(8, true, nullptr, [&](const std::size_t) {
        const bool inside = Core::IsInsideConcurrentBatch();
        const std::lock_guard lock(mutex);
        flags.push_back(inside);
        return true;
    });
    REQUIRE(flags.size() == 8);
    CHECK(std::ranges::all_of(flags, [](const bool inside) { return inside; }));
    CHECK_FALSE(Core::IsInsideConcurrentBatch());

    // A serial batch leaves the flag off: a lone stepped run still sweeps on all cores
    Core::RunBatch(4, false, nullptr, [&](const std::size_t) {
        CHECK_FALSE(Core::IsInsideConcurrentBatch());
        return true;
    });
    CHECK_FALSE(Core::IsInsideConcurrentBatch());
}
