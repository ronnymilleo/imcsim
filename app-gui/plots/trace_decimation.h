/**
 * @file    trace_decimation.h
 * @brief   Pixel-aligned min-max envelope decimation for monotonic waveform traces.
 */

#ifndef IMCSIM_TRACE_DECIMATION_H
#define IMCSIM_TRACE_DECIMATION_H

#include <cstddef>
#include <span>
#include <vector>

namespace GUI {

/**
 * @struct  DecimatedTrace
 * @brief   Output X and Y arrays of a decimated trace, ready for line plotting.
 */
struct DecimatedTrace {
    std::vector<double> Xs;
    std::vector<double> Ys;

    /**
     * @brief   Compares two DecimatedTrace values for equality.
     * @return  True when both arrays match.
     */
    bool operator==(const DecimatedTrace &) const = default;
};

// Envelope decimation
DecimatedTrace
DecimateMinMax(std::span<const double> xs, std::span<const double> ys, double x_min, double x_max, int pixel_width);

} // namespace GUI

#endif // IMCSIM_TRACE_DECIMATION_H
