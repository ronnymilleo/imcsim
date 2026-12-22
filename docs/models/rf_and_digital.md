# RF & Digital Models

[Back to Models Overview](overview.md) | [Documentation Hub](../README.md)

## Transmission Lines (`TL`)

Distributed two-port lines (`1+`/`1-` to `2+`/`2-`), simulated natively by **Nodalys** (`ngspice` refuses the part; see [`transmission_line.md`](../nodalys/transmission_line.md)). Currents report into positive pins (`TL1.P1`, `TL1.P2`).

| Parameter | Meaning & Default | Notes |
| :--- | :--- | :--- |
| `Z0`, `Delay` (`Td`) | Characteristic impedance (`50 Ohm`), one-way delay (`1 ns`) | $L_{\text{tot}} = Z_0 T_d$, $C_{\text{tot}} = T_d / Z_0$; UI shows quarter-wave $`1/(4 T_d)`$ |
| `DC R`, `Skin R`, `Ref freq` | Series loop resistance (`0`), skin resistance (`0`) at `f_ref` (`1 GHz`) | $`R(f) = R_{\text{DC}} + R_{\text{skin}}\sqrt{f / f_{\text{ref}}}`$ |
| `DC G`, `Loss tangent` | Shunt DC conductance (`0`), dielectric $\tan\delta$ (`0`) | $`G(f) = G_{\text{DC}} + 2\pi f C_{\text{tot}}\tan\delta`$ |

### Geometry Calculator & Analysis Support

- **From Geometry:** Closed-form synthesis for **Microstrip** (Hammerstad-Jensen $Z_0$/$`\varepsilon_{\text{eff}}`$, Wheeler thickness, Pozar $2R_s/W$, filling-factor scaled $\tan\delta$), **Centered Stripline** (Cohn/Pozar, $R_s/W$, $\varepsilon_{\text{eff}} = \varepsilon_r$), and **Coax** ($`\eta_0\ln(D/d)/(2\pi\sqrt{\varepsilon_r})`$, $`R_s(1/a + 1/b)/(2\pi)`$). Omits copper roughness, copper thinner than skin depth, and coupled differential lines.
- **SPICE `T` Netlist Syntax:** In SPICE-text blocks, accepts `Z0=`/`ZO=`, `TD=` or `F=` + `NL=`, plus `RDC=`, `RSKIN=`, `GDC=`, `TAND=`, and `FREF=`.

| Line Type | `.op` / `.dc` | `.ac` / `.sp` / `.noise` / `.sens ac` / `.hb` | `.tran` | `.pz` |
| :--- | :--- | :--- | :--- | :--- |
| **Lossless** (`R = G = 0`) | Pass-through ($V_1 = V_2$, $I_1 + I_2 = 0$) | Exact even/odd telegrapher stamp (singularity-free, 0 noise) | Exact Bergeron waves with chained `Td` corner breakpoints | Refused (infinite roots) |
| **Lossy / Dispersive** | `R_DC` & `G_DC` stamp | Exact $\sqrt{f}$ skin + $\omega C \tan\delta$ loss; Bosma passive thermal noise | **Refused** (requires convolution) | Refused (infinite roots) |

## Touchstone Blocks (`.s1p` / `.s2p`)

Measured linear one-port or two-port networks (`SNP`, **Nodalys-only**; [`s_parameter_block.md`](../nodalys/s_parameter_block.md)), embedded in the schematic upon import:

- **Touchstone v1 Format:** Reads `# <unit> S <MA|DB|RI> R <Z0>` (defaults `# GHz S MA R 50`), `!` comments, up to `100,000` strictly increasing frequencies (`S11 S21 S12 S22` for `.s2p`). Trailing noise columns are skipped; `Y`/`Z`/`H`/`G` parameters and Touchstone 2.0 (`[...]`) keywords are refused.
- **Interpolation & Edge Clamping:** Linearly interpolates each S-parameter in **magnitude and unwrapped phase** (preserving delay magnitude) and holds the first/last matrix outside the file span (keeps `.hb` harmonics working above the sweep, though out-of-band values are extrapolated constants).
- **Analysis & Noise Rules:**
  - **DC (`.op`, `.dc`, `.tf`, `.sens`):** Uses $`\operatorname{Re} S(f_1)`$ (exact DC when starting at `0 Hz`).
  - **Frequency (`.ac`, `.sp`, `.noise`, `.sens ac`, `.hb`):** Stamps $`(I - S)v - Z_0(I + S)i = 0`$ (regular even for ideal throughs, shorts, or opens) with passive Bosma noise $`k_B T(I - S S^H)`$ (zero if active).
  - **Refused:** `.tran` and `.pz` refuse Touchstone blocks before the run.

