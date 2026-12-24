/**
 * @file    screenshot_runner.h
 * @brief   Command-line parser and JSON manifest executor for scripted offscreen screenshot generation.
 */

#ifndef IMCSIM_SCREENSHOT_RUNNER_H
#define IMCSIM_SCREENSHOT_RUNNER_H

#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace GUI {

/**
 * @struct  ScreenshotCliOptions
 * @brief   Command-line arguments selecting a screenshot manifest, optional output directory override, and single-shot
 *          filter.
 */
struct ScreenshotCliOptions {
    std::filesystem::path ManifestPath;
    std::optional<std::filesystem::path> OutputDir;
    std::string OnlyShot;
};

// Command-line parsing
[[nodiscard]] std::expected<std::optional<ScreenshotCliOptions>, std::string>
ParseScreenshotCli(std::span<const std::string_view> args);
[[nodiscard]] std::expected<std::optional<ScreenshotCliOptions>, std::string> ParseScreenshotCli(int argc, char **argv);

// Manifest execution
[[nodiscard]] int RunScreenshotManifest(const ScreenshotCliOptions &options);

} // namespace GUI

#endif // IMCSIM_SCREENSHOT_RUNNER_H
