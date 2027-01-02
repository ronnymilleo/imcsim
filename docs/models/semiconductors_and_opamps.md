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

Four-stage JFET phasers such as the MXR Phase 90 use four N-channel JFETs (`2N5952`) as voltage-controlled resistors in cascaded all-pass filter stages. **imcsim** captures matched and mismatched quads directly with the built-in `2N5952` catalog model (`VTO = -2.3 V`, `BETA = 9.45e-4 A/V2`, `LAMBDA = 2.5e-3 1/V`, `RD = RS = 1 Ohm`, `IS = 3.357e-14 A`, `CGS = 4.6 pF`, `CGD = 4.0 pF`, `PB = 1.0 V`) and per-part **Custom** overrides—no separate JFET model is required and catalog defaults remain unchanged.

#### How Bias, LFO Swing, and Mismatch Shape the Notches

- **Triode-Region Channel Resistance:** In each all-pass stage, the JFET sits near $`V_{DS} \approx 0\text{ V}`$ DC (triode/ohmic region). Differentiating the Shichman-Hodges triode law $`I_D = \beta\,[2(V_{GS} - V_{TO})V_{DS} - V_{DS}^2](1 + \lambda V_{DS})`$ at $`V_{DS} = 0`$ gives the small-signal channel conductance $`g_{ds} = 2\beta(V_{GS} - V_{TO})`$ and controlled resistance:

```math
r_{ds}(V_{GS}) = \frac{1}{2\beta (V_{GS} - V_{TO})}, \qquad V_{GS} > V_{TO}
```

  Once $`V_{GS} \le V_{TO}`$, the model enters cutoff ($`r_{ds} \to \infty`$).
