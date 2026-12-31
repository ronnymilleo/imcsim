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
- **Differential Transconductance & Linearizing Diodes:** With `LinearizingDiodes` disabled, the effective proportionality factor is $`k_{\text{gm}} = \text{TransconductancePerAmp}`$ (`19.2 1/V`, giving $`g_m = 19.2\,I_{\text{ABC}}`$ near $v_d = 0$). Enabling `LinearizingDiodes` (when `DiodeBiasCurrent == 0`) keeps the selected built-in model (such as `LM13700`) and divides $k_{\text{gm}}$ by `3.0` (`~3x` wider linear differential input range):

```math
I_{\text{gm}} = I_{\text{abc,act}}\,\tanh\!\left(k_{\text{gm}}\,v_d\right)
```

- **Explicit `LM13700` Linearizing Diode Bias (`DiodeBiasCurrent`, units `A`):** Optional per-diode bias current $`I_D \in [0, 1\text{ mA}]`$ (matching the `2 mA` common-anode pin rating in TI `SNOSBW2`) on the existing six-terminal `OTA` (`Option A`). When $I_D > 0$, it models the physical differential diode bridge in parallel with `InputResistance` as $`I_{\text{diode}} = I_D\,\tanh(k_{\text{gm}}\,v_d)`$ (small-signal input resistance $`r_d = 1 / (k_{\text{gm}} I_D)`$, scaled automatically with temperature via $`k_{\text{gm}}(T)`$) and folds the $2 I_D$ common-anode return current into the supply rails (`VDD` to `VEE`, gated by $g_{\text{sup}}$). Under stiff voltage drive ($R_s = 0$), the bridge provides zero linearization; with finite series resistance $R_s$, linear headroom scales with $I_D R_s$. Combining `DiodeBiasCurrent > 0` with legacy `LinearizingDiodes = true` is rejected explicitly. `CA3080` and `CA3094` presets keep `DiodeBiasCurrent = 0`.

- **Input & Output Impedances:** Differential resistance `InputResistance` connects `IN+` to `IN-`. Output resistance `OutputResistance` is split symmetrically as `2 * OutputResistance` from `OUT` to `VDD` and from `OUT` to `VEE`.
- **Rail Headroom Clamping & Split Branches:** $I_{\text{gm}}$ splits smoothly into non-negative sourcing (`VDD` to `OUT`) and sinking (`OUT` to `VEE`) branches satisfying $`I_{\text{src}} - I_{\text{snk}} = I_{\text{gm}}`$ identically. Smooth `tanh` clamps (offset `0.10 V`, width `0.03 V`) throttle sourcing above `VDD - Headroom` and sinking below `VEE + Headroom`.
- **Newton Step Limiting:** Custom `Limit()` clamping limits upward steps on `I_ABC` to `0.2 V` per iteration above its turn-on region and pulls large `OUT` jumps back inside the headroom clamp knee.
- **Supported Analyses:** Operating Point, DC Sweep, AC Sweep, Transient, Noise (noiseless by default; opt-in broadband input-referred noise via `NoiseDensityVPerSqrtHz`), Harmonic Balance, and Pole-Zero.
- **Omitted:** Intrinsic high-frequency pole / slew-rate capacitance, self-heating, supply-noise/offset/quiescent-current thermal drift, `1/f` flicker noise, and stochastic transient/WAV noise injection.

## Input Offset & Bias Currents

Optional DC input error parameters default to `0` on every built-in preset so legacy schematics and deterministic reference runs remain bit-for-bit unchanged:

- **`InputOffsetVoltage` (`VOS`, JSON `"vos"`, units `V`):** Signed differential offset applied strictly to the transconductance stage as $`v_{d,\text{eff}} = v_d + V_{\text{OS}}`$. It is not applied across `InputResistance` or the linearizing diode bridge, so an unloaded input with `IB = IOS = 0` draws zero spurious DC current. Positive `VOS` drives the output current positive when `IN+ = IN-`; an external $`v_d = -V_{\text{OS}}`$ nulls the output.
- **`InputBiasCurrent` (`IB`, JSON `"ib"`, units `A`) and `InputOffsetCurrent` (`IOS`, JSON `"ios"`, units `A`):** Signed per-pin currents entering `IN+` and `IN-` and returning to `VEE` (matching NPN differential input stages), scaled by the supply turn-on gate $g_{\text{sup}}$ so exact six-terminal KCL holds across all rails:

