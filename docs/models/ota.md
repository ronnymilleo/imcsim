# Operational Transconductance Amplifiers (`OTA`)

[Back to Models Overview](overview.md) | [Documentation Hub](../README.md)

**imcsim** simulates six-terminal operational transconductance amplifiers (`OTA`, including `LM13700`, `CA3080`, and `CA3094`) natively in **Nodalys**. **ngspice** refuses the part with a message pointing to Nodalys; exported SPICE netlists emit a descriptive `imcsim_ota` placeholder subcircuit.

## Terminals & Probes

Terminals in component order: **`IN+`** (`INP`), **`IN-`** (`INN`), **`I_ABC`** (`IABC`), **`VDD`**, **`VEE`**, and **`OUT`**. Current probes report all six terminals, and terminal currents sum identically to zero.

## Equations & Behavior

Let $`v_d = V_{\text{IN+}} - V_{\text{IN-}}`$, $`v_{\text{bias}} = V_{\text{IABC}} - V_{\text{VEE}}`$, and $`v_{\text{sup}} = V_{\text{VDD}} - V_{\text{VEE}}`$. The compact model is purely algebraic and $C^\infty$ smooth with exact analytic derivatives:

- **Supply Turn-On Gate:** For $v_{\text{sup}} > 0$, a soft gate $`g_{\text{sup}} = \tanh(v_{\text{sup}} / 0.5\text{ V})`$ scales quiescent supply current ($`I_q g_{\text{sup}}`$ from `VDD` to `VEE`) and active bias current (`0` for $v_{\text{sup}} \le 0$).
- **`I_ABC` Bias Mirror Pin:** Models a diode-like sink from `I_ABC` to `VEE` using an overflow-safe softplus knee ($`V_T = 25.85\text{ mV}`$) above `BiasPinDrop` in series with `BiasPinResistance` (plus a `1 pS` leak conductance so the node stays nonsingular when driven negative):

```math
I_{\text{pin}} = \frac{V_T}{R_{\text{bias}}}\ln\!\left(1 + \exp\!\left(\frac{v_{\text{bias}} - V_{\text{bias}}}{V_T}\right)\right) + G_{\text{leak}}\,v_{\text{bias}}
```

- **Bias Saturation & Active Current:** Up to `90%` of `MaxBiasCurrent`, active bias current tracks the pin current linearly; above that knee, a smooth `tanh` transition (width `10%` of `MaxBiasCurrent`) caps $`I_{\text{abc,act}}`$ before multiplying by $g_{\text{sup}}$.
- **Differential Transconductance & Linearizing Diodes:** With `LinearizingDiodes` disabled, the effective proportionality factor is $`k_{\text{gm}} = \text{TransconductancePerAmp}`$ (`19.2 1/V`, giving $`g_m = 19.2\,I_{\text{ABC}}`$ near $v_d = 0$). Enabling `LinearizingDiodes` keeps the selected built-in model (such as `LM13700`) and divides $k_{\text{gm}}$ by `3.0` (`~3x` wider linear differential input range):

```math
I_{\text{gm}} = I_{\text{abc,act}}\,\tanh\!\left(k_{\text{gm}}\,v_d\right)
```

- **Input & Output Impedances:** Differential resistance `InputResistance` connects `IN+` to `IN-`. Output resistance `OutputResistance` is split symmetrically as `2 * OutputResistance` from `OUT` to `VDD` and from `OUT` to `VEE`.
- **Rail Headroom Clamping & Split Branches:** $I_{\text{gm}}$ splits smoothly into non-negative sourcing (`VDD` to `OUT`) and sinking (`OUT` to `VEE`) branches satisfying $`I_{\text{src}} - I_{\text{snk}} = I_{\text{gm}}`$ identically. Smooth `tanh` clamps (offset `0.10 V`, width `0.03 V`) throttle sourcing above `VDD - Headroom` and sinking below `VEE + Headroom`.
- **Newton Step Limiting:** Custom `Limit()` clamping limits upward steps on `I_ABC` to `0.2 V` per iteration above its turn-on region and pulls large `OUT` jumps back inside the headroom clamp knee.
- **Supported Analyses:** Operating Point, DC Sweep, AC Sweep, Transient, Noise (noiseless default), Harmonic Balance, and Pole-Zero.
- **Omitted:** Output Darlington buffers (`LM13700` pins 7–8 / 9–10; add an external BJT or op-amp buffer), input offset voltage/current, slew-rate capacitance, supply-noise/thermal drift, and broadband semiconductor noise.

