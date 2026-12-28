# RF, Plots & Measurements

Back to [Analyses](analyses.md).
See also [Editor](editor.md) for SVG/CSV/Touchstone exports and [RF & Digital Models](../models/rf_and_digital.md).

## Probing & Measurements

- **Probe tool (`P`)**: Click a wire to probe node voltage `V(n)`, a part to probe current `I(name)`, or near a
  multi-terminal lead (`Q1.C`, `RV1.W`) to probe that terminal; click again to unprobe. The Output **Trace list**
  is the single control for visible curves (`All` / `None`) and acts as the plot legend (solid = voltage, dashed =
  current, heavy = math).
- **Measurements tab**: Evaluates persistent scalar readings (mean, RMS, peak-to-peak, frequency, `-3 dB`
  frequencies, phase margin, min/max, DC values) across runs for any probed trace, with clipboard copy and CSV
  export.
- **Dual cursors**: Enable **Cursors** above Transient, AC sweep, or DC sweep plots to place two draggable vertical
  lines; statistics read between the cursors (or across the visible range when off).
- **Pin reference**: Click **Pin ref** above Transient, AC sweep (Bode), or DC sweep plots to snapshot the currently
  measured traces and math channels as translucent dashed ` (ref)` curves on their matching axes (including voltage,
  current, third math axis, and Bode magnitude/phase). Pinned references persist across circuit edits and re-runs for
  before/after comparison; click **Clear ref** to remove them, or open a new schematic or example to clear them
  automatically.

| Analysis | Plot Axes & Styles | Cursor / Span Readouts |
|---|---|---|
| **Transient** | Left: Voltage (solid), Right: Current (dashed); Logic lanes below | `V`/`I` at A & B, `Δ`, `Δt`, `1/Δt`, Peak-to-peak, Mean, RMS, Frequency |
| **AC sweep** | Bode (dB & deg), Nyquist, Polar, or Stepped Heat map | Magnitude & phase at A & B, Peak gain, `-3 dB` points, `f_u`, Phase margin |
| **DC sweep** | Transfer curves (1 curve per step) | Value at A & B, `Δ`, Slope (gain, $g_m$, or $R = 1/\text{slope}$), Min, Max, Mean |

## Plots, Logic Lanes & Buses

- **Logic lanes**: In transients, probed nodes tied to logic gates or flip-flops (including through block pins)
  stack as digital lanes below the analog plot (`1` ≥ 70%, `0` ≤ 30%, `X` drawn halfway). Toggle **Bit values** to
  label steady bit cells (`0`/`1`/`X`), or uncheck **Logic lanes** to move them back onto the analog axis.
- **Logic buses**: Under **Math** in the trace list (when logic parts exist), click **Buses** to group MSB→LSB
  logic nets into a named bus formatted in **bin**, **hex**, or **dec**. Buses draw as pinched value bands in
  plots/SVG and export as numeric columns in CSV.
- **Plot points window**: Set **Plot points** (`1000`–`10000`) at the top right of the transient plot to keep long
  runs responsive; use the **Range** scrollbar and **Follow** checkbox to navigate.

## Math Channels

Create derived traces with buttons or typed expressions (saved with the schematic without dirtying the file).
Expressions accept named nets (`V(OUT)`, `V(OUT, IN)`), node numbers (`V(3)`), currents (`I(R1)`, `I(Q1.C)`),
`ddt(...)`, `integ(...)`, and `abs(...)`. Units are tracked automatically (`W`, `Ohm`, `V/s`); non-`V`/non-`A`
results share a third Y-axis.

- **AC complex math**: Operates on complex phasors rebuilt from magnitude and phase—for example, `V(OUT)/V(IN)`
  plots complex gain/phase, `V(IN)/I(V1)` plots input impedance in ohms on the 3rd axis, `ddt()` multiplies by
  $j\omega$, and `integ()` divides by $j\omega$. Zero or undefined points (`integ()` at DC) leave clean gaps.

## Spectrum

Computes the FFT of active transient traces (between cursors A & B if enabled, otherwise over the visible transient
window):

- **Tones & THD**: Plots peak amplitude in `dBV` / `dBA` (`0 dBV` = 1 V peak), listing DC mean, fundamental
  frequency/amplitude, harmonics `2–10` in `dBc`, and **THD**.
- **Windows**: **Hann** (default, needs ≥ 5 fundamental periods) works on arbitrary spans; **Rectangular** yields
  narrower peaks (from ≥ 3 periods) when aligned to an exact integer number of periods.
- **Noise floor & density**: Traces with no tone ≥ 20 dB above neighboring median bins switch to **Density**
  ($\text{V}/\sqrt{\text{Hz}}$ or $\text{A}/\sqrt{\text{Hz}}$) and integrated **Noise** RMS; check **Noise
  density** to plot logarithmic spectral density. Resolution equals $1 / \text{span}$.

## Audio Export & Audition

For a full walkthrough covering WAV import, cabinet IRs, and export settings, see the
[Audio WAV Tutorial](../audio_tutorial.md).

On the **Transient** tab, any measured voltage, current, or math trace can be exported as a WAV file or auditioned
directly through SDL3:

