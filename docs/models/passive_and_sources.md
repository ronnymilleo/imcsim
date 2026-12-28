# Passives, Switches & Sources

[Back to Models Overview](overview.md) | [Documentation Hub](../README.md)

## Passive Components

| Part | SPICE Element | Defaults & Behavior | What Is Omitted |
| :--- | :--- | :--- | :--- |
| **Resistor** | `R` | Ideal linear resistance ($V = I R$, positive) | Parasitic `L`/`C`, tempco, voltage/power rating |
| **Capacitor** | `C` | Ideal $`I = C\,dV/dt`$; optional `IC=` initial voltage | ESR, leakage, dielectric effects, voltage rating |
| **Inductor** | `L` | Ideal $`V = L\,dI/dt`$; optional `IC=` initial current | Winding resistance, core loss, saturation, mutual coupling |
| **Potentiometer** | Two `R` (`a`, `b`) | `10 kOhm` total, wiper `0`–`1` (`0.5` default), taper **Linear (B)**, **Logarithmic (A)** $`(81^x - 1)/80`$ (`0.10` / `-20 dB` at midpoint), **Reverse-log (C)** $`1 - (81^{1-x} - 1)/80`$, or **S-curve (W)** $`0.5(16^{2x} - 1)/15`$ for $x \le 0.5$ mirrored around `0.5` (`0.10` at `0.25`, `0.50` at `0.50`, `0.90` at `0.75`). Terminal order `(A, B, W)`; track halves clamp at `1 mOhm` | Wiper contact resistance, mechanical detents, power rating |
| **Dual-Gang Potentiometer** | Four `R` (`1a`, `1b`, `2a`, `2b`) | Two matched tracks sharing one mechanical wiper (`0`–`1`, `0.5` default) and taper (**Linear**, **Logarithmic**, **Reverse-log**, or **S-curve (W)**). Terminal order `(A1, A2, W1, B1, B2, W2)`; live-editable on Nodalys and steppable in sweeps | Inter-gang tracking mismatch, wiper contact resistance, power rating |

- **Initial Conditions (`IC=`):** If any `C` or `L` specifies `IC=`, transient runs with `uic` (skipping the operating point; every `C`/`L` without `IC=` starts at zero). Otherwise, transient starts from the DC operating point.

### Tolerances & Monte Carlo

`Resistor`, `Capacitor`, `Inductor`, and DC `Voltage Source` parts accept a percentage tolerance $t$. Ordinary runs use nominal values; **Monte Carlo** (`2`–`1000` runs, default `100`; Run `0` is nominal) perturbs each toleranced part:

| Feature | Implementation Detail |
| :--- | :--- |
| **Gaussian distribution** | Factor `1 + t * z / 3`, where $`z \sim \mathcal{N}(0, 1)`$ is truncated at $\pm 3\sigma$ |
| **Uniform distribution** | Factor `1 + t * (2u - 1)`, with $`u \in [0, 1)`$ |
| **Sampling modes** | **Random** (independent draws per run) or **Latin Hypercube** (splits each dimension into $N$ equal-probability strata, Fisher-Yates shuffled) |
| **Match groups** | Parts sharing a **Match Group** name share the same dimension and random quantile per run, scaled by each part's tolerance |
| **Determinism & scope** | Custom `mt19937_64` + SplitMix64 seeding + top 53 bits + Box-Muller / Acklam inverse normal CDF. Does not vary `IC=`, semiconductor `.model` parameters, or parts inside blocks (blocks with tolerances refuse Monte Carlo) |

## Switches, Relays & Fuses

