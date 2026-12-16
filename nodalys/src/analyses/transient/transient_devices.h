/**
 * @file    transient_devices.h
 * @brief   Circuit-wide queries and step-lifecycle notifications over stateful transient devices.
 */

#ifndef NODALYS_TRANSIENT_DEVICES_H
#define NODALYS_TRANSIENT_DEVICES_H

#include "compiler/compiled_circuit.h"
#include <optional>
#include <string>
#include <vector>

namespace Nodalys {

// Breakpoints & constraints
[[nodiscard]] double FindNextCorner(const CompiledCircuit &compiled, double time);
[[nodiscard]] double FindNextSourceCorner(const CompiledCircuit &compiled, double time);
[[nodiscard]] double FindMaxDeviceStep(const CompiledCircuit &compiled, double stop_time);
[[nodiscard]] double FindMissedBreakpoint(const CompiledCircuit &compiled, double step_start, double step_end);
[[nodiscard]] std::optional<std::string> CheckTransientDevices(const CompiledCircuit &compiled);

// Step lifecycle
void ResetTransientDevices(CompiledCircuit &compiled);
void SeedDeviceRandomness(CompiledCircuit &compiled, unsigned int seed);
void NoteDeviceCorners(CompiledCircuit &compiled, double time, double max_step);
void AcceptDeviceStep(CompiledCircuit &compiled, const std::vector<double> &x);
void RejectDeviceStep(CompiledCircuit &compiled);
[[nodiscard]] bool HasDeviceSwitched(const CompiledCircuit &compiled);

} // namespace Nodalys

#endif // NODALYS_TRANSIENT_DEVICES_H
