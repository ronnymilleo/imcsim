# Directory scope keeps CI caches limited to dependencies and preserves user launchers in local builds.
if(IMCSIM_VENDOR_COMPILER_LAUNCHER)
    set(CMAKE_C_COMPILER_LAUNCHER "${IMCSIM_VENDOR_COMPILER_LAUNCHER}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${IMCSIM_VENDOR_COMPILER_LAUNCHER}")
endif()

# =============================================================================
# SDL
# =============================================================================

# Built from the submodule, not taken from the system, and linked statically: every platform carries the same
# version inside the executable, with no library to ship next to it. Its GPU API renders Dear ImGui (Direct3D 12 on
# Windows, Vulkan on Linux), and its tests, examples and test library stay out
set(SDL_SHARED OFF)
set(SDL_STATIC ON)
set(SDL_TEST_LIBRARY OFF)
set(SDL_TESTS OFF)
set(SDL_EXAMPLES OFF)
# Audio stays on for transient waveform playback; on Linux SDL3 dynamically loads PipeWire, PulseAudio and ALSA via
# dlopen (no new DT_NEEDED dependencies), and Windows/macOS use built-in WASAPI/CoreAudio. SDL_Renderer stays on as a
# fallback (D3D11, D3D9, OpenGL, Metal and CPU software rendering) for machines without Vulkan or Direct3D 12. Other
# unused subsystems stay out so the build does not depend on which of their libraries the machine has installed; video,
# GPU, dialogs and the gamepad (navigation in Dear ImGui) stay in
set(SDL_AUDIO ON)
set(SDL_CAMERA OFF)
set(SDL_RENDER ON)
set(SDL_HAPTIC OFF)
set(SDL_POWER OFF)
set(SDL_SENSOR OFF)
add_subdirectory(SDL)

# =============================================================================
# imgui
# =============================================================================

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/imgui)

add_library(imgui
        STATIC
            ${IMGUI_DIR}/imgui.cpp
            ${IMGUI_DIR}/imgui_draw.cpp
            ${IMGUI_DIR}/imgui_tables.cpp
            ${IMGUI_DIR}/imgui_widgets.cpp
            ${IMGUI_DIR}/imgui_demo.cpp
            ${IMGUI_DIR}/backends/imgui_impl_sdlgpu3.cpp
            ${IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp
            ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
            ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp
)

target_include_directories(imgui
        PUBLIC
            ${IMGUI_DIR}
            ${IMGUI_DIR}/backends
)

target_link_libraries(imgui
        PUBLIC
            SDL3::SDL3
)

target_compile_definitions(imgui PUBLIC IMGUI_DEFINE_MATH_OPERATORS)

# =============================================================================
# implot
# =============================================================================

# The demo is left out: it is not used and warns under C++23
set(IMPLOT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/implot)

add_library(implot
        STATIC
            ${IMPLOT_DIR}/implot.cpp
            ${IMPLOT_DIR}/implot_items.cpp
)

target_include_directories(implot
        PUBLIC
            ${IMPLOT_DIR}
)

target_link_libraries(implot
        PUBLIC
            imgui
)

# =============================================================================
# nlohmann/json
# =============================================================================

# Header-only; its own tests and install rules stay off because it is not the top-level project
add_subdirectory(json)

# =============================================================================
# CLI11
# =============================================================================

# Header-only CLI argument parser for Nodalys CLI
set(CLI11_BUILD_TESTS OFF CACHE BOOL "Build CLI11 tests" FORCE)
set(CLI11_BUILD_EXAMPLES OFF CACHE BOOL "Build CLI11 examples" FORCE)
set(CLI11_BUILD_DOCS OFF CACHE BOOL "Build CLI11 docs" FORCE)
add_subdirectory(CLI11)

# =============================================================================
# Catch2
# =============================================================================

if(BUILD_TESTS)
    add_subdirectory(Catch2)
    list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/Catch2/extras)
endif()
