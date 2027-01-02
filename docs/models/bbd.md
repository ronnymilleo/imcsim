# Bucket-Brigade Delay Lines (`BBD`)

Back to [Simulation Models Overview](overview.md) | [Documentation Hub](../README.md).

**imcsim** simulates analog bucket-brigade delay line (BBD) integrated circuits natively in **Nodalys**. **ngspice** refuses `BBD` parts with a message pointing to Nodalys; exported SPICE netlists emit a descriptive `imcsim_bbd` placeholder subcircuit.

## Terminals & Clock Modes

Terminals in component order: **`IN`**, **`CTRL`** (`CV` or `CLK`), **`VDD`**, **`GND`**, **`OUT1`**, and **`OUT2`**. Current probes report `U1.IN`, `U1.CTRL`, `U1.VDD`, `U1.GND`, `U1.OUT1`, and `U1.OUT2`.

| Clock Mode | Pin Label | Behavior |
| :--- | :--- | :--- |
| **Internal VCO** (`INTERNAL_VCO`, default) | `CV` | Maps `V(CTRL) - V(GND)` linearly and clamped across `[ControlMinVoltage, ControlMaxVoltage]` to `[MinClockHz, MaxClockHz]` |
| **External Clock** (`EXTERNAL_CLOCK`) | `CLK` | Shifts one bucket on each hysteretic edge of `V(CTRL) - V(GND)` crossing `ClockThresholdVoltage ± ClockHysteresisVoltage / 2` |

## Delay, Transfer Loss & Output Stage

For a device with $N$ stages and effective clock frequency $f_{\text{clk}}$, each half-clock interval is $`T_s = 1 / (2 f_{\text{clk}})`$ and the nominal propagation delay is:

```math
T_d = \frac{N}{2 f_{\text{clk}}}
```

- **Input & Supply:** `IN` shunts `InputResistance` (`100 kOhm`) in parallel with `InputCapacitance` (`10 pF`) to `GND`. `VDD` draws quiescent `SupplyCurrent` smoothly via $`I_{DD} = I_q \tanh(V_{DD} / 0.5\text{ V})`$ so $I_{DD} = 0$ at $V_{DD} = 0$.
- **Charge Transfer Inefficiency (CTE):** Aggregate loss across all $N$ stages is modeled as a single BIBO-stable pole calibrated to match the $N$-stage Nyquist attenuation $e^{-2 N \epsilon}$:

```math
\alpha = \tanh(N \epsilon), \qquad H_{\text{cte}}(z) = \frac{1 - \alpha}{1 - \alpha z^{-1}}
```

- **Soft-Clipping & Bias:** Both taps pass through a smooth hyperbolic-tangent limiter centered around $V_{\text{bias}} = \text{BiasRatio} \cdot V_{DD}$ with headroom $V_{\text{hr}} = \text{HeadroomRatio} \cdot V_{DD}$:

```math
V_{\text{clip}}(v) = V_{\text{bias}} + V_{\text{hr}} \tanh\!\left(\frac{G_{\text{DC}}(v - V_{\text{bias}})}{V_{\text{hr}}}\right)
```

- **Dual Outputs & Clock Feedthrough:** `OUT1` and `OUT2` update on alternating half-clock phases behind `OutputResistance` (`2 kOhm`) and add opposite-phase square-wave clock bleed (`±ClockFeedthroughVolts`). Summing `OUT1` and `OUT2` with a trimpot (as in analog chorus and delay pedals) cancels the clock feedthrough.
- **Noise (`.noise`):** Each output tap injects uncorrelated broadband thermal-equivalent current noise of voltage density `NoiseDensityVPerSqrtHz` behind `OutputResistance`.

### Transient Clock Resolution

For an internal VCO with clock feedthrough enabled, a transient reports a warning when the requested maximum time
step is at least half a period at the top of the configured clock range. The warning uses the fastest eligible BBD
in the circuit. The solver records voltages at accepted time points, so two consecutive points can land on the same
clock phase even when the model advanced through several bucket transfers. The warning describes that risk. The
actual control voltage, adaptive step sizes and tap mix determine what appears in the trace.