- **WAV export (`Export...` → `Save WAV...`)**: Opens the **Export WAV audio** modal to pick a **Trace**, **Whole run**
  or **Visible / cursor span**, **Sample rate**, **Bit depth**, **Interpolation**, **Remove DC offset**, and
  **Apply cabinet IR** (initialized from the audition strip's **Cab IR** state when an IR is loaded). Choose
  **Peak normalize** (with **Headroom (dBFS)**) or **Fixed full scale**, preview the sample count and clipping warning,
  and save a mono `.wav` file.
- **Real-time audition (`Listen` / `Stop`)**: Plays the selected trace at `44.1 kHz` (DC offset removed,
  peak-normalized to `-1.0 dBFS`) through SDL3 audio. Switch the trace or span dropdowns while playing for immediate
  A/B comparison, toggle **Loop** or **Mute**, adjust **Volume** (`0%–100%`), check the peak/headroom readout, and
  watch the transient playhead track playback at `1.0x` real time.
- **Cabinet/amp IR convolution**: The second row of the audition strip controls an optional impulse response applied
  after DC removal and before peak normalization (keeping the exact trace duration and playhead alignment):
  - Toggle **Cab IR** for instant dry/wet A/B switching (bundled **4x12 British (Greenback SM57)** CC0 1.0 cabinet IR
    starts loaded and bypassed so circuits stay uncolored until enabled).
  - Click **Load IR...** to load any uncompressed mono or stereo `.wav` IR (PCM 8/16/24/32-bit or IEEE float
    32/64-bit, up to `2.0 s`); non-matching sample rates are automatically resampled via Blackman-windowed sinc
    interpolation preserving passband gain.
  - Click **Default** to restore the bundled cabinet IR, or **Clear** to unload the IR completely.

## S-Parameters

Configure **Block pin** markers as **S-parameter ports** (numbered `1..N`, custom `Z0` default `50 Ω`) on the
top-level schematic. Ports hold `0 V` DC and terminate in `Z0` during AC (place DC-blocking capacitors or bias-tee
inductors on biased nodes).

- **Views & Matrices**: **Smith chart** (reflections $S_{ii}$, normalized/absolute $Z$, VSWR, return loss),
  **Magnitude & Phase** (`20 log|S|`), and **Quantity** (`S`, `Z`, or `Y`—`Z`/`Y` require Nodalys).
- **2-port Stability**: **Stability** view plots Rollett $K$, Edwards-Sinsky $\mu$ / $\mu'$ (unconditionally stable
  where $\mu > 1$ or $`K > 1, |\Delta| < 1`$), and **MAG** / **MSG** gain bounds. On the Smith chart, **Stability
  circles** shades unstable source/load regions at any frequency (**Worst case** jumps to lowest $\mu$).
- **2-port Noise (Nodalys only)**: Stability view adds **NF** and **$`F_{\min}`$** (referred to `290 K`), plus
  **$R_n$** and **$\Gamma_{\text{opt}}$** readouts; on the Smith chart, **Noise circles** draws `+0.5`, `+1`, and
  `+2 dB` circles around $\Gamma_{\text{opt}}$.
- **Export**: **Export...** saves SVG/CSV (including stability/noise circle tables); **Save Touchstone...** writes
  Touchstone v1 `.sNp` files (`RI`/`MA`/`DB`, shared `Z0`).

## Harmonic Balance

Solves periodic steady state directly on **Nodalys** (`1–64` harmonics, auto or manual **Samples**):

- **Single-tone**: **From sources** detects fundamental and harmonic count from periodic sources (`sine`, `AC`,
  `pulse`, `clock`). Plots harmonic stems (linear, `dB`, or `dBc`, **Peak** or **RMS** per Preferences) and
  reconstructed waveforms (`1–3` periods), with DC/THD tables.
- **Two-tone quasi-periodic**: Enable **Second tone** for non-commensurate tones $`f_1, f_2`$. Choose **Diamond**
  truncation ($|m_1| + |m_2| \le N$, equal tones) or **Box** truncation ($`|m_1| \le N_1, |m_2| \le N_2`$, strong LO
  + weak RF). Plots label `(m1, m2)` mixing products, compute worst-case **IM3**, list the full **Products** spur
  table, reconstruct beat waveforms, and read **Mixer conversion gain** and **Single-point IM3 & IP3**.
- **Power sweep**: Enable **Sweep the input power** on a 2-port circuit (`Start`–`Stop` in dBm, up to 1001 points;
  combines with **Second tone** for swept IM3 & extrapolated `IIP3`/`OIP3`). Plots $P_{\text{out}}$, transducer
  gain (`AM/AM`), **PAE**, **AM/PM**, and **P1dB**. **Export AM/AM-AM/PM table...** writes behavioral amplifier CSV
  tables:

  ```csv
  # imcsim AM/AM-AM/PM table v1
  # reference_impedance_ohm=50
  input_power_dbm,output_power_dbm,phase_shift_deg
  -20,-5.02,0
  -10,4.91,-0.35
  ```
- **Load-pull**: Enable **Pull the load** (mutually exclusive with 2-tone and power sweep) to sweep port 2 load
  $\Gamma_L$ across a `3×3` to `41×41` Smith-chart grid (`|Γ| < 0.99`). Draws 1/2/3 dB $P_{\text{out}}$ contours
  (blue) and 5/10/20% PAE contours (green) with optimum load markers.

## Link Budget Calculator

**Tools > Link Budget** opens an instant closed-form RF cascade and radio link planner (session-only, not saved in
schematics):

- **RF chain**: Add ordered stages from antenna inward (`Gain`, `NF`, `IIP3`/`OIP3`, `IP1dB`/`OP1dB`; **Passive
  loss** sets `NF = |loss|`). Computes cascaded Gain, Friis **NF**, worst-case in-phase **IIP3/OIP3**,
  **IP1dB/OP1dB**, and per-stage **Noise share** / **IP3 share** (highlighting the limiting stage).
- **Link**: Combines TX power/antenna gain (**EIRP**), **Free space** ($`20\log_{10}(4\pi d f / c)`$) or **Given
  loss**, RX antenna gain, chain/custom NF, noise bandwidth, antenna noise temperature, and required SNR to report
  **Received power**, **Noise floor**, **SNR**, **Sensitivity**, and **Margin** (flags red if negative).
