# Running Simulations & Live Runs

Back to [Editor](editor.md) | [Parts](parts.md).
See also [Analyses](analyses.md) and [RF, Plots & Measurements](rf_and_plots.md).

## Running & Stopping

- **Run (`F5`)**: Click **▶ Run** (`F5`) at the right end of the command bar to execute the selected analysis
  (saved per schematic; **View > Analysis Settings** opens its full settings pane).
- **Suggest**: On **Transient** and **AC sweep**, **Suggest** fills practical defaults—5 periods of the slowest
  waveform source at 200 points/period of the fastest (transient), or two decades past RC/RL/LC corners and op-amp
  bandwidths (AC).
- **Run again after edits**: Disabled by default. Turn on in **Edit > Preferences > Results** with **Wait after an
  edit** (`0.1` to `5.0 s`, default `0.5 s`) so edits trigger a fresh run once typing or dragging settles.
- **Background streaming**: Runs execute in the background while keeping the editor responsive. Transients and
  single AC/DC sweeps stream points as they arrive; **Stop** keeps partial curves (stepped runs and truth tables
  stop between steps and drop results; Monte Carlo keeps finished draws). Any schematic edit stops a running
  simulation and discards its output.
- **Point window & Follow**: Transients display a sliding **Plot points** window (`1000`–`10000` points) with a
  **Range** scrollbar and **Follow** checkbox so long runs stay fast. Statistics, cursors, schematic playback, and
  SVG export follow the visible window; math channels, spectrum, and full-run CSV export use the entire run.
- **Status bar & SOA warnings**: Displays runtime, step count, or failure details—click it for full warnings and
  solver logs. Ready and custom semiconductors and tubes (`Diode`, `LED`, `Zener`, `BJT`, `MOSFET`, `JFET`, `IGBT`,
  `Triode`, `Pentode`, `SCR`, `TRIAC`, `GTO`) check Safe Operating Area (SOA) limits (voltage, current, power, $I^2t$,
  $I_{\text{TSM}}$) and warn when exceeded; thyristor ratings default to `0` (unchecked until set).
- **Structural diagnostics & click-to-focus**: Before and alongside runs, imcsim checks for floating
  single-connection nodes (ignoring intentional 1-pin parts such as ground, `VCC`, clock, logic input/output, and pin
  markers), nodes with no DC path to ground (treating ideal capacitors and current sources as DC-open, and skipping
  groundless purely-digital circuits), and pure ideal voltage-source loops. When Nodalys fails to converge, it also
  reports the unknown with the largest residual and its connected parts. Offending nodes and components are highlighted
  on the canvas in warning amber or error red until the schematic is edited; click any targeted diagnostic row in the
  status bar popup to pan and frame it on the schematic.

## Live Runs & Schematic Effects

Toggle **Live** beside the analysis picker to pace a transient against wall-clock time (**Live run**, `2`–`60 s`,
default `10 s`, per **Stop time**): fast circuits slow down for observation, slow ones speed up. On **Nodalys**,
live transients run on the kept `LiveSession` and apply switch, changeover switch (`SPDT`/`DPDT`), logic input, and
potentiometer wiper/taper edits in place without recompiling.

| Live-Editable Part | How to Interact While Running | Notes |
|---|---|---|
| **Switch** | Click on canvas or toggle **Closed** | Outlined while live |
| **SPDT / DPDT Switch** | Click on canvas or pick **Throw A** / **Throw B** | Outlined; all poles switch together |
| **Push Button** | Hold mouse down on symbol or toggle **Pressed** | Outlined while live |
| **Logic Input** | Click on canvas or toggle **High** | Outlined while live |
| **Potentiometer** | Mouse wheel over part, **Wiper** field (5% steps), or **Taper** | Outlined; Nodalys reuses model in place |

- **Controls**: While live, Output marks its tab with a dot instead of taking focus. **Stop** pauses and keeps all
  points for scrolling, playback, or export; **Continue (`F5`)** resumes from the pause; **Discard** ends and
  clears the run. Live runs cap automatically at 1 hour wall time or 1,000,000 time steps.