For bleed measurements, start with a maximum step of one quarter of the shortest clock period (2.5 µs at 100 kHz,
625 ns at 400 kHz) and compare with a finer run if you need more detail. Coarser steps can still capture audio
modulation, and an equally weighted tap mix can cancel the opposite-phase bleed. WAV export filtering can reduce
out-of-band content present in the trace, but it cannot reconstruct transitions the transient missed.

## Small-Signal AC Response & Comb Filtering

Linearized around the DC operating point (with $f_{\text{clk}}$ set by the DC control voltage in `INTERNAL_VCO` mode, or the midpoint of `[MinClockHz, MaxClockHz]` in `EXTERNAL_CLOCK` mode), the two output taps follow:

```math
H_1(j\omega) = \mathrm{sinc}(\omega T_s)\, H_{\text{cte}}(e^{j\omega T_s})\, e^{-j\omega T_d}, \qquad
H_2(j\omega) = H_1(j\omega)\, e^{-j\omega T_s}
```

When a dry signal is summed equally with the delayed wet output (with matching polarity and gain), the combined magnitude forms a periodic comb filter:

```math
\left\lvert 1 + e^{-j\omega T_d} \right\rvert = 2 \left\lvert \cos(\pi f T_d) \right\rvert
```

Destructive notches occur at odd multiples of the first notch frequency:

```math
f_{\text{notch}, k} = \frac{2k + 1}{2 T_d}, \qquad k = 0, 1, 2, \dots
```

with notch spacing $\Delta f = 1 / T_d$.

## Built-In Models

| Model | Process | Stages ($N$) | $f_{\text{clk}}$ Range | Delay Range ($T_d$) | $G_{\text{DC}}$ | Bias Ratio | Headroom Ratio | $I_q$ (mA) | CTE ($\epsilon$) | Clock Bleed (mV) | Noise ($`\text{nV}/\sqrt{\text{Hz}}`$) |
| :--- | :--- | ---: | :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `MN3007` | PMOS | 1024 | 10–100 kHz | 5.12–51.2 ms | 0.95 | 0.45 | 0.25 | 8 | `1.0e-4` | 5 | 150 |
| `MN3207` | NMOS | 1024 | 10–100 kHz | 5.12–51.2 ms | 0.94 | 0.42 | 0.20 | 6 | `1.2e-4` | 6 | 180 |
| `MN3005` | PMOS | 4096 | 10–100 kHz | 20.48–204.8 ms | 0.95 | 0.45 | 0.25 | 10 | `1.0e-4` | 5 | 200 |
| `MN3205` | NMOS | 4096 | 10–100 kHz | 20.48–204.8 ms | 0.94 | 0.42 | 0.20 | 8 | `1.2e-4` | 6 | 220 |
| `MN3008` | PMOS | 2048 | 10–100 kHz | 10.24–102.4 ms | 0.95 | 0.45 | 0.25 | 8 | `1.0e-4` | 5 | 175 |
| `MN3208` | NMOS | 2048 | 10–100 kHz | 10.24–102.4 ms | 0.94 | 0.42 | 0.20 | 6 | `1.2e-4` | 6 | 200 |
| `SAD1024` | NMOS | 512 | 10–200 kHz | 1.28–25.6 ms | 0.95 | 0.45 | 0.22 | 12 | `1.5e-4` | 7 | 160 |

Select **`Custom`** in the part editor to override stage count, clock mode, frequency/control span, switching threshold/hysteresis, CTE loss, gain, bias/headroom ratios, impedances, supply current, clock feedthrough, or noise density.

## Two-Phase BBD Clock Drivers (`BBD_CLOCK_DRIVER`)

Seven-terminal clock generator/driver companions (`MN3101` for PMOS BBDs, `MN3102` for low-voltage NMOS BBDs) simulated natively in **Nodalys**. **ngspice** refuses `BBD_CLOCK_DRIVER` parts; exported SPICE netlists emit a descriptive `imcsim_bbd_clock` placeholder subcircuit.

