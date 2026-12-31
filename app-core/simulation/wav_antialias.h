/**
 * @file    wav_antialias.h
 * @brief   Oversampled Blackman-Harris FIR decimation filter for anti-aliased transient-to-WAV resampling.
 */

#ifndef IMCSIM_WAV_ANTIALIAS_H
#define IMCSIM_WAV_ANTIALIAS_H

#include "simulation/wav_export.h"
#include <cstddef>
#include <span>
#include <vector>

namespace Core {

/// Oversampling ratio used before FIR low-pass filtering and decimation to the output audio rate.
inline constexpr int ANTI_ALIAS_OVERSAMPLE_FACTOR = 8;
/// Odd tap count of the symmetric 4-term Blackman-Harris windowed-sinc decimation filter.
inline constexpr std::size_t ANTI_ALIAS_FIR_TAPS = 257;
/// Low-pass cutoff as a fraction of the output sample rate (~16.5 kHz at 44.1 kHz, ~18.0 kHz at 48 kHz).
inline constexpr double ANTI_ALIAS_CUTOFF_RATIO = 0.374;
/// Maximum number of output samples processed per bounded oversampled scratch chunk.
inline constexpr std::size_t ANTI_ALIAS_CHUNK_OUTPUT_SAMPLES = 4096;

// Filter design
std::vector<double> BuildAntiAliasFilterTaps(std::size_t tap_count = ANTI_ALIAS_FIR_TAPS,
                                             double cutoff_ratio = ANTI_ALIAS_CUTOFF_RATIO,
                                             int oversample_factor = ANTI_ALIAS_OVERSAMPLE_FACTOR);

// Segment evaluation
double EvaluateTraceSegment(std::span<const double> times,
                            std::span<const double> values,
                            std::span<const double> pchip_slopes,
                            std::size_t segment,
                            double time,
                            WavInterpolation interpolation);

// Filtered resampling
std::vector<double> ResampleTraceFilteredDecimate(std::span<const double> times,
                                                  std::span<const double> values,
                                                  std::span<const double> pchip_slopes,
                                                  double from_time,
                                                  std::size_t sample_count,
                                                  int sample_rate_hz,
                                                  WavInterpolation interpolation);

} // namespace Core

#endif // IMCSIM_WAV_ANTIALIAS_H
