/**
 * @file    jfet_device.h
 * @brief   SPICE Shichman-Hodges JFET compact model (NJF/PJF).
 */

#ifndef NODALYS_JFET_DEVICE_H
#define NODALYS_JFET_DEVICE_H

#include "devices/semiconductors/junction_fet_device.h"
#include "nodalys/types.h"

namespace Nodalys {

/**
 * @class   JfetDevice
 * @brief   N-channel or P-channel Shichman-Hodges JFET with symmetric drain/source reversal, gate-channel PN diodes,
 *          nonlinear depletion capacitances, series resistances, and temperature scaling.
 * @details Terminal indices: `0 = Drain`, `1 = Gate`, `2 = Source`.
 */
class JfetDevice final : public JunctionFetDevice {
public:
    JfetDevice(int drain,
               int gate,
               int source,
               int internal_drain,
               int internal_source,
               JfetParameters parameters,
               bool pjf);

    void SeedOperatingPoint(std::vector<double> &x) const override;
    void SetTemperature(const ThermalConditions &thermal) override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    JfetParameters m_Given;
    double m_ThresholdVoltage = 0.0;
    double m_Beta = 0.0;

    void ApplyChannelTemperature(const ThermalConditions &thermal);
    [[nodiscard]] FetChannel EvaluateChannel(double vgs_eff, double vds_eff) const override;
};

} // namespace Nodalys

#endif // NODALYS_JFET_DEVICE_H
