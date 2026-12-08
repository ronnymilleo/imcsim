/**
 * @file    hb_load_termination.cpp
 * @brief   Terminates a port of a harmonic balance by a load at the fundamental only, through a frequency stamp.
 */

#include "analyses/hb/hb_load_termination.h"

#include "analyses/hb/hb_load_pull_measures.h"
#include <cmath>

namespace Nodalys {

namespace {

/// Relative distance from the fundamental within which a frequency of the balance is the fundamental; the balance asks
/// for whole multiples of it, so any other harmonic is far off.
constexpr double FUNDAMENTAL_MATCH_SHARE = 1e-9;

/**
 * @brief   Adds the extra admittance of the load between the terminals of its port at the fundamental, and nothing at
 *          any other frequency.
 */
void StampLoadDelta(const void *context, const ComplexStamper &stamper, const double omega) {
    const auto &termination = *static_cast<const LoadTermination *>(context);
    if (std::abs(omega - termination.FundamentalOmega) > FUNDAMENTAL_MATCH_SHARE * termination.FundamentalOmega) {
        return;
    }
    const std::complex<double> delta = termination.ExtraAdmittance;
    const int positive = termination.Port.PosUnknown;
    const int negative = termination.Port.NegUnknown;
    stamper.Add(positive, positive, delta);
    stamper.Add(negative, negative, delta);
    stamper.Add(positive, negative, -delta);
    stamper.Add(negative, positive, -delta);
}

} // namespace

/**
 * @brief   Sets the load a port sees at the fundamental.
 * @param[in,out] termination  The termination, whose reflection coefficient and extra admittance change.
 * @param[in]     reflection   \f$\Gamma_L\f$ of the load against the reference impedance of the port, inside the unit
 *                             circle.
 */
void SetLoadReflection(LoadTermination &termination, const std::complex<double> reflection) {
    termination.Reflection = reflection;
    termination.ExtraAdmittance =
        ReflectionToAdmittance(reflection, termination.ReferenceOhms) - 1.0 / termination.ReferenceOhms;
}

/**
 * @brief   The frequency stamp that puts the load at the fundamental into the linear part of a balance.
 * @param[in] termination  The termination the stamp reads at each call, so a change of load needs no new stamp; it
 *                         must outlive the stamp.
 * @return  The stamp to register on the reactive matrix of the balance.
 */
FrequencyStamp MakeLoadStamp(const LoadTermination &termination) {
    return {.Stamp = StampLoadDelta, .Context = &termination};
}

} // namespace Nodalys
