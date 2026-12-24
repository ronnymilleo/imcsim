/**
 * @file    screenshot_capture.h
 * @brief   Offscreen SDL3 GPU renderer and framebuffer readback to PNG for scripted documentation screenshots.
 */

#ifndef IMCSIM_SCREENSHOT_CAPTURE_H
#define IMCSIM_SCREENSHOT_CAPTURE_H

#include "app_frame.h"
#include "overlays/glow_renderer.h"
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_rect.h>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace GUI {

/**
 * @class   OffscreenCapture
 * @brief   Owns an offscreen SDL3 GPU device, Dear ImGui context and color target texture, and reads rendered frames
 *          back to PNG files without opening an OS window.
 */
class OffscreenCapture {
public:
    OffscreenCapture() = default;
    ~OffscreenCapture();
    OffscreenCapture(const OffscreenCapture &) = delete;
    OffscreenCapture &operator=(const OffscreenCapture &) = delete;

    [[nodiscard]] std::expected<void, std::string> Init();
    void Shutdown();

    GlowRenderer &GetGlowRenderer();
    [[nodiscard]] std::expected<void, std::string>
    RenderFrame(AppFrame &frame, int width, int height, float delta_seconds, const std::function<void()> &overlay = {});
    [[nodiscard]] std::expected<void, std::string> SavePng(const std::filesystem::path &output_path,
                                                           std::optional<SDL_Rect> crop = std::nullopt);

private:
    SDL_GPUDevice *m_Device = nullptr;
    SDL_GPUTexture *m_TargetTexture = nullptr;
    int m_Width = 0;
    int m_Height = 0;
    bool m_HasSDL = false;
    bool m_HasImGuiBackend = false;
    GlowRenderer m_GlowRenderer;

    [[nodiscard]] std::expected<void, std::string> EnsureTargetSize(int width, int height);
    void ReleaseTargetTexture();
};

} // namespace GUI

#endif // IMCSIM_SCREENSHOT_CAPTURE_H
