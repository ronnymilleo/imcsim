/**
 * @file    application.h
 * @brief   Top-level application: owns the window, the GPU device, Dear ImGui and the main loop.
 */

#ifndef IMCSIM_APPLICATION_H
#define IMCSIM_APPLICATION_H

#include "app_frame.h"
#include "overlays/glow_renderer.h"

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>
#include <string>
#include <vector>

namespace GUI {

/**
 * @class   Application
 * @brief   Owns the SDL window, the SDL GPU device and Dear ImGui, and runs the main loop.
 * @details Call Init() once, then Run() if it succeeded, and always finish with Shutdown().
 *          Errors collected during the session are printed to stderr by Shutdown(). Each pass of the loop hands the
 *          events of the window to the AppFrame, runs a frame of it and draws what it leaves on the GPU.
 */
class Application {
public:
    Application() = default;
    ~Application() = default;

    int Init();
    int Run();
    void Shutdown();

private:
    // Platform and rendering
    float m_SDLWindowScale{};
    SDL_WindowFlags m_SDLWindowFlags{};
    SDL_Window *m_SDLWindow = nullptr;
    SDL_GPUDevice *m_GPUDevice = nullptr;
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
    int InitSDL();
    int InitGPU();
    int InitImGui();

    // Frame
    void PollEvents();
    void NewFrame();
    void UpdateWindowTitle();
    void EndFrame();
};

} // namespace GUI

#endif // IMCSIM_APPLICATION_H
