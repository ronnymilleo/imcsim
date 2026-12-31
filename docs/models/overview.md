# Simulation Models Overview

[Back to Documentation Hub](../README.md)

This reference documents the physical models, parameters, engine differences, and limitations behind every component in **imcsim**.

## How Circuits Are Simulated

**imcsim** runs circuits on either **Nodalys** (default, built-in C++23 solver; see [Nodalys Technical Documentation](../nodalys/README.md)) or **ngspice** (`Edit > Preferences > Simulation`). Both formulate Modified Nodal Analysis (MNA) equations, solve nonlinear DC operating points via damped Newton-Raphson, and linearize nonlinear devices around the DC operating point for small-signal analyses.

| Aspect | Nodalys (Default) | ngspice |
| :--- | :--- | :--- |
| **Formulation** | Native C++23 MNA compiled directly from the schematic | Generated SPICE netlist with `0 V` current-probe sources |
| **Transient (`.tran`)** | Adaptive LTE step control, Backward Euler on corners, exact waveform and threshold events (switches, fuses, thyristors, digital), dense output interpolation onto uniform grid | Adaptive step control with SPICE breakpoints; Trapezoidal or Gear-2 integration |
| **DC & Sweeps** | `.op`, `.dc`, stepped parameters and temperature | `.op`, `.dc`, stepped parameters and temperature |
| **Small-Signal** | `.ac`, `.tf`, `.noise`, `.pz` (QZ pencil), `.sens` (DC & AC adjoint), `.sp` (1+ ports, $Z$ & $Y$ matrices) | `.ac`, `.tf` (refused with `.nodeset`), `.noise`, `.pz` (refused with digital), `.sens` (DC only), `.sp` (2+ ports, 3+ linear points) |
| **Harmonic Balance** | Native AFT Newton-Raphson (single- & two-tone, up to 4000 unknowns) | Not supported |
| **Native-Only Parts** | Power `VDMOS`, `IGBT`, `TRIAC`, `GTO`, `DIAC`, `Triode`, `Pentode`, `BBD`, `BBD_CLOCK_DRIVER`, `COMPANDER`, `OTA`, `COMPARATOR`, `LINEAR_REGULATOR`, `CHARGE_PUMP`, `TL`, `SNP`, `RF`, `LAPLACE`/`ZDOMAIN`, `TriStateBuffer`, `OPEN_DRAIN` | Refused with reason (except `OPEN_DRAIN`, which runs as push-pull `dac_bridge`) |

### Cross-Analysis Behavior & Caveats

- **Temperature:** Default run temperature is `27 °C`. Stepped temperature scales semiconductor saturation currents and junction voltages (`D`, `Q`, `M`, and Nodalys `Thyristor` `IH` tempco); `R`, `C`, and `L` have no temperature coefficients.
- **Noise (`.noise`):** Resistors add thermal noise ($4k_B T R$); diodes and BJTs add shot noise; MOSFETs add channel thermal noise; all three add thermal noise from series terminal resistances. Semiconductor flicker ($1/f$) noise is off (`KF = 0`). Ideal sources, `C`, `L`, and ideal op-amps add no noise.
- **Transfer Function (`.tf`):** Linearizes at the DC operating point to report DC gain, input impedance, and output impedance (matching `.ac` at `0 Hz`). Refused on `ngspice` if `.nodeset` is present.
- **Sensitivity (`.sens`):** DC `.sens` differentiates one node voltage with respect to component values (potentiometer halves are summed; subcircuits report their most influential element; multi-element/switching parts are omitted; logic parts are refused on `ngspice`). AC `.sens` runs on **Nodalys** only via per-frequency complex adjoint solves including bias-point nonlinear modulation.
- **Pole-Zero (`.pz`):** Reports linearized roots in `rad/s`, omitting `0 V` current probes and cancelling pairs within $10^{-3}$. `ngspice` root-finding can stall or return spurious roots on some circuits and refuses digital parts; `Nodalys` uses a generalized QZ pencil and refuses switching/digital/distributed parts.
- **S-Parameters (`.sp`):** Ports terminate into their reference impedance $Z_0$ during `.sp` only (power-wave definition). Port numbers must be contiguous without gaps or repeats and $Z_0 > 0$. `Nodalys` supports single-port networks and computes $Z$/$`Y`$ matrices where finite.
- **Truth Table & Schematic Power:** Truth table runs one DC operating point per input vector (stateful latches report `X`). Displayed schematic power is $\sum V_k I_k$ into terminals (positive dissipates); op-amps exclude supply-rail currents.

## Component Fidelity (`Ideal` vs `Real`)

Diodes, Zeners, LEDs, BJTs, MOSFETs, and Op-Amps offer a per-component **Fidelity** toggle (`Real` by default, or `Ideal`). Switching to `Ideal` preserves the underlying ready, custom, or library model on the part so toggling back to `Real` restores all real parameters intact.

