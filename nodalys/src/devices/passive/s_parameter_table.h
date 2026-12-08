/**
 * @file    s_parameter_table.h
 * @brief   Reads the scattering matrix of a tabulated N-port at any frequency: interpolated between the points of the
 *          table, held at its edges, and made real for the DC operating point.
 */

#ifndef NODALYS_S_PARAMETER_TABLE_H
#define NODALYS_S_PARAMETER_TABLE_H

#include "nodalys/types.h"
#include <complex>
#include <vector>

namespace Nodalys {

// Reading the table
[[nodiscard]] std::vector<std::complex<double>> InterpolateScattering(const SParameterBlockParameters &params,
                                                                      double frequency_hz);
[[nodiscard]] std::vector<double> GetDcScattering(const SParameterBlockParameters &params);

} // namespace Nodalys

#endif // NODALYS_S_PARAMETER_TABLE_H
