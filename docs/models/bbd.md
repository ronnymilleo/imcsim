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
