/**
 * @file    parallel_batch.cpp
 * @brief   Runs a batch of independent indexed items on a per-batch team of std::jthread workers.
 */

#include "parallel/parallel_batch.h"

#include <algorithm>
#include <thread>

namespace Nodalys {

/**
 * @brief   Chooses how many worker threads a batch of independent items should use.
 * @param[in] count        Number of items in the batch.
 * @param[in] max_threads  Upper bound on the team size, or 0 to use the hardware concurrency.
 * @return  1 when the batch has at most one item or the bound is 1; otherwise the smaller of the item count and the
 *          bound (the hardware concurrency when the bound is 0), never less than 1.
 */
std::size_t GetBatchThreadCount(const std::size_t count, const std::size_t max_threads) {
    if (count <= 1) {
        return 1;
    }
    std::size_t limit = max_threads;
    if (limit == 0) {
        const unsigned int cores = std::thread::hardware_concurrency();
        limit = cores > 1 ? static_cast<std::size_t>(cores) : std::size_t{2};
    }
    return std::min(count, limit);
}

/**
 * @brief   Gives the contiguous index range a single worker owns in the static partition of a batch.
 * @details The one place the partition formula lives, so the runner and any caller mapping items to workers agree
 *          exactly; the ranges tile `[0, count)` without gaps or overlap for any team size.
 * @param[in] count   Number of items in the batch.
 * @param[in] team    Number of workers sharing the batch, at least 1.
 * @param[in] worker  Zero-based worker index, less than `team`.
 * @return  The half-open range `[count * worker / team, count * (worker + 1) / team)`.
 */
BatchRange GetBatchRange(const std::size_t count, const std::size_t team, const std::size_t worker) {
    return {.Begin = (count * worker) / team, .End = (count * (worker + 1)) / team};
}

} // namespace Nodalys
