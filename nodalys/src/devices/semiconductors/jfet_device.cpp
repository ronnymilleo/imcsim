/**
 * @file    jfet_device.cpp
 * @brief   SPICE Shichman-Hodges JFET compact model (NJF/PJF).
 */

#include "devices/semiconductors/jfet_device.h"

#include <cmath>

namespace Nodalys {

/**
 * @brief   Constructs an N-channel or P-channel Shichman-Hodges JFET (`J` element).
 * @param[in] drain            External drain MNA unknown index.
 * @param[in] gate             External gate MNA unknown index.
 * @param[in] source           External source MNA unknown index.
 * @param[in] internal_drain   Internal drain unknown index (negative if \f$R_D = 0\f$).
 * @param[in] internal_source  Internal source unknown index (negative if \f$R_S = 0\f$).
 * @param[in] parameters       Nominal JFET model parameters.
 * @param[in] pjf              True for P-channel PJF, false for N-channel NJF.
 */
JfetDevice::JfetDevice(const int drain,
                       const int gate,
                       const int source,
                       const int internal_drain,
                       const int internal_source,
                       const JfetParameters parameters,
                       const bool pjf)
    : JunctionFetDevice(drain,
                        gate,
                        source,
                        internal_drain,
                        internal_source,
                        ExtractJunctionFetGateParameters(parameters),
                        pjf),
      m_Given(parameters) {
    ApplyChannelTemperature(ThermalConditions{});
}

void JfetDevice::SeedOperatingPoint(std::vector<double> &x) const {
    SeedSaturationDrain(x, m_ThresholdVoltage);
}

void JfetDevice::SetTemperature(const ThermalConditions &thermal) {
    JunctionFetDevice::SetTemperature(thermal);
    ApplyChannelTemperature(thermal);
}

std::unique_ptr<Device> JfetDevice::Clone() const {
    return std::make_unique<JfetDevice>(*this);
}

void JfetDevice::ApplyChannelTemperature(const ThermalConditions &thermal) {
    constexpr double PERCENT_TO_UNIT = 0.01;
    const double dt = thermal.TemperatureKelvin - thermal.NominalKelvin;
    m_ThresholdVoltage = m_Given.ThresholdVoltage + m_Given.VtoTempCoeff * dt;
    m_Beta = m_Given.Beta * std::exp(m_Given.BetaTempCoeff * PERCENT_TO_UNIT * dt);
}

FetChannel JfetDevice::EvaluateChannel(const double vgs_eff, const double vds_eff) const {
    const double vov = vgs_eff - m_ThresholdVoltage;
    if (vov <= 0.0 || vds_eff <= 0.0) {
        return {};
    }
    const double lambda = m_Given.ChannelModulation;
    const double mod = 1.0 + lambda * vds_eff;
    if (vds_eff < vov) {
        const double core = vds_eff * (2.0 * vov - vds_eff);
        return {.Current = m_Beta * core * mod,
                .Gm = 2.0 * m_Beta * vds_eff * mod,
                .Gds = 2.0 * m_Beta * (vov - vds_eff) * mod + m_Beta * core * lambda};
    }
    return {.Current = m_Beta * vov * vov * mod, .Gm = 2.0 * m_Beta * vov * mod, .Gds = m_Beta * vov * vov * lambda};
}

} // namespace Nodalys