| Part | Model & Defaults | Switching Behavior | What Is Omitted |
| :--- | :--- | :--- | :--- |
| **Switch / Push Button** | `R-SW` (`1 mOhm` closed, `1 TOhm` open) | Static resistance set before run; push buttons support **normally open** (default) or **normally closed** polarity, press-and-hold in live mode, and optional timed press/release windows (`[PressTime, ReleaseTime)`) lowered to a `1 V`/`0 V` PWL control source on both engines | Contact bounce, capacitance, arc/voltage rating |
| **SPDT / DPDT / 3PDT Switch** | 2 (`a`, `b`), 4 (`1a`–`2b`), or 6 (`1a`–`3b`) `R` (`1 mOhm` active, `1 TOhm` inactive) | All ganged poles switch together between **Throw A** (default) and **Throw B**; `SPDT` and `DPDT` optionally enable **Center-Off** (`On-Off-On`) cycling `Throw A -> Off -> Throw B` with both throws open in `Off` (`3PDT` stays 2-position `On-On`). Terminal order `(COM, A, B)` per pole; live-editable on Nodalys | Contact bounce, break-before-make delay, capacitance, arc/voltage rating |
| **Voltage-Controlled Switch** | SPICE `S` (`VT = 2.5 V`, `VH = 0.1 V`, `RON = 10 mOhm`, `ROFF = 1 GOhm`) | Hysteretic threshold (`VH >= 0`): closes at $V_c \ge V_T + V_H$, opens at $V_c \le V_T - V_H$; `Nodalys` lands exact threshold crossings | Smooth `tanh` transition, finite switching speed, control-pin current (frozen at OP in `.ac`; refused in `.hb`) |
| **Relay** | Coil `70 Ohm` + `50 mH`; Contact `3.5 V` pull-in, `1 V` drop-out, `50 mOhm` / `1 GOhm` | `S` contact driven by $I_{\text{coil}} R_{\text{coil}}$; a flyback diode across the coil delays release | Contact bounce, armature travel time, coil heating |
| **Fuse** | `Ih = 1 A`, `I2t = 1.045 A^2 s`, `R_cold = 96.4 mOhm`, `R_blown = 1 GOhm` | Thermal ODE $\frac{dT}{dt} = \frac{i^2/I_h^2 - T}{\tau}$, $\tau = I^2 t / I_h^2$; latches open permanently at $T = 1.015$ | Arc voltage, breaking capacity, voltage rating, `R_cold` tempco, noise |

### Fuse Behavior & Ready Models

- **Blow Time & Cooling:** Below `Ih`, steady-state $T < 1$ so the fuse never blows. For step current $i > I_h$, blow time is $`-\tau \ln(1 - I_h^2 / i^2)`$ (e.g., `0.32 s` at `1.96 A` for default `1 A` fuse). Spaced overloads cool with time constant $\tau$.
- **Engines & Integration:** `Nodalys` solves the thermal state natively with exact blow-time breakpoints ([`fuse_device.md`](../nodalys/fuse_device.md)); `ngspice` runs the `imcsim_fuse` subcircuit (~3% agreement). Both engines default to **Gear** integration when a fuse is present to prevent trapezoidal inductive ringing, start every run/step intact (`.op`, `.dc`, `.ac` always see a whole fuse), and warn in Output when top-level fuses blow.
- **Ready Fuses:** Littelfuse `217` Series fast (`100 mA`, `500 mA`, `1 A`, `5 A`) and `218` Series slow-blow (`1 A`).

## Transformers

Two inductors coupled via SPICE `K` (`K < 1`, default `0.999`) in series with winding resistors (`0.1 Ohm` each). Primary inductance $L_p$ and turns ratio $n = N_p / N_s$ set $L_s = L_p / n^2$; dotted (`+`) terminals are in phase. Coupling `< 1` produces leakage inductance (load sag). Core saturation, hysteresis, core loss, inter-winding capacitance, and isolation ratings are omitted; a DC source across the primary is limited only by winding resistance.

## Independent, Controlled & Behavioral Sources

Independent `Voltage` (`V`) and `Current` (`I`, flowing from terminal `1` to `2` internally) sources are ideal (`0 Ohm` / `inf Ohm`), set their DC/OP value from `t = 0`, and schedule transient breakpoints on waveform corners.

