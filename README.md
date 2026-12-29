# imcsim

[![Release](https://img.shields.io/github/v/release/ronnymilleo/imcsim)](https://github.com/ronnymilleo/imcsim/releases)
[![Release Date](https://img.shields.io/github/release-date/ronnymilleo/imcsim)](https://github.com/ronnymilleo/imcsim/releases)
[![Coverage Status](https://coveralls.io/repos/github/ronnymilleo/imcsim/badge.svg?branch=main)](https://coveralls.io/repos/github/ronnymilleo/imcsim?branch=main)
[![CodeFactor](https://www.codefactor.io/repository/github/ronnymilleo/imcsim/badge)](https://www.codefactor.io/repository/github/ronnymilleo/imcsim)
[![CI](https://github.com/ronnymilleo/imcsim/actions/workflows/ci.yml/badge.svg)](https://github.com/ronnymilleo/imcsim/actions/workflows/ci.yml)

Immediate Mode Circuit Simulator, built with Dear ImGui and SDL3. Circuits are simulated with
[ngspice](https://ngspice.sourceforge.io/) or with Nodalys, the solver built into imcsim.

![imcsim simulating a single-ended Class-A tube guitar amplifier on Nodalys: a 12AX7 triode preamp and EL84 power
pentode with glowing filaments on the left, and the input, preamp, speaker and plate-current waveforms with audio
auditioning and statistics in the Output window on the right](docs/images/screenshot.png)

New to imcsim? The [tutorial](docs/tutorial.md) builds, simulates and exports a first circuit in about ten minutes.

## Features

### Editor & Schematics

- **Dockable ImGui interface**: schematic canvas, **Easy Control** and plots open as three central tabs by default
  (float or dock them anywhere and keep layouts across sessions), with a command bar, part rail and quick search
  (`Space`).
- **Easy Control panel**: auto-discovers potentiometers, switches, `SPDT`/`DPDT`/`3PDT` changeover switches, push
  buttons and logic inputs in a customizable front panel (knobs, vertical or horizontal faders, groups, custom labels,
  hidden trimpots and bipolar readouts) saved per schematic—ready to tweak live or re-simulate with `Run` (`F5`).
- **Drafting & organization**: IEC and ANSI symbols, optional terminal numbers, E6–E192 standard values, net labels,
  physical buses, multi-selection, undo/redo and JSON schematics saved with all analysis settings.
- **Hierarchy & reuse**: reusable schematic blocks with edge pins and instance parameters, nested block editing,
  classic Fender/Marshall/Vox ready tone-stack blocks, and vendor SPICE subcircuits imported from libraries
  (`.include`/`.lib` kept self-contained in the schematic).
- **Themes & examples**: 9 color themes (7 dark, 2 light) and 76 built-in example circuits across analog, audio, power,
  RF, digital and hierarchical designs (including guitar tone stacks, distortion, BBD chorus, analog delay, flanger,
  MXR Phase 90 phaser, Boss GE-7 graphic EQ, and Ross/Dyna Comp OTA compressor pedals, and a single-ended Class-A tube
  guitar amplifier).

### Components & Models

- **Passives & sources**: resistors, capacitors, inductors, single- and dual-gang potentiometers (Linear B,
  Logarithmic A, Reverse-log C and S-curve W tapers), transformers, DC/AC/Pulse/EXP/PWL sources (with built-in test signal
  presets, CSV and WAV import), SFFM, AM, seedable Noise/Random transient sources, controlled sources and behavioral
  `V=`/`I=` expressions.
- **Semiconductors & fidelity**: diodes (including `1N34A` germanium and `BAT41` Schottky), Zeners (up to `18V`
  `1N4746A`), LEDs, BJTs (including `2N5089`/`2N5087`), JFETs (`NJF`/`PJF`, including `2N5952`), MOSFETs and VDMOS with
  ready models, custom SPICE parameters or imported `.model` cards, plus per-component **Ideal vs Real fidelity** and
  voltage/current/power rating warnings.
- **Power, switches, tubes, BBD & op-amps**: linear voltage regulators (`78Lxx`/`78xx`/`79xx`/`LM317`), DC-DC charge
  pumps (`LT1054`/`TC1044SCPA`/`MAX1044`, doubler/inverter, averaged or switched), IGBTs with turn-off tail current,
  SCR/TRIAC/GTO/DIAC thyristors, $I^2t$ fuses, vacuum tubes (Norman Koren triodes `12AX7`/`12AU7`/`12AT7`/`6SN7` and
  power pentodes `EL34`/`6L6GC`/`EL84`/`6V6GT` with filament glow), OTAs (`LM13700`/`CA3080`/`CA3094` with linearizing
  diodes), bucket-brigade delay lines (`MN3007`/`MN3207`/`MN3005`/`MN3205`/`MN3008`/`MN3208`/`SAD1024`, `Custom`),
  two-phase BBD clock drivers (`MN3101`/`MN3102`), dual companders (`NE570`/`SA571`/`V571`, 2:1 / 1:2), switches,
  `SPDT`/`DPDT`/`3PDT` changeover switches (with `On-Off-On` center-off mode on `SPDT`/`DPDT`), momentary NO/NC timed
  push buttons, relays, analog voltage comparators (`LM311`/`LM393`/`TLV3501`), ideal GBW op-amps and Boyle macromodels
  (`uA741`, `LM358`, `LM324`, `TL072`, `TL062`, `NE5532`, `OP07`, `JRC4558`, custom).
- **RF & digital**: lossless and lossy transmission lines with a geometry calculator, Touchstone `.s1p`/`.s2p` blocks,
  RF IC blocks, logic inputs/outputs, gates, flip-flops, 7-segment displays and 8 ready digital blocks.

### Analyses

- **Core analyses**: Operating Point, Transient (exact threshold events, cubic dense output and clock-paced **Live**
  interactive mode for switches, `SPDT`/`DPDT` changeover switches, push buttons, logic inputs and potentiometers), AC
  sweep and DC sweep.
- **Sweeps & statistics**: 1-D/2-D/3-D parameter stepping (including potentiometer wipers and AC heat map) and Monte
  Carlo (Gaussian/uniform, Latin Hypercube Sampling, match groups, measurement histograms and yield).
- **RF & small-signal**: Harmonic Balance (single/two-tone, spur table, power sweep, load-pull), S-parameters (Smith
  chart, stability circles, noise figure/circles), Noise, Transfer Function, DC/AC Sensitivity, Poles & Zeros, Loop
  Stability (`.stb`) and digital Truth Table.

### Plots, Diagnostics & Exports

- **Interactive plots**: dual draggable cursors, XY / Lissajous mode, live measurements table (`.meas`-style
  statistics, peak-to-peak, RMS, bandwidth, phase margin), math channels (including complex AC expressions and named
  nets) and FFT/THD spectrum.
- **Diagnostics & overlays**: Convergence View, Explain Mode (MNA stamps), schematic node/voltage/current heat maps,
  part power coloring, logic analyzer lanes, bus decoding and Logic Lights.
- **Exports, BOM & AI**: light/dark SVG plots (including 2-D/3-D AC Heat Map SVG/CSV export), SVG schematics with
  colored probes, CSV tables, Touchstone `.sNp` files, **Bill of Materials** (`Markdown`/`CSV`), one-click **Copy for
  AI** circuit & results summaries, mono **WAV audio export**, real-time SDL3 **Listen** auditioning, and
  **cabinet/amp IR convolution** (with a bundled CC0 4x12 British cabinet IR).

### Dual Simulation Engines

- **Nodalys** (default) and **ngspice**, selectable in Preferences: Nodalys is imcsim's built-in clean-room C++23
  engine (also shipped as the standalone `nodalys` CLI), verified against closed-form solutions and ngspice.

## Screenshots

Classic Fender Blackface, Marshall Plexi and Vox AC30 passive guitar tone stacks compared side by side in an AC sweep
from 20 Hz to 20 kHz:

![Three passive guitar tone stack blocks driven in parallel, with their signature mid-scoop magnitude and phase curves
in the Output window](docs/images/guitar_tone_stacks.png)

Harmonic Balance Load-Pull of a Class-A BJT RF stage on Nodalys, plotting constant output-power and power-added
efficiency contours across the Smith chart:

![A 2N3904 Class-A RF stage and its Harmonic Balance load-pull contours on the Smith chart](docs/images/load_pull.png)

Bode plot of a common-emitter stage next to its hybrid-pi model, with the peak and the -3 dB band of each response in
the table under the plots:

![The small-signal example: a 2N3904 stage and its hybrid-pi model, and their magnitude and phase from 1 Hz to
100 MHz](docs/images/bode.png)

Output characteristics of a 2N3904 from a stepped DC sweep, one curve per base current:

![A DC sweep of the collector voltage for five base currents, each curve labeled with its current](docs/images/dc_sweep.png)

## Documentation

Browse the full [documentation hub](docs/README.md) or jump straight to a topic:

| Topic | Guide | Description |
| :--- | :--- | :--- |
| Overview | [Documentation Hub](docs/README.md) | Complete index of guides, models and engine docs |
| Quickstart | [Tutorial](docs/tutorial.md) | Build, simulate and export a circuit in ~10 minutes |
| User Guide | [Editor & Schematics](docs/guide/editor.md) | Canvas, drafting, shortcuts, blocks and SPICE imports |
| User Guide | [Parts & Properties](docs/guide/parts.md) | Placing parts, values, fidelity modes and probes |
| User Guide | [Running & Live Mode](docs/guide/running_and_live.md) | Engines, solver options, diagnostics and Live runs |
| User Guide | [Analyses & Sweeps](docs/guide/analyses.md) | OP, Transient, AC/DC, Stepping, Monte Carlo and `.stb` |
| User Guide | [RF, Plots & Exports](docs/guide/rf_and_plots.md) | HB, S-parameters, Link Budget, math channels and SVG/CSV |
| Models | [Simulation Models](docs/models/overview.md) | Model fidelity, assumptions and per-part reference |
| Themes | [Themes](docs/themes.md) | All 9 dark and light color themes side by side |
| Build | [Building & Packaging](docs/building.md) | Source builds, AUR, macOS/Windows, tests and settings paths |
| Engine | [Nodalys Technical Docs](docs/nodalys/README.md) | Clean-room solver equations, devices and benchmarks |
| Internals | [Architecture](docs/architecture.md) | Layer boundaries and include dependency graphs |
| API Reference | [Doxygen API Docs](https://ronnymilleo.github.io/imcsim/) | C++23 API reference for `nodalys`, `app-core` and `app-gui` |

## Quick Install

Every release on the [releases](https://github.com/ronnymilleo/imcsim/releases) page bundles `ngspice` and the
standalone `nodalys` CLI:

- **Linux** (glibc 2.39+): download the AppImage, run `chmod +x imcsim-*-x86_64.AppImage && ./imcsim-*-x86_64.AppImage`
  (requires a Vulkan GPU driver; use `--appimage-extract` to access `nodalys` inside `usr/bin`).
- **macOS** (macOS 26+, Apple silicon): open `imcsim-<version>-macos-arm64.dmg` and drag `imcsim` to Applications.
  Because the app is not notarized, allow it in System Settings > Privacy & Security > Open Anyway, or run
  `xattr -dr com.apple.quarantine /Applications/imcsim.app`.
- **Windows** (Windows 10 1903+, x64): extract `imcsim-<version>-windows-x64.zip` and run `imcsim.exe` (`nodalys.exe`
  is in the same folder).

For Arch Linux (`packaging/aur`), Intel Macs (`packaging/macos/build.sh`), distro dependencies, building from source,
running the test suites and settings file locations, see [Building from source & packaging](docs/building.md).

## Roadmap

This is a possible roadmap, not a promise: priorities depend on user feedback and available time, and items are tracked
in the project's backlog.

- **Electrothermal simulation**: self-heating thermal networks coupled with semiconductor and power-device models
- **Verilog / Verilator co-simulation**: Verilog modules placed as schematic parts and simulated alongside analog circuits

## License

imcsim is free software under the GNU General Public License v3.0 or later (`GPL-3.0-or-later`). See [LICENSE](LICENSE)
for the full text; libraries in `vendor/` and `ngspice` keep their own licenses.