Terminals in component order: **`OSC`**, **`MOD`**, **`VDD`**, **`GND`**, **`CP1`**, **`CP2`**, and **`VGG`**.

| Output Mode | Behavior |
| :--- | :--- |
| **Fast CV** (`FAST_CV`, default) | Maps `V(MOD) - V(GND)` linearly and clamped across `[ModMinVoltage, ModMaxVoltage]` to complementary DC control voltages `[CvOutMinVoltage, CvOutMaxVoltage]` on `CP1`/`CP2` for fast audio runs while `OSC` stays high-Z |
| **Two-Phase Clock** (`TWO_PHASE_CLOCK`) | Hysteretic Schmitt RC oscillator on `OSC` driving an external RC timing network through `OscDriveResistance` (`500 Ohm`) between supply-scaled thresholds (`OscLowThresholdRatio = 0.30`, `OscHighThresholdRatio = 0.70`) narrowed by up to `50%` as `MOD` rises; outputs complementary `0` to `VDD` clocks on `CP1`/`CP2` with exact edge events |

`VGG` always tracks `VggRatio * VDD` (`14/15` default) behind `OutputResistance` (`200 Ohm`) when `VDD > 0`.

| Model | Target BBD Family | $f_{\text{clk}}$ Range | $V_{\text{MOD}}$ Range | $V_{\text{CV}}$ Range | $V_{GG}/V_{DD}$ | $R_{\text{osc}}$ ($\Omega$) | $R_{\text{out}}$ ($\Omega$) | $I_q$ (mA) |
| :--- | :--- | :--- | :--- | :--- | ---: | ---: | ---: | ---: |
| `MN3101` | PMOS (`MN3005`/`MN3007`/`MN3008`) | 10–100 kHz | 0–5 V | 0–5 V | `14/15` | 500 | 200 | 2.0 |
| `MN3102` | NMOS (`MN3205`/`MN3207`/`MN3208`) | 10–100 kHz | 0–5 V | 0–5 V | `14/15` | 500 | 200 | 1.5 |

## Dual Companders (`COMPANDER`)

Six-terminal single-section gain-control companders (`NE570`, `SA571`, `V571`) simulated natively in **Nodalys**. **ngspice** refuses `COMPANDER` parts; exported SPICE netlists emit a descriptive `imcsim_compander` placeholder subcircuit.

Terminals in component order: **`IN`**, **`CRECT`**, **`VDD`**, **`GND`**, **`OUT`**, and **`VREF`**. Internal `VREF` tracks `BiasRatio * VDD` (`0.5 * VDD`) behind `OutputResistance`, and `IN` terminates to `VREF` through `InputResistance` (`20 kOhm`) so AC-coupled signals self-bias around mid-rail.

### Gain Law & Rectifier Equations

A smooth $C^1$ full-wave rectifier drives the external `CRECT` timing capacitor across internal `RectifierResistance` ($R_{\text{rect}}$, giving time constant $\tau = R_{\text{rect}} C_{\text{rect}}$) with average-to-RMS factor $`\pi / (2\sqrt{2})`$ so a steady sine wave charges `CRECT` to its RMS voltage. Letting $V_0 = \text{ReferenceVoltage}$ and $V_{\text{floor}} = V_0 / \text{MaxGain}$, the smooth positive envelope $`E(v_{\text{rect}})`$ prevents singular gain at silence:

| Operating Mode | Rectifier Sense | Gain Cell | Steady-State RMS Law |
| :--- | :--- | :--- | :--- |
| **Compressor (2:1)** (`COMPRESSOR`, default) | `OUT - VREF` (feedback) | $`G = V_0 / E(v_{\text{rect}})`$ | $`V_{\text{out}} = \sqrt{V_0\, V_{\text{in}}}`$ (+10 dB boost at -20 dB below $V_0$) |
| **Expander (1:2)** (`EXPANDER`) | `IN - VREF` (forward) | $`G = E(v_{\text{rect}}) / V_0`$ | $V_{\text{out}} = V_{\text{in}}^2 / V_0$ (-20 dB extra attenuation at -20 dB below $V_0$) |