- **Easy Control tab**: Switch to **Easy Control** (see [Editor & Schematics](editor.md#easy-control)) to tweak
  potentiometers, switches, push buttons, and logic inputs from one front-panel view. Changes apply in place during
  **Live** runs on Nodalys; when stopped (including WAV audio simulations), adjust any control and click **Run**
  (`F5`) right inside the panel to re-simulate.
- **Time bar playback**: After any transient, **Play**, **Loop**, and the time slider below the plot (or dragging
  the red playhead) scrub the schematic across the visible window.
- **View > Wire Colors**:
  - **Plain**: Default theme wire color.
  - **Nodes**: Distinct colors and node numbers on wires.
  - **Voltage**: Linear heat scale from lowest to highest node voltage, with node voltage readouts.
  - **Current**: 4-decade logarithmic heat map of branch currents.
  - **Power**: 4-decade logarithmic heat map on parts (hover tooltip shows sign—negative when delivering power).
  - **Sensitivity**: Part coloring after DC (4-decade) or AC (3-decade) sensitivity.
- **View > Live Effects**: **Current Flow** (animated directional arrows), **LED Glow** (log brightness from ~50 µA
  to 20 mA), **Heat Glow** (resistor dissipation over top 2 decades), **Logic Lights** (accent fill on high logic
  I/O and 7-segment displays), and **Fuse** (brief burst when blowing). Vacuum tubes show a warm amber filament glow
  whenever **LED Glow** or **Heat Glow** is enabled.

## Terminals & Current Signs

Turn on **Terminal numbers** in **Edit > Preferences > Appearance** to inspect pin numbering on rotated/mirrored
parts. Currents follow SPICE sign conventions: positive into terminal 1 (and into each terminal of multi-terminal
devices, summing to zero). Voltage sources and `VCC` report **negative** current while delivering power out of `+`.
On the schematic, a current probe arrow points in the positive-current direction.

| Part | Terminal 1 | Terminal 2 | Terminal 3+ | Current Names |
|---|---|---|---|---|
| **R, C, L, Fuse, Switch** | Left | Right | — | `I(name)` (1 → 2) |
| **SPDT / DPDT Switch** | `COM` (`P1 COM` on DPDT) | `Throw A`, `Throw B` | DPDT `4–6`: `P2 COM`, `A`, `B` | `I(name.a)`, `.b` (`.1a`–`.2b`) |
| **Diode, Zener, LED** | Anode | Cathode | — | `I(name)` (A → K) |
| **Voltage / Current source** | `+` / Arrow tail | `-` / Arrow head | — | `I(name)` (1 → 2) |
| **Potentiometer** | End 1 (left) | End 2 (right) | `3`: Wiper (top) | `I(name.A)`, `.B`, `.W` |
| **BJT / IGBT** | Collector | Base / Gate | `3`: Emitter | `.C`, `.B`/`.G`, `.E` |
| **MOSFET / JFET** | Drain | Gate | `3`: Source | `.D`, `.G`, `.S` |
| **Triode (`VT`)** | Plate | Grid | `3`: Cathode | `.P`, `.G`, `.K` |
| **Pentode (`VT`)** | Plate | Control Grid | `3`: Screen Grid, `4`: Cathode | `.P`, `.G1`, `.G2`, `.K` |
| **SCR / GTO** | Anode | Cathode | `3`: Gate | `.A`, `.K`, `.G` |
| **TRIAC / DIAC** | MT2 | MT1 | `3`: Gate (TRIAC only) | `.MT2`, `.MT1`, `.G` (`I(DIAC1)`) |
| **Op-Amp** | Output | `+` input | `3`: `-` input, `4`: `V+`, `5`: `V-` | `I(name)` (into output) |
| **V-Switch (S) / Relay (K)** | Contact top | Contact bottom | `3`: Control/Coil `+`, `4`: `-` | `I(S1)` / `I(K1.S)`, `I(K1.C)` |
| **Transformer (T)** | Primary `+` | Primary `-` | `3`: Sec `+`, `4`: Sec `-` | `I(T1.P)`, `I(T1.S)` |
| **Transmission line (TL)** | Port 1 center | Port 1 shield | `3`: Port 2 center, `4`: shield | `I(TL1.P1)`, `I(TL1.P2)` |
| **Touchstone (`.s1p`/`.s2p`)** | Port 1 (left) | Ref (`.s1p`) / Port 2 (`.s2p`) | `3`: Ref (`.s2p`) | `I(SNP1.P1)`, `.P2` |
| **VCVS (E) / VCCS (G)** | Output `+` | Output `-` | `3`: Ctrl `+`, `4`: Ctrl `-` | `I(name)` (output 1 → 2) |
| **CCCS (F) / CCVS (H) / B / LoopProbe** | `+` / Output `+` | `-` / Output `-` | — | `I(name)` (1 → 2) |
| **Gate / NOT / Buffer** | Input A | Input B (or Y on NOT/Buf) | `3+`: Extra inputs / Output Y | — |
| **Flip-flops (D, T / JK, SR)** | D, T / J, S | CLK / K, R | SET, RESET, Q, QN (JK/SR: CLK at 3) | — |

- **Controlled & behavioral sources**: `CCCS`/`CCVS` pick any plotted current `I(name)`. Behavioral sources (`B`)
  take net voltages `V(OUT)`, `V(IN, OUT)` and currents `I(R1)` with SPICE math (`tanh()`, `exp()`, `abs()`,
  `min()`, `max()`, `a ? b : c`, `time`, `temper`). Nodalys rejects unsupported ngspice-only tokens (`limit()`,
  random functions, `hertz`, or `time` in HB) before running; use `min(max(x, lo), hi)` instead of `limit()`.
- **Op-amps**: Ideal op-amps take **GBW** and clamp near `V+`/`V-`; Boyle macromodels (`uA741`, `LM358`, `TL072`,
  `NE5532`, `OP07`, `Custom`) model input bias, slew rate, output headroom, current limit, and supply current. See
  [Semiconductors & Op-Amps](../models/semiconductors_and_opamps.md).

## Choosing the simulation engine

Pick **Backend** in **Edit > Preferences > Simulation**: **Nodalys** (default) or **ngspice**. Any active or paused
live run finishes on its starting engine before a change takes effect.

| Capability | Nodalys (Default) | ngspice |
|---|---|---|
| **Standard analyses** (OP, Tran, AC, DC, Noise, TF, Sens, PZ, S-param, Truth) | All supported | All supported (AC Sens disabled) |
| **Harmonic Balance** (1-tone, 2-tone, Power sweep, Load-pull) | Supported | Not available |
| **Loop stability (`.stb`)** | Supported | Not available |
| **AC Sensitivity & S-param Z/Y matrices & 2-port Noise (NF, Fmin, circles)** | Supported | Not available |
| **1-port S-parameters & 2-point linear sweeps** | Supported | Needs ≥ 2 ports, ≥ 3 linear points |
| **IGBT, Triode, Pentode, TRIAC, GTO, DIAC, Transmission line, Touchstone, VDMOS** | Native | Refused (VDMOS falls back to Level 1) |
| **Logic gates & flip-flops** | Smooth continuous model (runs AC/Noise too) | Digital `XSPICE` (`X` states in latches) |
| **Noise/Random transient seed** | Repeats white, 1/f, telegraph & Random | Repeats telegraph & Random only |
| **Imported SPICE `.subckt` / `.model` support** | R, C, L, sources, E/G/F/H/B, D, BJT, Level 1 MOS, switches, `.param` | Full ngspice syntax |
| **Standalone CLI** | `nodalys` ([Nodalys docs](../nodalys/README.md)) | — |

See [Model Overview](../models/overview.md) for detailed model parity notes.

## Solver Options

The **Solver** section in **Analysis Settings** stores per-schematic options honored by both engines:

- **Rel. tolerance (`reltol`, default `1m`)**: Relative Newton and transient step tolerance (`1n`–`0.1`).
- **Current / Voltage tolerance (`abstol` `1p`, `vntol` `1u`)**: Absolute floor for small-signal convergence.
- **Integration (`method`)**: **Default** uses Trapezoidal rule (switching automatically to Gear when a fuse is
  present); **Trapezoidal** preserves oscillator amplitude; **Gear** (`Gear-2`) damps stiff switching ringing.
- **Nominal temp. (`tnom`, default `27 °C`, `-200`–`500 °C`)**: Reference temperature of semiconductor model
  parameters (ambient run temperature stays `27 °C` unless stepped).
