/**
 * @file    mesfet_device.h
 * @brief   Curtice-quadratic MESFET compact model (NMF/PMF).
 */

#ifndef NODALYS_MESFET_DEVICE_H
#define NODALYS_MESFET_DEVICE_H

#include "devices/semiconductors/junction_fet_device.h"
#include "nodalys/types.h"

namespace Nodalys {

/**
 * @class   MesfetDevice
 * @brief   N-channel or P-channel Curtice-quadratic MESFET with \f$\tanh(\alpha V_{DS})\f$ saturation, symmetric
 *          drain/source reversal, Schottky gate diodes, and nonlinear depletion capacitances.
 * @details Terminal indices: `0 = Drain`, `1 = Gate`, `2 = Source`.
 */
class MesfetDevice final : public JunctionFetDevice {
public:
    MesfetDevice(int drain,
                 int gate,
                 int source,
                 int internal_drain,
                 int internal_source,
                 MesfetParameters parameters,
                 bool pmf);

    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    MesfetParameters m_Parameters;

    [[nodiscard]] FetChannel EvaluateChannel(double vgs_eff, double vds_eff) const override;
};

} // namespace Nodalys

#endif // NODALYS_MESFET_DEVICE_H