- **Two Comb Notches:** Each all-pass stage places a $`90^\circ`$ phase corner at $`f_p = 1 / (2\pi R_{\text{eff}} C)`$, where $`R_{\text{eff}} = r_{ds}`$ without a shunt resistor or $`R_{\text{eff}} = r_{ds} \parallel 24\text{ k}\Omega`$ in the shipped example (`C1`–`C4 = 47 nF`, clamping the cutoff corner near `141 Hz`). When all four stages match and sum 1:1 with the dry path without feedback, cancellations occur at total wet phase shifts of $`180^\circ`$ and $`540^\circ`$: $`f_1 = f_p \tan(\pi/8) \approx 0.414\,f_p`$ and $`f_2 = f_p \tan(3\pi/8) \approx 2.414\,f_p`$, with the characteristic ratio $`f_2 / f_1 = \tan(3\pi/8)/\tan(\pi/8) \approx 5.83`$.
- **Gate-Source Bias (`VGS`) vs. `VREF`:** Measure each JFET's resting bias as $`V_{GS} = V_G - V_S`$ from an **Operating point** run rather than assuming $`V_S = V_{\text{REF}}`$ exactly. In `guitar_phaser_pedal.imcsim`, `VREF` is `4.500 V`, while cascaded `TL072` input offsets place the four drain/source pairs at `4.506`, `4.512`, `4.518`, and `4.523 V` at DC; with `LFO_GATE = 2.338 V` at centered `RV2`, `J1` rests at $`V_{GS} = -2.168\text{ V}`$.
- **LFO Excursion and Frozen AC Operating Point:** An **AC sweep** linearizes around the DC operating point, so `LFO_GATE` is held fixed at its resting DC value. During a **Transient** run, the `TL062` triangle LFO (`U8`, `U9`) and `2N5088` emitter follower (`Q1`) sweep `LFO_GATE` continuously across that bias point (at centered `RV1` and `RV2` over `1.6 s` in the shipped example, `LFO_GATE` spans `2.077–2.742 V` at `3.96 Hz`, while instantaneous `J1` $`V_{GS}`$ spans `-2.478` to `-1.540 V` once audio signal swing is included). Setting bias too close to `VTO` pinches off stages on the negative LFO trough; setting it too close to `0 V` compresses resistance modulation at the positive peak and risks forward-biasing the gate PN junction ($`V_{GS} > 0`$).
- **Notch Loss and Why a Single Trim Cannot Recover Both:** All four gates share one `LFO_GATE` bus (through `R11`, `R15`, `R19`, `R23 = 10 kOhm`). When a quad spreads in `VTO`, lowering `LFO_GATE` pushes the least-negative-`VTO` stages into cutoff while the remaining stages still conduct. Those cut-off stages stop contributing variable phase shift (open circuit in the synthetic fixture, or pinned near the `141 Hz` passive shunt corner in the shipped example), reducing the active phase budget so one comb notch collapses, becomes shallow, or drops out of `20 Hz–20 kHz`. Adjusting `RV2` moves all four gates together: raising `LFO_GATE` to keep the lowest-$`\lvert V_{TO}\rvert`$ stage active increases overdrive on the deeper-`VTO` stages even faster, shifting both notches upward and distorting their spacing rather than independently restoring both nominal frequencies.
- **Effect of Other JFET Parameters:**
  - **`BETA`:** Scales channel conductance $`g_{ds} = 2\beta(V_{GS} - V_{TO})`$ multiplicatively at every bias point. Spread in `BETA` separates stage corner frequencies and softens notch depth across the whole sweep even when `VTO` values match; matching both `VTO` and $`I_{DSS} = \beta V_{TO}^2`$ aligns $`r_{ds}(V_{GS})`$ throughout the LFO cycle.
  - **`RD`, `RS`:** Add directly in series with the channel ($`r_{\text{eff}} = r_{ds} + R_D + R_S`$), setting a floor on minimum resistance at high overdrive. At the bundled `2N5952` values (`1 Ohm` each), `2 Ohm` is negligible beside kilohm-scale phaser stages.
  - **`LAMBDA`:** Enters through $`(1 + \lambda V_{DS})`$, so it has negligible effect on linearized AC notch locations at $`V_{DS} \approx 0`$ and adds only minor even-order asymmetry at large audio swings.
  - **`CGS`, `CGD`, `PB`:** Zero-bias gate capacitances (`4.6 pF` and `4.0 pF` on `2N5952`) are orders of magnitude below the `47 nF` phase capacitors (`C1`–`C4`) and do not shift audio notches; `PB` governs their voltage scaling and the gate junction's built-in potential.
  - **`IS`:** Negligible while reverse-biased ($`V_{GS} < 0`$), but sets forward gate-diode conduction and LFO/audio distortion if misbiased positive.

#### Calibration Procedure on the Shipped Phaser Example

Open **File > Examples > Audio > Guitar phaser pedal (MXR Phase 90)** (`app-gui/examples/guitar_phaser_pedal.imcsim`). Key references in this schematic:

