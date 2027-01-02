# Semiconductors & Op-Amps

[Back to Models Overview](overview.md) | [Documentation Hub](../README.md)

## Diodes, Zeners & LEDs

All three use the SPICE `D` Shockley diode model with depletion and diffusion charge:

| Parameter | Meaning | Notes & Ideal Mode Behavior |
| :--- | :--- | :--- |
| `IS`, `N`, `RS` | Saturation current, emission coefficient, series resistance | Ideal mode keeps `IS`, sets `N = 0.05` (~20–45 mV knee) and `RS = 0` |
| `BV`, `IBV` | Reverse breakdown voltage and test current | Zeners regulate at `BV` (kept in Ideal); diodes/LEDs raise `BV = 1 MV` in Ideal and warn on breakdown in Real |
| `CJO`, `VJ`, `M` | Zero-bias junction capacitance, junction potential, grading coeff. ($0 < M \le 0.9$) | Ideal mode sets `CJO = 0` |
| `TT` | Transit time (reverse recovery charge $Q_{rr} \approx T_T I_F$) | Ideal mode sets `TT = 0` |
| `IF max`, `P max` | Datasheet average forward current and power ratings | Checked post-run on `Real` non-library parts (Zeners checked on power only) |

- **Omitted:** Optical emission (LEDs model forward $V_F$ only), forward recovery, package parasitics, self-heating, and the soft low-current knee of real Zeners.

## Bipolar Transistors (BJT)

NPN and PNP transistors use the SPICE Gummel-Poon `Q` model:

| Parameter | Meaning | Ideal Mode (`MakeIdealBJTParameters`) |
| :--- | :--- | :--- |
| `IS`, `BF`, `BR` | Saturation current, forward & reverse current gain | Kept (pure Ebers-Moll core) |
| `VAF`, `IKF` | Forward Early voltage, high-current roll-off knee (`0` = off) | Set to `0` |
| `ISE`, `NE` | Base-emitter leakage (lowers $\beta$ at low $I_C$, e.g. ~145 on `2N3904` near `1 mA` vs `BF = 416`) | `ISE` set to `0` |
| `RB`, `RC`, `RE` | Base, collector, and emitter ohmic resistances | Set to `0` |
| `CJE`, `CJC`, `TF` | BE/BC junction capacitances and forward transit time ($f_T$) | Set to `0` |
| `VCEO`, `IC max`, `P max` | Datasheet ratings (peak $V_{CE}$, peak $I_C$, average power) | Suppressed in Ideal mode |

- **Omitted:** Reverse Early/knee (`VAR`, `IKR`), BC leakage (`ISC`), excess phase, substrate capacitance (`CJS`), quasi-saturation, and self-heating.

## MOSFETs & Power VDMOS

Discrete N- and P-channel MOSFETs tie body to source (no body effect) and pair a Level-1 Shichman-Hodges channel with a body diode ([`mosfet_device.md`](../nodalys/mosfet_device.md)):

| Group | Parameters | Notes |
| :--- | :--- | :--- |
| **Level-1 Channel** | `VTO`, `KP`, `LAMBDA`, `RD`, `RS`, `CGSO`, `CGDO`, `W`, `L` | Square law $`I_D = \frac{1}{2} K_P \frac{W}{L}(V_{GS}-V_{TO})^2 (1 + \lambda V_{DS})`$ in saturation |
| **Body Diode** | `IS`, `N`, `RB`, `CJO`/`CBD`, `VJ`/`PB`, `M`/`MJ`, `TT` | Full Shockley diode (`10 fA`, `N=1`, `VJ=0.8 V`, `M=0.5` defaults), reverse recovery $T_T I_F$, temperature law (`EG=1.11 eV`, `XTI=3`), noiseless |
| **Power VDMOS** | `RG`, `CGS`, `CGDMIN`, `CGDMAX`, `A` | **Nodalys-only** native VDMOS (`IsVdmos`): internal `RG`, linear `CGS`, and arctan Miller $`C_{GD}(V_{GD}) = C_{\text{min}} + (C_{\text{max}}-C_{\text{min}})\!\left(1 + \frac{2}{\pi}\arctan(A V_{GD})\right)`$ for $V_{GD} \le 0$ |