```math
I_{B+} = g_{\text{sup}}\left(I_B + \tfrac{1}{2} I_{\text{OS}}\right), \qquad I_{B-} = g_{\text{sup}}\left(I_B - \tfrac{1}{2} I_{\text{OS}}\right)
```

- **Typical, bounded, and measured values:** Built-in presets stay at `0`. To study worst-case or measured units, switch to **`Custom`** and enter datasheet or bench values:

| Reference | `VOS` (`V`) | `IB` (`A`) | `IOS` (`A`) |
| :--- | ---: | ---: | ---: |
| Built-in presets (default) | `0` | `0` | `0` |
| `CA3080` typical (`FN475`) | `0.4 mV` | `2 uA` | `0.1 uA` |
| `CA3080` max bound (`FN475`) | `5 mV` | `5 uA` | `0.6 uA` |
| `LM13700` typical (`SNOSBW2`) | `0.4 mV` | `0.4 uA` | `0.1 uA` |
| `LM13700` max bound (`SNOSBW2`) | `4 mV` | `5 uA` | `0.5 uA` |

## Intrinsic Noise (Small-Signal Noise Analysis)

Optional broadband input-referred noise defaults to `0` on every built-in preset so legacy noise analyses remain bit-for-bit unchanged:

- **`NoiseDensityVPerSqrtHz` (`NOISE`, JSON `"noise_density"`, units `V/sqrt(Hz)`):** Input-referred broadband voltage noise density calibrated at reference bias current $`I_{\text{ABC,ref}} = 500\text{ uA}`$ (matching TI `SNOSBW2` / Intersil `FN475`).
- **Bias scaling (shot-noise physics):** At active bias current $`I_{\text{abc,act}}`$ and effective differential transconductance $`g_{m,\text{eff}} = g_{m,\text{src}} - g_{m,\text{snk}}`$, the equivalent output noise current PSD injected symmetrically to `VDD`/`VEE` is:

```math
S_{i,\text{out}} = \left(e_{n,\text{ref}}\,g_{m,\text{eff}}\right)^2 \frac{I_{\text{ABC,ref}}}{I_{\text{abc,act}}}
```

  so input-referred noise scales as $`e_n(I_{\text{ABC}}) = e_{n,\text{ref}}\sqrt{I_{\text{ABC,ref}} / I_{\text{abc,act}}}`$. An unpowered or rail-clamped OTA contributes zero noise.
- **No double counting:** External resistor thermal noise continues to be modeled solely by `ResistorDevice`, and the OTA reports its own separate `NoiseContribution` entry under its reference designator when `NoiseDensityVPerSqrtHz > 0`.
- **Deterministic transient audio unchanged:** Small-signal AC noise analysis (`RunNoise`) is strictly frequency-domain. Setting `NoiseDensityVPerSqrtHz` never adds stochastic noise to transient simulations or exported WAV renders.

## Bandwidth & Parasitic Capacitances

Optional pin capacitances default to `0 F` on every built-in preset so legacy schematics remain bit-for-bit unchanged:

- **`InputCapacitance` (`Cin`, units `F`):** Differential capacitor connected between `IN+` and `IN-`.
- **`OutputCapacitance` (`Cout`, units `F`):** Split symmetrically as `Cout / 2` from `OUT` to `VDD` and `Cout / 2` from `OUT` to `VEE`, preserving exact six-terminal KCL and presenting total `Cout` to AC ground. External load capacitors combine directly with `Cout` without double-fitting the same pole.
- **Datasheet provenance (`±15 V`, `I_ABC = 500 uA`, `1 MHz`):**
  - `CA3080` (Renesas/Intersil `FN475`): `Cin ≈ 3.6 pF`, `Cout ≈ 5.6 pF`, open-loop `-3 dB` BW `~2 MHz`, slew rate `~50 V/us`.
  - `LM13700` (TI `SNOSBW2`): `Cin ≈ 4 pF`, `Cout ≈ 5 pF`, open-loop `-3 dB` BW `~2 MHz`, slew rate `~50 V/us`.
- **Calibration gaps & deferred effects:** Neither datasheet publishes open-loop frequency-response curves below `I_ABC = 10 uA` or at a single `9 V` supply. The uncalibrated intrinsic HF pole and slew-rate capacitance therefore remain disabled; typical pedal loads (such as `150 kOhm || 1 nF`) dominate by more than two orders of magnitude.
- **Supported analyses with parasitic capacitances:** Operating Point, DC Sweep, AC Sweep, Pole-Zero, Transient (BE, Trapezoidal, Gear-2), Noise, and Harmonic Balance.

