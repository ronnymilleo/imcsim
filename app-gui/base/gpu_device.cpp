/**
 * @file    gpu_device.cpp
 * @brief   Creates an SDL3 GPU device configured for the shader formats and Direct3D 12 resource tier the interface
 *          uses.
 */

#include "base/gpu_device.h"

namespace GUI {

/**
 * @brief   Creates an SDL GPU device accepting SPIR-V, DXBC and Metal shaders and Direct3D 12 Tier 1 resource binding.
 * @details Both the Dear ImGui SDL_GPU backend and GlowRenderer ship DXBC shaders on Direct3D 12 rather than DXIL.
 *          Asking for DXBC avoids forcing Shader Model 6.0 on older Windows 10 GPUs, and allowing fewer resource slots
 *          lets Direct3D 12 Tier 1 adapters initialize instead of failing SDL's default Tier 2 requirement.
 * @param[in] is_debug_mode  True to request GPU API validation layers when installed.
 * @return  Newly created GPU device, or nullptr on failure (check SDL_GetError()).
 */
SDL_GPUDevice *CreateGPUDevice(const bool is_debug_mode) {
    const SDL_PropertiesID properties = CreateGPUDeviceProperties(is_debug_mode);
    if (properties == 0) {
        return nullptr;
    }
    SDL_GPUDevice *device = SDL_CreateGPUDeviceWithProperties(properties);
    SDL_DestroyProperties(properties);
    return device;
}

/**
 * @brief   Builds the SDL property set passed to SDL_CreateGPUDeviceWithProperties().
 * @param[in] is_debug_mode  True to request GPU API validation layers when installed.
 * @return  Property set handle owned by the caller (release with SDL_DestroyProperties()), or 0 on allocation failure.
 */
SDL_PropertiesID CreateGPUDeviceProperties(const bool is_debug_mode) {
    const SDL_PropertiesID properties = SDL_CreateProperties();
    if (properties == 0) {
        return 0;
    }
    SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXBC_BOOLEAN, true);
    SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN, true);
    SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_METALLIB_BOOLEAN, true);
    SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_D3D12_ALLOW_FEWER_RESOURCE_SLOTS_BOOLEAN, true);
    SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, is_debug_mode);
    return properties;
}

} // namespace GUI
