/**
 * @file    trace_decimation.cpp
 * @brief   Pixel-aligned min-max envelope decimation for monotonic waveform traces.
 */

#include "plots/trace_decimation.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace GUI {

namespace {

/**
 * @struct  BucketState
 * @brief   Running minimum, maximum and NaN placeholder for one horizontal pixel bucket.
 */
struct BucketState {
    bool HasValue = false;
    bool HasNan = false;
    std::size_t MinIndex = 0;
    std::size_t MaxIndex = 0;
    std::size_t NanIndex = 0;
    double MinValue = 0.0;
    double MaxValue = 0.0;
};

/**
 * @struct  VisibleRange
 * @brief   Index bounds of the visible portion of a trace, expanded by one neighbor on each side.
 */
struct VisibleRange {
    std::size_t First = 0;
    std::size_t FirstVisible = 0;
    std::size_t LastVisibleEnd = 0;
    std::size_t End = 0;
};

void PushSample(DecimatedTrace &output, const double x, const double y) {
    output.Xs.push_back(x);
    output.Ys.push_back(y);
}

DecimatedTrace CopyRange(const std::span<const double> xs,
                         const std::span<const double> ys,
                         const std::size_t first,
                         const std::size_t end) {
    DecimatedTrace output;
    const std::size_t count = end - first;
    output.Xs.reserve(count);
    output.Ys.reserve(count);
    for (std::size_t index = first; index < end; ++index) {
        PushSample(output, xs[index], ys[index]);
    }
    return output;
}

void UpdateBucket(BucketState &bucket, const std::size_t index, const double value) {
    if (std::isnan(value)) {
        if (!bucket.HasNan) {
            bucket.HasNan = true;
            bucket.NanIndex = index;
        }
        return;
    }
    if (!bucket.HasValue) {
        bucket.HasValue = true;
        bucket.MinIndex = index;
        bucket.MaxIndex = index;
        bucket.MinValue = value;
        bucket.MaxValue = value;
        return;
    }
    if (value < bucket.MinValue) {
        bucket.MinValue = value;
        bucket.MinIndex = index;
    }
    if (value > bucket.MaxValue) {
        bucket.MaxValue = value;
        bucket.MaxIndex = index;
    }
}

void FlushBucket(DecimatedTrace &output,
                 const std::span<const double> xs,
                 const std::span<const double> ys,
                 const BucketState &bucket) {
    if (!bucket.HasValue) {
        if (bucket.HasNan) {
            PushSample(output, xs[bucket.NanIndex], ys[bucket.NanIndex]);
        }
        return;
    }
    if (bucket.MinIndex == bucket.MaxIndex) {
        PushSample(output, xs[bucket.MinIndex], ys[bucket.MinIndex]);
        return;
    }
    const std::size_t first = std::min(bucket.MinIndex, bucket.MaxIndex);
    const std::size_t second = std::max(bucket.MinIndex, bucket.MaxIndex);
    PushSample(output, xs[first], ys[first]);
    PushSample(output, xs[second], ys[second]);
}

std::size_t ComputeBucketIndex(const double x, const double x_min, const double span, const std::size_t bucket_count) {
    const double scaled = static_cast<double>(bucket_count) * ((x - x_min) / span);
    if (!std::isfinite(scaled) || scaled <= 0.0) {
        return 0;
    }
    const auto index = static_cast<std::size_t>(scaled);
    return std::min(index, bucket_count - 1);
}

std::optional<VisibleRange> FindVisibleRange(const std::span<const double> xs, const double x_min, const double x_max) {
    const std::size_t count = xs.size();
    const std::size_t first_visible = static_cast<std::size_t>(std::ranges::lower_bound(xs, x_min) - xs.begin());
    const std::size_t last_visible_end = static_cast<std::size_t>(std::ranges::upper_bound(xs, x_max) - xs.begin());
    // Reject traces that lie wholly to the left or right of the visible range
    if (first_visible == count || last_visible_end == 0) {
        return std::nullopt;
    }
    return VisibleRange{.First = first_visible > 0 ? first_visible - 1 : 0,
                        .FirstVisible = first_visible,
                        .LastVisibleEnd = last_visible_end,
                        .End = std::min(count, last_visible_end + 1)};
}

void FillMinMaxBuckets(DecimatedTrace &output,
                       const std::span<const double> xs,
                       const std::span<const double> ys,
                       const VisibleRange &range,
                       const double x_min,
                       const double span,
                       const std::size_t bucket_count) {
    if (range.First < range.FirstVisible) {
        PushSample(output, xs[range.First], ys[range.First]);
    }
    bool has_bucket = false;
    std::size_t current_bucket = 0;
    BucketState bucket;
    for (std::size_t index = range.FirstVisible; index < range.LastVisibleEnd; ++index) {
        const std::size_t next_bucket = ComputeBucketIndex(xs[index], x_min, span, bucket_count);
        if (has_bucket && next_bucket != current_bucket) {
            FlushBucket(output, xs, ys, bucket);
            bucket = {};
        }
        has_bucket = true;
        current_bucket = next_bucket;
        UpdateBucket(bucket, index, ys[index]);
    }
    if (has_bucket) {
        FlushBucket(output, xs, ys, bucket);
    }
    if (range.LastVisibleEnd < range.End) {
        PushSample(output, xs[range.LastVisibleEnd], ys[range.LastVisibleEnd]);
    }
}

} // namespace

