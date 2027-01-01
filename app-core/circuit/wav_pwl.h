/**
 * @file    wav_pwl.h
 * @brief   Reconstruction of decoded WAV samples as piecewise linear source points.
 */

#ifndef IMCSIM_WAV_PWL_H
#define IMCSIM_WAV_PWL_H

#include "circuit/components/source.h"
#include "circuit/wav_decode.h"
#include <cstddef>
#include <expected>
#include <string>
#include <vector>

namespace Core {

/// The production band-limited mode uses four PWL intervals per original sample interval.
inline constexpr int WAV_BAND_LIMITED_FACTOR = 4;

[[nodiscard]] std::expected<std::vector<PWLPoint>, std::string>
BuildWavPWLPoints(const DecodedWav &decoded, double peak_amplitude, int reconstruction_factor);
std::size_t GetWavPWLFrameLimit(int reconstruction_factor);

} // namespace Core

#endif // IMCSIM_WAV_PWL_H
