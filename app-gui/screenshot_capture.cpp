/**
 * @file    screenshot_capture.cpp
 * @brief   Offscreen SDL3 GPU renderer and framebuffer readback to PNG for scripted documentation screenshots.
 */

#include "screenshot_capture.h"

#include "base/imgui_setup.h"
#include "base/theme.h"
#include "imgui.h"
#include "imgui_impl_sdlgpu3.h"
#include "implot.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <vector>

namespace GUI {

namespace {

constexpr SDL_GPUTextureFormat TARGET_FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr int BYTES_PER_PIXEL = 4;

struct SurfaceDeleter {
    void operator()(SDL_Surface *surface) const {
        if (surface != nullptr) {
            SDL_DestroySurface(surface);
        }
    }
};

using SurfacePtr = std::unique_ptr<SDL_Surface, SurfaceDeleter>;

SDL_Rect ClampCrop(const SDL_Rect crop, const int width, const int height) {
    const int x = std::clamp(crop.x, 0, std::max(0, width - 1));
    const int y = std::clamp(crop.y, 0, std::max(0, height - 1));
    const int max_w = std::max(1, width - x);
    const int max_h = std::max(1, height - y);
    return {.x = x, .y = y, .w = std::clamp(crop.w, 1, max_w), .h = std::clamp(crop.h, 1, max_h)};
}

[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string>
DownloadTextureBytes(SDL_GPUDevice *device, SDL_GPUTexture *texture, const int width, const int height) {
    const auto byte_size =
        static_cast<Uint32>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * BYTES_PER_PIXEL);
    SDL_GPUTransferBufferCreateInfo transfer_info{};
    transfer_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    transfer_info.size = byte_size;
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(device, &transfer_info);
    if (transfer == nullptr) {
        return std::unexpected(std::format("SDL_CreateGPUTransferBuffer failed: {}", SDL_GetError()));
    }

    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
    if (cmd == nullptr) {
        SDL_ReleaseGPUTransferBuffer(device, transfer);
        return std::unexpected(std::format("SDL_AcquireGPUCommandBuffer failed: {}", SDL_GetError()));
    }
    SDL_GPUCopyPass *copy_pass = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion source{};
    source.texture = texture;
    source.w = static_cast<Uint32>(width);
    source.h = static_cast<Uint32>(height);
    source.d = 1;
    SDL_GPUTextureTransferInfo destination{};
    destination.transfer_buffer = transfer;
    SDL_DownloadFromGPUTexture(copy_pass, &source, &destination);
    SDL_EndGPUCopyPass(copy_pass);

    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (fence == nullptr) {
        SDL_ReleaseGPUTransferBuffer(device, transfer);
        return std::unexpected(std::format("SDL_SubmitGPUCommandBufferAndAcquireFence failed: {}", SDL_GetError()));
    }
    const bool waited = SDL_WaitForGPUFences(device, true, &fence, 1);
    SDL_ReleaseGPUFence(device, fence);
    if (!waited) {
        SDL_ReleaseGPUTransferBuffer(device, transfer);
        return std::unexpected(std::format("SDL_WaitForGPUFences failed: {}", SDL_GetError()));
    }

    void *mapped = SDL_MapGPUTransferBuffer(device, transfer, false);
    if (mapped == nullptr) {
        SDL_ReleaseGPUTransferBuffer(device, transfer);
        return std::unexpected(std::format("SDL_MapGPUTransferBuffer failed: {}", SDL_GetError()));
    }
    const auto *raw = static_cast<const std::uint8_t *>(mapped);
    std::vector<std::uint8_t> pixels(raw, raw + byte_size);
    SDL_UnmapGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    return pixels;
}

[[nodiscard]] std::expected<void, std::string> WriteRgbaPng(std::vector<std::uint8_t> &pixels,
                                                            const int width,
                                                            const int height,
                                                            const std::optional<SDL_Rect> crop,
                                                            const std::filesystem::path &output_path) {
    SurfacePtr full(
        SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels.data(), width * BYTES_PER_PIXEL));
    if (!full) {
        return std::unexpected(std::format("SDL_CreateSurfaceFrom failed: {}", SDL_GetError()));
    }
    SDL_Surface *to_save = full.get();
    SurfacePtr cropped;
    if (crop) {
        const SDL_Rect rect = ClampCrop(*crop, width, height);
        cropped.reset(SDL_CreateSurface(rect.w, rect.h, SDL_PIXELFORMAT_RGBA32));
        if (!cropped) {
            return std::unexpected(std::format("SDL_CreateSurface failed: {}", SDL_GetError()));
        }
        SDL_SetSurfaceBlendMode(full.get(), SDL_BLENDMODE_NONE);
        if (!SDL_BlitSurface(full.get(), &rect, cropped.get(), nullptr)) {
            return std::unexpected(std::format("SDL_BlitSurface failed: {}", SDL_GetError()));
        }
        to_save = cropped.get();
    }
    std::error_code ec;
    if (output_path.has_parent_path()) {
        std::filesystem::create_directories(output_path.parent_path(), ec);
    }
    if (!SDL_SavePNG(to_save, output_path.string().c_str())) {
        return std::unexpected(std::format("SDL_SavePNG({}): {}", output_path.string(), SDL_GetError()));
    }
    return {};
}

} // namespace