/**
 * @brief   Decimates a monotonically non-decreasing waveform trace to preserve its visual min-max envelope within the
 *          given horizontal range.
 * @details Binary-searches `[x_min, x_max]` and widens the slice by one neighbor on each side so lines continue to the
 *          plot borders. Returns the exact raw visible samples whenever there are at most `2 * pixel_width` points,
 *          when `pixel_width <= 0`, or when the X span is zero or overflows. Otherwise groups the in-range points into
 *          `pixel_width` equal-width buckets and emits each non-empty bucket's minimum and maximum samples in their
 *          original time order. NaN values never corrupt min/max comparisons or hide valid peaks; a bucket containing
 *          only NaN values emits one NaN sample to keep gaps visible.
 * @param[in] xs           Monotonically non-decreasing X values.
 * @param[in] ys           Y values paired with `xs`; extra elements beyond the shorter span are ignored.
 * @param[in] x_min        Left edge of the visible X range.
 * @param[in] x_max        Right edge of the visible X range.
 * @param[in] pixel_width  Width of the plot area in pixels.
 * @return  The raw visible slice or its min-max envelope; empty when there are no points crossing `[x_min, x_max]` or
 *          when the range is non-finite or reversed.
 */
DecimatedTrace DecimateMinMax(const std::span<const double> xs,
                              const std::span<const double> ys,
                              const double x_min,
                              const double x_max,
                              const int pixel_width) {
    const std::size_t count = std::min(xs.size(), ys.size());
    if (count == 0 || !std::isfinite(x_min) || !std::isfinite(x_max) || x_max < x_min) {
        return {};
    }
    const std::span<const double> x_slice = xs.first(count);
    const std::span<const double> y_slice = ys.first(count);
    const std::optional<VisibleRange> range = FindVisibleRange(x_slice, x_min, x_max);
    if (!range) {
        return {};
    }

    const std::size_t visible_count = range->End - range->First;
    const double span = x_max - x_min;
    if (pixel_width <= 0 || visible_count <= static_cast<std::size_t>(pixel_width) * 2 || !std::isfinite(span)
        || span <= 0.0) {
        return CopyRange(x_slice, y_slice, range->First, range->End);
    }

    const auto bucket_count = static_cast<std::size_t>(pixel_width);
    DecimatedTrace output;
    output.Xs.reserve(bucket_count * 2 + 2);
    output.Ys.reserve(bucket_count * 2 + 2);
    FillMinMaxBuckets(output, x_slice, y_slice, *range, x_min, span, bucket_count);
    return output;
}

} // namespace GUI