## Temperature Dependence

`OtaDevice::SetTemperature()` follows the analysis temperature relative to `TNOM` (default `27 °C = 300.15 K`). Supported ambient operating range is `-55 °C` to `+125 °C`; every call recomputes from immutable nominal parameters so repeated temperature sweeps never compound scaling:

- **Transconductance factor (`1/T`):** Matches the thermal-voltage scaling of the differential input pair, $`k_{\text{gm}}(T) = k_{\text{gm,nom}}\,(T_{\text{nom}} / T)`$.
- **Bias mirror drop (`BiasPinDropTempco`, units `V/K`):** Linear diode shift clamped non-negative, $`V_{\text{bias}}(T) = \max\left(0,\; V_{\text{bias,nom}} + \alpha\,(T - T_{\text{nom}})\right)`$. Built-in presets use `-2 mV/K` for `CA3080` (one $V_{BE}$ junction) and `-4 mV/K` for `LM13700` / `CA3094` (two diode drops). The `OtaParameters` struct defaults to `0 V/K`; legacy saved custom OTAs that omit `vbias_tc` inherit the default `LM13700` preset value (`-4 mV/K`).
- **Bias mirror knee:** The `I_ABC` softplus knee scales proportionally with absolute temperature as $`V_{T,\text{knee}}(T) = 25.85\text{ mV}\cdot(T / T_{\text{nom}})`$.
- **Nominal identity:** At $T = T_{\text{nom}}$ (`IsNominal(thermal)`), exact nominal values are restored bit-for-bit.
- **Unsupported thermal effects:** Self-heating (electrothermal feedback), input offset voltage/bias current drift, quiescent supply current drift, and `InputResistance`/`OutputResistance` temperature coefficients are not modeled.

## Built-In Models

| Model | $`k_{\text{gm}}`$ (1/V) | $`V_{\text{bias}}`$ (V) | $`V_{\text{bias}}\text{ TC}`$ (mV/K) | $`R_{\text{bias}}`$ ($\Omega$) | $`I_{\text{abc,max}}`$ (mA) | $`R_{\text{in}}`$ ($`\text{k}\Omega`$) | $`R_{\text{out}}`$ ($`\text{M}\Omega`$) | Headroom (V) | $`I_q`$ (mA) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `LM13700` | `19.2` | `1.20` | `-4.0` | `100` | `2.0` | `100` | `50` | `1.2` | `1.3` |
| `CA3080` | `19.2` | `0.65` | `-2.0` | `100` | `2.0` | `100` | `50` | `1.0` | `0.8` |
| `CA3094` | `19.2` | `1.20` | `-4.0` | `100` | `2.0` | `100` | `5` | `1.2` | `1.0` |

All built-in presets default to `LinearizingDiodes = false`. Toggling **Linearizing diodes** in properties preserves the selected preset instead of switching to `Custom`, and serializes `"linearizing_diodes": true` in `.imcsim` files. Select **`Custom`** in the part editor to override any parameter.

## `LM13700` Darlington Output Buffer (`OTA_BUFFER`)

Place **OTA Darlington buffer** (`ComponentType::OTA_BUFFER`, grouped under the **OTA** rail button) to model the uncommitted NPN Darlington emitter-follower stages inside an `LM13700` (TI `SNOSBW2`).

### TI `LM13700` 16-Pin DIP / SOIC Pinout & Package Accounting

| Pin | Channel A | Pin | Channel B |
| ---: | :--- | ---: | :--- |
| `1` | `AMP BIAS INPUT A` (`I_ABC A`) | `16` | `AMP BIAS INPUT B` (`I_ABC B`) |
| `2` | `DIODE BIAS A` (`D A`) | `15` | `DIODE BIAS B` (`D B`) |
| `3` | `IN+ A` | `14` | `IN+ B` |
| `4` | `IN- A` | `13` | `IN- B` |
| `5` | `OUT A` | `12` | `OUT B` |
| `6` | `V-` (shared, OTAs only) | `11` | `V+` (shared, OTAs + buffers) |
| `7` | `BUF IN A` | `10` | `BUF IN B` |
| `8` | `BUF OUT A` | `9` | `BUF OUT B` |