Switching **Mode** preserves the selected built-in IC model without forcing `Custom`. The output passes through a $C^1$ rail limiter strictly linear inside $`\pm 0.85\, S`$, where available swing is $`S = \max(0, \min(\text{BiasRatio}, 1 - \text{BiasRatio}) V_{DD} - \text{Headroom})`$.

| Model | $V_0$ (V rms) | `MaxGain` (V/V) | $R_{\text{rect}}$ ($\Omega$) | $R_{\text{in}}$ ($\Omega$) | $R_{\text{out}}$ ($\Omega$) | Bias Ratio | Headroom (V) | $I_q$ (mA) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `NE570` | `0.775` | `100` | `10k` | `20k` | `100` | `0.50` | `0.70` | `1.6` |
| `SA571` | `0.775` | `80` | `10k` | `20k` | `100` | `0.50` | `0.60` | `1.6` |
| `V571` | `0.775` | `100` | `10k` | `20k` | `80` | `0.50` | `0.65` | `1.8` |

## Compander-Equipped BBD Analog Delay Workflow

Classic analog delay pedals (such as the Boss DM-2 and Memory Man) wrap the BBD between a 2:1 compressor and a matched 1:2 expander so quiet signals stay well above the BBD clock/thermal noise floor while strong transients avoid clipping the delay line:

1. **Supply & Mid-Rail:** Power the `NE570`/`SA571` sections and `MN3205`/`MN3005` BBD from `9 V` (or `15 V` via a `CHARGE_PUMP` doubler + `LINEAR_REGULATOR` for extra headroom). Both compander sections generate `VREF = 0.5 * VDD` automatically.
2. **Pre-Emphasis & Compression:** AC-couple the input into `U1` (`COMPANDER`, `COMPRESSOR` mode) with `CRECT = 1 uF` (`tau = 10 ms`). Quiet inputs are boosted toward `0.775 V rms`, raising SNR entering the BBD.
3. **BBD Delay Stage:** Feed `U1.OUT` into an `MN3205` (or `MN3005`) BBD in `INTERNAL_VCO` mode (or clocked by an `MN3102`/`MN3101` `BBD_CLOCK_DRIVER`). Sum `OUT1` and `OUT2` with equal resistors or a clock-cancel trimpot (`RV`), keeping channel attenuation small because the 1:2 expander squares any gain error in dB.
4. **Expansion & Output:** AC-couple the summed BBD output into `U3` (`COMPANDER`, `EXPANDER` mode) with a matching `CRECT = 1 uF`. Signals near reference restore cleanly while idle BBD channel noise between notes drops by more than `15 dB`.

## Analog BBD Pedal Examples

- **Guitar BBD chorus pedal** (`guitar_chorus_pedal.imcsim`): Boss CE-2-inspired 9 V `MN3207` chorus with `2N5088` buffer, `JRC4558` pre/reconstruction filters, `LM358` triangle LFO, Rate (`RV1`), Depth (`RV2`), and clock-cancel trimpot (`RV3`).
- **Guitar BBD analog delay pedal** (`guitar_analog_delay_pedal.imcsim`): Boss DM-2-inspired 9 V `MN3205` delay with Time (`RV1`), Repeats (`RV2`), Mix (`RV3`), and clock-cancel trimpot (`RV4`).
- **Guitar companded BBD analog delay pedal (MN3005 + SA571)** (`guitar_mn3005_compander_delay_pedal.imcsim`): 9 V `SA571` 2:1 compressor (`U1`), `JRC4558` anti-aliasing filter and AC-coupled feedback summer (`U2`), `MN3005` 4096-stage BBD (`U3`) biased at `4.05 V` with clock-cancel trimpot (`RV4`), `JRC4558` reconstruction filter (`U4`), `SA571` 1:2 expander (`U5`), dry path, and Time (`RV1`), Repeats (`RV2`), and Mix (`RV3`) Easy Controls.
- **Guitar BBD flanger pedal** (`guitar_flanger_pedal.imcsim`): Boss BF-2-inspired 9 V `MN3007` flanger with `2SC1815` NPN emitter-follower buffer, `JRC4558` anti-aliasing/resonance summer and reconstruction/phase-inverter stages, `SPDT` Positive/Negative flanging selector (`SW2`), `SPDT` Filter Matrix freeze switch (`SW1`), `LM358` triangle LFO, Rate (`RV1`), Depth (`RV2`), Manual (`RV3`), Resonance (`RV4`), and clock-cancel trimpot (`RV5`).

