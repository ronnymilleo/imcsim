/**
 * @file    triode_device.h
 * @brief   Three-terminal Norman Koren vacuum tube triode device for Nodalys.
 */

#ifndef NODALYS_DEVICES_VACUUM_TUBES_TRIODE_DEVICE_H
#define NODALYS_DEVICES_VACUUM_TUBES_TRIODE_DEVICE_H

#include "devices/device.h"
#include "nodalys/types.h"

namespace Nodalys {

/**
 * @class   TriodeDevice
 * @brief   Norman Koren vacuum tube triode with smooth plate current and positive-grid conduction.
 * @details Terminal indices: `0 = Plate`, `1 = Grid`, `2 = Cathode`. Inter-electrode capacitances (\f$C_{gp}\f$,
 *          \f$C_{gk}\f$, \f$C_{pk}\f$) are added by CircuitCompiler around this core device so dynamic stamping and
 *          harmonic balance reuse CapacitorDevice directly.
 */
class TriodeDevice : public Device, public NonlinearDevice {
public:
    TriodeDevice(int plate, int grid, int cathode, TriodeParameters parameters);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    double OutputNoiseVariance(const std::vector<double> &x_dc,
                               const std::vector<std::complex<double>> &adjoint,
                               double frequency_hz) const override;
    void SetTemperature(const ThermalConditions &thermal) override;
    bool Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const override;

    [[nodiscard]] DeviceRoles GetRoles() override { return {.Nonlinear = this}; }

    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    /// Evaluated plate and grid currents with their exact analytic partial derivatives at one bias point.
    struct OperatingPoint {
        double PlateCurrent = 0.0;     ///< \f$I_p\f$ from plate to cathode, in Amperes.
        double PlateConductance = 0.0; ///< \f$g_p = \partial I_p / \partial V_{pk}\f$, in Siemens.
        double Transconductance = 0.0; ///< \f$g_m = \partial I_p / \partial V_{gk}\f$, in Siemens.
        double GridCurrent = 0.0;      ///< \f$I_g\f$ from grid to cathode, in Amperes.
        double GridConductance = 0.0;  ///< \f$g_{gk} = \partial I_g / \partial V_{gk}\f$, in Siemens.
    };

    int m_Plate;
    int m_Grid;
    int m_Cathode;
    TriodeParameters m_Parameters;
    ThermalConditions m_Thermal;

    OperatingPoint Evaluate(double vpk, double vgk) const;
};

} // namespace Nodalys

#endif // NODALYS_DEVICES_VACUUM_TUBES_TRIODE_DEVICE_H