- **ngspice Caveat:** `ngspice` Level-1 omits `N`, `RB`, `TT`, and all VDMOS parameters (`RG`, `CGS`, `CGDMIN`, `CGDMAX`, `A`); when set, `ngspice` approximates the device as Level-1 (`CGSO`/`CGDO` mapped from `CGS`/`CGDMIN`) and emits a warning.
- **Ideal Mode:** Keeps `VTO`, `KP`, `W`, `L`, and body `IS`, `VJ`, `M`; zeroes `LAMBDA`, `RD`, `RS`, `CGSO`, `CGDO`, sets `IsVdmos = false` (`RG`/`CGS`/`CGD* = 0`), sets body `N = 1`, and zeroes `RB`, `CJO`, `TT`.
- **Omitted:** Subthreshold conduction, velocity saturation, short-channel effects, body-diode breakdown (`BV`), and self-heating. Ratings (`VDS`, `VGS`, `ID` peak, `P max` average) apply to `Real` non-library parts.

## JFETs (NJF / PJF)

Discrete N-channel (`NJF`) and P-channel (`PJF`) junction FETs use the SPICE Shichman-Hodges `J` model on both **Nodalys** (`JfetDevice`) and **ngspice**:

| Parameter | Meaning | Ideal Mode (`MakeIdealJFETParameters`) |
| :--- | :--- | :--- |
| `VTO`, `BETA` | Pinch-off threshold (negative for both `NJF` and `PJF`) and transconductance $\beta$ | Kept |
| `IS`, `PB` | Gate PN junction saturation current and built-in potential | Kept |
| `LAMBDA` | Channel-length modulation $\lambda$ (`1/V`) | Set to `0` |
| `RD`, `RS` | Ohmic drain and source series resistances | Set to `0` |
| `CGS`, `CGD` | Zero-bias gate-source and gate-drain depletion capacitances | Set to `0` |
| `VDS max`, `VGS max`, `ID max`, `P max` | Datasheet ratings (peak $`\lvert V_{DS}\rvert`$, $`\lvert V_{GS}\rvert`$, $`\lvert V_{GD}\rvert`$, $`\lvert I_D\rvert`$, average power) | Suppressed in Ideal mode |

- **Sign Convention & Saturation:** For `NJF`, $`v_{gs,\text{eff}} = V_{GS}`$ and $`v_{ds,\text{eff}} = V_{DS}`$; for `PJF`, $`v_{gs,\text{eff}} = V_{SG}`$ and $`v_{ds,\text{eff}} = V_{SD}`$. Saturation current is $`I_D = \beta (v_{gs,\text{eff}} - V_{TO})^2 (1 + \lambda v_{ds,\text{eff}})`$. Both engines probe `J1.D`, `J1.G`, and `J1.S`.
- **Omitted:** Gate-junction forward/reverse breakdown, subthreshold leakage, temperature coefficients (`BETATCE`, `VTOTC`), flicker noise coefficients (`KF`, `AF`), and self-heating. Compatible with OP, DC, AC, Transient, Noise, and Nodalys Harmonic Balance.

### Phase 90 JFET Matching and Bias Calibration

Open **File > Examples > Audio > Guitar phaser pedal (MXR Phase 90)** (`guitar_phaser_pedal.imcsim`) on Nodalys.
Start with the four stock `2N5952` JFETs. The goal is to keep two distinct notches moving through the useful
frequency range. A single very deep notch at one setting tells you little about the rest of the sweep.

#### Calibrate the shipped example