### Companded MN3005 Delay Example (`guitar_mn3005_compander_delay_pedal.imcsim`)

This public example wraps a 4096-stage `MN3005` BBD between an `SA571` 2:1 compressor (`U1`) and an `SA571` 1:2 expander (`U5`) on a single `9 V` rail (`VREF = 4.50 V`), while keeping the bare `MN3205` delay (`guitar_analog_delay_pedal.imcsim`) unchanged for comparison. Feedback (`Repeats`, `RV2`) taps the AC-coupled reconstruction filter output (`BBD_FILT`) before the expander and returns to the anti-aliasing summer (`U2`) after the compressor, keeping loop gain strictly below unity (`< 0.81`) even at `RV2 = 100%`.

#### Default Probes & Simulation Settings

| Probe | Net | Role |
| :--- | :--- | :--- |
| **Dry** | `V(DRY)` | Input `440 Hz` tone burst (`0.35 V` peak, `9` cycles from `10.0` to `30.5 ms`) before compression |
| **BBD input** | `V(BBD_IN)` | Compressed, anti-aliasing filtered (`3.39 kHz`), AC-coupled, and `4.05 V`-biased signal entering `U3` (`0.45 * VDD`) |
| **Wet** | `V(WET)` | Reconstruction-filtered (`3.22 kHz`) and `SA571` 1:2-expanded delayed echoes, AC-coupled around `0 V` |
| **Output** | `V(OUT)` | Dry/wet blend from `RV3` (`50%` default) into the `100 kOhm` load, ready for **Listen** or **Save WAV...** |

- **Step and duration.** The default 280 ms run uses a 50 µs step and fits in the 10,000-point plot window. With the clock trim centered, reducing the step from 50 to 6.25 µs changed the first two wet echo levels by less than 0.3 mV RMS (57–73 and 102–118 ms). Use 2.5 µs or less to inspect unbalanced clock feedthrough at 100 kHz, then check convergence at a smaller step.
- **Burst timing.** Keep the 10 ms silent pre-roll when measuring the built-in burst. With **Time** at maximum, the first wet echo starts about 215 ms into the run (10 ms plus 204.8 ms of delay). The default run then shows only one echo.
- **Continuous tones.** For a steady-state measurement, start with the selected delay plus three to five 10 ms rectifier time constants after the tone starts. That gives about 75–95 ms at the default **Time** setting or 235–255 ms at maximum. Feedback can prolong settling. Compare RMS levels over successive whole-cycle windows and extend the run until they stabilize.

#### Reproducible Measurements (Nodalys)

Verified by `imcsim-tests "[bbd_examples][compander]"` on `guitar_mn3005_compander_delay_pedal.imcsim`:

- **DC bias & delay timing:** `VDD = 9.00 V`, `VREF = 4.50 V`, `BBD_IN = 4.05 V` (target `0.45 * VDD = 4.05 V`). At default `Time` (`RV1 = 60%`, `CV = 1.964 V`, $`f_{\text{clk}} = 45.35\text{ kHz}`$), first-echo cross-correlation measures `45.26 ms` vs `45.16 ms` from $`N / (2 f_{\text{clk}})`$ (`+0.10 ms` filter group delay). At `RV1 = 20%` (`CV = 3.927 V`, $`f_{\text{clk}} = 80.69\text{ kHz}`$), it measures `25.48 ms` vs `25.38 ms` theoretical.
- **Repeat decay & stability:** At default controls (`RV1 = 60%`, `RV2 = 80%`, `RV3 = 50%`), `WET` echoes decay cleanly from `E1 = 204.1 mV rms` to `E2 = 69.8 mV rms` and `E3 = 23.8 mV rms` (`E2/E1 = 0.342`, `-9.3 dB` per repeat) over a `0.19 mV rms` inter-echo gap. At `RV2 = 0%`, `E2` drops to `0.46 mV rms` (`-53 dB`); at `RV2 = 100%` over `0.50 s`, repeats stay bounded and strictly decaying (`E1 = 204.1` → `E2 = 133.7` → `E3 = 88.1` → `E4 = 55.5` → `2.79 mV rms` tail). With **Time** and **Repeats** both at maximum, run for 1.1 s. Measure AC RMS on `WET` in 16 ms windows starting at 216.8 ms and spaced 204.8 ms apart. The first five echoes measured 201.9, 121.4, 75.3, 47.5 and 30.1 mV RMS.
- **Matched-output weak vs strong bursts (`RV2 = 0%`, `RV3 = 100%`, 26-cycle `440 Hz` burst vs uncompanded `MN3005` path):**