| Waveform | Parameters | OP / DC Value | AC Excitation | Notes & Import Rules |
| :--- | :--- | :--- | :--- | :--- |
| **DC** | `Value` | `Value` | None | Same model used by `VCC` and `Logic Input` |
| **AC / Sine** | `SIN(offset amp freq)` + `AC mag` | `offset` | `AC mag` (`1` default) | No phase, delay, or damping factor |
| **Pulse** | `PULSE(low high delay rise fall width period)` | `low` | None | `Clock` uses `PULSE` with `0.1%` period rise/fall and `0 Ohm` output |
| **EXP** | `EXP(v1 v2 td1 tau1 td2 tau2)` | `v1` | None | Defaults: `0`–`5 V` (`1 mA`), `1 ms`/`0.5 ms` rise, `5 ms`/`1 ms` fall |
| **SFFM** | `SFFM(vo va fc mdi fs)` | `vo` | None | Defaults: `1 kHz` carrier, `1 V` (`1 mA`), index `5`, `100 Hz` signal |
| **AM** | `AM(vo 0 va mf fc td)` | `vo` | None | Suppressed-carrier product of `mf` and `fc` starting at `td` |
| **PWL** | `PWL(t1 v1 t2 v2 ...)` | `v1` | None | Holds `v1` before `t1`, linear segments, holds last point. Imports **CSV** (`#`/`//` comments, suffixes) and **WAV** (8/16/24/32-bit PCM, 32/64-bit float, mono-averaged, scaled to **WAV peak**); bisection lookup |
| **Noise** | `TRNOISE(na nt alpha namp rtsam capt emt)` | `DC offset` | None | White (`na`, step `nt`, RMS $`\sqrt{2/3}\,n_a`$, density $n_a\sqrt{2 n_t}$), $1/f$ (`namp`, $0 < \alpha < 2$), RTS (`rtsam`, `capt`, `emt`). Seeded in `Nodalys`; white/$`1/f`$ unseeded in `ngspice 47` |
| **Random** | `TRRANDOM(type ts td p1 0)` | `offset/mean` | None | `1` uniform, `2` Gaussian, `3` exponential, `4` Poisson. Transient capped at `1M` sample points (`ngspice` caches Gaussian pairs across runs) |

### Initial Voltage, Nodeset, Controlled & Behavioral Sources

- **Initial Voltage (`.ic`) & Nodeset (`.nodeset`):** `.ic V(node)=val` holds the node with a stiff source during OP and releases at $t = 0$ (or seeds capacitors without `IC=` under `uic`). `.nodeset V(node)=val` biases multi-state Newton convergence and releases (`ngspice` refuses `.tf` if `.nodeset` is present).
- **Controlled Sources:** Ideal linear `VCVS` (`E`, `V/V`), `VCCS` (`G`, `A/V`), `CCCS` (`F`, `A/A`), and `CCVS` (`H`, `V/A`) with infinite input impedance, zero output impedance, and no saturation or bandwidth limit. Current sensing uses `V` sources or inserted `0 V` probes.
- **Behavioral Sources (`B`, `V=` / `I=`):** Evaluate expressions of `V(NET)`, `V(A, B)`, `I(PART)`, SPICE suffixes, ternary `?:`, `time`, `temper`, and functions (`tanh`, `exp`, `abs`, `min`, `max`, `pwr`, `u`, `nint`, natural `log`). Ideal and noiseless, linearized at OP for `.ac`/`.noise`. **Nodalys** computes exact analytic derivatives ([`behavioral_source.md`](../nodalys/behavioral_source.md)) and refuses `limit()` (use `min(max(x, lo), hi)`), `atan2()`, random functions, `hertz`, and time-dependent expressions in Harmonic Balance. Avoid `time` in `.dc` sweeps due to an `ngspice` sweep-state quirk.
