# LM13700 Linearizing Diodes: Bias Current Feasibility Study

[OTA Model](ota.md) | [Documentation Hub](../README.md)

This standalone engineering note evaluates replacing or complementing the compact factor-of-three linearizing-diode approximation in `Nodalys::OtaDevice` with an explicit bias-current model calibrated to the TI `LM13700` datasheet (`SNOSBW2`). No production code was modified for this study; **architectural agreement is required before changing the public `OTA` model or its terminal count**.

## Context & Existing Model

- **Compact approximation:** In `nodalys/src/devices/audio/ota_device.cpp`, setting `LinearizingDiodes = true` divides `TransconductancePerAmp` (`19.2 1/V`) by `3.0`:

```math
I_{\text{gm}} = I_{\text{abc,act}}\,\tanh\!\left(\frac{19.2}{3}\,v_d\right)
```

- **Disabled case & `CA3080` preservation:** With `LinearizingDiodes = false`, both `LM13700` and `CA3080` keep exact `19.2 1/V` differential transconductance ($`I_{\text{gm}} = I_{\text{abc,act}}\tanh(19.2\,v_d)`$). Any future diode-bias extension must preserve this disabled path and leave `CA3080` / `CA3094` unchanged.
- **Thermal-voltage note:** `ota_device.cpp` uses `V_T = 25.85 mV` for the `I_ABC` softplus knee. Its ideal pair slope $`1 / (2 V_T) = 19.34\text{ V}^{-1}`$ differs from the typical datasheet value `19.2 1/V` by `0.7%`.
- **Dyna Comp Modern:** Both the bundled example `app-gui/examples/guitar_ota_compressor_pedal.imcsim` (`LM13700`, omitting `linearizing_diodes`) and the synthetic compressor fixture `tests/dyna_comp_fixture.h` (`CA3080`, `LinearizingDiodes = false`) disable linearization.

## TI `LM13700` (`SNOSBW2`) Translinear Diode Equations

Two matched diodes share a common anode on the diode bias pin (`D`), with cathodes tied to `IN+` and `IN-`. Using the per-diode quiescent current $`I_D`$ (so the common-anode bias pin sinks/sources $`I_{D,\text{pin}} = 2 I_D`$, matching the `SNOSBW2` absolute maximum rating $`I_{D,\text{pin}} \le 2\text{ mA}`$ at $`I_D \le 1\text{ mA}`$):

- **Small-signal bridge resistance:** Each diode presents $`V_T / I_D`$, giving a differential input resistance in parallel with internal $`R_{\text{in}} = 100\text{ k}\Omega`$:

```math
r_d = \frac{2 V_T}{I_D}, \qquad R_{\text{in,eff}} = r_d \parallel R_{\text{in}}
```

- **Translinear current transfer:** With differential input current $`I_{\text{in}}`$ ($`\lvert I_{\text{in}}\rvert < I_D`$), the common-anode bridge establishes:

```math
v_d = V_T \ln\!\left(\frac{I_D + I_{\text{in}}}{I_D - I_{\text{in}}}\right) \implies I_{\text{out}} = I_{\text{ABC}}\tanh\!\left(\frac{v_d}{2 V_T}\right) = I_{\text{ABC}}\,\frac{I_{\text{in}}}{I_D}
```

- **Finite series drive ($`R_s`$):** Converting an input voltage $`V_{\text{in}}`$ through series resistance $`R_s`$ (with $`R_{\text{in}}`$ in parallel) yields a globally smooth, strictly monotone equation in $`v_d`$ with no `log(0)` domain boundary:

```math
I_D R_s \tanh\!\left(\frac{v_d}{2 V_T}\right) + v_d\!\left(1 + \frac{R_s}{R_{\text{in}}}\right) - V_{\text{in}} = 0
```

- **Small-signal transconductance:**

```math
g_{m,\text{eff}} = \frac{I_{\text{ABC}}}{I_D}\,\frac{1}{R_s + r_d\!\left(1 + R_s / R_{\text{in}}\right)}
```

