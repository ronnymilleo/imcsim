/**
 * @file    application.cpp
 * @brief   Top-level application: owns the window, the GPU or renderer backend, Dear ImGui and the main loop.
 */

#include "application.h"

#include "backends/ngspice/ngspice_library.h"
#include "base/gpu_device.h"
#include "base/imgui_setup.h"
#include "base/theme.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlgpu3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "implot.h"
#include "schematic/preferences.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string>
#include <utility>

namespace GUI {

namespace {

// Debug builds ask for the validation layers of the GPU API; SDL runs without them when they are not installed
#ifdef NDEBUG
constexpr bool GPU_DEBUG_MODE = false;
#else
constexpr bool GPU_DEBUG_MODE = true;
#endif

/**
 * @brief   Where a build that ships digital.cm keeps it: beside the program on Windows, in the PlugIns folder of the
 *          macOS bundle (SDL gives its Resources folder), and in lib/imcsim of the Linux layout, as the AppImage does.
 */
std::filesystem::path GetCodeModelDirectory(const std::filesystem::path &base_path) {
#if defined(_WIN32)
    return base_path;
#elif defined(__APPLE__)
    return base_path / ".." / "PlugIns";
#else
    return base_path / ".." / "lib" / "imcsim";
#endif
}

} // namespace

/**
 * @brief   Constructs an uninitialized application configured with the given startup options.
 * @param[in] options  Startup flags such as forcing the CPU software renderer.
 */
Application::Application(const ApplicationOptions options) : m_Options(options) {
}

/**
 * @brief   Returns the active rendering backend chosen during Init().
 * @return  Active RenderBackend, or RenderBackend::NONE before Init() or after Shutdown().
 */
RenderBackend Application::GetRenderBackend() const {
    return m_RenderBackend;
}

/**
 * @brief   Initializes SDL, the GPU or SDL_Renderer backend and Dear ImGui, in that order.
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE if any step fails.
 * @note    The simulator is told where the program keeps the digital code models, for a build that ships them.
 */
int Application::Init() {
    if (InitSDL() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if (const char *base_path = SDL_GetBasePath()) {
        Core::SetCodeModelDirectory(GetCodeModelDirectory(base_path));
    }
    if (InitRenderBackend() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if (InitImGui() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

/**
 * @brief   Runs the main loop until the user closes the window.
 * @return  EXIT_SUCCESS when the loop ends normally.
 */
int Application::Run() {
    while (m_IsOpen) {
        PollEvents();

        if (SDL_GetWindowFlags(m_SDLWindow) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(10);
            continue;
        }

        NewFrame();
        m_Frame.Update();
        UpdateWindowTitle();
        if (m_Frame.IsQuitConfirmed()) {
            m_IsOpen = false;
        }
        EndFrame();
    }

    return EXIT_SUCCESS;
}

/**
 * @brief   Releases every resource created by Init() and prints the collected errors.
 * @note    Safe to call after a partial Init() regardless of which rendering backend was selected.
 */
void Application::Shutdown() {
    // Stop and destroy any SDL_AudioStream before SDL_Quit() tears down the audio subsystem
    m_Frame.StopAudio();

    if (m_GPUDevice != nullptr) {
        SDL_WaitForGPUIdle(m_GPUDevice);
    }

    m_GlowRenderer.Shutdown();
    if (ImGui::GetCurrentContext() != nullptr) {
        if (m_HasImGuiRendererBackend) {
            switch (m_RenderBackend) {
            case RenderBackend::SDL_GPU:
                ImGui_ImplSDLGPU3_Shutdown();
                break;
            case RenderBackend::SDL_RENDERER:
                ImGui_ImplSDLRenderer3_Shutdown();
                break;
            case RenderBackend::NONE:
            default:
                break;
            }
            m_HasImGuiRendererBackend = false;
        }
        if (m_HasImGuiPlatformBackend) {
            ImGui_ImplSDL3_Shutdown();
            m_HasImGuiPlatformBackend = false;
        }
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
    }

    if (m_Renderer != nullptr) {
        SDL_DestroyRenderer(m_Renderer);
        m_Renderer = nullptr;
    }

    if (m_GPUDevice != nullptr) {
        if (m_SDLWindow != nullptr) {
            SDL_ReleaseWindowFromGPUDevice(m_GPUDevice, m_SDLWindow);
        }
        SDL_DestroyGPUDevice(m_GPUDevice);
        m_GPUDevice = nullptr;
    }

    m_RenderBackend = RenderBackend::NONE;

    if (m_SDLWindow != nullptr) {
        SDL_DestroyWindow(m_SDLWindow);
        m_SDLWindow = nullptr;
    }
    SDL_Quit();

    DumpErrors();
}

void Application::AddError(const std::string &message) {
    m_Errors.push_back(message);
}

void Application::DumpErrors() {
    if (m_Errors.empty()) {
        return;
    }
    std::string message;
    for (const std::string &error : m_Errors) {
        fprintf(stderr, "[imcsim] Error: %s\n", error.c_str());
        message += error + "\n";
    }
    // A program started from a file manager or the Windows release build has no console to show stderr
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "imcsim", message.c_str(), nullptr);
    m_Errors.clear();
}

int Application::InitImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();

    ImGuiIO &io = ImGui::GetIO();
    // The layout and preferences go to the user's data folder (~/.local/share/imcsim on Linux, or under
    // XDG_DATA_HOME), so they do not depend on where the program starts or need a writable install folder
    std::string preferences_path;
    if (char *pref_path = SDL_GetPrefPath(nullptr, "imcsim")) {
        m_SettingsPath = std::string(pref_path) + "imgui.ini";
        preferences_path = std::string(pref_path) + std::string(PREFERENCES_FILE_NAME);
        SDL_free(pref_path);
        io.IniFilename = m_SettingsPath.c_str();
    }
    ConfigureImGui();
    m_Frame.LoadPreferencesFile(std::move(preferences_path));

    ImGuiStyle &style = ImGui::GetStyle();
    style.ScaleAllSizes(m_SDLWindowScale);
    style.FontScaleDpi = m_SDLWindowScale;
    io.ConfigDpiScaleFonts = true;

    switch (m_RenderBackend) {
    case RenderBackend::SDL_GPU: {
        if (!ImGui_ImplSDL3_InitForSDLGPU(m_SDLWindow)) {
            AddError(std::string("ImGui_ImplSDL3_InitForSDLGPU(): ") + SDL_GetError());
            return EXIT_FAILURE;
        }
        m_HasImGuiPlatformBackend = true;
        ImGui_ImplSDLGPU3_InitInfo init_info{};
        init_info.Device = m_GPUDevice;
        init_info.ColorTargetFormat = SDL_GetGPUSwapchainTextureFormat(m_GPUDevice, m_SDLWindow);
        if (!ImGui_ImplSDLGPU3_Init(&init_info)) {
            AddError(std::string("ImGui_ImplSDLGPU3_Init(): ") + SDL_GetError());
            return EXIT_FAILURE;
        }
        m_HasImGuiRendererBackend = true;
        // The glows are an effect the editor can do without, so a failure is reported but does not stop the program
        if (m_GlowRenderer.Init(m_GPUDevice, init_info.ColorTargetFormat) != EXIT_SUCCESS) {
            AddError(std::string("Glow renderer: ") + SDL_GetError());
        }
        break;
    }
    case RenderBackend::SDL_RENDERER:
        if (!ImGui_ImplSDL3_InitForSDLRenderer(m_SDLWindow, m_Renderer)) {
            AddError(std::string("ImGui_ImplSDL3_InitForSDLRenderer(): ") + SDL_GetError());
            return EXIT_FAILURE;
        }
        m_HasImGuiPlatformBackend = true;
        if (!ImGui_ImplSDLRenderer3_Init(m_Renderer)) {
            AddError(std::string("ImGui_ImplSDLRenderer3_Init(): ") + SDL_GetError());
            return EXIT_FAILURE;
        }
        m_HasImGuiRendererBackend = true;
        break;
    case RenderBackend::NONE:
    default:
        AddError("InitImGui(): no active render backend");
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

/**
 * @brief   Initializes SDL_GPU when supported, falling back to hardware SDL_Renderer (D3D11, D3D9, OpenGL, Metal) and
 *          finally to SDL's pure CPU software renderer.
 */
int Application::InitRenderBackend() {
    std::vector<std::string> attempt_errors;
    const bool is_initialized = m_Options.IsSoftwareRendererForced
                                  ? TryInitRenderer(SDL_SOFTWARE_RENDERER, attempt_errors)
                                  : (TryInitGPU(attempt_errors) || TryInitRenderer(nullptr, attempt_errors)
                                     || TryInitRenderer(SDL_SOFTWARE_RENDERER, attempt_errors));
    if (!is_initialized) {
        for (const std::string &error : attempt_errors) {
            AddError(error);
        }
        return EXIT_FAILURE;
    }

    SDL_SetWindowPosition(m_SDLWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_ShowWindow(m_SDLWindow);
    return EXIT_SUCCESS;
}

int Application::InitSDL() {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        AddError(std::string("SDL_Init(): ") + SDL_GetError());
        return EXIT_FAILURE;
    }

    m_SDLWindowScale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    m_SDLWindowFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    m_SDLWindow = SDL_CreateWindow("imcsim",
                                   static_cast<int>(1280 * m_SDLWindowScale),
                                   static_cast<int>(800 * m_SDLWindowScale),
                                   m_SDLWindowFlags);
    if (m_SDLWindow == nullptr) {
        AddError(std::string("SDL_CreateWindow(): ") + SDL_GetError());
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}

bool Application::TryInitGPU(std::vector<std::string> &attempt_errors) {
    SDL_GPUDevice *device = CreateGPUDevice(GPU_DEBUG_MODE);
    if (device == nullptr) {
        attempt_errors.push_back(std::string("SDL_CreateGPUDeviceWithProperties(): ") + SDL_GetError());
        return false;
    }
    if (!SDL_ClaimWindowForGPUDevice(device, m_SDLWindow)) {
        attempt_errors.push_back(std::string("SDL_ClaimWindowForGPUDevice(): ") + SDL_GetError());
        SDL_DestroyGPUDevice(device);
        return false;
    }
    SDL_SetGPUSwapchainParameters(device, m_SDLWindow, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
    m_GPUDevice = device;
    m_RenderBackend = RenderBackend::SDL_GPU;
    return true;
}

bool Application::TryInitRenderer(const char *driver_name, std::vector<std::string> &attempt_errors) {
    SDL_Renderer *renderer = SDL_CreateRenderer(m_SDLWindow, driver_name);
    if (renderer == nullptr) {
        const std::string_view label = driver_name != nullptr ? driver_name : "default";
        attempt_errors.push_back(std::format("SDL_CreateRenderer({}): {}", label, SDL_GetError()));
        return false;
    }
    // Software renderers may not support vertical sync, so a failure here is ignored
    (void)SDL_SetRenderVSync(renderer, 1);
    m_Renderer = renderer;
    m_RenderBackend = RenderBackend::SDL_RENDERER;
    return true;
}

void Application::EndFrame() {
    switch (m_RenderBackend) {
    case RenderBackend::SDL_GPU:
        EndFrameGPU();
        break;
    case RenderBackend::SDL_RENDERER:
        EndFrameRenderer();
        break;
    case RenderBackend::NONE:
    default:
        break;
    }
}

void Application::EndFrameGPU() {
    SDL_GPUCommandBuffer *command_buffer = SDL_AcquireGPUCommandBuffer(m_GPUDevice);
    if (command_buffer == nullptr) {
        return;
    }

    ImDrawData *draw_data = ImGui::GetDrawData();
    SDL_GPUTexture *swapchain_texture = nullptr;
    const bool is_minimized =
        draw_data == nullptr || draw_data->DisplaySize.x <= 0.0f || draw_data->DisplaySize.y <= 0.0f;
    if (!is_minimized
        && SDL_WaitAndAcquireGPUSwapchainTexture(command_buffer, m_SDLWindow, &swapchain_texture, nullptr, nullptr)
        && swapchain_texture != nullptr) {
        // Uploads the vertex and index buffers, which cannot happen inside a render pass
        ImGui_ImplSDLGPU3_PrepareDrawData(draw_data, command_buffer);

        const ImVec4 background = GetThemeBackground();
        SDL_GPUColorTargetInfo target_info{};
        target_info.texture = swapchain_texture;
        target_info.clear_color = SDL_FColor{background.x, background.y, background.z, background.w};
        target_info.load_op = SDL_GPU_LOADOP_CLEAR;
        target_info.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass *render_pass = SDL_BeginGPURenderPass(command_buffer, &target_info, 1, nullptr);
        m_GlowRenderer.SetRenderPass(render_pass);
        ImGui_ImplSDLGPU3_RenderDrawData(draw_data, command_buffer, render_pass);
        m_GlowRenderer.SetRenderPass(nullptr);
        SDL_EndGPURenderPass(render_pass);
    }

    SDL_SubmitGPUCommandBuffer(command_buffer);
}

void Application::EndFrameRenderer() {
    ImDrawData *draw_data = ImGui::GetDrawData();
    if (draw_data == nullptr || draw_data->DisplaySize.x <= 0.0f || draw_data->DisplaySize.y <= 0.0f) {
        return;
    }

    const ImGuiIO &io = ImGui::GetIO();
    const ImVec4 background = GetThemeBackground();
    SDL_SetRenderScale(m_Renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    SDL_SetRenderDrawColorFloat(m_Renderer, background.x, background.y, background.z, background.w);
    SDL_RenderClear(m_Renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(draw_data, m_Renderer);
    SDL_RenderPresent(m_Renderer);
}

void Application::NewFrame() {
    switch (m_RenderBackend) {
    case RenderBackend::SDL_GPU:
        ImGui_ImplSDLGPU3_NewFrame();
        break;
    case RenderBackend::SDL_RENDERER:
        ImGui_ImplSDLRenderer3_NewFrame();
        break;
    case RenderBackend::NONE:
    default:
        return;
    }
    ImGui_ImplSDL3_NewFrame();
}

void Application::PollEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        ImGui_ImplSDL3_ProcessEvent(&event);
        const bool is_main_window_closed =
            event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(m_SDLWindow);
        // A schematic file dropped on the window joins the schematic, like File > Import
        if (event.type == SDL_EVENT_DROP_FILE && event.drop.data != nullptr) {
            m_Frame.RequestImport(std::filesystem::path(event.drop.data));
        }
        if (event.type == SDL_EVENT_QUIT || is_main_window_closed) {
            // The editor asks before unsaved changes are lost and Run() quits once it confirms. Minimized
            // windows draw no frames, so the window is restored for the question to show up
            m_Frame.RequestQuit();
            if (SDL_GetWindowFlags(m_SDLWindow) & SDL_WINDOW_MINIMIZED) {
                SDL_RestoreWindow(m_SDLWindow);
            }
        }
    }
}

/**
 * @brief   Gives the window the title the frame names, only when it changed.
 */
void Application::UpdateWindowTitle() {
    std::string title = m_Frame.GetWindowTitle();
    if (title != m_WindowTitle) {
        SDL_SetWindowTitle(m_SDLWindow, title.c_str());
        m_WindowTitle = std::move(title);
    }
}

/**
 * @brief   Parses command-line arguments for normal desktop application launch (`--software-renderer`).
 * @param[in] args  Command-line tokens excluding `argv[0]`.
 * @return  Parsed startup options, or an error string when an unknown argument is supplied.
 */
std::expected<ApplicationOptions, std::string> ParseApplicationCli(const std::span<const std::string_view> args) {
    ApplicationOptions options;
    for (const std::string_view arg : args) {
        if (arg == "--software-renderer") {
            options.IsSoftwareRendererForced = true;
        } else if (arg.starts_with("-psn_")) {
            // macOS LaunchServices may pass a process serial number when starting an application bundle
            continue;
        } else {
            return std::unexpected(std::format("Unknown command-line option '{}'", arg));
        }
    }
    return options;
}

/**
 * @brief   Overload parsing raw `main(argc, argv)` arguments for normal desktop application launch.
 * @param[in] argc  Argument count from `main`.
 * @param[in] argv  Argument vector from `main`.
 * @return  Parsed startup options, or an error string when an unknown argument is supplied.
 */
std::expected<ApplicationOptions, std::string> ParseApplicationCli(const int argc, char **argv) {
    std::vector<std::string_view> args;
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr) {
            args.emplace_back(argv[i]);
        }
    }
    return ParseApplicationCli(args);
}

} // namespace GUI
