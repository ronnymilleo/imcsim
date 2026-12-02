/**
 * @file    hb_load_pull_measures.h
 * @brief   The figures of one load of a load-pull: the impedance of the load, the power it takes, gain and PAE.
 */

#ifndef NODALYS_HB_LOAD_PULL_MEASURES_H
#define NODALYS_HB_LOAD_PULL_MEASURES_H

#include "nodalys/results.h"
#include <complex>

namespace Nodalys {

/**
 * @struct  LoadReadings
 * @brief   What one load of a load-pull is measured from, at the fundamental, as peak phasors.
 */
struct LoadReadings {
    double Incident = 0.0;               ///< \f$a_1\f$, the peak incident wave of port 1, real and positive.
    std::complex<double> LoadVoltage;    ///< \f$V_2\f$, the peak voltage across port 2.
    std::complex<double> LoadReflection; ///< \f$\Gamma_L\f$ of the load at the fundamental.
    double ReferenceOhms = 0.0;          ///< Reference impedance of port 2, which \f$\Gamma_L\f$ is against.
    double SupplyPowerWatts = 0.0;       ///< DC power the independent sources deliver.
};

// Load
[[nodiscard]] std::complex<double> ReflectionToImpedance(std::complex<double> reflection, double reference_ohms);
[[nodiscard]] std::complex<double> ReflectionToAdmittance(std::complex<double> reflection, double reference_ohms);

// Figures of one load
[[nodiscard]] LoadPullPoint MeasureLoadPullPoint(const LoadReadings &readings);

} // namespace Nodalys

#endif // NODALYS_HB_LOAD_PULL_MEASURES_H