- **Two limiting regimes:**
  - *Current-driven ($`R_s \gg r_d`$, $`R_s \ll R_{\text{in}}`$):* $`I_{\text{in}} \approx V_{\text{in}} / R_s`$ and $`g_{m,\text{eff}} \approx I_{\text{ABC}} / (I_D R_s)`$. Linear range scales with $`I_D R_s`$, not a fixed `3x` factor.
  - *Stiff voltage drive ($`R_s \ll r_d`$):* $`v_d \approx V_{\text{in}}`$ and the bridge provides **zero** linearization, collapsing back to raw $`I_{\text{ABC}}\tanh(v_d / (2 V_T))`$.

- **Seven-terminal KCL:** With common-anode current $`I_{D,\text{pin}} = 2 I_D`$ entering pin `D`, the diode branch currents split as $`I_{D1} = I_D - I_{\text{in}}`$ and $`I_{D2} = I_D + I_{\text{in}}`$ into `IN+` and `IN-` (where external bias resistors or sources return $`2 I_D`$ to `VEE`). Including $`v_d / R_{\text{in}}`$, the internal terminal currents satisfy:

```math
I_{\text{IN+}} = -I_D + I_{\text{in}} + \frac{v_d}{R_{\text{in}}}, \qquad I_{\text{IN-}} = -I_D - I_{\text{in}} - \frac{v_d}{R_{\text{in}}}, \qquad I_D^{\text{pin}} = 2 I_D
```

so $`I_{\text{IN+}} + I_{\text{IN-}} + I_D^{\text{pin}} = 0`$ and all seven terminals (`IN+`, `IN-`, `I_ABC`, `D`, `VDD`, `VEE`, `OUT`) sum identically to zero.

## Quantitative Comparison (`[ota][linearization]`)

All results below were measured by `nodalys/tests/devices/ota_linearizing_diode_study_tests.cpp` (`out/debug/bin/nodalys-tests "[ota]" -d yes`, `I_ABC = 100 uA`, $`R_{\text{in}} = 100\text{ k}\Omega`$, `V_T = 25.85 mV`). The `gm-matched` rows pick $`R_s = \frac{3}{19.2\,I_D} - r_d`$ to match the compact `/3` small-signal slope (`0.6400 mA/V`).

### Small-Signal Slope & Linear Input Range (`I_ABC = 100 uA`)

| Model / Case | $`I_D`$ ($`\mu\text{A}`$) | $`R_s`$ ($`\Omega`$) | $`g_m`$ (mA/V) | `1 dB` (mVpk) | `1%` THD (mVpk) |
| :--- | ---: | ---: | ---: | ---: | ---: |
| `CA3080/LM13700 raw` | `0` | `0` | `1.9200` | `31.90` | `18.32` |
| `LM13700 compact /3` | `0` | `0` | `0.6400` | `95.70` | `54.95` |
| `Bridge R_s=0 (stiff)` | `500` | `0` | `1.9342` | `31.66` | `18.18` |
| `Bridge gm-matched` | `100` | `1046` | `0.6378` | `140.02` | `88.03` |
| `Bridge gm-matched` | `500` | `209` | `0.6396` | `139.84` | `87.97` |
| `Bridge gm-matched` | `1000` | `105` | `0.6398` | `139.82` | `87.97` |
| `Bridge R_s=1k` | `100` | `1000` | `0.6570` | `134.87` | `84.50` |
| `Bridge R_s=1k` | `500` | `1000` | `0.1811` | `605.68` | `461.80` |
| `Bridge R_s=1k` | `1000` | `1000` | `0.0950` | `1178.24` | `993.98` |
| `Bridge R_s=10k` | `100` | `10000` | `0.0946` | `1182.32` | `986.41` |
| `Bridge R_s=10k` | `500` | `10000` | `0.0198` | `5673.90` | `5221.57` |
| `Bridge R_s=10k` | `1000` | `10000` | `0.0099` | `11283.99` | `10390.62` |

### THD% (`H3` dBc) vs Input Amplitude (`I_ABC = 100 uA`)

