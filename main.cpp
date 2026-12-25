/**
 * @file    main.cpp
 * @brief   Program entry point: initializes, runs and shuts down the application.
 */

#include "application.h"
#include "screenshot_runner.h"

#include "backends/ngspice/ngspice_backend.h"
#include <cstdio>
#include <cstdlib>
#include <print>

/**
 * @brief   Entry point of the desktop application and offscreen screenshot capture mode.
 * @param[in] argc  Command-line argument count.
 * @param[in] argv  Command-line argument vector.
 * @return  Process exit status (`EXIT_SUCCESS` on clean completion).
 */
int main(const int argc, char **argv) {
    Core::UseNgspiceByDefault();
    const auto screenshot_cli = GUI::ParseScreenshotCli(argc, argv);
    if (!screenshot_cli) {
        std::println(stderr, "Error: {}", screenshot_cli.error());
        return EXIT_FAILURE;
    }
    if (*screenshot_cli) {
        return GUI::RunScreenshotManifest(**screenshot_cli);
    }

    const auto app_options = GUI::ParseApplicationCli(argc, argv);
    if (!app_options) {
        std::println(stderr, "Error: {}", app_options.error());
        return EXIT_FAILURE;
    }

    GUI::Application app(*app_options);
    int result = app.Init();
    if (result == EXIT_SUCCESS) {
        result = app.Run();
    }
    app.Shutdown();
    return result;
}
