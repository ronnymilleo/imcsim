# Small-Signal AC / Bode Analysis (`.ac`)

**Implementation files:**
- [`nodalys/src/analyses/ac/ac_analysis.cpp`](../../nodalys/src/analyses/ac/ac_analysis.cpp) (`ComputeACSweep`)
- [`nodalys/src/mna/mna_system.cpp`](../../nodalys/src/mna/mna_system.cpp) (`MnaSystem::SolveAc`, `MnaSystem::SolveAcMultiple`, `MnaSystem::AssembledRealMatrix`)
- [`nodalys/src/mna/batched_solve.cpp`](../../nodalys/src/mna/batched_solve.cpp) (`SolveSparseBatch`, `SolveAcBatch`, sharing one symbolic ordering)
- [`nodalys/src/mna/mna_solve.cpp`](../../nodalys/src/mna/mna_solve.cpp) (`AssembleAcSparseMatrix`, `FactorEquilibratedSparse`, `SolveSparseEquilibrated`)
- [`nodalys/src/devices/passive/passive_devices.cpp`](../../nodalys/src/devices/passive/passive_devices.cpp), [`nodalys/src/devices/sources/controlled_sources.cpp`](../../nodalys/src/devices/sources/controlled_sources.cpp), [`nodalys/src/devices/semiconductors/diode_device.cpp`](../../nodalys/src/devices/semiconductors/diode_device.cpp), [`nodalys/src/devices/semiconductors/bjt_device.cpp`](../../nodalys/src/devices/semiconductors/bjt_device.cpp) and [`nodalys/src/devices/semiconductors/mosfet_device.cpp`](../../nodalys/src/devices/semiconductors/mosfet_device.cpp) (`StampAc`, `AcTerminalCurrent`)

---

## 1. Algorithms and Mathematical Formulation

### 1.1 Exact Linearization Around the DC Operating Point
Small-signal AC analysis computes the sinusoidal steady-state phasor response $`\tilde{\mathbf{x}}(j\omega)\,e^{j\omega t}`$ to small perturbations superimposed on the nonlinear DC equilibrium $\mathbf{x}_{\text{DC}}$:
1. First, the nonlinear DC operating point $\mathbf{x}_{\text{DC}}$ is solved via `SolveOperatingPoint`.
2. All independent DC sources are zeroed ($\Delta V_{\text{DC}} = 0$, $\Delta I_{\text{DC}} = 0$); only independent sources configured with an AC stimulus inject their complex phasor $`\tilde{U}_{\text{AC}} = M_{\text{AC}}\,e^{j\phi_{\text{AC}}}`$.
3. Every nonlinear semiconductor device is replaced by its exact tangent linear model evaluated at $\mathbf{x}_{\text{DC}}$:
   - **Diode (`DiodeDevice`):** differential conductance $`g_d = \left.\frac{\partial I_D}{\partial V_j}\right|_{\text{DC}}`$ in parallel with total junction capacitance $`C_d = C_{\text{dep}}(V_j) + \tau_T g_d`$ (complex admittance $g_d + j\omega C_d$) plus series resistance $R_S$.
   - **Gummel-Poon BJT (`BjtDevice`):** full hybrid-$`\pi`$ small-signal equivalent derived from the Gummel-Poon equations at $`\mathbf{x}_{\text{DC}}`$ ($`g_\pi, g_\mu, g_m, g_o`$, terminal resistances $`R_B, R_C, R_E`$) augmented by depletion and diffusion capacitances $`C_\pi = C_{\text{dep,BE}} + \tau_F \frac{\partial(I_{\text{fwd}}/q_b)}{\partial V_{BE}}`$, $`C_\mu = C_{\text{dep,BC}} + \tau_R g_{\text{rev}}`$, $C_{CS}$ (collector-substrate), and the **base-width modulation capacitive transadmittance** (`geqcb`):

     ```math
     Y_{\text{cb}} = j\omega\,\tau_F\,\frac{\partial(I_{\text{fwd}}/q_b)}{\partial V_{BC}}
     ```

   - **Level-1 MOSFET (`MosfetDevice`):** channel transconductance $g_m = \frac{\partial I_{DS}}{\partial V_{GS}}$, output conductance $g_{ds} = \frac{\partial I_{DS}}{\partial V_{DS}}$, linearized bulk diodes BD/BS, and overlap/depletion capacitances ($`C_{GS}, C_{GD}, C_{BD}, C_{BS}`$).

### 1.2 $`C^1`$-Continuous Forward-Bias Depletion Capacitance Extrapolation ($`v \ge \text{FC}\cdot V_J`$)
To avoid the singularity of $`C(v) = C_{J0}(1 - v/V_J)^{-M}`$ as a forward-biased PN junction approaches $V_J$, `Nodalys` implements SPICE3f5's exact tangent linear extrapolation above $v = \text{FC}\cdot V_J$ in `EvaluateDepletion`:

```math
C(v) = \frac{C_{J0}}{(1 - \text{FC})^M}\left(1 + \frac{M(v - \text{FC}\cdot V_J)}{V_J(1 - \text{FC})}\right)
```

guaranteeing both continuous charge $`Q(v)`$ and continuous capacitance $`C(v) = dQ/dv`$ across transient and high-frequency Miller-effect AC simulations.

### 1.2b The Frequency Grid
The directive is `.ac [dec|oct|lin] <np> <fstart> <fstop>`, read into `AcSweepConfig` (`SweepType`, the decade by default, which is what `imcsim` uses; a missing type word is a decade sweep):
- `dec` and `oct` give `<np>` points per decade or per octave, $`f_k = f_{\text{start}}\,b^{k/N}`$ with $b = 10$ or $2$, up to the last point not above `fstop`; `fstop` is a point only when the grid reaches it.
- `lin` gives `<np>` points in all, spaced evenly, with both ends.
- `<np>` is a whole number of at least 1 and `0 < fstart <= fstop`, for a linear sweep too (ngspice lets a linear sweep start at 0; Nodalys does not). A bad number or range is refused with a message that quotes the line.

The grid comes from one function, `MakeFrequencySweep()` ([`nodalys/src/analyses/common/frequency_sweep.h`](../../nodalys/src/analyses/common/frequency_sweep.h)), shared with the noise, AC sensitivity and S-parameter analyses, so they space their points alike.

### 1.3 Solving the Complex MNA System $`\mathbf{Y}(j\omega)\,\tilde{\mathbf{x}} = \tilde{\mathbf{b}}_{\text{AC}}`$
At each frequency $f_k$ on the logarithmic grid ($N_{\text{dec}}$ points per decade, $\omega_k = 2\pi f_k$):
- The real part of node-voltage diagonals receives `Gmin = 1e-12 S`, while the imaginary part remains free of artificial susceptance.
- Capacitors stamp $+j\omega_k C$ between their terminals; inductors stamp $-j\omega_k L$ on their branch-current diagonal; ideal transformers and controlled sources stamp their linear transfer ratios.
- `SolveAcBatch` solves the complex sparse system $`\mathbf{Y}(j\omega_k)\,\tilde{\mathbf{x}} = \tilde{\mathbf{b}}_{\text{AC}}`$ at every frequency through the batched solve API ([`batched_solve.h`](../../nodalys/src/mna/batched_solve.h)) using **complex magnitude row equilibration**, **partial-pivoting $PA = LU$ in $\mathbb{C}$**, and **1 step of complex iterative refinement**.

The whole sweep shares **one fill-reducing symbolic ordering**. The DC and reactive matrices are assembled once and shared
read-only; the ordering is computed from the first frequency's sparsity pattern, and each frequency assembles its complex
matrix into its own worker workspace and factors and solves with that shared ordering on a per-batch `std::jthread` team
([`parallel_batch.h`](../../nodalys/src/parallel/parallel_batch.h)). A frequency whose pattern drifts from the shared one
(a frequency-dependent stamp opening a new slot at some $\omega$) factors with one ordering derived from the **union of
all the sweep's patterns**, computed once in a pattern pass before the solve pass; a system whose size differs gets an
ordering of its own pattern. The orderings are pure functions of the batch, so the sweep is bitwise identical to a serial
one on any core count, drift included, and `SymbolicAnalysisCount` reports 1 without drift and 2 with drift. A singular
matrix is reported at the lowest failing frequency, the one a serial sweep hits first.

**Streaming and cancel.** With a `RunMonitor`, the sweep publishes the result made so far through `PostAcChunk` while it
runs: workers complete out of order, but only the contiguous completed prefix goes out, serialized under one mutex that
also reads each point out, at the pace of [`sweep_stream.h`](../../nodalys/src/analyses/common/sweep_stream.h) (a
wall-clock interval or a point cap). `ShouldStop` is asked between frequencies; a stop keeps the prefix, truncates the
result to it and returns it with `IsComplete` false instead of an error. `OnProgress` reports the share of frequencies
made. The pattern pass always completes, so a stop cannot change which ordering a frequency would factor with.

### 1.4 Magnitude in dB and Phase
- **Magnitude:** $`|H|_{\text{dB}} = 20\log_{10}\bigl(\max(|\tilde{X}(j\omega_k)|, 10^{-15})\bigr)`$.
- **Phase:** `std::arg` in degrees, wrapped into $`(-180^\circ, +180^\circ]`$ as the ngspice backend reports it, so a filter whose phase passes $-180^\circ$ jumps by $360^\circ$ on both backends.