| Model / Case | `10 mVpk` | `30 mVpk` | `60 mVpk` | `100 mVpk` |
| :--- | ---: | ---: | ---: | ---: |
| `CA3080/LM13700 raw` | `0.304% (-50.3 dB)` | `2.555% (-31.9 dB)` | `8.382% (-21.6 dB)` | `16.577% (-15.8 dB)` |
| `LM13700 compact /3` | `0.034% (-69.3 dB)` | `0.304% (-50.3 dB)` | `1.185% (-38.5 dB)` | `3.100% (-30.2 dB)` |
| `Bridge R_s=0 (stiff) 500uA` | `0.309% (-50.2 dB)` | `2.590% (-31.7 dB)` | `8.477% (-21.5 dB)` | `16.714% (-15.8 dB)` |
| `Bridge gm-matched 100uA` | `0.011% (-78.9 dB)` | `0.103% (-59.7 dB)` | `0.432% (-47.3 dB)` | `1.342% (-37.4 dB)` |
| `Bridge gm-matched 500uA` | `0.011% (-78.9 dB)` | `0.103% (-59.7 dB)` | `0.433% (-47.3 dB)` | `1.344% (-37.4 dB)` |
| `Bridge gm-matched 1000uA` | `0.011% (-78.9 dB)` | `0.103% (-59.7 dB)` | `0.433% (-47.3 dB)` | `1.345% (-37.4 dB)` |
| `Bridge R_s=1k 100uA` | `0.012% (-78.2 dB)` | `0.113% (-59.0 dB)` | `0.473% (-46.5 dB)` | `1.474% (-36.6 dB)` |
| `Bridge R_s=1k 500uA` | `0.000% (-111.8 dB)` | `0.002% (-92.7 dB)` | `0.009% (-80.6 dB)` | `0.026% (-71.6 dB)` |
| `Bridge R_s=1k 1000uA` | `0.000% (-128.6 dB)` | `0.000% (-109.5 dB)` | `0.001% (-97.4 dB)` | `0.004% (-88.5 dB)` |
| `Bridge R_s=10k 100uA` | `0.000% (-127.9 dB)` | `0.000% (-108.8 dB)` | `0.001% (-96.8 dB)` | `0.004% (-87.9 dB)` |
| `Bridge R_s=10k 500uA` | `0.000% (-168.7 dB)` | `0.000% (-149.6 dB)` | `0.000% (-137.6 dB)` | `0.000% (-128.7 dB)` |
| `Bridge R_s=10k 1000uA` | `0.000% (-186.6 dB)` | `0.000% (-167.5 dB)` | `0.000% (-155.5 dB)` | `0.000% (-146.6 dB)` |

### Matrix Across $`I_{\text{ABC}}`$ and $`I_D`$ ($`R_s = 1\text{ k}\Omega`$, $`R_{\text{in}} = 100\text{ k}\Omega`$)

| $`I_{\text{ABC}}`$ ($`\mu\text{A}`$) | $`I_D`$ ($`\mu\text{A}`$) | $`r_d`$ ($`\Omega`$) | $`g_{m,\text{raw}}`$ (mA/V) | $`g_{m,/3}`$ (mA/V) | $`g_{m,\text{brdg}}`$ (mA/V) | `1%` THD (mVpk) |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `10` | `100` | `517.00` | `0.1920` | `0.0640` | `0.0657` | `84.50` |
| `10` | `500` | `103.40` | `0.1920` | `0.0640` | `0.0181` | `461.80` |
| `10` | `1000` | `51.70` | `0.1920` | `0.0640` | `0.0095` | `993.98` |
| `100` | `100` | `517.00` | `1.9200` | `0.6400` | `0.6570` | `84.50` |
| `100` | `500` | `103.40` | `1.9200` | `0.6400` | `0.1811` | `461.80` |
| `100` | `1000` | `51.70` | `1.9200` | `0.6400` | `0.0950` | `993.98` |
| `500` | `100` | `517.00` | `9.6000` | `3.2000` | `3.2848` | `84.50` |
| `500` | `500` | `103.40` | `9.6000` | `3.2000` | `0.9054` | `461.80` |
| `500` | `1000` | `51.70` | `9.6000` | `3.2000` | `0.4752` | `993.98` |

### Key Divergence Findings