| Component | Kept in `Ideal` Mode | Removed / Overridden in `Ideal` Mode |
| :--- | :--- | :--- |
| **Diode / Zener / LED** | `IS`, `VJ`, `M`; Zeners keep `BV` & `IBV` for regulation | Sets `N = 0.05` (~20–45 mV turn-on knee), `RS = 0`, `CJO = 0`, `TT = 0`; non-Zeners raise `BV = 1 MV` |
| **BJT (`NPN` / `PNP`)** | Ideal Ebers-Moll core (`IS`, `BF`, `BR`) | Sets `VAF = 0`, `IKF = 0`, `ISE = 0`, `RB = RC = RE = 0`, `CJE = CJC = 0`, `TF = 0` |
| **MOSFET / VDMOS** | Level-1 square law (`VTO`, `KP`, `W`, `L`) + body `IS`, `VJ`, `M` | Sets `LAMBDA = 0`, `RD = RS = 0`, `CGSO = CGDO = 0`, `IsVdmos = false` (`RG`/`CGS`/`CGD* = 0`), body `N = 1`, `RB = CJO = TT = 0` |
| **Op-Amp** | `100 dB` open-loop gain, 1-pole `GBW` (`1 MHz` default), `±10 mV` supply clamp | Replaces Boyle macromodel with ideal transconductance stage (no `Vos`, `IB`, `SR`, `CMRR`, `Rout`, `Isc`, or `Iq`) |

- **SOA Warnings:** Datasheet rating checks are disabled while a component is set to `Ideal`.

## Solver Options & Library Models

Configure tolerances, integration method, and nominal extraction temperature in the **Solver** section of analysis settings:

| Option | Netlist Option | Nodalys Setting | Default | Valid Range |
| :--- | :--- | :--- | :--- | :--- |
| **Relative tolerance** | `.options reltol=` | `ConvergenceOptions::RelTol` | `1e-3` | `1e-9` to `0.1` |
| **Current tolerance** | `.options abstol=` | `ConvergenceOptions::CurrentAbsTol` | `1e-12 A` | `1e-18` to `1e-6 A` |
| **Voltage tolerance** | `.options vntol=` | `ConvergenceOptions::VoltageAbsTol` | `1e-6 V` | `1e-12` to `1e-2 V` |
| **Integration method** | `.options method=trap\|gear` | `TransientConfig::Method` | `trapezoidal` | `trap` or `gear` (`gear` auto-selected for fuses/thyristors) |
| **Nominal temperature** | `.options tnom=` | `Circuit::SetTemperature()` nominal | `27 °C` | `-200 °C` to `500 °C` |

- **Hierarchical & SPICE-Text Blocks:** Schematic blocks emit parameterized `.subckt` definitions with block-scoped `.model` names (`imcsim_<BLOCK>_...`); node `0` inside any block maps to global ground. Imported SPICE-text blocks run verbatim in `ngspice` and via Nodalys's native subcircuit expander ([`subcircuit_text.md`](../nodalys/subcircuit_text.md)), which supports `R, C, L, V, I, E, G, H, F, B, D, Q, M, S, T`, `.param`, `.model`, and nested `.subckt`, refusing unsupported syntax (such as `JFET`, `.func`, or MOSFET `LEVEL != 1`) with the exact line number.
- **Imported `.model` Cards:** Emitted once with a `LIB_` prefix. Imported MOSFETs use `W`/`L` from the `.model` card (or SPICE defaults) rather than schematic custom fields; imported LEDs glow warm white.
- **SOA Ratings Scope:** After `.op` and `.tran`, **imcsim** checks `Real`, non-library `Diode`, `BJT`, `MOSFET`, `JFET`, `IGBT`, `Triode`, `Pentode`, and `Thyristor` (`SCR`/`TRIAC`/`GTO`) parts against datasheet limits—peak voltage/current for transistors, tubes and surge limits, run-averaged forward current/power for diodes (Zeners checked on power alone; thyristor `I2t` checked over any `10 ms` window; tubes checked on peak plate/screen voltages, peak plate current, and average plate/screen dissipation).

## Model References

- [Passive Parts & Sources](passive_and_sources.md)
- [Semiconductors & Op-Amps](semiconductors_and_opamps.md)
- [Vacuum Tubes](vacuum_tubes.md)
- [Operational Transconductance Amplifiers (OTA)](ota.md)
- [OTA Nonidealities Study](ota_nonidealities_study.md)
- [LM13700 Linearizing Diodes Study](ota_linearizing_diodes.md)
- [Power ICs (Linear Regulators & Charge Pumps)](power_ics.md)
- [Bucket-Brigade Delay Lines, Clock Drivers & Companders](bbd.md)
- [RF & Digital](rf_and_digital.md)
