/**
 * @file    hb_load_termination.h
 * @brief   Terminates a port of a harmonic balance by a load at the fundamental only, through a frequency stamp.
 */

#ifndef NODALYS_HB_LOAD_TERMINATION_H
#define NODALYS_HB_LOAD_TERMINATION_H

#include "analyses/hb/hb_two_port.h"
#include "mna/mna_system.h"
#include <complex>

namespace Nodalys {

/**
 * @struct  LoadTermination
 * @brief   The load a port sees at the fundamental, on top of the resistor of its reference impedance.
 * @details The port keeps the resistor of its reference impedance at every frequency; at the fundamental, the stamp
 *          adds the difference between the admittance of the load and the one of that resistor, so the port sees the
 *          load there and its reference impedance at DC and at the harmonics.
 */
struct LoadTermination {
    PortTap Port;                    ///< Where the load is connected.
    double FundamentalOmega = 0.0;   ///< Angular frequency of the fundamental, in radians per second.
    double ReferenceOhms = 0.0;      ///< Reference impedance of the port, which the reflection coefficient is against.
    std::complex<double> Reflection; ///< \f$\Gamma_L\f$ of the load at the fundamental.
    std::complex<double> ExtraAdmittance; ///< \f$Y_L - 1 / Z_0\f$, the admittance the stamp adds at the fundamental.
};

// Load
void SetLoadReflection(LoadTermination &termination, std::complex<double> reflection);

// Stamp
[[nodiscard]] FrequencyStamp MakeLoadStamp(const LoadTermination &termination);

} // namespace Nodalys

#endif // NODALYS_HB_LOAD_TERMINATION_H