OffscreenCapture::~OffscreenCapture() {
    Shutdown();
}

/**
 * @brief   Initializes SDL in background mode, creates an offscreen GPU device and initializes Dear ImGui, ImPlot and
 *          the additive GlowRenderer.
 * @return  Nothing on success, or an error string when SDL or the GPU device cannot be initialized.
 */
std::expected<void, std::string> OffscreenCapture::Init() {
    SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return std::unexpected(std::format("SDL_Init failed: {}", SDL_GetError()));
    }
    m_HasSDL = true;

    m_Device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL
                                       | SDL_GPU_SHADERFORMAT_METALLIB,
                                   false,
                                   nullptr);
    if (m_Device == nullptr) {
        return std::unexpected(std::format("SDL_CreateGPUDevice failed: {}", SDL_GetError()));
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ConfigureImGui();

    ImGui_ImplSDLGPU3_InitInfo init_info{};
    init_info.Device = m_Device;
    init_info.ColorTargetFormat = TARGET_FORMAT;
    if (!ImGui_ImplSDLGPU3_Init(&init_info)) {
        return std::unexpected("ImGui_ImplSDLGPU3_Init failed");
    }
    m_HasImGuiBackend = true;
    (void)m_GlowRenderer.Init(m_Device, TARGET_FORMAT);
    return {};
}

/**
 * @brief   Releases the offscreen texture, GlowRenderer, ImGui/ImPlot contexts, GPU device and SDL video subsystem.
 */
void OffscreenCapture::Shutdown() {
    if (m_Device != nullptr) {
        SDL_WaitForGPUIdle(m_Device);
    }
    ReleaseTargetTexture();
    m_GlowRenderer.Shutdown();
    if (ImGui::GetCurrentContext() != nullptr) {
        if (m_HasImGuiBackend) {
            ImGui_ImplSDLGPU3_Shutdown();
            m_HasImGuiBackend = false;
        }
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
    }
    if (m_Device != nullptr) {
        SDL_DestroyGPUDevice(m_Device);
        m_Device = nullptr;
    }
    if (m_HasSDL) {
        SDL_Quit();
        m_HasSDL = false;
    }
}

/**
 * @brief   Returns the additive glow renderer bound to the offscreen GPU device.
 * @return  Reference to the GlowRenderer passed into AppFrame constructors.
 */
GlowRenderer &OffscreenCapture::GetGlowRenderer() {
    return m_GlowRenderer;
}

/**
 * @brief   Advances and renders one offscreen application frame into the color target texture.
 * @param[in,out] frame          Application frame to update and render.
 * @param[in]     width          Framebuffer width in pixels.
 * @param[in]     height         Framebuffer height in pixels.
 * @param[in]     delta_seconds  Simulated frame time step in seconds.
 * @param[in]     overlay        Optional foreground overlay callback invoked right before ImGui::Render().
 * @return  Nothing on success, or an error string if the GPU target or command buffer fails.
 */