1. **Stiff voltage drive (`R_s = 0`):** The compact `/3` model falsely claims `95.70 mVpk` `1 dB` compression and `-69.3 dB` `H3` at `10 mVpk`, while physical diodes under stiff voltage drive give `31.66 mVpk` and `-50.2 dB` — essentially identical to the unlinearized `CA3080`.
2. **Matched small-signal slope (`gm = 0.64 mA/V`):** Even at identical small-signal gain, the translinear bridge expands `1 dB` swing by `~46%` (`139.8` vs `95.7 mVpk`), expands `1%` THD swing by `~60%` (`88.0` vs `55.0 mVpk`), and reduces small-signal `H3` by `~9.6 dB` (`-78.9` vs `-69.3 dBc` at `10 mVpk`) because diode degeneration cancels the cubic `tanh` term by an extra factor of $`1 + R_s / r_d \approx 3`$.
3. **Current-driven regime ($`R_s = 1\text{ k}\Omega`$, `10 kOhm`):** Real `LM13700` designs adjust $`I_D`$ and $`R_s`$ independently to trade gain for volts of linear headroom (`994 mVpk` to `10.4 Vpk` at `1%` THD). A single fixed `/3` factor cannot represent that behavior.

## Terminal & Serialization Design Options

| Criterion | Option A: Optional `diode_bias_current` on 6-Terminal `OTA` | Option B: Dedicated 7-Terminal `LM13700` with Explicit `D` Pin |
| :--- | :--- | :--- |
| **Terminal count** | Stays 6 (`IN+`, `IN-`, `I_ABC`, `VDD`, `VEE`, `OUT`) | Changes to 7 (adds common-anode diode bias pin `D`) |
| **Physical accuracy** | Models `r_d = 2 V_T / I_D` and input diode compression between `IN+` and `IN-`, assuming an ideal internal `I_D` source | True current-driven diode network; users wire external bias resistor/source to `D` and return paths from `IN+`/`IN-` |
| **KCL accounting** | Cannot expose external `D` pin current; `2 I_D` must be folded internally into `VEE` (breaks external bias-divider loading) | Exact 7-terminal KCL (`I_INP + I_INN + I_D == 0` plus bias/supply/output terms summing to `0`) |
| **`.imcsim` compatibility** | Adds optional `"diode_bias_current"` field; missing field keeps legacy `"linearizing_diodes": true/false` behavior verbatim | Requires a new part type (e.g. `LM13700_7PIN`) or versioned schematic migration; existing 6-terminal files must stay loadable |
| **Scope & UI risk** | Small: `OtaParameters`, `OtaDevice`, `parameter_conversion_ota.cpp`, `file_model_fields.cpp`, and `part_editor_models.cpp` | Large: new schematic symbol, pin geometry, netlist/SPICE export placeholder, current probe labels, and GUI editor workflow |

## Recommended Migration Plan

Because the current compact `/3` model suffices for legacy schematics and the Dyna Comp Modern example disables linearization altogether, **defer breaking the existing 6-terminal `OTA` contract** until a schematic explicitly requires external `I_D` biasing.

When architectural agreement is reached to add bias-dependent linearization:

1. **Preserve legacy schematics first:** Keep the existing 6-terminal `OTA` part and treat `"linearizing_diodes": false` and `"linearizing_diodes": true` (without `diode_bias_current` or a 7-pin part) identically to today so saved `.imcsim` files render and simulate bit-for-bit unchanged.
2. **Choose the target model explicitly:**
   - Adopt **Option A** if the goal is a low-risk parameter upgrade that adds differential diode-bridge resistance `r_d = 2 V_T / I_D` and `R_s`-dependent compression to the existing 6-terminal `OTA` (when `"diode_bias_current" > 0`).
   - Adopt **Option B** as a **separate** 7-terminal component (leaving the 6-terminal `OTA` intact) if external diode-bias networks, supply-rail return currents, or dynamic `I_D` modulation must be simulated physically.
3. **Validation plan:**
   - Verify exact finite-difference DC and AC Jacobians across stiff voltage drive, matched `gm`, current-driven linearity, and $`I_D`$ clamping above the `2 mA` pin limit.
   - Verify exact KCL on every terminal (6 or 7) in Operating Point, AC Sweep, and Transient analyses.
   - Verify legacy `.imcsim` round-trip tests for `"linearizing_diodes": false`, `"linearizing_diodes": true`, and omitted field (`CA3080`, `CA3094`, and `LM13700`).
   - Cross-check harmonic distortion (`H3` / THD) and `1 dB` compression against the analytical tables in `ota_linearizing_diode_study_tests.cpp`.