---

## 2. Benchmark Tables: Analytical Golden vs. `ngspice` vs. `Nodalys`

### 2.1 First-Order RC Low-Pass Filter ([`rc_bode.csv`](../../tests/reference/rc_bode.csv))
- **Circuit:** $R = 1\text{ k}\Omega$, $C = 100\text{ nF}$ ($f_c = \frac{1}{2\pi R C} = 1591.55\text{ Hz}$).
- **Analytical Transfer Function (Golden):**

  ```math
  H(j\omega) = \frac{1}{1 + j\omega R C}
  ```

| Frequency | Golden (Mag / Phase) | `ngspice` (Mag / Phase) | `Nodalys` (Mag / Phase) | `Nodalys` vs. Golden Error |
| :--- | :---: | :---: | :---: | :---: |
| $10.00\text{ Hz}$ | $-0.000171\text{ dB}$ / $-0.359995^\circ$ | $-0.000171\text{ dB}$ / $-0.359995^\circ$ | $-0.000171\text{ dB}$ / $-0.359995^\circ$ | $8.69 \times 10^{-9}\text{ dB}$ / $`1.80 \times 10^{-10\,\circ}`$ |
| $100.00\text{ Hz}$ | $-0.017112\text{ dB}$ / $-3.595274^\circ$ | $-0.017112\text{ dB}$ / $-3.595274^\circ$ | $-0.017112\text{ dB}$ / $-3.595274^\circ$ | $8.65 \times 10^{-9}\text{ dB}$ / $`1.79 \times 10^{-9\,\circ}`$ |
| $1584.89\text{ Hz}$ ($\approx f_c$) | $-2.992137\text{ dB}$ / $-44.879937^\circ$ | $-2.992137\text{ dB}$ / $-44.879937^\circ$ | $-2.992137\text{ dB}$ / $-44.879937^\circ$ | $4.36 \times 10^{-9}\text{ dB}$ / $`1.43 \times 10^{-8\,\circ}`$ |
| $10.00\text{ kHz}$ | $-16.072235\text{ dB}$ / $-80.956939^\circ$ | $-16.072235\text{ dB}$ / $-80.956939^\circ$ | $-16.072235\text{ dB}$ / $-80.956939^\circ$ | $2.14 \times 10^{-10}\text{ dB}$ / $`8.91 \times 10^{-9\,\circ}`$ |
| $100.00\text{ kHz}$ | $-35.964697\text{ dB}$ / $-89.088186^\circ$ | $-35.964697\text{ dB}$ / $-89.088186^\circ$ | $-35.964697\text{ dB}$ / $-89.088186^\circ$ | $2.20 \times 10^{-12}\text{ dB}$ / $`9.12 \times 10^{-10\,\circ}`$ |
| **Max Error (41 pts)** | — | **$2.49 \times 10^{-14}\text{ dB}$** | **$8.69 \times 10^{-9}\text{ dB}$** | **$8.69 \times 10^{-9}\text{ dB}$ / $`2.87 \times 10^{-8\,\circ}`$** |

---

### 2.2 Second-Order Resonant Series RLC Filter ([`rlc_bode.csv`](../../tests/reference/rlc_bode.csv))
- **Circuit:** $R = 100\text{ }\Omega$, $L = 10\text{ mH}$, $C = 100\text{ nF}$ ($f_0 = \frac{1}{2\pi\sqrt{LC}} = 5032.92\text{ Hz}$, quality factor $Q \approx 3.16$).
- **Analytical Capacitor Transfer Function (Golden):**

  ```math
  H_C(j\omega) = \frac{1}{1 - \omega^2 L C + j\omega R C}
  ```

