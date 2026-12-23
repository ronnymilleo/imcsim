# Simulation Analyses & Diagnostics

Back to [Running & Live Runs](running_and_live.md).
For plot interactions, math channels, spectrum, S-parameters, and harmonic balance details, see [RF, Plots &
Measurements](rf_and_plots.md).

## Analysis Overview

| Analysis | Purpose | Engines | Stepping / Monte Carlo |
|---|---|---|---|
| **Operating point** | DC node voltages and branch currents | Nodalys, ngspice | 1-D/2-D Step, Monte Carlo |
| **Transient** | Time-domain waveforms from $t=0$ to $T_{\text{stop}}$ | Nodalys, ngspice | 1-D/2-D Step, Monte Carlo, Live |
| **AC sweep** | Small-signal frequency response (Bode, Nyquist, Polar) | Nodalys, ngspice | 1-D/2-D Step (+ Heat map), MC |
| **DC sweep** | DC transfer curves over 1 or 2 swept sources | Nodalys, ngspice | 1-D Step (if 1 source), Monte Carlo |
| **Noise** | Output & input-referred noise density + per-part share | Nodalys, ngspice | Single run |
| **Transfer function** | DC small-signal gain, $R_{\text{in}}$, and $R_{\text{out}}$ | Nodalys, ngspice (no NS) | Single run |
| **Sensitivity** | DC node sensitivity or AC gain/phase sensitivity per part | DC: both; AC: Nodalys | Single run |
| **Poles and zeros** | $s$-plane poles/zeros, $f_0$, $Q$, damping (Bode overlay) | Nodalys (recommended), ngspice | Single run |
| **S-parameters** | Multi-port $S$, $Z$, $Y$ matrices, Smith chart, stability, NF | Both ($Z$/$`Y`$/NF/1-port: Nodalys) | Single run |
| **Harmonic balance** | Periodic steady state (1-tone, 2-tone, power sweep, load-pull) | Nodalys only | Power / Load-pull sweeps |
| **Loop stability** | Bidirectional `.stb` open-loop $`T(j\omega)`$, PM, GM, verdict | Nodalys only | Single run |
| **Truth table** | Combinational DC logic table across up to 10 `Logic input`s | Nodalys, ngspice | Single run |

## Operating Point & Transient

- **Operating point**: Computes DC node voltages and branch currents (capacitors open, inductors shorted), updates
  canvas annotations, and plots **Newton convergence** on Nodalys.
- **Transient**: Integrates nonlinear DAEs over `[0, Stop time]` with adaptive local-truncation-error step control,
  waveform breakpoint landing, and exact threshold-crossing event root finding (switches, thyristors, and digital
  thresholds).
- **Dense output (Nodalys)**: Reconstructs uniform output grid samples using smooth-history cubic polynomial
  interpolation, dropping to linear across switching discontinuities to prevent overshoot; see [Transient
  Analysis](../nodalys/transient_analysis.md).

## Stepping Parameters & AC Heat Map

Available for **Operating point**, **Transient**, **AC sweep**, and **DC sweep** under **Run mode > Step a
parameter**:

- **1-D stepping**: Sweep **Temperature**, any resistor, capacitor, or inductor, or a **potentiometer wiper** (`0` to
  `1`, following its configured taper) by **Range** (`Start`, `Stop`, `Step`) or **List** (up to 50 values). Transient
  and AC highlight one **shown step** while drawing others faintly; OP plots measured traces against the step value; DC
  sweep draws a curve family.
- **2-D stepping (up to 50 × 50 grid)**: Check **Step a second parameter, one run per pair** (on OP, Transient, or
  AC) to evaluate all outer × inner pairs in parallel across CPU cores (including potentiometer wipers alongside parts
  or temperature). Pick **Outer step** and **Inner step** above the plot to inspect any pair.
- **3-D AC Heat Map**: Switch a stepped AC sweep to **Heat map** (beside Bode, Nyquist, and Polar) to plot **Gain
  (dB)** or **Phase (deg)** on a Viridis color grid. With 2 stepped parameters, switch planes (**Frequency x
  outer**, **Frequency x inner**, **Outer x inner**) and pick a slice along the third dimension.

## Monte Carlo

Evaluates circuit spread across **2–1000** runs (plus a **Nominal** baseline) on **Operating point**,
**Transient**, **AC sweep**, or **DC sweep**:

