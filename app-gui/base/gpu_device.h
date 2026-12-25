/**
 * @file    gpu_device.h
 * @brief   Creates an SDL3 GPU device configured for the shader formats and Direct3D 12 resource tier the interface
 *          uses.
 */

#ifndef IMCSIM_GPU_DEVICE_H
#define IMCSIM_GPU_DEVICE_H

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_properties.h>

namespace GUI {

// Creation
[[nodiscard]] SDL_GPUDevice *CreateGPUDevice(bool is_debug_mode);
[[nodiscard]] SDL_PropertiesID CreateGPUDeviceProperties(bool is_debug_mode);

} // namespace GUI

#endif // IMCSIM_GPU_DEVICE_H
