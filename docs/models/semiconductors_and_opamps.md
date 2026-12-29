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