## RF IC Blocks (`RF`)

Three-terminal (`IN`, `OUT`, `REF`) behavioral RF stage driven by datasheet figures (**Nodalys-only**; [`rf_block.md`](../nodalys/rf_block.md)), with **LNA**, **Wideband Driver**, **Power Amplifier**, and **Mixer** presets:

| Parameter | Simulation Role |
| :--- | :--- |
| `Gain (dB)`, `Input Z`, `Output Z` | Matched port conductances ($S_{11} = S_{22} = S_{12} = 0$) and unilateral forward $g_m$ giving $S_{21} = +10^{G_{\text{dB}}/20}$ |
| `Noise figure (dB)` | Excess output current noise at $T_0 = 290\text{ K}$, matching `.noise` and two-port `.sp` noise ($F_{\min}$, $R_n$, $\Gamma_{\text{opt}}$) |
| `Input P1dB (dBm)`, `Input IIP3 (dBm)` | Optional; calibrate a smooth $C^\infty$ odd-symmetric compression curve (exact analytic derivatives for `.hb` and `.tran`) |
| `LO phase noise`, `LO offset`, `Supply current` | Carried as metadata into **Tools > Link Budget** (worst-case LO phase noise and summed DC supply current; no port stamp effect) |

## Transfer Function Blocks

**Nodalys-only** linear controlled blocks ([`transfer_function_sources.md`](../nodalys/transfer_function_sources.md)):

- **Continuous Laplace $`H(s)`$:** Proper rational transfer functions ($m \le n$) realized in controllable canonical MNA state-space; exact in `.op`, `.dc`, `.ac`, `.tf`, `.noise`, `.sp`, `.pz` (exact finite poles/zeros), `.hb`, and `.tran` (Trapezoidal and Gear-2). Improper functions ($m > n$) are refused.
- **Discrete Z-Domain $`H(z)`$:** Uniform sampling at $f_s = 1/T_s$ with zero-order hold (ZOH), evaluated in Direct Form II Transposed at exact sample-instant transient breakpoints with step-rejection rollback. Supports `.op`/`.dc` ($`H(1)`$), `.ac`/`.sp`/`.noise`/`.hb` ($z = e^{j\omega T_s}$), and `.tran`; **refused in `.pz`**.

## Logic Gates, Flip-Flops, Clocks & Logic I/O

- **Parts:** Combinational gates (`AND`, `OR`, `NOT`, `NAND`, `NOR`, `XOR` odd-parity, `XNOR` even-parity, `BUFFER`; `2`–`8` inputs for multi-input gates), `Tri-State Buffer` (**Nodalys-only**), and rising-edge Flip-Flops (`D`, `JK`, `T`, `SR` with active-high asynchronous `SET`/`RESET`, initializing at $Q = 0$).
- **Electrical Interface & Output Stages:**
  - **Inputs:** `1 GOhm` pull-down to ground (unconnected pins read `0`) and `30%` / `70%` switching thresholds of `LogicLevel` (`5 V` default; intermediate levels read `X`).
  - **Outputs:** Drive `0 V` or `LogicLevel` behind `50 Ohm` with `PropagationDelay` (`10 ns` default). Output mode supports **Push-Pull** or **Open-Drain** (`Nodalys` releases high to `1 GOhm` high-Z for wired-AND buses; `ngspice` only simulates push-pull via XSPICE `dac_bridge`).
- **Engines & Analyses:** `Nodalys` runs an event-driven mixed-signal engine (`DigitalEngineDevice`) with exact A2D threshold crossings and D2A Thevenin drivers; `ngspice` uses XSPICE `adc_bridge`/`dac_bridge` (requires `digital.cm`). Both engines refuse `.sens`, `.pz`, and `.sp` on digital parts; latches/loops with idle inputs fail DC OP and start from `0 V` in transient with a warning.
- **Clocks & Logic I/O:** `Clock` is an ideal `0 Ohm` `PULSE` source (`0.1%` period rise/fall edges, `0 V` during start delay, no AC excitation). `Logic Input` is a constant `DC` source (`0` or `LogicLevel`). `Logic Output` and `7-Segment Display` are passive readouts (`30%`/`70%` thresholds) adding no netlist element. Purely digital circuits need no `Ground` symbol because bridges/sources tie internally to node `0`.
- **Omitted:** No `VCC`/ground supply pins or supply-rail current draw, no asymmetric rise/fall propagation delays, and no setup/hold timing checks or metastability.