1. Set `SW1` to **Throw A** (Phase 90, four stages), close `SW2` (Block) and center `RV1` (Speed) and
   `RV2` (Bias Trim). To reveal the hidden trim, open [Easy Control](../guide/editor.md#easy-control),
   choose **Customize** and enable **Show hidden**. Throw B selects Phase 45, which has only one notch.
2. Run the saved **AC sweep** from 20 Hz to 20 kHz at 200 points per decade. The input AC magnitude is 1 V.
   On the Bode magnitude plot for `V(OUT)`, use [Pin ref](../guide/rf_and_plots.md#probing--measurements)
   to retain the matched response. Open `SW2` for Script mode to disable feedback.
   Rerun the sweep to see the deeper notches. Compare curves with the same switch settings.
3. To try a mismatched quad, select `J1` through `J4` in turn. Keep **Fidelity** at **Real**, choose
   **Model > Custom** and enter one row from the table below in stage order. Use volts for `VTO` and
   A/V² for `BETA` (enter `0.992m` for 0.992 mA/V²). Keep the other catalog parameters unchanged.
   Restore the `2N5952` preset on each part to return to the baseline.
4. [Step the wiper](../guide/analyses.md#stepping-parameters--ac-heat-map) of `RV2` in **AC sweep**.
   Try `0.40, 0.45, 0.48, 0.50, 0.52, 0.55, 0.65`. Inspect each **Shown step** or use the gain heat map.
   For manual adjustment, hold **Shift** while dragging the trim and rerun the sweep. Increasing the wiper
   lowers `LFO_GATE` and generally lowers both notch frequencies.
5. Place cursors A and B at the two minima. Record each frequency and magnitude in dB over the full sweep.
   To reproduce the example tests, evaluate prominence in the 50 Hz–15 kHz window. Find the highest level on
   each side of a minimum, take the lower of those two peaks and subtract the minimum, all in dB.
   Record a missing or out-of-window notch separately. Keep the frequency grid fixed for comparisons
   because a narrow minimum can fall between samples.
6. Return to a single run with the chosen trim. AC analysis freezes the bias at the operating point.
   To check movement, run a 1.6 s transient and inspect the saved `V(LFO_GATE)` and `V(OUT)` traces.
   At centered controls the gate bus spans about 2.08–2.74 V at 3.96 Hz. The default 0.2 s shows less
   than one cycle. Probe the gate and source of each JFET to check its actual gate-to-source excursion.

#### Check the two notches

These readings use the shipped circuit. Each cell gives frequency in Hz and prominence in dB.

| Quad | Mode | RV2 | Lower notch | Upper notch |
| :--- | :--- | ---: | ---: | ---: |
| Stock | Block | 0.50 | 360 / 11.43 | 2218 / 11.70 |
| Stock | Script | 0.50 | 386 / 44.00 | 2244 / 52.72 |
| Moderate_150mV | Block | 0.50 | 168 / 10.44 | 2000 / 11.77 |
| Moderate_150mV | Block | 0.48 | 433 / 11.50 | 3098 / 10.93 |
| Moderate_150mV | Script | 0.50 | 205 / 48.83 | 2023 / 54.83 |
| Moderate_150mV | Script | 0.48 | 458 / 44.55 | 3134 / 62.03 |

In Block mode the stock quad clears the example test's 8 dB threshold at 0.45, 0.48, 0.50 and 0.52.
At 0.40 the upper notch reaches only 5.94 dB prominence. At 0.55 only one minimum remains in the test window.
For the moderate quad, moving the trim from 0.50 to 0.48 sends the upper notch past 3 kHz while the lower
one moves past 400 Hz. The common gate control cannot adjust the two frequencies independently.

#### Why matching matters

At DC measure $`V_{GS}=V_G-V_S`$ on each device. The TL072 offsets place the sources around 4.506–4.523 V
even though `VREF` is 4.500 V. With the trim centered, `LFO_GATE` is about 2.338 V and `J1` has
$`V_{GS}=-2.168\text{ V}`$. Near zero drain-to-source voltage, the model's conducting channel has resistance

```math
r_{ds} \approx \frac{1}{2\beta (V_{GS}-V_{TO})}, \qquad V_{GS}>V_{TO}.
```

A device with a less negative threshold reaches cutoff earlier as the gate falls. Its 24 kΩ shunt and
47 nF capacitor then set a corner near 141 Hz. Raising the gate moves all four stages, including those still
conducting. Differences in `BETA` change the slope of conductance versus bias. `RD` and `RS` add series
resistance, while `LAMBDA` has little effect near zero drain-to-source voltage. The gate capacitances are
small compared with 47 nF. Check for forward gate conduction if the signal drives the gate above the source.

#### Reproduce the synthetic study

Run `out/debug/bin/imcsim-tests "[jfet][phase90][.study]"` from the repository root in a Debug build.
The fixture uses ideal op-amps, 47 nF stages, equal dry and wet mixing, direct gate bias, no feedback
and no 24 kΩ shunts. The following arrays are ordered from `J1` to `J4`.

| Quad | `VTO` per stage (V) | `BETA` per stage (mA/V²) |
| :--- | :--- | :--- |
| `Matched_nom` | `-2.30, -2.30, -2.30, -2.30` | `0.945, 0.945, 0.945, 0.945` |
| `Tight_25mV` | `-2.275, -2.290, -2.310, -2.325` | `0.992, 0.964, 0.926, 0.898` |
| `Moderate_150mV` | `-2.15, -2.25, -2.35, -2.45` | `1.087, 0.992, 0.898, 0.803` |
| `Unmatched_ds` | `-1.80, -2.10, -2.50, -2.90` | `1.543, 1.134, 0.800, 0.595` |

The study sweeps 20 Hz–20 kHz at 25 points per decade. Here depth is the attenuation below 0 dB
at a sampled minimum. The best bias maximizes the shallower of the two depths. For the trim scan from
−2.20 to −1.40 V, the study counts settings where both depths reach 15 dB and reports the count minus
one times the 0.05 V increment. This statistic does not establish a continuous usable interval.

| Quad | Best $`V_{GS}`$ (V) | $`f_1`$ (Hz) | Depth 1 (dB) | $`f_2`$ (Hz) | Depth 2 (dB) | Usable Span (V) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Matched_nom` | `-2.05` | `662.3` | `50.61` | `3810.9` | `51.61` | `0.80` |
| `Tight_25mV` | `-1.90` | `1049.6` | `45.31` | `6039.9` | `48.24` | `0.80` |
| `Moderate_150mV` | `-1.65` | `1663.5` | `42.85` | `9572.6` | `54.24` | `0.70` |
| `Unmatched_ds` | `-2.00` | `26.4` | `57.99` | `3810.9` | `39.90` | `0.65` |

Nine static bias points model an LFO excursion of −1.90 ± 0.15 V. The ratio compares the highest
and lowest sampled frequencies of the first notch.

| Quad | $`f_{1,\min}`$ (Hz) | $`f_{1,\max}`$ (Hz) | $`f_1`$ Ratio | $`f_{2,\min}`$ (Hz) | $`f_{2,\max}`$ (Hz) | Min Depth (dB) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Matched_nom` | `662.3` | `1383.7` | `2.09` | `3810.9` | `7962.1` | `23.84` |
| `Tight_25mV` | `662.3` | `1383.7` | `2.09` | `3810.9` | `7962.1` | `23.59` |
| `Moderate_150mV` | `550.8` | `1383.7` | `2.51` | `3475.6` | `7962.1` | `23.99` |
| `Unmatched_ds` | `26.4` | `726.2` | `27.54` | `3169.8` | `6622.6` | `25.48` |

The tight quad tracks the matched lower notch over this grid. The wider sets change its sweep ratio.
In `Tight_25mV`, each threshold lies within **±25 mV** of −2.30 V, a **50 mV** difference between extremes.
That tolerance and the **−1.90 V** center describe this fixture only. For physical parts, compare measured
`VGS(off)`, `IDSS` and channel resistance near the intended bias. Verify the sweep in the actual circuit
because JFET characteristics, capacitor tolerances, temperature and amplifier offsets vary.

## IGBTs

**Nodalys-only** datasheet macromodel (`ngspice` refuses the part; netlist exports an `imcsim_igbt` subcircuit for inspection) ([`igbt_device.md`](../nodalys/igbt_device.md)):

| Parameter | Meaning | Model Behavior |
| :--- | :--- | :--- |
| `VGE(th)`, `gfs`, `gfs at IC` | Gate threshold and transconductance | Channel $I_{ch} = \frac{K}{2} v_{ov}^2$ ($`K = g_{fs}^2 / (2 I_{gfs})`$) smoothly blended ($m=4$) with on-state line |
| `V0`, `RCE` | On-state line $`V_{CE(\text{sat})} = V_0 + R_{CE} I_C`$ | Governs saturation when gate is driven hard on |
| `Cies`, `Coes`, `Cres` | Constant input, output, and reverse transfer capacitances | Produces the Miller plateau during switching |
| `Tail share`, `tail tau` | Turn-off tail amplitude fraction and decay time constant | Exponential decay carrying charge $\alpha I \tau$ in transient only |
| `Diode VF` | Co-packaged freewheeling diode drop (`0` = disabled) | Emitter-to-collector diode included in peak `IC` rating |

- **Limits & Ratings:** Checks peak `VCE`, `VGE`, `IC`, and average `P max`. Omits voltage-dependent capacitances, voltage/temperature-dependent tail, avalanche, latch-up, short-circuit withstand, reverse breakdown, and self-heating. Compatible with all analyses (including `.hb` and `.pz`).

## Thyristors (SCR), TRIACs, GTOs & DIACs

Latching switches modeled natively in **Nodalys** (`ThyristorDevice`, [`thyristor_device.md`](../nodalys/thyristor_device.md)) using Gear integration; `ngspice` simulates only the `SCR` via the two-transistor `imcsim_scr` subcircuit (no `VBO`, `dv/dt`, `tq`, or `IH` tempco) and refuses `TRIAC`, `GTO`, and `DIAC`.

| Part | Pins | Conduction | Triggering | Release | Engine Support |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **SCR** | `A`, `K`, `G` | Unidirectional (`V0 + RT*IT`) | Gate $I_G \ge I_{GT}$ (`VGT`, `RG`), `VBO`, `dv/dt` | $I_A < I_H$ (scaled by `IH tempco`), recovery `tq` | `Nodalys` (all); `ngspice` (`imcsim_scr` subset) |
| **TRIAC** | `MT2`, `MT1`, `G` | Bidirectional (`±V0` deadband) | 4-quadrant gate (`IGT`), `±VBO`, `|dv/dt|` | $`\lvert I\rvert < I_H`$, bidirectional `tq` | `Nodalys` only |
| **GTO** | `A`, `K`, `G` | Unidirectional | Gate $I_G \ge I_{GT}$, `VBO`, `dv/dt` | $I_A < I_H$ or negative gate $-I_G \ge I_{GQ}$ | `Nodalys` only |
| **DIAC** | `MT2`, `MT1` | Bidirectional snapback | Symmetric breakover `|V| >= VBO` (`32 V`, `V0 = 27 V`) | $`\lvert I\rvert < I_H`$ (`1 mA`) | `Nodalys` only |

- **Shared Rules & Limits:** Every run starts blocking; `.hb` and `.pz` refuse thyristors; latching current $I_L$ is merged into $I_H$; GTO turn-off is instantaneous (no storage time or tail); no reverse recovery or self-heating. Ratings check peak `VDRM`/`VRRM`, `IT(AV)` (or `IT(RMS)` on TRIAC), peak `ITSM`, and `10 ms` $I^2 t$.

## Op-Amps

Five-terminal amplifiers (`OUT`, `+`, `-`, `V+`, `V-`):

- **Ideal Op-Amp:** Single-pole transconductance stage (`100 dB` DC gain, configurable `GBW` defaulting to `1 MHz`, zero input bias, zero `Rout`, noiseless `noisy=0`, `±10 mV` supply-clamp diodes). Omits slew rate, offset, current limit, and supply-rail load return.
- **Boyle Macromodel:** Four-stage topology (NPN, PNP, or P-JFET differential input pair; `30 pF` Miller gain stage + CMRR; LTC AN48 buffered voltage/current limiters; `Iq` supply source) derived from datasheet specs:

| Datasheet Spec | Macromodel Mapping (AN48) |
| :--- | :--- |
| `SR`, `GBW` | Tail current $I_{EE} = \text{SR} \cdot C_2$; load resistors $`R_C = 1 / (2\pi \cdot \text{GBW} \cdot C_2)`$ |
| `IB`, `PM` | Input $`\beta = I_{EE} / (2 I_B)`$ (or JFET $I_S = I_B / 2$); excess-phase $`C_1 = \frac{C_2}{2}\tan(90^\circ - \text{PM})`$ |
| `Avol`, `CMRR` | Second-stage gain $`G_B = A_{\text{vol}} / (G_A R_2 R_{O2})`$; $G_{\text{CM}} = G_A / \text{CMRR}$ |
| `Rout`, `Isc`, Headrooms, `Iq`, `Vos` | `RO2`, current-limiter threshold, `V+`/`V-` swing limits, quiescent supply current, positive `Vos` source |

- **Boyle Limitations:** Actual `GBW` measures ~10% low due to the second phase-margin pole; `LM358` and `LM324` omit crossover distortion and sink to ~50 mV above `V-` into `10 kOhm`; omits `Ios`, temperature drift, input common-mode range limits, PSRR, >2 poles, supply-pin load return, and datasheet noise densities (noise comes from internal resistors/input transistors).

## Analog Voltage Comparators (`COMPARATOR`)

**Nodalys-only** five-terminal analog voltage comparator (`IN+`, `IN-`, `VDD`, `VEE`, `OUT`); `ngspice` refuses the part and netlist export writes a descriptive `imcsim_comparator` subcircuit.

| Parameter | Meaning | Notes |
| :--- | :--- | :--- |
| `OutputStage` | `OPEN_COLLECTOR` or `PUSH_PULL` | Toggled independently of the selected preset |
| `OpenLoopGain` | Small-signal differential gain at threshold (`V/V`) | Sets the smooth `tanh` transition width |
| `InputResistance` | Differential resistance between `IN+` and `IN-` | Unconditional DC path |
| `SinkResistance`, `MaxSinkCurrent` | On-state drive resistance and smooth current limit | Applied to sink (and source in push-pull) |
| `PullUpLeakageResistance` | Off-state leakage from `OUT` to `VEE` | Keeps open-collector `OUT` non-singular |
| `NegativeHeadroom`, `PositiveHeadroom` | Saturation drop above `VEE` / below `VDD` | Softplus-gated to prevent reverse conduction |
| `HysteresisVoltage` | Built-in input hysteresis band width (`V`) | Regenerative internal state node; disables `.hb` when nonzero |
| `PropagationDelaySeconds` | First-order RC switching delay (`s`) | Breaks algebraic loops in relaxation oscillators |
| `SupplyCurrent` | Quiescent supply current from `VDD` to `VEE` | Smoothly gated off when `VDD <= VEE` |

## Ready Models & Datasheets

| Category | Built-In Models | Datasheet / Reference Basis |
| :--- | :--- | :--- |
| **Diodes / Zeners / LEDs** | `1N4148`, `1N4007`, `1N5819`, `1N5817`, `1N34A`, `BAT41`; `3V3`, `5V1`, `12V`, `18V` (`1N4746A`); `Red`, `Green`, `Blue` LED | onsemi `1N914/D`, `1N5817/D`, `1N4746A/D`; Diodes Inc `DS28002`; Central/NTE `1N34A`; ST `BAT41` `DS0845`; Vishay `BZX55`; Kingbright `WP7113*` |
| **BJTs** | `2N3904`, `2N2222A`, `BC547B`, `2N5088`, `2N5089`, `BC549C`, `2SC732`, `2SC945`, `2SC2240`, `2SC1815` (NPN); `2N3906`, `2N2907A`, `BC557B`, `2N5087`, `2SA733`, `2SA1015` (PNP) | onsemi `2N3904/D`, `P2N2222A/D`, `BC546/D`, `2N5088/2N5089/D`, `2N3906/D`, `P2N2907A/D`, `BC556B/D`, `2N5086/2N5087/D`; classic audio & vintage Japanese pedal BJTs |
| **MOSFETs (Level 1)** | `2N7000`, `BS170`, `IRF540N` (NMOS); `BS250`, `IRF9540N` (PMOS) | onsemi `2N7000TA/D`, `BS170/D`; Fairchild `IRF540N`; Philips `BS250`; IR `PD-91437B` |
| **Power VDMOS (Nodalys)** | `2N7002`, `BSS138`, `AO3400`, `IRLZ44N` (NMOS); `BSS84`, `AO3401`, `IRF9Z34N` (PMOS) | Representative logic-level & power VDMOS parameters (`RG`, `CGS`, `CGDMIN`/`CGDMAX`, `A`) |
| **JFETs (NJF / PJF)** | `J201`, `2N5457`, `2N5458`, `BF245B`, `2SK30A`, `2N5952` (NJF); `J175`, `2N5460` (PJF) | Representative SPICE Shichman-Hodges models with $`I_{DSS} = \beta V_{TO}^2`$; onsemi `2N5951/2N5952/D` |
| **IGBTs (Nodalys)** | `600V 30A`, `1200V 40A` | Typical trench IGBT classes with co-packaged freewheeling diode |
| **Op-Amps (Boyle)** | `uA741`, `LM358`, `LM324`, `TL072`, `TL062`, `NE5532`, `OP07`, `JRC4558`, `Custom` | Classic 741 + TI `SLOS094H` (`Vos`), `SLOS068AB`, `LM324`, `SLOS080W`, `SLOS075K`, `SLOS099H` |
| **Comparators (Nodalys)** | `LM311`, `LM393`, `TLV3501`, `Custom` | TI `LM311`, `LM393`, and `TLV3501` datasheets (`OpenLoopGain`, `Rsink`, `MaxSinkCurrent`, `HysteresisVoltage`, `PropagationDelaySeconds`) |
| **Fuses** | `100 mA`, `500 mA`, `1 A`, `5 A` Fast; `1 A` Slow-Blow | Littelfuse `217` Series (fast) and `218` Series (slow-blow) |

## References

- **ngspice Manual:** [ngspice.sourceforge.io/docs.html](https://ngspice.sourceforge.io/docs.html) — SPICE element and model equations.
- **MNA & Circuit Simulation:** J. Vlach & K. Singhal, *Computer Methods for Circuit Analysis and Design*; L. O. Chua & P.-M. Lin, *Computer-Aided Analysis of Electronic Circuits*; L. W. Nagel, *SPICE2* (UC Berkeley ERL-M520, 1975); K. S. Kundert, *The Designer's Guide to SPICE and Spectre*.
- **Op-Amp Macromodels:** G. Boyle et al., *IEEE JSSC* SC-9(6), 1974; W. Jung, *Linear Technology AN48*, 1991; B. Baker, *Burr-Brown AB-046 / TI SBOA027*, 1993.