- **Phase-shift JFETs:** `J1`, `J2`, `J3`, `J4` (`2N5952`, `NJF`) across stages `U3`–`U6` (`TL072`, `C1`–`C4 = 47 nF`, `24 kOhm` shunts `R10`, `R14`, `R18`, `R22`, and `10 kOhm` gate resistors `R11`, `R15`, `R19`, `R23`).
- **Controls ([Easy Control](../guide/editor.md#easy-control)):** `RV1` (**Speed**, `Controls`, `500 kOhm` reverse-log, default `50%`), `RV2` (**Bias Trim**, `Internal`, `250 kOhm` linear, default `50%`, hidden by default—enable **Customize > Show hidden** or select `RV2` on the schematic), `SW1` (**Phase 90 / 45**, `Switches`, `Throw A` = 4-stage `AP4_OUT` / two notches, `Throw B` = 2-stage `AP2_OUT` / one notch), and `SW2` (**Block / Script**, `Switches`, `Closed` = Block Logo with `C5`/`R7` feedback, `Open` = Script Logo pure all-pass). Increasing the `RV2` wiper toward `1.0` (`100%`) pulls `LFO_GATE` toward ground (more negative $`V_{GS}`$, lower notch frequencies); lowering `RV2` toward `0.0` raises `LFO_GATE` toward `VZENER` (`5.001 V`, higher notch frequencies).
- **Saved probes & AC sweep:** Voltage probes `V(IN)`, `V(VREF)`, `V(LFO_GATE)`, and `V(OUT)` are pre-placed; the saved **AC sweep** spans `20 Hz` to `20 kHz` at `200` points/decade (`Vin1` has `ac_magnitude = 1.0`).

Follow these steps to compare matched and mismatched quads and calibrate `RV2`:

1. **Capture a matched baseline:** Leave `J1`–`J4` on the default `2N5952` model, `SW1` on `Throw A` (Phase 90), and `RV2` at `50%` (`0.50`). Run **Operating point** to check `VREF` (`4.500 V`), `VZENER` (`5.001 V`), and `LFO_GATE` (`2.338 V`). Run **AC sweep** (`20 Hz–20 kHz`, `200` pts/dec), select `V(OUT)` on the Bode magnitude plot, and click **Pin ref** ([RF, Plots & Measurements](../guide/rf_and_plots.md#probing--measurements)) to keep the matched curve as a dashed `(ref)` overlay. Opening `SW2` (Script Logo) deepens the notches from ~`11–12 dB` prominence (Block) to ~`44–53 dB` (Script), making mismatch shifts easier to read; re-close `SW2` afterward to verify Block Logo response.
2. **Assign custom parameters to `J1`–`J4`:** Select each JFET (`J1`–`J4`) in turn, keep **Fidelity** on `Real`, switch **Model** from `2N5952` to `Custom` (pre-filled with the bundled `2N5952` values), and edit `VTO` (`V`) and `BETA` (`A/V2`, entering e.g. `0.992m` or `9.92e-4` for `0.992 mA/V²`) for each transistor—for example using a quad from the table below. Leave `LAMBDA`, `RD`, `RS`, `IS`, `CGS`, `CGD`, and `PB` at their `2N5952` values unless testing secondary parameters.
3. **Sweep `RV2` (Bias Trim):** Use either of two methods:
   - **Automated parameter step:** Under **Analysis Settings > AC sweep > Run mode > Step a parameter** ([Stepping Parameters & AC Heat Map](../guide/analyses.md#stepping-parameters--ac-heat-map)), pick potentiometer `RV2` wiper over a range (e.g., `0.40` to `0.65` in `0.02–0.05` steps) or a targeted list (`0.45, 0.48, 0.50, 0.52`). Step through **Shown step** or switch the AC plot to **Heat map** (`Gain (dB)`) to inspect both notch trajectories across trim positions.
   - **Interactive trim:** Open **Easy Control > Customize > Show hidden**, adjust **Bias Trim (`RV2`)** (hold `Shift` for fine drag), and re-run **AC sweep**.
4. **Measure both notches over `20 Hz–20 kHz`:** In the **AC sweep** Output tab, enable **Cursors** on `V(OUT)`, place cursor **A** on the lower minimum ($`f_1`$) and cursor **B** on the upper minimum ($`f_2`$), and record both frequencies and magnitudes. Compute notch depth relative to the adjacent passband or lobe level (prominence in dB; in Script mode and the synthetic fixture the passband is flat, whereas Block feedback adds resonant peaks beside the notches).
5. **Verify dynamic LFO sweep:** Once an `RV2` setting keeps both notches active with adequate depth, run a **Transient** simulation over multiple LFO cycles (longer than the default `0.2 s`, since one centered LFO period is ~`0.25 s` at `3.96 Hz`) and inspect `V(LFO_GATE)` and `V(OUT)` to confirm continuous modulation without sustained cutoff or forward gate clipping.

#### Representative Results: Synthetic Fixture vs. Shipped Example

The synthetic matching study in `tests/phase90_jfet_matching_study_tests.cpp` (run locally with `imcsim-tests "[jfet][phase90][.study]"`) isolates four ideal-op-amp all-pass stages (`R_in = R_fb = 10 kOhm`, `C_phase = 47 nF`, `V_DD = 9 V`, `V_ref = 4.5 V`, direct DC gate control `V_ctrl = 4.5 V + V_GS`, 50/50 passive `10 kOhm` dry/wet summing, no `24 kOhm` parallel shunt, and no feedback) on Nodalys across four `2N5952` custom-parameter quads:

| Quad | `VTO` per stage (V) | `BETA` per stage (mA/V²) |
| :--- | :--- | :--- |
| `Matched_nom` | `-2.30, -2.30, -2.30, -2.30` | `0.945, 0.945, 0.945, 0.945` |
| `Tight_25mV` | `-2.275, -2.290, -2.310, -2.325` | `0.992, 0.964, 0.926, 0.898` |
| `Moderate_150mV` | `-2.15, -2.25, -2.35, -2.45` | `1.087, 0.992, 0.898, 0.803` |
| `Unmatched_ds` | `-1.80, -2.10, -2.50, -2.90` | `1.543, 1.134, 0.800, 0.595` |

Sweeping $`V_{GS}`$ from `-2.20 V` to `-1.40 V` in `0.05 V` steps (`20 Hz–20 kHz`, `25` points/decade; usable trim span counts steps where both notches appear in band with at least `15 dB` depth) yields:

| Quad | Best $`V_{GS}`$ (V) | $`f_1`$ (Hz) | Depth 1 (dB) | $`f_2`$ (Hz) | Depth 2 (dB) | Usable Span (V) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Matched_nom` | `-2.05` | `662.3` | `50.61` | `3810.9` | `51.61` | `0.80` |
| `Tight_25mV` | `-1.90` | `1049.6` | `45.31` | `6039.9` | `48.24` | `0.80` |
| `Moderate_150mV` | `-1.65` | `1663.5` | `42.85` | `9572.6` | `54.24` | `0.70` |
| `Unmatched_ds` | `-2.00` | `26.4` | `57.99` | `3810.9` | `39.90` | `0.65` |

Tracking the same four quads across a synthetic 9-point LFO excursion of $`V_{GS} = -1.90 \pm 0.15\text{ V}`$ (plus a `5 ms` / `50 us` transient convergence check on `Matched_nom` at `-1.90 V`) yields:

| Quad | $`f_{1,\min}`$ (Hz) | $`f_{1,\max}`$ (Hz) | $`f_1`$ Ratio | $`f_{2,\min}`$ (Hz) | $`f_{2,\max}`$ (Hz) | Min Depth (dB) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Matched_nom` | `662.3` | `1383.7` | `2.09` | `3810.9` | `7962.1` | `23.84` |
| `Tight_25mV` | `662.3` | `1383.7` | `2.09` | `3810.9` | `7962.1` | `23.59` |
| `Moderate_150mV` | `550.8` | `1383.7` | `2.51` | `3475.6` | `7962.1` | `23.99` |
| `Unmatched_ds` | `26.4` | `726.2` | `27.54` | `3169.8` | `6622.6` | `25.48` |

In this synthetic bench, `Tight_25mV` retains the full `0.80 V` trim window and identical sweep ratio (`2.09`), `Moderate_150mV` narrows the usable window to `0.70 V` and stretches the lower notch sweep (`2.51`), and `Unmatched_ds` narrows the window to `0.65 V`, loses notch 2 at $`V_{GS} = -2.10\text{ V}`$ from early pinch-off, drags $`f_1`$ down to `26.4 Hz`, and explodes the lower sweep ratio to `27.54`.

> **Fixture-specific guidance:** The **`25 mV` `VTO` spread target** (`Tight_25mV`, `±25 mV` around `-2.30 V`) and **`-1.90 V` `VGS` center** apply specifically to the synthetic four-stage fixture above (ideal op-amps, no `24 kOhm` shunt, direct DC gate bias, and constant-$`I_{DSS}`$ synthetic `BETA` scaling). Do not apply `-1.90 V` directly as a fixed target in `guitar_phaser_pedal.imcsim` or in hardware.

On the shipped **`guitar_phaser_pedal.imcsim`** circuit (`20 Hz–20 kHz`, `200` points/decade on Nodalys), the `24 kOhm` shunts, `TL072` offsets, and feedback network shift the operating window:

- **Matched `2N5952` at default `RV2 = 0.50`** (`LFO_GATE = 2.338 V`, `J1` resting $`V_{GS} = -2.168\text{ V}`$): **Block 90** (`SW1` Throw A, `SW2` closed) places notches at `360 Hz` (`11.43 dB` prominence) and `2218 Hz` (`11.70 dB`); **Script 90** (`SW2` open) places them at `386 Hz` (`44.0 dB`) and `2244 Hz` (`52.7 dB`, ratio `5.82` vs. ideal `5.83`); **Phase 45** (`SW1` Throw B) yields a single notch at `935 Hz` (`11.89 dB`, Block) or `968 Hz` (`54.2 dB`, Script).
- **Tested usable `RV2` region (Block 90, two notches above `8 dB` prominence):** `RV2 = 0.45–0.52` (`LFO_GATE - VREF` from `-1.976 V` to `-2.238 V`). At `RV2 = 0.40` or `0.55`, only one notch satisfies that criterion; increasing `RV2` further drives the matched JFETs toward cutoff (in Script 90, `RV2 = 0.65` shifts the pair down near `58 / 340 Hz`).
- **`Moderate_150mV` in `J1`–`J4` order:** At centered `RV2 = 0.50`, Block 90 shifts to `168 / 2000 Hz` and Script 90 to `205 / 2023 Hz`. Re-trimming to `RV2 = 0.48` moves Block 90 to `433 / 3098 Hz` and Script 90 to `458 / 3134 Hz`—confirming that `RV2` shifts both notches together without independently restoring the matched pair.

#### Differences Between the Synthetic Fixture, Shipped Example, and Real Parts

| Aspect | Synthetic Study Fixture | Shipped Example (`guitar_phaser_pedal.imcsim`) | Real Hardware (`2N5952` Pedals) |
| :--- | :--- | :--- | :--- |
| **All-pass stages** | Ideal op-amps, `R_in = R_fb = 10 kOhm`, `47 nF`, no shunt, no feedback | `TL072` Boyle models (`Vos` shifts DC sources to `4.506–4.523 V`), `24 kOhm` parallel shunts (`~141 Hz` cutoff floor), switchable `C5`/`R7` feedback (`SW2`), Phase 90/45 (`SW1`) | Physical op-amp offsets, capacitor/resistor tolerances (`47 nF`, `24 kOhm`), and PCB parasitics |
| **Gate bias & LFO** | Direct DC voltage `V_ctrl = 4.5 V + V_GS`; LFO modeled as static sweep around `-1.90 ± 0.15 V` | `5V1` Zener (`VZENER = 5.001 V`), `RV2` (`250 kOhm`), `TL062` + `2N5088` LFO (`2.077–2.742 V` at `3.96 Hz` centered) | Zener and trimpot tolerances, temperature drift of bias rails, and LFO amplitude variation |
| **JFET physics & spread** | Shichman-Hodges hard pinch-off at `VTO`; synthetic constant-$`I_{DSS}`$ `BETA` scaling at fixed `27 °C` | Same Shichman-Hodges compact model with `2N5952` defaults or per-part `Custom` overrides | Wide datasheet window (`VTO = -1.3` to `-3.5 V`, `IDSS = 4` to `8 mA`), soft subthreshold tail near cutoff, and `VTO`/`BETA` thermal drift |
| **Calibration takeaway** | Benchmark reference: `<= 25 mV` `VTO` spread and `-1.90 V` center are fixture-specific | Calibrate `RV2` per quad using AC sweep + multi-cycle transient; `RV2 = 0.45–0.52` on matched defaults | Hand-match quads by measured `VGS(off)` and `IDSS` (or `rds(on)` at target `VGS`) and trim the physical bias pot in-circuit |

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
