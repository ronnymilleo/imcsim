/**
 * @file    application.h
 * @brief   Top-level application: owns the window, the GPU or renderer backend, Dear ImGui and the main loop.
 */

#ifndef IMCSIM_APPLICATION_H
#define IMCSIM_APPLICATION_H

#include "app_frame.h"
#include "overlays/glow_renderer.h"

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_video.h>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @enum    RenderBackend
 * @brief   Graphics backend driving the main window and Dear ImGui rendering.
 */
enum class RenderBackend {
    NONE,
    SDL_GPU,
    SDL_RENDERER
};

/**
 * @struct  ApplicationOptions
 * @brief   Command-line startup options for the desktop application.
 */
struct ApplicationOptions {
    bool IsSoftwareRendererForced = false; ///< Skip GPU drivers and render directly on the CPU with SDL_Renderer.

    /**
     * @brief   Checks whether two ApplicationOptions instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const ApplicationOptions &) const = default;
};

/**
 * @class   Application
 * @brief   Owns the SDL window, the active SDL_GPU or SDL_Renderer backend and Dear ImGui, and runs the main loop.
 * @details Call Init() once, then Run() if it succeeded, and always finish with Shutdown().
 *          When SDL_GPU is unavailable (such as older Direct3D 11/9 GPUs or virtual machines without Vulkan/D3D12),
 *          Init() falls back to SDL_Renderer and then to SDL's pure CPU software renderer. Errors collected during the
 *          session are printed to stderr by Shutdown().
 */
class Application {
public:
    explicit Application(ApplicationOptions options = {});
    ~Application() = default;

    RenderBackend GetRenderBackend() const;
    int Init();
    int Run();
    void Shutdown();

private:
    // Platform and rendering
    ApplicationOptions m_Options;
    RenderBackend m_RenderBackend = RenderBackend::NONE;
    float m_SDLWindowScale{};
    SDL_WindowFlags m_SDLWindowFlags{};
    SDL_Window *m_SDLWindow = nullptr;
    SDL_GPUDevice *m_GPUDevice = nullptr;
    SDL_Renderer *m_Renderer = nullptr;
    bool m_HasImGuiPlatformBackend = false;
    bool m_HasImGuiRendererBackend = false;
    GlowRenderer m_GlowRenderer; ///< Declared before the frame, whose editor draws with it.

    // Application state
    std::vector<std::string> m_Errors;
    bool m_IsOpen{true};
    /// imgui.ini in the user's data folder; ImGui keeps only the pointer, so the path lives here.
    std::string m_SettingsPath;
    /// Last title given to the window, so it is only set again when the file or its state changes.
    std::string m_WindowTitle;
    AppFrame m_Frame{m_GlowRenderer};

    // Errors
    void AddError(const std::string &message);
    void DumpErrors();

    // Initialization
    int InitImGui();
    int InitRenderBackend();
    int InitSDL();
    bool TryInitGPU(std::vector<std::string> &attempt_errors);
    bool TryInitRenderer(const char *driver_name, std::vector<std::string> &attempt_errors);

    // Frame
    void EndFrame();
    void EndFrameGPU();
    void EndFrameRenderer();
    void NewFrame();
    void PollEvents();
    void UpdateWindowTitle();
};

// Command-line parsing
[[nodiscard]] std::expected<ApplicationOptions, std::string>
ParseApplicationCli(std::span<const std::string_view> args);
[[nodiscard]] std::expected<ApplicationOptions, std::string> ParseApplicationCli(int argc, char **argv);

} // namespace GUI

#endif // IMCSIM_APPLICATION_H