- **Package accounting:** One physical `LM13700` DIP-16/SOIC-16 holds two `OTA` cores (`U1A`, `U1B`) and two independent `OTA_BUFFER` stages. The Bill of Materials lists one row per placed schematic unit (matching how dual/quad op-amps and companders are counted).
- **Terminals & probes:** Three pins in order: **`IN`**, **`VDD`**, and **`OUT`**. There is **no `VEE` pin** because the silicon connects both Darlington collectors strictly to `V+` (pin 11), with no internal connection to `V-` or `I_ABC`. Current probes report `IN`, `VDD`, and `OUT`, and terminal currents sum identically to zero.
- **Bias & external load:** Unlike the older `LM13600`, `LM13700` buffer bias is independent of `I_ABC`. An unconnected buffer draws `0 A` idle current. Because the open-emitter Darlington can only source current, connect an external pull-down resistor (such as `5 kOhm` to `V-` in the datasheet or `10 kOhm` to ground) or current sink to `OUT`.
- **Model & engines:** Both **Nodalys** (compiler macromodel reusing two Gummel-Poon `BjtDevice` NPNs) and **ngspice** (self-contained 2-NPN `.subckt` with explicit numeric `.model` cards) simulate `OTA_BUFFER` natively. The output NPN (`Q2`) is area-scaled by `OutputAreaScale` (`5.0` by default) relative to `Q1` (`IS = 1e-15 A`, `BF = 75`, `VAF = 80 V`, `IKF = 5 mA`, `RB = 50 Ohm`, `RC = 20 Ohm`, `RE = 10 Ohm`, `CJE = 2 pF`, `CJC = 1 pF`, `TF = 0.5 ns`), reproducing `~1.2–1.4 V` (`2 V_BE`) level shift and `~0.5 uA` input bias current at `±15 V` with `5 kOhm` to `V-`.
- **Ratings:** Operating Point and Transient runs emit a rating warning when peak `|I(OUT)|` exceeds `MaxOutputCurrent` (`20 mA` by default, per `SNOSBW2`).
- **Direct OTA output:** `OTA.OUT` remains independently accessible; wire `OTA.OUT -> OTA_BUFFER.IN` directly, insert an R/C network between them, or leave the buffer omitted (`CA3080` and `CA3094` have no uncommitted Darlington buffer and remain unchanged).

## Ross / Dyna Comp Compressor Example Workflow

Open **File > Examples > Audio > Guitar OTA compressor pedal (Ross/Dyna Comp)** (`guitar_ota_compressor_pedal.imcsim`) to explore a 9 V single-supply closed-loop OTA compressor on Nodalys:

1. **Power & Input Buffer:** A `1N5817` Schottky diode (`D1`) and RC filter (`R1`, `C1`, `C2`) generate `VDD`, split by `R2`/`R3` and `C3` into the mid-rail reference `VREF`. `Q1` (`2N5089`) buffers `IN` to `DRY_BUF`.
2. **OTA Core & Darlington Buffer:** `R8`/`R9` (`10 kOhm` / `220 Ohm`) attenuate the signal into `U1` (`LM13700`) so the differential swing stays in the linear region of `tanh`. `R11` (`150 kOhm`) and `C6` (`47 pF`) convert output current to voltage around `VREF`, AC-coupled via `C7`/`R12` into the uncommitted `LM13700` Darlington output buffer (`U1B`) with external pull-down resistor `R13` (`10 kOhm`) driving `COMP_RAW`.
3. **Closed-Loop Sidechain:** `C8`, **Sustain** (`RV1`), clamp/rectifier diodes (`D2`/`D3`, `1N4148`), **Attack** (`RV3`), envelope capacitor `C9`, and release resistor `R14` drive `Q3` (`2N5089`). Stronger signals raise `ENV`, steering current away from `U1`'s `I_ABC` pin while trickle resistor `R17` guarantees a nonzero bias floor.
4. **Output & Blend:** **Level** (`RV2`, logarithmic) sets wet gain, **Blend** (`RV4`, linear, `0` = dry to `1` = wet) mixes `DRY_BUF` with compressed signal into `U2` (`TL072`), and `C12`/`R21`/`R22` AC-couple `OUT` near `0 V` DC.
5. **Inspecting Compression:** Run **Transient** to plot `IN`, `VREF`, `I_ABC`, and `OUT`, export audio via **Export > Save WAV...**, or audition with **Listen**.
