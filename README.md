# imcsim

[![Release](https://img.shields.io/github/v/release/ronnymilleo/imcsim)](https://github.com/ronnymilleo/imcsim/releases)
[![Release Date](https://img.shields.io/github/release-date/ronnymilleo/imcsim)](https://github.com/ronnymilleo/imcsim/releases)
[![Coverage Status](https://coveralls.io/repos/github/ronnymilleo/imcsim/badge.svg?branch=main)](https://coveralls.io/github/ronnymilleo/imcsim?branch=main)
[![CodeFactor](https://www.codefactor.io/repository/github/ronnymilleo/imcsim/badge)](https://www.codefactor.io/repository/github/ronnymilleo/imcsim)
[![CI](https://github.com/ronnymilleo/imcsim/actions/workflows/ci.yml/badge.svg)](https://github.com/ronnymilleo/imcsim/actions/workflows/ci.yml)

Immediate Mode Circuit Simulator, built with Dear ImGui and SDL3. Circuits are simulated with
[ngspice](https://ngspice.sourceforge.io/) or with Nodalys, the solver built into imcsim.

![imcsim with an RC low-pass filter driven by a 1 kHz sine: the schematic with its probed nodes and their voltages at
the playhead on the left, and the transient of both nodes with their statistics in the Output window on the
right](docs/images/screenshot.png)

New to imcsim? The [tutorial](docs/tutorial.md) builds, simulates and exports a first circuit in about ten minutes.

## Features

- Resistors, capacitors, inductors, ground, a VCC rail, and voltage and current sources (DC, sine or pulse), and Noise
  and Random sources for the transient: white, 1/f and telegraph noise, or values drawn from a distribution and held
  for each step
- Diodes, Zener diodes, LEDs, NPN and PNP bipolar transistors, and N- and P-channel MOSFETs, each with ready models,
  custom SPICE parameters or a vendor's `.model` imported from a library; IGBTs from datasheet figures, with the tail
  current of their turn-off, on the Nodalys engine
- Blocks: part of a schematic grouped into a reusable part with named pins on any edge and parameters each instance
  can set, edited in place, with its wires routed around it; blocks inside blocks, entered level by level; and a
  vendor's subcircuits, such as op-amp models, imported from a SPICE library as blocks kept as text, following its
  `.include` and `.lib` lines. The schematic file keeps them all, so it opens anywhere
- Controlled sources (VCVS, VCCS, CCCS, CCVS), behavioral voltage and current sources that follow a free expression of
  named nets and currents, such as `V(CARRIER)*(1+V(MSG)/2)`, and op-amps: ideal with a gain-bandwidth product and an output
  limited by its supply pins, or a uA741, LM358 (PNP input), TL072 (JFET input), NE5532, OP07 or custom part built
  as a Boyle macromodel from datasheet values (slew rate, bias current, output swing, current limit, input offset)
- Warnings when a diode goes into reverse breakdown or past its average forward current or power rating, or a
  transistor exceeds its voltage, current or power ratings
- Operating point, transient, AC sweep, DC sweep, noise, transfer function, sensitivity, pole-zero, S-parameter and truth table analyses, with node
  voltages and component currents
- Stepping a resistor, capacitor, inductor or the temperature over a range or a list, as SPICE's `.step`: the
  transient, AC sweep and DC sweep plot every step as a family of curves, and the operating point plots each measured
  value against the step
- Monte Carlo runs of the operating point, transient, AC sweep or DC sweep, with each part that has a tolerance drawn within it
  (Gaussian or uniform, from a seed that repeats on every platform): every run as a faint curve beside the nominal one,
  a histogram of any measurement, such as the -3 dB frequency, and a table of the values each run drew
- Plots of transients, Bode diagrams and DC sweeps (including curve families, such as transistor characteristics):
  pick what to measure with the Probe tool, read every trace under the cursor, currents dashed apart from voltages;
  measured voltages and currents are marked on the schematic in the colors of their traces, currents with an arrow
  in the direction they flow when positive
- Oscilloscope-style measurements beside the transient, Bode and DC sweep plots: two draggable cursors and a panel
  that reads every trace at both, with its extremes and mean over the span and the slope between the cursors on a
  DC sweep, peak-to-peak, RMS and frequency on a transient, and peak, -3 dB band, unity gain frequency and phase
  margin on a response
- A spectrum of the transient traces, as on a spectrum analyzer, with the fundamental, the harmonics and the THD of
  each, over a Hann or rectangular window, or the noise density of a trace with no tone in it
- Noise at one node across frequency, at the output and referred to the input, with the share of each part
- A transfer function from an input source to an output: the DC gain, the input impedance and the output impedance
- A sensitivity analysis: how much the DC voltage of a node changes with the value of each part, as a table and as
  colors on the schematic; with Nodalys also the AC kind, how many dB and degrees the response changes for 1 % of each
  part across frequency, ranked at the -3 dB point to tell which part sets a corner
- Poles and zeros from an input source to a node, on an s-plane with their frequency, quality factor and damping, and
  marked on the Bode plot of an AC sweep
- S-parameters of one port (Nodalys) or two or more, set on Block pin markers: a Smith chart with the impedance, VSWR and return loss
  under the pointer, magnitude and phase plots, the impedance and admittance matrices (Nodalys), the whole matrix saved as
  a Touchstone `.sNp` file, and for a two-port its stability (K, mu, MAG and MSG, source and load stability circles)
  and, with Nodalys, its noise figure (NF, Fmin, Rn and the optimum source, with noise circles on the Smith chart)
- A truth table of a digital circuit: every combination of the chosen logic inputs and the 0, 1 or X it gives at the
  measured outputs
- Two simulation engines, picked in Edit > Preferences > Simulation: Nodalys, the default, and ngspice. Nodalys is a
  solver written for imcsim from published circuit theory and tested against closed-form results and against ngspice
  on every example. Nodalys runs every analysis of ngspice, with temperature, fuses, behavioral sources, blocks imported from
  SPICE libraries and seedable noise and random sources, and what it does not cover is refused with the reason (see the
  [user guide](docs/user_guide.md#choosing-the-simulation-engine)). It also comes as `nodalys`, a command line that
  reads SPICE netlists
- A harmonic balance, on Nodalys: the periodic or two-tone quasi-periodic steady state of a circuit, with the amplitude
  of each harmonic or `(m1, m2)` mixing product, spur table, reconstructed waveform, THD, power sweep and load-pull
- A link budget calculator (Tools > Link Budget) that answers while you type: the cascade of a chain of RF stages
  (gain, Friis noise figure, IIP3 and OIP3, P1dB, and the share of each stage in the noise and the IP3), then a link
  received through it, from the transmitted power and a free-space or given path loss to the noise floor, SNR and
  margin
- Math channels on transient, DC sweep and AC sweep plots, as on an oscilloscope: an operation between two traces picked
  with buttons, or a typed expression such as `V(OUT, IN)`, `V(3)*I(R1)` or `ddt(V(2))`, with units followed (W, Ohm,
  V/s) and a third axis for any unit other than volts and amperes; on an AC sweep they work on complex values, so
  `V(IN)/I(V1)` plots an impedance in magnitude and phase; channels are saved with the schematic and can use named
  nets
- Operating point and transient results on the schematic: values on hover, wires colored by node, by voltage or by a
  current heat map that shows the path of the current, parts colored by power, and a time bar to play a transient
- Logic signals plot as stacked lanes under the analog traces, like a logic analyzer, and named buses read several of
  them together as one value in binary, hexadecimal or decimal
- Exports for reports: plots as SVG images (light for print or dark, at any size) or CSV tables, and the schematic
  as an SVG image with its probes, so the two figures can be shown side by side
- Nine color themes, seven dark and two light, switched in Edit > Preferences or from View > Theme (see
  [Themes](docs/themes.md))
- Multi-selection (Shift+click, selection box, whole node by double click), moving and turning groups, sliding wire
  segments, copy, cut and paste (also between windows), importing a file or an example into the schematic (also by dropping
  the file on the window), net labels that join distant points by name, and an option to turn parts and leave their
  wires in place
- Potentiometers, with the wiper set in the properties, and switches and push buttons that are open or closed,
  voltage-controlled switches and relays whose coil current sets when the contact closes, fuses that blow by their
  I2t and cool between overloads, thyristors (SCRs), TRIACs and GTOs (which a negative gate current also turns off) that fire on gate current, latch on and release below
  their holding current, DIACs that break over and trigger them, transformers of two coupled inductors with a turns ratio, and transmission lines, lossless or
  lossy, on the Nodalys engine
- Touchstone blocks: a one-port or two-port loaded from a measured `.s1p` or `.s2p` file, interpolated between its points,
  in the AC sweep, S-parameters, noise and harmonic balance on the Nodalys engine
- Piecewise linear sources whose points are typed in or imported from a CSV table or a WAV recording
- Logic gates (AND, OR, NAND, NOR, XOR and XNOR with 2 to 8 inputs, NOT and a buffer) and D, JK, T and SR
  flip-flops, driven by a Clock source (frequency, duty cycle, logic level and start delay, written as a pulse so there
  are no rise or fall times to set) and a Logic input that drives a net high or low, and simulated with the digital
  code models of ngspice behind analog bridges, so their outputs are voltages that plot and probe like any other
- Initial voltage markers that set the voltage a node starts a transient at, for circuits that need a push to start,
  and nodesets that guess where the operating point of a bistable circuit starts, the same on ngspice and Nodalys
- Solver options saved with the schematic (tolerances, integration method, nominal temperature), honoured by both
  engines
- Logic outputs and 7-segment displays that show the levels of their nets on the schematic, lit by the Logic Lights
  effect, and eight ready logic blocks built from the gates: a 4-bit counter and shift register, a multiplexer, a
  demultiplexer, a 2-to-4 decoder, a 4-bit adder and comparator, and a BCD to 7-segment decoder
- Standard values: an option to take resistors, capacitors and inductors from the E6 to E192 series, typed or stepped
  with the arrows, keys or mouse wheel
- IEC or ANSI symbols, optional terminal numbers, parts rotated (R) and mirrored left to right (M) or top to bottom
  (Shift+M), undo and redo, and schematics saved as JSON together with the settings of every analysis and the
  measured traces
- Dockable windows: the schematic, plots, properties, analysis settings and netlist float or dock beside, above,
  below or as tabs of each other, and the layout is kept between sessions
- A command bar with Run always at its right end, a part rail of icons drawn from the symbols themselves, a part
  search (Space), menus with shortcuts, a status bar that leads with the run state, and the Output window beside the
  schematic
- Part properties in a popover over the schematic (double click or Enter), values typed straight onto a selected
  part (`4k7`), a right-click menu, and Fit (Home)
- Run (F5) from the command bar, with the analysis and its settings beside it, settings suggested from the sources and
  parts, and the result of the last run in the status bar; an optional preference runs the analysis again after edits
- Analyses run in the background with progress and Stop; transient plots and the schematic grow as chunks arrive, and
  a configurable window of points keeps long runs responsive
- Live transients paced by the clock: flip switches, hold push buttons, change logic inputs and turn potentiometers on
  the schematic while the run continues, then pause, continue or discard the session
- 55 example circuits sorted by topic, each with its analyses and measurements set up: dividers, RC and RLC filters, the
  noise of an RC low-pass, the gain and impedances of an attenuator, an amplitude modulator from a behavioral source,
  diode curves, a Zener regulator, a rectifier and a Schottky mixer with their harmonic balance, BJT and MOSFET switches and
  characteristics, a current mirror, common-emitter and class AB amplifiers, the stability of a common-emitter stage,
  the Monte Carlo spread of a bias point, an astable multivibrator started by an initial voltage, a bistable whose state
  a nodeset picks, op-amp amplifiers and their input offsets, an integrator, a Schmitt trigger and a Sallen-Key filter
  with the part that sets its corner, an ideal transformer made of controlled sources, switching circuits, thyristor ones (a half-wave controlled rectifier, one with an inductive load and a freewheeling diode, a controlled bridge, a TRIAC light dimmer and one triggered by a DIAC, a GTO chopper), an IGBT chopper with an inductive load, transmission lines (reflections on a mismatched line and a quarter-wave transformer), a measured filter from a Touchstone file, digital ones
  (gates, a truth table of the basic gates, half and full adders, an SR latch, a ripple counter, a decoder with logic
  outputs and a decade counter on a 7-segment display), and blocks: one RC filter used twice, an 8-bit counter of two
  4-bit blocks, and a precision rectifier from a vendor's op-amp and diode models

## Screenshots

Bode plot of a common-emitter stage next to its hybrid-pi model, with the peak and the -3 dB band of each response in the table under the plots:

![The small-signal example: a 2N3904 stage and its hybrid-pi model, and their magnitude and phase from 1 Hz to
100 MHz](docs/images/bode.png)

Output characteristics of a 2N3904 from a stepped DC sweep, one curve per base current:

![A DC sweep of the collector voltage for five base currents, each curve labeled with its current](docs/images/dc_sweep.png)

## Documentation

The [tutorial](docs/tutorial.md) walks through a first circuit step by step. The [user guide](docs/user_guide.md)
explains the editor, terminal numbers, current signs, probes, plots and exports, and
[Simulation models](docs/models.md) describes the model behind every part and what it leaves out. [Themes](docs/themes.md)
shows the same circuit and its plots in each color theme. [Nodalys](docs/nodalys/README.md) documents the engine:
each analysis and device, with the equations behind it.

## Roadmap

This is a possible roadmap, not a promise: what comes next depends on what users ask for and on the time available, and
it can change at any time. The ideas below are tracked as tasks in the project's backlog and grouped here by theme,
roughly in the order they are likely to come.

- **Digital**: Verilog modules placed as parts and simulated together with the analog circuit
- **Sources, parts and models**: power semiconductors (IGBT, GTO and thyristor rating warnings), a calculator
  from the geometry of a line to its electrical figures, and higher-level MOSFET models
- **Analyses**: loop gain and stability margins (`.stb`) on Nodalys and measurements (`.meas`) on result traces

## Install

Every release on the [releases](https://github.com/ronnymilleo/imcsim/releases) page carries ngspice, so nothing
else needs to be installed beyond what each system lists below. To build from source instead, see [Build](#build).

### Linux

Any distribution with glibc 2.39 or newer (Ubuntu 24.04, Debian 13, Fedora 40 and later): download the AppImage,
make it executable and run it:

```
chmod +x imcsim-*-x86_64.AppImage
./imcsim-*-x86_64.AppImage
```

It carries ngspice and SDL3; only a Vulkan driver for your GPU is needed. The `nodalys` command line, the
standalone form of the Nodalys engine, sits beside `imcsim` in `usr/bin` inside the image (run
`./imcsim-*-x86_64.AppImage --appimage-extract` to get it out).

On Arch Linux, the package is not on the AUR yet, since AUR registrations are paused for now. Until it is, build
it from the PKGBUILD in this repository, which builds the release it names:

```
cd packaging/aur
makepkg -si
```

The package installs `nodalys`, the command line of the Nodalys engine, beside `imcsim`.

### macOS

macOS 26 or newer, Apple silicon: download `imcsim-<version>-macos-arm64.dmg`, open it and drag imcsim into
Applications. The app is not notarized, so the first time it is opened macOS blocks it: allow it in System
Settings > Privacy & Security > Open Anyway, or remove the quarantine flag:

```
xattr -dr com.apple.quarantine /Applications/imcsim.app
```

On an Intel Mac, build it with `packaging/macos/build.sh` (see [Build › macOS](#macos-1)).

### Windows

Windows 10 version 1903 or newer, x64: download `imcsim-<version>-windows-x64.zip`, extract it anywhere and run
`imcsim.exe`. The zip also carries `nodalys.exe`, the command line of the Nodalys engine.

### Settings

Edit > Preferences keeps your choices (theme, symbols, wire colors, live effects, standard values) in
`preferences.json`, and the window layout is kept in `imgui.ini`, both in `~/.local/share/imcsim` on Linux,
`~/Library/Application Support/imcsim` on macOS and `%APPDATA%\imcsim` on Windows.

## Build

On every system the build needs:

- CMake 4.3 or newer
- A C++23 compiler (tested with GCC 16, Apple Clang 21 and Visual Studio 2026)
- Ninja (or another CMake generator)
- Git, for the submodules in `vendor/`: SDL3, Dear ImGui (`docking` branch), ImPlot, nlohmann/json and Catch2.
  SDL is compiled and linked statically with the project, so every platform carries the same version

Clone with the submodules:

```
git clone --recurse-submodules <repository-url>
cd imcsim
```

If you already cloned without submodules, run `git submodule update --init`. The binary is written to
`out/<build-type>/bin/`.

### Linux

The program renders with Vulkan. Besides the common tools, it needs:

- the build dependencies of SDL3 (X11, Wayland, libxkbcommon)
- the Vulkan loader at run time (`vulkan-icd-loader` on Arch, `libvulkan1` on Ubuntu), which SDL opens when the
  program starts, and the Vulkan driver for your GPU
- ngspice built as a shared library (`libngspice` and its `sharedspice.h` header; tested with ngspice 47)
- pkg-config, which CMake uses to find ngspice

On Arch Linux:

```
sudo pacman -S cmake ninja gcc pkgconf vulkan-icd-loader ngspice \
    libxcursor libxi libxfixes libxinerama libxrandr libxss libxtst libxkbcommon wayland wayland-protocols libdecor mesa
```

The Arch `ngspice` package already includes the shared library. Also install the Vulkan driver for your GPU
(for example `vulkan-radeon`).

On Ubuntu 25.04 or newer:

```
sudo apt install ninja-build g++ pkgconf libvulkan1 mesa-vulkan-drivers libngspice0-dev \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev \
    libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl-dev
sudo snap install cmake --classic
```

Ubuntu's own `cmake` package is older than 4.3, hence the snap. The default `g++` must support C++23; if the build
fails on missing standard library features, install a newer one (for example `g++-15`) and configure with
`-DCMAKE_CXX_COMPILER=g++-15`. These Ubuntu instructions are not tested regularly; please report what differs.

Other distributions usually split ngspice into a development package, such as `libngspice-devel` on Fedora.
If CMake reports `No package 'ngspice' found`, the shared library or its `ngspice.pc` file is missing.

Build and run:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./out/debug/bin/imcsim
```

### macOS

The program renders with Metal, part of macOS. It needs macOS 26 or newer, the first whose C++ library parses
floating-point numbers with `std::from_chars`. Install the Xcode Command Line Tools (`xcode-select --install`),
then, with [Homebrew](https://brew.sh):

```
brew install cmake ninja pkgconf libngspice
```

`libngspice` is the shared library alone; the `ngspice` formula is the command-line program, which also pulls in
X11. If CMake reports `Could NOT find PkgConfig`, `pkgconf` is missing.

The build makes an application bundle, which runs from Finder or the terminal:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
open out/debug/bin/imcsim.app
```

Run `./out/debug/bin/imcsim.app/Contents/MacOS/imcsim` instead to see the logs in the terminal. On macOS the
shortcuts use Cmd where this documentation says Ctrl, and the menus show them so.

This bundle loads ngspice from Homebrew. `cmake --install build --prefix <folder>` lays out a standalone
`imcsim.app`, with `libngspice` copied into `Contents/Frameworks` and the bundle signed again ad hoc. To share
the app, build it with the packaging script instead:

```
packaging/macos/build.sh
```

The script builds ngspice from its sources for macOS 26: the Homebrew library only runs on the macOS version it was
built for. It then builds imcsim against it, and writes `out/macos/imcsim-<version>-macos-<arch>.dmg`, for the
architecture of the Mac it runs on. Like the release, this app is not notarized; see [Install › macOS](#macos) to
open it the first time.

### Windows

Build with Visual Studio 2026 (the "Desktop development with C++" workload, which brings CMake and Ninja), from a
Developer PowerShell. The program renders with Direct3D 12, part of Windows, and the repository carries the
Windows build of ngspice in `vendor/ngspice-windows`, so nothing else is needed:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
out\debug\bin\imcsim.exe
```

The build copies `ngspice.dll` next to the executable. `cmake --install build --prefix <folder>` lays out the
folder of the release zip.

## Tests

The tests use Catch2 and run some circuits through ngspice, so they need the same libraries as the application:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

## Optional

- `clang-format`: if installed, the build formats the sources automatically.
- `vulkan-validation-layers` (Linux): Debug builds use them when they are installed; on Windows the Direct3D 12
  debug layer comes with the system.

## License

imcsim is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version
(`GPL-3.0-or-later`). See [LICENSE](LICENSE) for the full text.

The libraries in `vendor/` and ngspice keep their own licenses.
