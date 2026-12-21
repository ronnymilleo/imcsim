/**
 * @file    pentode_device.h
 * @brief   Four-terminal Norman Koren vacuum tube pentode and beam-tetrode device for Nodalys.
 */

#ifndef NODALYS_DEVICES_VACUUM_TUBES_PENTODE_DEVICE_H
#define NODALYS_DEVICES_VACUUM_TUBES_PENTODE_DEVICE_H

#include "devices/device.h"
#include "nodalys/types.h"

namespace Nodalys {

/**
 * @class   PentodeDevice
 * @brief   Norman Koren vacuum tube pentode / beam tetrode with smooth plate knee, screen current and control-grid
 *          conduction.
 * @details Terminal indices: `0 = Plate (P)`, `1 = Control Grid (G1)`, `2 = Screen Grid (G2)`, `3 = Cathode (K)`.
 *          Inter-electrode capacitances (\f$C_{g1p}\f$, \f$C_{g1k}\f$, \f$C_{pk}\f$, \f$C_{g2k}\f$) are added by
 *          CircuitCompiler around this core device so dynamic stamping and harmonic balance reuse CapacitorDevice
 *          directly.
 */
class PentodeDevice : public Device, public NonlinearDevice {
public:
    PentodeDevice(int plate, int control_grid, int screen_grid, int cathode, PentodeParameters parameters);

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
    /// Evaluated plate, screen and control-grid currents with their exact analytic partial derivatives.
    struct OperatingPoint {
        double PlateCurrent = 0.0;                ///< \f$I_p\f$ from plate to cathode, in Amperes.
        double PlateConductance = 0.0;            ///< \f$g_p = \partial I_p / \partial V_{pk}\f$, in Siemens.
        double Transconductance = 0.0;            ///< \f$g_m = \partial I_p / \partial V_{g1k}\f$, in Siemens.
        double PlateScreenTransconductance = 0.0; ///< \f$g_{g2} = \partial I_p / \partial V_{g2k}\f$, in Siemens.
        double ScreenCurrent = 0.0;               ///< \f$I_{g2}\f$ from screen grid to cathode, in Amperes.
        double ScreenConductance = 0.0;           ///< \f$g_{22} = \partial I_{g2} / \partial V_{g2k}\f$, in Siemens.
        double ScreenGridTransconductance = 0.0;  ///< \f$g_{21} = \partial I_{g2} / \partial V_{g1k}\f$, in Siemens.
        double ControlGridCurrent = 0.0;          ///< \f$I_{g1}\f$ from control grid to cathode, in Amperes.
        double ControlGridConductance = 0.0;      ///< \f$g_{g1k} = \partial I_{g1} / \partial V_{g1k}\f$, in Siemens.
    };

    int m_Plate;
    int m_ControlGrid;
    int m_ScreenGrid;
    int m_Cathode;
    PentodeParameters m_Parameters;
    ThermalConditions m_Thermal;

    OperatingPoint Evaluate(double vpk, double vg1k, double vg2k) const;
};

} // namespace Nodalys

#endif // NODALYS_DEVICES_VACUUM_TUBES_PENTODE_DEVICE_H