std::expected<void, std::string> OffscreenCapture::RenderFrame(AppFrame &frame,
                                                               const int width,
                                                               const int height,
                                                               const float delta_seconds,
                                                               const std::function<void()> &overlay) {
    if (const auto target = EnsureTargetSize(width, height); !target) {
        return target;
    }
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = {static_cast<float>(width), static_cast<float>(height)};
    io.DisplayFramebufferScale = {1.0f, 1.0f};
    io.DeltaTime = delta_seconds;

    ImGui_ImplSDLGPU3_NewFrame();
    frame.Update(overlay);

    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_Device);
    if (cmd == nullptr) {
        return std::unexpected(std::format("SDL_AcquireGPUCommandBuffer failed: {}", SDL_GetError()));
    }
    ImDrawData *draw_data = ImGui::GetDrawData();
    ImGui_ImplSDLGPU3_PrepareDrawData(draw_data, cmd);

    const ImVec4 background = GetThemeBackground();
    SDL_GPUColorTargetInfo target_info{};
    target_info.texture = m_TargetTexture;
    target_info.clear_color = SDL_FColor{background.x, background.y, background.z, background.w};
    target_info.load_op = SDL_GPU_LOADOP_CLEAR;
    target_info.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *render_pass = SDL_BeginGPURenderPass(cmd, &target_info, 1, nullptr);
    m_GlowRenderer.SetRenderPass(render_pass);
    ImGui_ImplSDLGPU3_RenderDrawData(draw_data, cmd, render_pass);
    m_GlowRenderer.SetRenderPass(nullptr);
    SDL_EndGPURenderPass(render_pass);

    if (!SDL_SubmitGPUCommandBuffer(cmd)) {
        return std::unexpected(std::format("SDL_SubmitGPUCommandBuffer failed: {}", SDL_GetError()));
    }
    return {};
}

/**
 * @brief   Reads the current offscreen color target texture from the GPU and writes it (or a crop of it) as a PNG.
 * @param[in] output_path  Destination PNG path; parent directories are created automatically.
 * @param[in] crop         Optional pixel crop rectangle within `[0..width, 0..height]`.
 * @return  Nothing on success, or an error message if GPU readback or PNG writing fails.
 */
std::expected<void, std::string> OffscreenCapture::SavePng(const std::filesystem::path &output_path,
                                                           const std::optional<SDL_Rect> crop) {
    if (m_Device == nullptr || m_TargetTexture == nullptr || m_Width <= 0 || m_Height <= 0) {
        return std::unexpected("No rendered frame is available to save");
    }
    std::expected<std::vector<std::uint8_t>, std::string> pixels =
        DownloadTextureBytes(m_Device, m_TargetTexture, m_Width, m_Height);
    if (!pixels) {
        return std::unexpected(pixels.error());
    }
    return WriteRgbaPng(*pixels, m_Width, m_Height, crop, output_path);
}

std::expected<void, std::string> OffscreenCapture::EnsureTargetSize(const int width, const int height) {
    if (width <= 0 || height <= 0) {
        return std::unexpected("Invalid screenshot dimensions");
    }
    if (m_TargetTexture != nullptr && m_Width == width && m_Height == height) {
        return {};
    }
    if (m_Device != nullptr) {
        SDL_WaitForGPUIdle(m_Device);
    }
    ReleaseTargetTexture();

    SDL_GPUTextureCreateInfo texture_info{};
    texture_info.type = SDL_GPU_TEXTURETYPE_2D;
    texture_info.format = TARGET_FORMAT;
    texture_info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    texture_info.width = static_cast<Uint32>(width);
    texture_info.height = static_cast<Uint32>(height);
    texture_info.layer_count_or_depth = 1;
    texture_info.num_levels = 1;
    texture_info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    m_TargetTexture = SDL_CreateGPUTexture(m_Device, &texture_info);
    if (m_TargetTexture == nullptr) {
        return std::unexpected(std::format("SDL_CreateGPUTexture failed: {}", SDL_GetError()));
    }
    m_Width = width;
    m_Height = height;
    return {};
}

void OffscreenCapture::ReleaseTargetTexture() {
    if (m_Device != nullptr && m_TargetTexture != nullptr) {
        SDL_ReleaseGPUTexture(m_Device, m_TargetTexture);
        m_TargetTexture = nullptr;
    }
    m_Width = 0;
    m_Height = 0;
}

} // namespace GUI