## Built-In Models

| Model | $`k_{\text{gm}}`$ (1/V) | $`V_{\text{bias}}`$ (V) | $`R_{\text{bias}}`$ ($\Omega$) | $`I_{\text{abc,max}}`$ (mA) | $`R_{\text{in}}`$ ($`\text{k}\Omega`$) | $`R_{\text{out}}`$ ($`\text{M}\Omega`$) | Headroom (V) | $`I_q`$ (mA) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `LM13700` | `19.2` | `1.20` | `100` | `2.0` | `100` | `50` | `1.2` | `1.3` |
| `CA3080` | `19.2` | `0.65` | `100` | `2.0` | `100` | `50` | `1.0` | `0.8` |
| `CA3094` | `19.2` | `1.20` | `100` | `2.0` | `100` | `5` | `1.2` | `1.0` |

All built-in presets default to `LinearizingDiodes = false`. Toggling **Linearizing diodes** in properties preserves the selected preset instead of switching to `Custom`, and serializes `"linearizing_diodes": true` in `.imcsim` files. Select **`Custom`** in the part editor to override any parameter.

## Frequency Response & Bandwidth Characterization

The compact `OtaDevice` model is purely algebraic with no internal reactive states. `nodalys/tests/devices/ota_bandwidth_tests.cpp` (`[ota][bandwidth]`) characterizes both `CA3080` and `LM13700` presets (raw and linearized) on single `9 V` and split $`\pm 15\text{ V}`$ supplies at $`I_{\text{ABC}} = 10\,\mu\text{A}`$, $`100\,\mu\text{A}`$, and $`500\,\mu\text{A}`$.

### Datasheet Reference Points & Operating-Point Gaps

| Part & Source | Test Condition | Open-Loop `-3 dB` BW | $`C_{\text{in}}`$ | $`C_{\text{out}}`$ | Slew Rate |
| :--- | :--- | ---: | ---: | ---: | ---: |
| `CA3080` (Renesas/Intersil FN475) | $`\pm 15\text{ V}`$, $`I_{\text{ABC}} = 500\,\mu\text{A}`$ | `~2 MHz` | `~3.6 pF` | `~5.6 pF` | `~50 V/us` |
| `LM13700` (TI SNOSBW2) | $`\pm 15\text{ V}`$, $`I_{\text{ABC}} = 500\,\mu\text{A}`$ | `~2 MHz` | `~4 pF` | `~5 pF` | `~50 V/us` |

**Unsupported operating points:** Neither datasheet publishes open-loop frequency-response curves below $`I_{\text{ABC}} = 10\,\mu\text{A}`$ or high-frequency bandwidth plots at a single `9 V` supply rail. Extrapolating an uncalibrated internal pole to those pedal-biasing regimes is therefore not supported by published vendor data.

### Separating Intrinsic, Load, Feedback, and Numerical Effects

