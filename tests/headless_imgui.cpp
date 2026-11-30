/**
 * @file    headless_imgui.cpp
 * @brief   Dear ImGui and ImPlot set up as the application sets them up, with no window and no GPU, so a test can run
 *          whole frames.
 */

#include "headless_imgui.h"

#include "base/theme.h"

namespace TestSupport {

namespace {

/// The size of the main window when the application first opens, before any display scaling.
constexpr ImVec2 DISPLAY_SIZE = {1280.0f, 800.0f};
/// One frame of a 60 Hz display, the time ImGui sees go by from one frame to the next.
constexpr float FRAME_SECONDS = 1.0f / 60.0f;
/// What a texture is called once "made"; nothing draws with it, but ImGui wants an identifier that is not invalid.
constexpr ImTextureID HEADLESS_TEXTURE_ID = 1;

} // namespace

/**
 * @brief   Creates the contexts and gives them the configuration, the theme and the fonts of the application.
 */
HeadlessImGui::HeadlessImGui() : m_Gui(ImGui::CreateContext()), m_Plot(ImPlot::CreateContext()) {
    ImGuiIO &io = ImGui::GetIO();
    // A test must leave no file behind, and must not read the layout of an earlier run
    io.IniFilename = nullptr;
    io.DisplaySize = DISPLAY_SIZE;
    io.DeltaTime = FRAME_SECONDS;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    // FinishFrame() handles the textures as a renderer would, so the fonts are baked at each size they are drawn at
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    // As the GPU renderer does, so a plot of many points may pass the 64k vertices that 16-bit indices reach
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    GUI::ApplyTheme();
    GUI::LoadThemeFonts();
}

/**
 * @brief   Destroys the contexts, ImPlot first since it lives inside ImGui.
 */
HeadlessImGui::~HeadlessImGui() {
    ImPlot::DestroyContext(m_Plot);
    ImGui::DestroyContext(m_Gui);
}

/**
 * @brief   Stands in for the renderer after ImGui::Render(): every texture ImGui asked to create or update is taken as
 *          done, and every one it asked to destroy as gone.
 */
void HeadlessImGui::FinishFrame() {
    for (ImTextureData *texture : ImGui::GetPlatformIO().Textures) {
        switch (texture->Status) {
        case ImTextureStatus_WantCreate:
            texture->SetTexID(HEADLESS_TEXTURE_ID);
            texture->SetStatus(ImTextureStatus_OK);
            break;
        case ImTextureStatus_WantUpdates:
            texture->SetStatus(ImTextureStatus_OK);
            break;
        case ImTextureStatus_WantDestroy:
            texture->SetTexID(ImTextureID_Invalid);
            texture->SetStatus(ImTextureStatus_Destroyed);
            break;
        case ImTextureStatus_OK:
        case ImTextureStatus_Destroyed:
        default:
            break;
        }
    }
}

} // namespace TestSupport
