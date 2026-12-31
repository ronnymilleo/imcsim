# Small-Signal DC Transfer Function Analysis (`.tf`)

**Implementation files:**
- [`nodalys/src/analyses/tf/tf_analysis.cpp`](../../nodalys/src/analyses/tf/tf_analysis.cpp) (`ComputeTransferFunction`)
- [`app-core/backends/nodalys/nodalys_backend.cpp`](../../app-core/backends/nodalys/nodalys_backend.cpp) (`NodalysBackend::RunTransferFunction`)
- [`nodalys/tests/analyses/tf_analysis_tests.cpp`](../../nodalys/tests/analyses/tf_analysis_tests.cpp) (differential and single-ended ports)
- [`tests/backend_comparison_tests.cpp`](../../tests/backend_comparison_tests.cpp) (`Both backends agree on the small-signal DC transfer function`)

---

## 1. Algorithms and Mathematical Formulation

Use `.tf V(a,b) Vin` to measure the voltage $`V_{\text{out}} = V(a) - V(b)`$ in response to an independent voltage or current source. The two output nodes must be distinct. Either may be ground. The single-ended form `.tf V(a) Vin` means `.tf V(a,0) Vin`.

Nodalys computes three quantities at DC ($\omega = 0$).

1. **Small-Signal DC Gain:**

   ```math
   A_v = \frac{\partial V_{\text{out}}}{\partial V_{\text{in}}} \quad (\text{V/V, dimensionless}) \qquad \text{or} \qquad R_m = \frac{\partial V_{\text{out}}}{\partial I_{\text{in}}} \quad (\text{V/A, transresistance in }\Omega)
   ```

2. **Input Impedance ($Z_{\text{in}}$):** small-signal Thévenin resistance seen looking into the circuit from the input source terminals.
3. **Output Impedance ($Z_{\text{out}}$):** small-signal Thévenin resistance seen between `a` and `b` with all independent sources zeroed.

### 1.1 Assembling the DC Tangent Jacobian $`\mathbf{J}(\mathbf{x}_{\text{DC}})`$
1. First, `Nodalys` computes the nonlinear DC operating point $\mathbf{x}_{\text{DC}}$ via `SolveOperatingPoint`.
2. Both small-signal solves reuse the DC Jacobian from the converged operating point.
   - Independent voltage sources become short circuits when their excitation is zero.
   - Independent current sources become open circuits when their excitation is zero.
   - Inductors stamp their DC short-circuit constraint ($V_{n^+} - V_{n^-} - R_{\text{ser}} I_L = 0$) and capacitors stamp open circuits ($\omega = 0$).
   - Diodes, BJTs, and MOSFETs stamp their exact differential conductances ($`g_d, g_\pi, g_\mu, g_m, g_o, g_{ds}`$) evaluated at $`\mathbf{x}_{\text{DC}}`$.