1. **Intrinsic compact model (algebraic):** Across `20 Hz` to `10 MHz` under purely resistive loads (`1 kOhm` and `10 kOhm`), both `CA3080` and `LM13700` stay flat within `< 1.2e-5 dB` and `0.000 deg` phase shift at matched active $`I_{\text{ABC}}`$, with `LinearizingDiodes = true` shifting gain by exactly `1/3` (`-9.5424 dB`).
2. **External RC load dominance:** Adding external parallel loading reproduces the exact first-order pole $`1 / \sqrt{1 + (f / f_c)^2}`$ and $`-\arctan(f / f_c)`$ (within `1.2e-5 dB` and `4.3e-6 deg` across `20 Hz` to `10 MHz`), using $`R_{\text{eff}} = R_{\text{load}} \parallel R_{\text{out}}`$ ($`R_{\text{out}} = 50\text{ M}\Omega`$):
   - Typical pedal load (`150 kOhm || 1 nF`): $`f_c = 1.061\text{ kHz}`$ ideal (`1.064 kHz` with $`R_{\text{out}}`$), more than `100x` below the `~2 MHz` datasheet open-loop bandwidth.
   - Light capacitive load (`10 kOhm || 10 pF`): $`f_c = 1.592\text{ MHz}`$ ideal (`1.592 MHz` with $`R_{\text{out}}`$), approaching the datasheet parasitic region.
3. **Feedback dynamics:** In closed-loop designs such as the Ross/Dyna Comp compressor, dominant low-frequency behavior comes from the external output RC network (`R11`/`C6`), coupling capacitors, and the nonlinear sidechain envelope network rather than intrinsic OTA roll-off.
4. **Transient numerical error:** Settled `TRAPEZOIDAL` transient runs match AC sweeps within `~1.1e-5 dB` (the tiny `tanh` compression residual at `100 uV` peak input) and `0.000 deg` on resistive `10 kOhm` loads from `100 Hz` to `100 kHz`. With RC loading, residuals reflect second-order trapezoidal frequency warping ($`O(\Delta t^2)`$) that shrinks by `~4x` each time steps per period double near and above $`f_c`$.

### Modeling Recommendation

**Defer** adding an uncalibrated intrinsic bandwidth model to the default compact OTA. For audio-band schematics loaded by typical kOhm/nF networks, external RC loads already dominate by more than two orders of magnitude. If ultrasonic or RF OTA simulations later warrant parasitic roll-off, add opt-in pin capacitances (`InputCapacitance = 0`, `OutputCapacitance = 0` by default) so every existing schematic remains bit-for-bit unchanged.

## Ross / Dyna Comp Compressor Example Workflow

Open **File > Examples > Audio > Guitar OTA compressor pedal (Ross/Dyna Comp)** (`guitar_ota_compressor_pedal.imcsim`) to explore a 9 V single-supply closed-loop OTA compressor on Nodalys:

1. **Power & Input Buffer:** A `1N5817` Schottky diode (`D1`) and RC filter (`R1`, `C1`, `C2`) generate `VDD`, split by `R2`/`R3` and `C3` into the mid-rail reference `VREF`. `Q1` (`2N5089`) buffers `IN` to `DRY_BUF`.
2. **OTA Core:** `R8`/`R9` (`10 kOhm` / `220 Ohm`) attenuate the signal into `U1` (`LM13700`) so the differential swing stays in the linear region of `tanh`. `R11` (`150 kOhm`) and `C6` (`47 pF`) convert output current to voltage around `VREF`, buffered by `Q2` (`2N5089`) to `COMP_RAW`.
3. **Closed-Loop Sidechain:** `C8`, **Sustain** (`RV1`), clamp/rectifier diodes (`D2`/`D3`, `1N4148`), **Attack** (`RV3`), envelope capacitor `C9`, and release resistor `R14` drive `Q3` (`2N5089`). Stronger signals raise `ENV`, steering current away from `U1`'s `I_ABC` pin while trickle resistor `R17` guarantees a nonzero bias floor.
4. **Output & Blend:** **Level** (`RV2`, logarithmic) sets wet gain, **Blend** (`RV4`, linear, `0` = dry to `1` = wet) mixes `DRY_BUF` with compressed signal into `U2` (`TL072`), and `C12`/`R21`/`R22` AC-couple `OUT` near `0 V` DC.
5. **Inspecting Compression:** Run **Transient** to plot `IN`, `VREF`, `I_ABC`, and `OUT`, export audio via **Export > Save WAV...**, or audition with **Listen**.