| Frequency | Golden (Mag / Phase) | `ngspice` (Mag / Phase) | `Nodalys` (Mag / Phase) | `Nodalys` vs. Golden Error |
| :--- | :---: | :---: | :---: | :---: |
| $100.00\text{ Hz}$ | $+0.003258\text{ dB}$ / $-0.360137^\circ$ | $+0.003258\text{ dB}$ / $-0.360137^\circ$ | $+0.003258\text{ dB}$ / $-0.360137^\circ$ | $8.69 \times 10^{-10}\text{ dB}$ / $`2.25 \times 10^{-9\,\circ}`$ |
| $1.00\text{ kHz}$ | $+0.331313\text{ dB}$ / $-3.742631^\circ$ | $+0.331313\text{ dB}$ / $-3.742631^\circ$ | $+0.331313\text{ dB}$ / $-3.742631^\circ$ | $9.17 \times 10^{-10}\text{ dB}$ / $`2.31 \times 10^{-8\,\circ}`$ |
| $5011.87\text{ Hz}$ (peak $Q \approx 3.16$) | $+10.033352\text{ dB}$ / $-88.481654^\circ$ | $+10.033352\text{ dB}$ / $-88.481654^\circ$ | $+10.033352\text{ dB}$ / $-88.481654^\circ$ | $8.75 \times 10^{-9}\text{ dB}$ / $`2.69 \times 10^{-8\,\circ}`$ |
| $10.00\text{ kHz}$ | $-9.583037\text{ dB}$ / $-167.967731^\circ$ | $-9.583037\text{ dB}$ / $-167.967731^\circ$ | $-9.583037\text{ dB}$ / $-167.967731^\circ$ | $1.21 \times 10^{-9}\text{ dB}$ / $`5.87 \times 10^{-9\,\circ}`$ |
| $100.00\text{ kHz}$ | $-51.906271\text{ dB}$ / $-179.085871^\circ$ | $-51.906271\text{ dB}$ / $-179.085871^\circ$ | $-51.906271\text{ dB}$ / $-179.085871^\circ$ | $8.68 \times 10^{-10}\text{ dB}$ / $`5.00 \times 10^{-10\,\circ}`$ |
| **Max Error (51 pts)** | — | **$6.48 \times 10^{-14}\text{ dB}$** | **$8.75 \times 10^{-9}\text{ dB}$** | **$8.75 \times 10^{-9}\text{ dB}$ / $`2.88 \times 10^{-8\,\circ}`$** |

> [!NOTE]
> In passive RC and RLC filters, the $\sim 8.7 \times 10^{-9}\text{ dB}$ difference (at the **9th decimal place**) between `Nodalys` and the lossless formula comes solely from the safety diagonal conductance `Gmin = 1e-12 S` ($`20\log_{10}(1 + 1\text{ k}\Omega \cdot 10^{-12}\text{ S}) \approx 8.686 \times 10^{-9}\text{ dB}`$).

---

### 2.3 Parity Across All 8 Shipped AC / Bode Examples in `imcsim` ([`examples_tests.cpp`](../../tests/examples_tests.cpp))

| Shipped Example | Freq. Points | Active & Passive Devices | Max Magnitude Diff (`Nodalys` vs. `ngspice`) | Max Phase Diff (`Nodalys` vs. `ngspice`) |
| :--- | :---: | :--- | :---: | :---: |
| `rc_low_pass_filter.imcsim` | 101 | $`R, C`$ (1st-order low-pass filter) | **$8.69 \times 10^{-9}\text{ dB}$** | **$`2.87 \times 10^{-8\,\circ}`$** |
| `series_rlc.imcsim` | 151 | $`R, L, C`$ (2nd-order series resonance) | **$8.88 \times 10^{-9}\text{ dB}$** | **$`3.64 \times 10^{-8\,\circ}`$** |
| `rc_blocks.imcsim` | 101 | Cascaded parameterized RC subcircuit blocks | **$8.65 \times 10^{-8}\text{ dB}$** | **$`2.87 \times 10^{-7\,\circ}`$** |
| `sallen_key_low_pass.imcsim` | 201 | 2nd-order active Sallen-Key low-pass filter (Op-Amp) | **$2.61 \times 10^{-7}\text{ dB}$** | **$`2.03 \times 10^{-6\,\circ}`$** |
| `non_inverting_amplifier.imcsim` | 101 | Non-inverting op-amp amplifier with GBW roll-off | **$3.11 \times 10^{-6}\text{ dB}$** | **$`9.90 \times 10^{-6\,\circ}`$** |
| `hybrid_pi_model.imcsim` | 161 | 2N3904 BJT ($`C_\pi, C_\mu, r_o`$) vs. explicit hybrid-$`\pi`$ ($100\text{ Hz}\text{–}100\text{ MHz}$) | **$4.29 \times 10^{-4}\text{ dB}$** | **$`1.37 \times 10^{-3\,\circ}`$** |
| `op_amp_integrator.imcsim` | 201 | Active Miller integrator with op-amp | **$4.35 \times 10^{-4}\text{ dB}$** | **$`2.85 \times 10^{-3\,\circ}`$** |
| `common_emitter_amplifier.imcsim` | 161 | Full AC-coupled & bypassed BJT Common-Emitter amplifier | **$9.30 \times 10^{-4}\text{ dB}$** | **$`2.99 \times 10^{-3\,\circ}`$** |

---

### 2.4 Execution Performance ([`nodalys_benchmark_tests.cpp`](../../tests/nodalys_benchmark_tests.cpp))

| Circuit | Nodes | `ngspice` | **`Nodalys`** | Speedup |
| :--- | ---: | ---: | ---: | :---: |
| **RC Filter (100 nodes, AC 350 pts)** | 101 | 19.878 ms | 58.571 ms | 0.34x *(dense complex LU)* |