### 1.2 Solve 1: Unit Input Excitation ($`\delta u_{\text{in}} = 1 \implies \text{Gain and } Z_{\text{in}}`$)
`Nodalys` solves the real linear system $`\mathbf{J}(\mathbf{x}_{\text{DC}})\,\delta\mathbf{x}^{(1)} = \mathbf{b}_{\text{in}}`$:
- **Voltage-source input** at MNA branch $b_{\text{in}}$ ($`\mathbf{b}_{\text{in}}[b_{\text{in}}] = +1\text{ V}`$):

  ```math
  \text{Gain} = \delta V_{\text{out}}^{(1)}, \qquad Z_{\text{in}} = -\frac{1}{\delta I_{b_{\text{in}}}^{(1)}}
  ```

  *(The minus sign follows SPICE's MNA branch convention, where voltage-source branch current is positive when entering the positive terminal and leaving the negative terminal; thus a $`+1\text{ V}`$ source driving a passive load $`R`$ carries $`\delta I_{b_{\text{in}}} = -1/R`$).*
- **Current-source input** between $n^+$ and $n^-$ ($`\mathbf{b}_{\text{in}}[n^+] = -1\text{ A}`$, $`\mathbf{b}_{\text{in}}[n^-] = +1\text{ A}`$):

  ```math
  \text{Gain} = \delta V_{\text{out}}^{(1)}, \qquad Z_{\text{in}} = \delta V_{n^-}^{(1)} - \delta V_{n^+}^{(1)}
  ```

- For a voltage input, the solver reports $`10^{20}\,\Omega`$ when the absolute current for a 1 V excitation is at most $`1.01\,G_{\min} \times 1\,\mathrm{V}`$.

### 1.3 Solve 2: Unit Output Test Current Injection
With the independent sources zeroed, the solver injects 1 A at `a` and withdraws 1 A at `b`. Ground has no matrix row and its voltage is zero. The voltage difference for this test current gives the output impedance.

```math
Z_{\text{out}} = \frac{\delta V_a^{(2)} - \delta V_b^{(2)}}{1\,\mathrm{A}}
```

For example, put 1 kΩ, 2 kΩ and 1 kΩ in series from a voltage source to ground. Let `a` and `b` be the two ends of the middle resistor, with `a` closer to the source. The gain is 0.5 V/V and the input impedance is 4 kΩ. Shorting the source puts the two outer resistors in series across the middle resistor, giving 1 kΩ at the output. Reversing the terminals to `V(b,a)` gives −0.5 V/V and preserves both impedances.

---

## 2. Benchmark Table: Analytical Golden vs. `ngspice` vs. `Nodalys`

The three benchmark circuits below span passive networks with closed-form solutions, a Gummel-Poon BJT emitter follower, and a closed-loop non-inverting amplifier using the full Boyle uA741 macromodel:

| Circuit | Metric | Golden (Analytical) | `ngspice` | **`Nodalys`** | Relative Diff (`Nodalys` vs. `ngspice`) |
| :--- | :--- | :---: | :---: | :---: | :---: |
| **1. Resistive Divider** | Gain ($V/V$) | $\frac{2200}{1000 + 2200} = 0.687500$ | `0.687500` | **`0.687500`** | $6.9 \times 10^{-10}$ |
| ($V_1 = 12\text{ V}$, $R_1 = 1\text{ k}\Omega$, $R_2 = 2.2\text{ k}\Omega$) | $Z_{\text{in}}$ ($\Omega$) | $1000 + 2200 = 3200.00$ | `3200.00` | **`3200.00`** | $6.9 \times 10^{-10}$ |
| | $Z_{\text{out}}$ ($\Omega$) | $1000 \parallel 2200 = 687.500$ | `687.500` | **`687.500`** | $6.9 \times 10^{-10}$ |
| **2. BJT Emitter Follower** | Gain ($`V/V`$) | — *(Gummel-Poon)* | `0.988802` | **`0.988802`** | $`< 10^{-6}`$ |
| (2N3904, $`V_{CC} = 12\text{ V}`$, $`R_B = 10\text{ k}\Omega`$, $`R_E = 1\text{ k}\Omega`$) | $`Z_{\text{in}}`$ ($`\Omega`$) | — *(Gummel-Poon)* | `1.59483e+05` | **`1.59483e+05`** | $`< 10^{-6}`$ |
| | $`Z_{\text{out}}`$ ($`\Omega`$) | — *(Gummel-Poon)* | `11.1997` | **`11.1997`** | $`< 10^{-6}`$ |
| **3. Non-Inverting uA741 Op-Amp** | Gain ($V/V$) | $`\frac{1 + R_2/R_1}{1 + (1 + R_2/R_1)/A_{\text{OL}}} \approx 9.99918`$ | `9.999180` | **`9.999180`** | $4.0 \times 10^{-8}$ |
| ($R_1 = 1\text{ k}\Omega$, $R_2 = 9\text{ k}\Omega$, $G_{\text{ideal}} = 10$) | $Z_{\text{in}}$ ($\Omega$) | $\sim 2.09\text{ G}\Omega$ | `2.086678e+09` | **`2.086631e+09`** | $2.2 \times 10^{-5}$ ($`0.0022\%`$) |
| | $Z_{\text{out}}$ ($\Omega$) | $`\frac{R_{\text{out,OL}}}{1 + \beta A_{\text{OL}}} \approx 3.8\text{ m}\Omega`$ | `3.805862e-03` | **`3.769496e-03`** | $\Delta = 36\text{ }\mu\Omega$ |

> [!NOTE]
> **Why does the closed-loop uA741 output impedance differ by $`36\text{ }\mu\Omega`$ (`3.806 mOhm` vs. `3.769 mOhm`)?**
> In the Boyle uA741 macromodel ([`opamp_macromodels.cpp`](../../nodalys/src/compiler/macromodels/opamp_macromodels.cpp), lowered via `AddBoyleOpAmp` from [`compiler_parts.cpp`](../../app-core/backends/nodalys/compiler_parts.cpp)), the short-circuit current limiter senses the drop across `RSO` ($`1\text{ }\Omega`$) through a controlled source `ECL` with gain $`\approx 33.8`$ driving two anti-parallel diodes (`D1` and `D2`) that feed into the high-impedance gain node (`n_gain`, impedance $`R_2 \times G_B \times R_{O2} \approx 1.5 \times 10^7`$).
> In `ngspice`, `CKTgmin = 1e-12 S` is placed in parallel with **each diode junction** (`2e-12 S` total across `D1 || D2`), creating a parasitic small-signal leakage path of $33.8 \times 2\times 10^{-12} \times 10 \times 1.5\times 10^7 \approx 0.01$ ($`\sim 1\%`$ of loop gain). In `Nodalys`, diodes follow the pure Shockley equation and `Gmin` is placed from nodes to ground, yielding $Z_{\text{out}} = 3.769\text{ m}\Omega$ (faithful to the theoretical loop gain without off-diode leakage).

---

### 2.2 Execution Performance ([`nodalys_benchmark_tests.cpp`](../../tests/nodalys_benchmark_tests.cpp))

| Circuit | Non-Ground Nodes | `ngspice` | **`Nodalys`** | Speedup |
| :--- | :---: | ---: | ---: | :---: |
| **Resistive Divider** | 2 | 0.040 ms | **0.001 ms** | **28.29x** |
| **BJT Emitter Follower** | 4 | 0.072 ms | **0.004 ms** | **18.62x** |
