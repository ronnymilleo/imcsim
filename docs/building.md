# Building from Source & Packaging

[Project README](../README.md) · [Documentation Hub](README.md)

This guide covers building **imcsim** and the standalone **nodalys** CLI from source on Linux, macOS and Windows,
packaging installers, running the test suites and locating saved user settings.

## Common Requirements

Every platform requires:

- **CMake** 4.3 or newer
- **C++23 compiler** (tested with GCC 16, Apple Clang 21 and Visual Studio 2026)
- **Ninja** (or another CMake generator)
- **Git**, for the submodules in `vendor/`: `SDL` (SDL3, compiled and linked statically so every platform carries the
  same version), `imgui` (`docking` branch), `implot`, `json` (`nlohmann/json`), `CLI11`, `Catch2`, and
  `doxygen-awesome-css` (HTML theme for the generated API documentation).

Clone with submodules:

```sh
git clone --recurse-submodules https://github.com/ronnymilleo/imcsim.git
cd imcsim
```

If you already cloned without submodules, run:

```sh
git submodule update --init
```

Build outputs are written to `out/<build-type>/bin/` (for example `out/debug/bin/` or `out/release/bin/`).

---

## Linux

On Linux, imcsim renders with **Vulkan**. In addition to the common tools, the build requires:

- SDL3 build dependencies (X11, Wayland, `libxkbcommon`, `libdecor`)
- The Vulkan loader at runtime (`vulkan-icd-loader` on Arch, `libvulkan1` on Ubuntu), opened by SDL on startup, plus a
  Vulkan driver for your GPU
- `ngspice` built as a shared library (`libngspice` and its `sharedspice.h` header; tested with ngspice 47)
- `pkg-config` (`pkgconf`), which CMake uses to locate `ngspice`

### Arch Linux

```sh
sudo pacman -S cmake ninja gcc pkgconf vulkan-icd-loader ngspice \
    libxcursor libxi libxfixes libxinerama libxrandr libxss libxtst libxkbcommon wayland wayland-protocols libdecor mesa
```

The Arch `ngspice` package already includes the shared library. Also install the Vulkan driver for your GPU (for
example `vulkan-radeon`).

#### Arch Package (PKGBUILD)

The package is not on the AUR yet because AUR registrations are paused. Until it is, you can build and install the
package locally from `packaging/aur` (which builds the release it names and installs `nodalys` alongside `imcsim`):

```sh
cd packaging/aur
makepkg -si
```

### Ubuntu 25.04 or Newer

```sh
sudo apt install ninja-build g++ pkgconf libvulkan1 mesa-vulkan-drivers libngspice0-dev \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev \
    libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl-dev
sudo snap install cmake --classic
```

Ubuntu's apt `cmake` package is older than 4.3, hence the snap. The default `g++` must support C++23; if the build
fails on missing standard library features, install a newer compiler (for example `g++-15`) and configure with
`-DCMAKE_CXX_COMPILER=g++-15`. These Ubuntu instructions are not tested regularly; please report what differs.

### Other Distributions

Other distributions typically split ngspice into a development package (such as `libngspice-devel` on Fedora). If CMake
reports `No package 'ngspice' found`, either the shared library or its `ngspice.pc` file is missing.

### Build & Run (Linux)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./out/debug/bin/imcsim
```

---

## macOS

On macOS, imcsim renders with **Metal**. It requires **macOS 26 or newer**, the first release whose C++ standard library
supports `std::from_chars` on floating-point numbers.

Install the Xcode Command Line Tools (`xcode-select --install`), then install the build dependencies with
[Homebrew](https://brew.sh):

```sh
brew install cmake ninja pkgconf libngspice
```

`libngspice` installs only the shared library; the `ngspice` formula is the CLI program and pulls in X11. If CMake
reports `Could NOT find PkgConfig`, `pkgconf` is missing.

### Build & Run (macOS)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
open out/debug/bin/imcsim.app
```

Run `./out/debug/bin/imcsim.app/Contents/MacOS/imcsim` instead to view logs directly in the terminal.

> On macOS, keyboard shortcuts use **Cmd** wherever the documentation says **Ctrl**, and the menus display them
> accordingly.

### Standalone Bundle & Distributable DMG (Apple Silicon & Intel)

The development build above loads `libngspice` from Homebrew. To lay out a standalone `imcsim.app` with `libngspice`
copied into `Contents/Frameworks` and re-signed ad hoc:

```sh
cmake --install build --prefix <folder>
```

To build a distributable disk image (including on an **Intel Mac**), run the packaging script from the repository root:

```sh
packaging/macos/build.sh
```

The script compiles `ngspice` from source targeting the macOS deployment version in `CMakeLists.txt` (since Homebrew's
library only runs on the macOS version it was built for), builds `imcsim` against it, bundles the digital code models,
and writes `out/macos/imcsim-<version>-macos-<arch>.dmg` for the host architecture. Like the GitHub releases, the
resulting app is not notarized; allow it in System Settings > Privacy & Security > Open Anyway, or run:

```sh
xattr -dr com.apple.quarantine /Applications/imcsim.app
```

---

## Windows

On Windows, imcsim renders with **Direct3D 12**. Build from a **Developer PowerShell** using **Visual Studio 2026**
(with the "Desktop development with C++" workload, which includes CMake and Ninja). The repository bundles the Windows
build of ngspice in `vendor/ngspice-windows`, so no extra dependencies are needed:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
out\debug\bin\imcsim.exe
```

The build copies `ngspice.dll` alongside the executable. Running `cmake --install build --prefix <folder>` lays out
the folder structure used for the release zip.

---

## Running Tests

The tests use **Catch2** and run circuits through both Nodalys and ngspice, so they require the same system libraries as
the application.

### CTest

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

### Sharded Test Runner

For faster parallel runs across thematic suites (`nodalys`, `core-backends`, `examples`, `gui`, `imcsim`, or `all`),
use `tools/run_test_suite.py`:

```sh
python tools/run_test_suite.py --suite all --bin-dir out/debug/bin
```

---

## Optional Tools

- `clang-format`: when installed, the build formats project sources automatically via the `format` target.
- `vulkan-validation-layers` (Linux): Debug builds enable Vulkan validation layers automatically when installed; on
  Windows, the Direct3D 12 debug layer is included with the system.
- `doxygen` (plus optional `graphviz`): generates the HTML API documentation with
  `mkdir -p out/doxygen && doxygen docs/doxygen/Doxyfile` (output written to `out/doxygen/html/index.html`).
- Documentation checks (run with the project virtual environment):
  - `.venv/bin/python tools/markdown_check.py`: checks Markdown math rendering rules, relative links, heading anchors,
    and doc index coverage (add `--github-api` to verify against GitHub's GFM API using `gh`).
  - `.venv/bin/python tools/doxygen_check.py`: checks Doxygen warnings and C++ documentation style rules.

---

## Settings & Layout Locations

Choices made in **Edit > Preferences** (theme, symbols, wire colors, live effects, standard values, engine selection)
are stored in `preferences.json`, and dockable window layouts are stored in `imgui.ini`:

| Operating System | Directory |
| :--- | :--- |
| Linux | `~/.local/share/imcsim` |
| macOS | `~/Library/Application Support/imcsim` |
| Windows | `%APPDATA%\imcsim` |
