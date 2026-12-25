/**
 * @file    application_tests.cpp
 * @brief   Tests for desktop application CLI parsing and SDL GPU device creation properties.
 */

#include "application.h"
#include "base/gpu_device.h"
#include "screenshot_runner.h"

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_properties.h>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>

namespace {

/**
 * @class   ScopedProperties
 * @brief   Releases an SDL_PropertiesID handle when leaving scope.
 */
class ScopedProperties {
public:
    explicit ScopedProperties(const SDL_PropertiesID id) : m_Id(id) {}

    ~ScopedProperties() {
        if (m_Id != 0) {
            SDL_DestroyProperties(m_Id);
        }
    }

    ScopedProperties(const ScopedProperties &) = delete;
    ScopedProperties &operator=(const ScopedProperties &) = delete;

    [[nodiscard]] SDL_PropertiesID Get() const { return m_Id; }

private:
    SDL_PropertiesID m_Id = 0;
};

} // namespace

TEST_CASE("ParseApplicationCli accepts normal launches and --software-renderer", "[application]") {
    const std::array<std::string_view, 0> empty_args{};
    const auto normal = GUI::ParseApplicationCli(empty_args);
    REQUIRE(normal.has_value());
    CHECK_FALSE(normal->IsSoftwareRendererForced);

    const std::array<std::string_view, 1> software_args = {"--software-renderer"};
    const auto forced = GUI::ParseApplicationCli(software_args);
    REQUIRE(forced.has_value());
    CHECK(forced->IsSoftwareRendererForced);

    // macOS LaunchServices process serial number arguments do not break bundle launches
    const std::array<std::string_view, 2> bundle_args = {"-psn_0_49152", "--software-renderer"};
    const auto bundle = GUI::ParseApplicationCli(bundle_args);
    REQUIRE(bundle.has_value());
    CHECK(bundle->IsSoftwareRendererForced);

    std::string prog = "imcsim";
    std::string flag = "--software-renderer";
    std::array<char *, 2> raw_argv = {prog.data(), flag.data()};
    const auto from_argv = GUI::ParseApplicationCli(static_cast<int>(raw_argv.size()), raw_argv.data());
    REQUIRE(from_argv.has_value());
    CHECK(from_argv->IsSoftwareRendererForced);

    GUI::Application default_app;
    CHECK(default_app.GetRenderBackend() == GUI::RenderBackend::NONE);
}

TEST_CASE("ParseApplicationCli rejects unknown options and does not collide with ParseScreenshotCli", "[application]") {
    const std::array<std::string_view, 1> unknown_flag = {"--unknown-renderer"};
    const auto bad_flag = GUI::ParseApplicationCli(unknown_flag);
    REQUIRE_FALSE(bad_flag.has_value());
    CHECK(bad_flag.error().contains("--unknown-renderer"));

    const std::array<std::string_view, 2> mixed_unknown = {"--software-renderer", "unexpected_arg"};
    CHECK_FALSE(GUI::ParseApplicationCli(mixed_unknown).has_value());

    // Passing --software-renderer leaves ParseScreenshotCli inactive so main() falls through to Application
    const std::array<std::string_view, 1> software_only = {"--software-renderer"};
    const auto screenshot_cli = GUI::ParseScreenshotCli(software_only);
    REQUIRE(screenshot_cli.has_value());
    CHECK_FALSE(screenshot_cli->has_value());
}

TEST_CASE("CreateGPUDeviceProperties enables SPIR-V, DXBC, Metal and D3D12 Tier 1 without requiring DXIL",
          "[application]") {
    const ScopedProperties release_props(GUI::CreateGPUDeviceProperties(false));
    REQUIRE(release_props.Get() != 0);
    CHECK(SDL_GetBooleanProperty(release_props.Get(), SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, false));
    CHECK(SDL_GetBooleanProperty(release_props.Get(), SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXBC_BOOLEAN, false));
    CHECK_FALSE(SDL_GetBooleanProperty(release_props.Get(), SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN, false));
    CHECK(SDL_GetBooleanProperty(release_props.Get(), SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN, false));
    CHECK(SDL_GetBooleanProperty(release_props.Get(), SDL_PROP_GPU_DEVICE_CREATE_SHADERS_METALLIB_BOOLEAN, false));
    CHECK(SDL_GetBooleanProperty(release_props.Get(),
                                 SDL_PROP_GPU_DEVICE_CREATE_D3D12_ALLOW_FEWER_RESOURCE_SLOTS_BOOLEAN,
                                 false));
    CHECK_FALSE(SDL_GetBooleanProperty(release_props.Get(), SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, true));

    const ScopedProperties debug_props(GUI::CreateGPUDeviceProperties(true));
    REQUIRE(debug_props.Get() != 0);
    CHECK(SDL_GetBooleanProperty(debug_props.Get(), SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, false));
}
