/**
 * @file    wav_filter_taps.h
 * @brief   Blackman-Harris windowed-sinc FIR tap design for WAV resampling.
 */

#ifndef IMCSIM_WAV_FILTER_TAPS_H
#define IMCSIM_WAV_FILTER_TAPS_H

#include <cstddef>
#include <vector>

namespace Core {

std::vector<double> BuildBlackmanHarrisSincTaps(std::size_t tap_count, double cutoff_ratio, int oversample_factor);

} // namespace Core

#endif // IMCSIM_WAV_FILTER_TAPS_H
