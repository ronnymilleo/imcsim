/**
 * @file    mesfet_device.cpp
 * @brief   Curtice-quadratic MESFET compact model (NMF/PMF).
 */

#include "devices/semiconductors/mesfet_device.h"

#include <cmath>

namespace Nodalys {

/**
 * @brief   Constructs an N-channel or P-channel Curtice-quadratic MESFET (`Z` element).
 * @param[in] drain            External drain MNA unknown index.
 * @param[in] gate             External gate MNA unknown index.
 * @param[in] source           External source MNA unknown index.
 * @param[in] internal_drain   Internal drain unknown index (negative if \f$R_D = 0\f$).
 * @param[in] internal_source  Internal source unknown index (negative if \f$R_S = 0\f$).
 * @param[in] parameters       Nominal MESFET model parameters.
 * @param[in] pmf              True for P-channel PMF, false for N-channel NMF.
 */
MesfetDevice::MesfetDevice(const int drain,
                           const int gate,
                           const int source,
                           const int internal_drain,
                           const int internal_source,
                           const MesfetParameters parameters,
                           const bool pmf)
    : JunctionFetDevice(drain,
                        gate,
                        source,
                        internal_drain,
                        internal_source,
                        ExtractJunctionFetGateParameters(parameters),
                        pmf),
      m_Parameters(parameters) {
}

std::unique_ptr<Device> MesfetDevice::Clone() const {
    return std::make_unique<MesfetDevice>(*this);
}

FetChannel MesfetDevice::EvaluateChannel(const double vgs_eff, const double vds_eff) const {
    const double vov = vgs_eff - m_Parameters.ThresholdVoltage;
    if (vov <= 0.0 || vds_eff <= 0.0) {
        return {};
    }
    const double beta = m_Parameters.Beta;
    const double alpha = m_Parameters.Alpha;
    const double lambda = m_Parameters.ChannelModulation;
    const double t = std::tanh(alpha * vds_eff);
    const double mod = 1.0 + lambda * vds_eff;
    const double beta_vov2 = beta * vov * vov;
    return {.Current = beta_vov2 * mod * t,
            .Gm = 2.0 * beta * vov * mod * t,
            .Gds = beta_vov2 * (lambda * t + mod * alpha * (1.0 - t * t))};
}

} // namespace Nodalys
