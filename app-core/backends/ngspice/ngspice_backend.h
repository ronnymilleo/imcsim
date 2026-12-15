/**
 * @file    ngspice_backend.h
 * @brief   Simulation backend that runs circuits through the ngspice shared library.
 */

#ifndef IMCSIM_NGSPICE_BACKEND_H
#define IMCSIM_NGSPICE_BACKEND_H

#include "simulation/simulation_backend.h"
#include <mutex>
#include <optional>

namespace Core {

/**
 * @class   NgspiceBackend
 * @brief   Runs circuits through the ngspice shared library, one global instance per process.
 * @details Runs are synchronous and single-threaded, and the library is cleaned after each one.
 */
class NgspiceBackend : public SimulationBackend {
public:
    std::string_view GetName() const override;
    const BackendCapabilities &GetCapabilities() const override;

    OperatingPointRun RunOperatingPoint(const Circuit &circuit,
                                        const std::optional<double> &temperature_celsius,
                                        bool allow_warm_restart) override;
    TransientRun RunTransient(const Circuit &circuit,
                              const TransientSettings &settings,
                              const std::optional<double> &temperature_celsius,
                              const RunMonitor &monitor,
                              bool allow_warm_restart = false) override;
    ACSweepRun RunACSweep(const Circuit &circuit,
                          const ACSweepSettings &settings,
                          const std::optional<double> &temperature_celsius,
                          const RunMonitor &monitor,
                          bool allow_warm_restart) override;
    DCSweepRun RunDCSweep(const Circuit &circuit,
                          const DCSweepSettings &settings,
                          const std::optional<double> &temperature_celsius,
                          const RunMonitor &monitor,
                          bool allow_warm_restart) override;
    NoiseRun RunNoise(const Circuit &circuit, const NoiseSettings &settings) override;
    TransferFunctionRun RunTransferFunction(const Circuit &circuit, const TransferFunctionSettings &settings) override;
    SensitivityRun RunSensitivity(const Circuit &circuit, const SensitivitySettings &settings) override;
    PoleZeroRun RunPoleZero(const Circuit &circuit, const PoleZeroSettings &settings) override;
    SParametersRun RunSParameters(const Circuit &circuit, const SParameterSettings &settings) override;

private:
    /// Works the capabilities out once, on first use, by whichever thread asks first, since they are known only after
    /// ngspice starts.
    mutable std::once_flag m_CapabilitiesReady;
    mutable BackendCapabilities m_Capabilities;
};

// Default backend
void UseNgspiceByDefault();

} // namespace Core

#endif // IMCSIM_NGSPICE_BACKEND_H
