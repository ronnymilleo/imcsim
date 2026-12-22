# Behavioral RF IC Block (`RfBlockDevice`)

**Implementation files:**
- [`nodalys/include/nodalys/types.h`](../../nodalys/include/nodalys/types.h) (`RfBlockParameters`)
- [`nodalys/src/devices/sources/rf_block_device.h`](../../nodalys/src/devices/sources/rf_block_device.h) / [`rf_block_device.cpp`](../../nodalys/src/devices/sources/rf_block_device.cpp) (`RfBlockDevice`)
- [`nodalys/src/compiler/circuit_lowering.cpp`](../../nodalys/src/compiler/circuit_lowering.cpp) (`Lower(const RfBlockSpec &)`)
- [`nodalys/tests/devices/rf_block_tests.cpp`](../../nodalys/tests/devices/rf_block_tests.cpp)

---

## 1. Two-Port Formulation

`RfBlockDevice` models a three-terminal (`in`, `out`, `ref`) unilateral RF IC block with matched port conductances and a smooth voltage-controlled Norton output current source:

```math
G_{\text{in}} = \frac{1}{Z_{\text{in}}}, \qquad G_{\text{out}} = \frac{1}{Z_{\text{out}}}, \qquad g_m = \frac{2\sqrt{10^{G_{\text{dB}}/10}}}{\sqrt{Z_{\text{in}} Z_{\text{out}}}}
```

With $`i_{\text{out}}(v_{\text{in}} - v_{\text{ref}})`$ flowing from `ref` into `out`, terminating port 1 in $Z_{\text{in}}$ and port 2 in $Z_{\text{out}}$ gives:

```math
S_{11} = S_{22} = S_{12} = 0, \qquad S_{21} = +10^{G_{\text{dB}}/20}, \qquad v_{\text{out}} / v_{\text{in}} = +10^{G_{\text{dB}}/20} \sqrt{Z_{\text{out}} / Z_{\text{in}}} > 0
```

No internal branch unknowns are allocated.

## 2. Smooth $`C^\infty`$ Compression ($`P_{1\text{dB}}`$ and $`\text{IIP}_3`$)

For available input power $`P_{\text{in}} = 10^{(P_{\text{dBm}} - 30)/10}`$ into matched $Z_{\text{in}}$, the peak input voltage is $V_p = \sqrt{2 P_{\text{in}} Z_{\text{in}}}$. `RfBlockDevice` selects a $C^\infty$ odd-symmetric strictly monotonic transconductance curve $`i_{\text{out}}(v) = g_m F(v)`$ with $`F'(0) = 1`$:

| Configured limits | Curve $`F(v)`$ | Calibration |
|---|---|---|
| Neither $P_{1\text{dB}}$ nor $`\text{IIP}_3`$ | $v$ | Purely linear |
| Only $P_{1\text{dB}}$ | $`V_s \tanh(v / V_s)`$ | $V_{1\text{dB}} / V_s \approx 0.712697$ matches exact 1.0 dB HB fundamental drop |
| Only $`\text{IIP}_3`$ | $`V_s \tanh(v / V_s)`$ | $V_s = V_{\text{IIP3}} / 2$ matches small-signal $`c_3 = 4 / (3 V_{\text{IIP3}}^2)`$ |
| Both, $`\text{IIP}_3 - P_{1\text{dB}} \ge \Delta_0`$ | $`V_s \tanh\!\left(\frac{v}{V_s} + \beta\left(\frac{v}{V_s}\right)^3\right)`$ | $`\beta \in [0, 1/3)`$ and $V_s$ solved at construction for exact HB $P_{1\text{dB}}$ and $`\text{IIP}_3`$ |
| Both, $`\text{IIP}_3 - P_{1\text{dB}} < \Delta_0`$ | $`V_s\left[(1 - \alpha)\tanh\!\left(\frac{v}{V_s}\right) + \frac{\alpha}{\gamma}\tanh\!\left(\frac{\gamma v}{V_s}\right)\right]`$ | $\alpha = 0.05$, $\gamma \ge 1$ and $V_s$ solved at construction for exact HB $P_{1\text{dB}}$ and $`\text{IIP}_3`$ |

where $`\Delta_0 = 20\log_{10}(2 / 0.712697) \approx 8.9625\text{ dB}`$ is the canonical $\tanh$ separation. Exact analytic derivatives $`g_m(v) = g_m F'(v)`$ are stamped at every Newton and Harmonic Balance AFT sample.

## 3. Noise

$G_{\text{in}}$ and $G_{\text{out}}$ are stamped noiselessly, and the two-port's excess noise is represented by a shunt output current noise source across (`out`, `ref`) at IEEE reference temperature $T_0 = 290\text{ K}$:

```math
S_{i,\text{out}} = \frac{4 k T_0 (F - 1) G}{Z_{\text{out}}}, \qquad F = 10^{\text{NF}/10}, \qquad G = 10^{G_{\text{dB}}/10}
```

In two-port S-parameter noise extraction (`ComputeTwoPortNoise`), this yields $\text{NF} = F_{\min} = \text{NoiseFigureDecibels}$, $R_n = \frac{F - 1}{4} Z_{\text{in}}$, and $\Gamma_{\text{opt}} = 0$ at $Z_{01} = Z_{\text{in}}$, and matches `.noise` at $T_0 = 290\text{ K}$.

## 4. Datasheet Metadata Fields

Because `RfBlockDevice` is a 3-terminal (`in`, `out`, `ref`) behavioral port model without power-supply terminals, `SupplyCurrentAmps` ($\ge 0$) and `LoPhaseNoiseDbcHz` / `LoPhaseNoiseOffsetHz` ($> 0$) are validated at `Build()` time and carried for system-level RF chain budgets (`Core::CollectRfChain` and `LinkBudgetWindow`) without injecting DC bias current into signal ports.
