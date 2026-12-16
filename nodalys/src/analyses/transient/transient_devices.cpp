/**
 * @file    transient_devices.cpp
 * @brief   Circuit-wide queries and step-lifecycle notifications over stateful transient devices.
 */

#include "analyses/transient/transient_devices.h"

#include "devices/device.h"
#include "devices/sources/independent_sources.h"
#include "devices/sources/transient_noise.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>

namespace Nodalys {

/**
 * @brief   Finds the earliest waveform or switching corner strictly after `time` across all transient devices.
 * @param[in] compiled  Compiled circuit holding the devices.
 * @param[in] time      Simulation instant already reached in seconds.
 * @return  Next breakpoint time in seconds, or positive infinity.
 */
double FindNextCorner(const CompiledCircuit &compiled, const double time) {
    double corner = std::numeric_limits<double>::infinity();
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (const TransientDevice *transient = device->AsTransient()) {
            corner = std::min(corner, transient->NextBreakpoint(time));
        }
    }
    return corner;
}

/**
 * @brief   Finds the earliest waveform corner strictly after `time` among independent sources only.
 * @param[in] compiled  Compiled circuit holding the devices.
 * @param[in] time      Simulation instant already reached in seconds.
 * @return  Next source corner in seconds, or positive infinity.
 */
double FindNextSourceCorner(const CompiledCircuit &compiled, const double time) {
    double corner = std::numeric_limits<double>::infinity();
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (device->AsIndependentSource() != nullptr) {
            if (const TransientDevice *transient = device->AsTransient()) {
                corner = std::min(corner, transient->NextBreakpoint(time));
            }
        }
    }
    return corner;
}

/**
 * @brief   Queries the smallest internal time-step limit requested by any transient device.
 * @param[in] compiled   Compiled circuit holding the devices.
 * @param[in] stop_time  Configured transient stop time in seconds.
 * @return  Maximum allowed time step in seconds, or positive infinity.
 */
double FindMaxDeviceStep(const CompiledCircuit &compiled, const double stop_time) {
    double limit = std::numeric_limits<double>::infinity();
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (const TransientDevice *transient = device->AsTransient()) {
            limit = std::min(limit, transient->MaxTimeStep(stop_time));
        }
    }
    return limit;
}

/**
 * @brief   Queries devices for any missed threshold-crossing breakpoint inside `(step_start, step_end)`.
 * @param[in] compiled    Compiled circuit holding the devices.
 * @param[in] step_start  Start time of the attempted step in seconds.
 * @param[in] step_end    End time of the attempted step in seconds.
 * @return  Earliest missed breakpoint inside the step, or positive infinity.
 */
double FindMissedBreakpoint(const CompiledCircuit &compiled, const double step_start, const double step_end) {
    double earliest = std::numeric_limits<double>::infinity();
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (const TransientDevice *transient = device->AsTransient()) {
            earliest = std::min(earliest, transient->MissedBreakpoint(step_start, step_end));
        }
    }
    return earliest;
}

/**
 * @brief   Checks whether any device explicitly refuses time-domain transient simulation.
 * @param[in] compiled  Compiled circuit holding the devices.
 * @return  First refusal reason string, or `std::nullopt` when all devices are supported.
 */
std::optional<std::string> CheckTransientDevices(const CompiledCircuit &compiled) {
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (const FrequencyDevice *freq = device->AsFrequency()) {
            if (const std::string_view reason = freq->TransientUnsupportedReason(); !reason.empty()) {
                return std::string(reason);
            }
        }
    }
    return std::nullopt;
}

/**
 * @brief   Restores every transient device in `compiled` to its clean pre-run state.
 * @param[in,out] compiled  Compiled circuit holding the devices.
 */
void ResetTransientDevices(CompiledCircuit &compiled) {
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (TransientDevice *transient = device->AsTransient()) {
            transient->ResetTransientState();
        }
    }
}

/**
 * @brief   Seeds all random/noise independent sources deterministically from `seed` (or hardware entropy when zero).
 * @param[in,out] compiled  Compiled circuit holding the devices.
 * @param[in]     seed      User-configured seed, or `0` to draw a fresh seed.
 */
void SeedDeviceRandomness(CompiledCircuit &compiled, const unsigned int seed) {
    const std::uint64_t base_seed = seed != 0 ? static_cast<std::uint64_t>(seed) : std::random_device{}();
    for (std::size_t index = 0; index < compiled.Devices.size(); ++index) {
        if (IndependentSourceDevice *source = compiled.Devices[index]->AsIndependentSource()) {
            source->SetRandomSeed(MixTransientSeed(base_seed, index));
        }
    }
}

/**
 * @brief   Notifies transient devices that a discontinuity or `t = 0` start corner at `time` was committed.
 * @param[in,out] compiled  Compiled circuit holding the devices.
 * @param[in]     time      Simulation time of the committed corner in seconds.
 * @param[in]     max_step  Active maximum step size of the transient run in seconds.
 */
void NoteDeviceCorners(CompiledCircuit &compiled, const double time, const double max_step) {
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (TransientDevice *transient = device->AsTransient()) {
            transient->NoteCorner(time, max_step);
        }
    }
}

/**
 * @brief   Commits the solved state `x` to every stateful transient device after step acceptance.
 * @param[in,out] compiled  Compiled circuit holding the devices.
 * @param[in]     x         Converged MNA solution vector at the end of the accepted step.
 */
void AcceptDeviceStep(CompiledCircuit &compiled, const std::vector<double> &x) {
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (TransientDevice *transient = device->AsTransient()) {
            transient->AcceptStep(x);
        }
    }
}

/**
 * @brief   Restores committed device states across all transient devices when a step is rejected.
 * @param[in,out] compiled  Compiled circuit holding the devices.
 */
void RejectDeviceStep(CompiledCircuit &compiled) {
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (TransientDevice *transient = device->AsTransient()) {
            transient->RejectStep();
        }
    }
}

/**
 * @brief   Reports whether any transient device changed discrete state during the step just solved.
 * @param[in] compiled  Compiled circuit holding the devices.
 * @return  True if any transient device switched state.
 */
bool HasDeviceSwitched(const CompiledCircuit &compiled) {
    return std::ranges::any_of(compiled.Devices, [](const std::unique_ptr<Device> &device) {
        const TransientDevice *transient = device->AsTransient();
        return transient != nullptr && transient->HasSwitched();
    });
}

} // namespace Nodalys