| Burst Level | Path | `OUT` (mV rms) | `BBD_IN` Level | Output THD (%) | Effect at Matched Output |
| :--- | :--- | ---: | ---: | ---: | :--- |
| Weak (`50 mV` pk) | Companded (`SA571` + `MN3005`) | `31.52` | `162.2 mV rms` | — | `+13.98 dB` higher signal entering the BBD |
| Weak (`50 mV` pk) | Direct `MN3005` (no compander) | `31.53` | `32.5 mV rms` | — | Baseline uncompanded BBD drive |
| Strong (`2.00 V` pk) | Companded (`SA571` + `MN3005`) | `1069.2` | `1.47 V pk` | `2.66` | `-17.4%` lower BBD peak swing, lower THD |
| Strong (`2.00 V` pk) | Direct `MN3005` (no compander) | `1074.0` | `1.77 V pk` | `3.83` | Deeper `MN3005` soft clipping |

- **2 kHz interference benchmark & limits:** The hidden study `imcsim-tests "[.study]"` (`tests/mn3005_compander_delay_study_tests.cpp`, kept outside default CI) injects a deterministic `20 mV` peak (`14.14 mV rms`) `2 kHz` sinusoidal interference between the `MN3005` output and the `SA571` expander, measuring `32.25 dB` suppression during quiet gaps (`14.27` → `0.35 mV rms`). Treat this strictly as a controlled single-tone between-notes attenuation check, **not** as broadband hardware SNR: real pedal SNR also includes broadband thermal noise, residual clock bleed, charge-transfer aliasing, op-amp/rail noise, and compander noise modulation ("breathing") while loud notes hold the expander open. Deterministic `.tran` runs carry no thermal noise unless explicit noise sources are added, and `.noise` linearizes at the silent DC operating point rather than tracking an audio envelope.

#### How to Hear the Compander Effect

1. Open **Guitar companded BBD analog delay pedal (MN3005 + SA571)**, select **Nodalys**, and run the default transient (`50 us`, `280 ms`). Compare `V(DRY)` with `V(BBD_IN)` (boosted and level-compressed) and `V(WET)` (restored first echo followed by steeper companded repeat decay).
2. Open **Easy Control** (`RV1` Time, `RV2` Repeats, `RV3` Mix). Turn **Mix** to `100%` (`RV3 = 1.0`) and rerun the transient. Click **Listen** (or **Export > Save WAV...**) on `V(OUT)` to hear the pure wet repeats, then compare against the uncompanded **Guitar BBD analog delay pedal** (`guitar_analog_delay_pedal.imcsim`).
3. Load a short guitar or synth WAV with quiet and loud notes into `Vin1`. Keep the attack. Set `StopTime` to the end of the phrase plus one delay interval for each repeat you want to hear. For example, allow about 1.03 s beyond the phrase for five repeats at maximum **Time**. Rerun and export `V(BBD_IN)` and `V(OUT)` using **Remove DC offset** and the same **Fixed full scale** voltage for both. Check that neither file clips. **Listen** normalizes each trace separately. The compressor raises quiet notes relative to loud ones at the BBD input. Listen for the expander reducing the echo tails between notes.
