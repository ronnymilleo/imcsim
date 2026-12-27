/**
 * @file    bbd_clock_driver_device.h
 * @brief   Two-phase BBD clock driver (MN3101 / MN3102) device with `FAST_CV` and `TWO_PHASE_CLOCK` modes.
 */

#ifndef NODALYS_BBD_CLOCK_DRIVER_DEVICE_H
#define NODALYS_BBD_CLOCK_DRIVER_DEVICE_H

#include "devices/device.h"
#include "nodalys/bbd_clock_types.h"
#include <complex>
#include <cstddef>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   BbdClockDriverDevice
 * @brief   Seven-terminal two-phase BBD clock driver (`OSC`, `MOD`, `VDD`, `GND`, `CP1`, `CP2`, `VGG`).
 * @details Always drives `VGG = VggRatio * VDD` (guarded for `VDD <= 0`) through `OutputResistance`. In `FAST_CV`
 *          mode, `MOD` maps smoothly to `[CvOutMinVoltage, CvOutMaxVoltage]` on `CP1` (complementary on `CP2`) while
 *          `OSC` stays high-Z. In `TWO_PHASE_CLOCK` mode, `OSC` runs a hysteretic Schmitt RC relaxation oscillator
 *          through `OscDriveResistance` modulated by `MOD`, outputting complementary `0` to `VDD` clocks.
 */
class BbdClockDriverDevice : public Device,
                             public FrequencyDevice,
                             public TransientDevice,
                             public EventDevice,
                             public NonlinearDevice {
public:
    BbdClockDriverDevice(int osc_node,
                         int mod_node,
                         int vdd_node,
                         int gnd_node,
                         int cp1_node,
                         int cp2_node,
                         int vgg_node,
                         const BbdClockDriverParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;

    // FrequencyDevice role
    [[nodiscard]] bool SupportsPoleZero() const override { return false; }

    void StampFrequencyDelta(const ComplexStamper &stamper, double omega) const override;

    // TransientDevice role
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;
    bool HasSwitched() const override;

    // EventDevice role
    [[nodiscard]] std::size_t EventCount() const override;
    [[nodiscard]] double EvaluateEvent(std::size_t index, const std::vector<double> &x) const override;

    // NonlinearDevice role
    bool SupportsHarmonicBalance() const override { return false; }

    [[nodiscard]] DeviceRoles GetRoles() override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    /// Target voltage and partial derivatives for a single Thevenin output terminal.
    struct OutputDrive {
        double Voltage = 0.0;
        double ModDerivative = 0.0;
        double SupplyDerivative = 0.0;
    };

    /// Computed drive targets for all active driver outputs at the current operating state.
    struct DriverTargets {
        OutputDrive Osc;
        OutputDrive Cp1;
        OutputDrive Cp2;
        OutputDrive Vgg;
    };

    int m_OscNode;
    int m_ModNode;
    int m_VddNode;
    int m_GndNode;
    int m_Cp1Node;
    int m_Cp2Node;
    int m_VggNode;
    BbdClockDriverParameters m_Params;
    double m_OscDriveConductance = 0.0;
    double m_OutputConductance = 0.0;

    // Cached DC operating-point derivatives for small-signal AC current readouts
    double m_DcCp1ModGain = 0.0;
    double m_DcCp2ModGain = 0.0;
    double m_DcCp1SupplyGain = 0.0;
    double m_DcCp2SupplyGain = 0.0;
    double m_DcVggSupplyGain = 0.0;

    // Hysteretic oscillator state and tentative step tracking
    bool m_HasAcceptedStart = false;
    bool m_LastStartedFromUic = false;
    bool m_LastWasTransient = false;
    bool m_SavedIsOscHigh = false;
    bool m_PendingOscHigh = false;

    [[nodiscard]] bool EvaluateNextOscState(double v_osc, double v_mod, double v_dd, bool hold_discrete_state) const;
    [[nodiscard]] DriverTargets ComputeTargets(double v_mod, double v_dd, bool is_transient) const;
    void StampOutput(MnaSystem &sys,
                     int out_node,
                     double conductance,
                     const OutputDrive &drive,
                     double v_mod,
                     double v_dd) const;
};

} // namespace Nodalys

#endif // NODALYS_BBD_CLOCK_DRIVER_DEVICE_H