1. **Assign tolerances**: Set **Tolerance** (`>0` to `50%`) on resistors, capacitors, inductors, or DC-only voltage
   sources (or click **Tolerance of all** / **Clear all** in Analysis Settings, or **Use E24 (5%)** from
   Preferences). Parts inside hierarchical blocks cannot yet carry tolerances.
2. **Match groups**: Give matched parts the same **Match group** name so they share one underlying random draw
   scaled by each part's own tolerance.
3. **Distribution, sampling & seed**: Pick **Gaussian** ($3\sigma$ clipped) or **Uniform**, **Random** or **Latin
   hypercube** (stratified per dimension for faster tail coverage), and a reproducible **Seed**.
4. **Nodalys model reuse**: Worker threads reuse one compiled `LiveSession` model per thread across draws (including
   full semiconductor circuits, not only passives), starting each draw cold from the nominal netlist.
5. **Results & Yield**: The **Monte Carlo** tab plots a histogram (nominal marker, mean, $\sigma$, min, max, 1%/99%
   percentiles), a sortable table of draws (click a row to inspect that run—curves are kept for the first 100
   runs), and **Export runs...** (CSV). Enable **Yield** with **Min**/**Max** bounds on any measurement to track
   pass percentage.

## Small-Signal & Digital Analyses

- **Noise (`.noise`)**: Plots output noise density ($`\text{V}/\sqrt{\text{Hz}}`$), input-referred noise, integrated
  RMS noise, and each component's percentage noise share. *(Separate from transient **Noise** / **Random** sources,
  which inject white, $`1/f`$, telegraph, or distributed noise in the time domain; see [Passive &
  Sources](../models/passive_and_sources.md).)*
- **Transfer function (`.tf`)**: Reports DC small-signal gain (`V/V` or `V/A`), input resistance, and output
  resistance from an input source to an output node. (ngspice refuses circuits with `Nodeset` markers.)
- **Sensitivity (`.sens`)**:
  - *DC kind*: Ranks passive parts, sources, and controlled gains by normalized `Per 1 %` output voltage change;
    tick **Color the schematic** to shade parts by influence.
  - *AC kind (Nodalys only)*: Plots `1 %` gain (dB) and phase (deg) sensitivity across frequency with a draggable
    marker (starts at `-3 dB`, **Go to the -3 dB point**) and schematic part coloring.
- **Poles and zeros (`.pz`)**: Plots poles (`×`) and zeros (`○`) on a symmetric log or linear $`s`$-plane with
  natural frequency, $`Q`$, and damping ratio. Right-half-plane roots are flagged in warning color. Check **Show
  poles and zeros** on an AC sweep tab to overlay their natural frequencies on the Bode plot. Nodalys is
  recommended over ngspice for reliable root finding.
- **Loop stability (`.stb`, Nodalys only)**: Place a **Loop probe** (`0 V` series probe preserving DC bias and
  impedance loading in all other analyses) in series with the feedback loop, pick it in **Analysis Settings**, and
  run **Loop stability**. Displays a **Stable / Marginally stable / Unstable** verdict, phase margin (PM), gain
  margin (GM), crossover frequencies, and switches between **Bode** (`|T|`, phase, `0 dB` / `-180°` guides) and
  **Nyquist** ($`T(j\omega)`$ vs `-1 + j0` critical point) with SVG/CSV export.
- **Truth table**: Sweeps up to 10 checked `Logic input` parts across all $`2^N`$ combinations via independent
  operating points and displays probed outputs as `0`, `1`, or `X` with **Copy as Markdown** (combinational
  circuits; sequential latches read `X` on state-holding rows).

## Diagnostics

- **Convergence View**: In the **Operating point** tab on Nodalys, the **Newton convergence** log plot shows
  normalized residual (largest KCL/KVL mismatch over row tolerance) and step delta per iteration against the `1`
  convergence line, marking iterations limited by device damping.
- **Explain Mode (`Tools > Explain the solve`, Nodalys only)**: Inspects the last operating point's Newton
  iteration table, compiles the current circuit (up to 40 unknowns) to display the assembled MNA matrix and
  individual per-part stamps, and lists first-step Backward Euler capacitor companion models ($`G_{\text{eq}} = C/h`$, $`I_{\text{eq}} = -C v_0 / h`$) for a chosen **First step (s)**.
