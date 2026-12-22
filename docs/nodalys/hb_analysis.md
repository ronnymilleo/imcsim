# Harmonic Balance Analysis (`.hb`)

**Implementation files:**
- [`nodalys/src/linear/fft.h`](../../nodalys/src/linear/fft.h) and [`nodalys/src/linear/fft.cpp`](../../nodalys/src/linear/fft.cpp) (`FftPlan`, `RealToHarmonics`, `RealToNormalizedSpectrum`, `HarmonicsToReal`)
- [`nodalys/src/analyses/hb/hb_analysis.cpp`](../../nodalys/src/analyses/hb/hb_analysis.cpp) (`ComputeHarmonicBalance`, `ComputeThd`)
- [`nodalys/include/nodalys/analyses.h`](../../nodalys/include/nodalys/analyses.h) (`HarmonicBalanceConfig`) and [`nodalys/include/nodalys/results.h`](../../nodalys/include/nodalys/results.h) (`HarmonicBalanceResult`)
- [`nodalys/src/parser/netlist_parser.cpp`](../../nodalys/src/parser/netlist_parser.cpp) (`.hb` directive)
- [`nodalys/src/cli/main.cpp`](../../nodalys/src/cli/main.cpp) (`-a hb`) and [`nodalys/src/export/`](../../nodalys/src/export/) (`csv_exporter.cpp`, `json_exporter.cpp`, `raw_exporter.cpp`)
- [`app-core/backends/nodalys/nodalys_backend.cpp`](../../app-core/backends/nodalys/nodalys_backend.cpp) (`NodalysBackend::RunHarmonicBalance` — exclusive to Nodalys in `imcsim`)
- [`nodalys/src/analyses/hb/hb_power_sweep.cpp`](../../nodalys/src/analyses/hb/hb_power_sweep.cpp) and [`nodalys/src/analyses/hb/hb_power_measures.cpp`](../../nodalys/src/analyses/hb/hb_power_measures.cpp) (`ComputeHarmonicBalancePowerSweep`, power sweep; see 3.1), sharing [`hb_two_port.cpp`](../../nodalys/src/analyses/hb/hb_two_port.cpp) (ports, drive and readings) and [`hb_continuation.cpp`](../../nodalys/src/analyses/hb/hb_continuation.cpp) (step halving) with the load-pull
- [`nodalys/src/analyses/hb/hb_load_pull.cpp`](../../nodalys/src/analyses/hb/hb_load_pull.cpp), [`hb_load_pull_grid.cpp`](../../nodalys/src/analyses/hb/hb_load_pull_grid.cpp), [`hb_load_termination.cpp`](../../nodalys/src/analyses/hb/hb_load_termination.cpp) and [`hb_load_pull_measures.cpp`](../../nodalys/src/analyses/hb/hb_load_pull_measures.cpp) (`ComputeHarmonicBalanceLoadPull`, load-pull; see 3.2)
- [`app-gui/analysis/run_harmonic_balance.cpp`](../../app-gui/analysis/run_harmonic_balance.cpp), [`app-gui/analysis/harmonic_balance_samples.cpp`](../../app-gui/analysis/harmonic_balance_samples.cpp), and [`app-gui/windows/output_tabs/harmonic_balance_tab.cpp`](../../app-gui/windows/output_tabs/harmonic_balance_tab.cpp), with [`app-gui/windows/output_tabs/power_sweep_tab.cpp`](../../app-gui/windows/output_tabs/power_sweep_tab.cpp) for a power sweep and [`app-gui/windows/output_tabs/load_pull_tab.cpp`](../../app-gui/windows/output_tabs/load_pull_tab.cpp) with [`app-gui/results/load_pull_contours.cpp`](../../app-gui/results/load_pull_contours.cpp) for a load-pull
- [`nodalys/tests/linear/fft_tests.cpp`](../../nodalys/tests/linear/fft_tests.cpp) and [`nodalys/tests/analyses/hb/hb_analysis_tests.cpp`](../../nodalys/tests/analyses/hb/hb_analysis_tests.cpp)

---

## 1. Overview and Scope

Single-tone Harmonic Balance (`.hb`) solves the **periodic steady state** of nonlinear circuits driven at a fundamental frequency $f_0$ ($T_0 = 1/f_0$) directly in the frequency domain, bypassing long transient settling times in high-$`Q`$ resonant tanks and long-$`\tau`$ rectifiers or filters. Because `ngspice` has no Harmonic Balance solver, `.hb` is Nodalys's first exclusive analysis in `imcsim`.

### 1.1 Supported Inputs and Guardrails
- **Accepted excitations:** DC sources, undamped `SIN`/`AC` sources at integer multiples $n f_0$ ($1 \le n \le H$), `PULSE`, and `CLOCK` waveforms whose period equals $T_0 / n$ (initial delays are wrapped modulo $T_0$).
- **Explicitly refused:**
  - Non-periodic or damped waveforms (`EXP`, `PWL`, `SFFM`, `AM`, `NOISE`, `RANDOM`, damped `SIN`).
  - Frequencies that are not integer multiples of $f_0$ or harmonics exceeding `Harmonics` ($H$).
  - Event-hysteretic switches (`V_SWITCH` / `RELAY` in `imcsim`; static switches and push buttons are supported).
- **Oversampling & truncation checks:** When `Samples == 0`, `ValidateAndResolveSampleCount` selects $`M = \text{NextPowerOfTwo}(\max(16, 4H))`$. Explicit power-of-two sample counts must satisfy $M > 2H$ (Nyquist guard against harmonic aliasing). Warnings are emitted when a `PULSE`/`CLOCK` edge is narrower than $T_0 / M$, when $`|X_H| > 1\%\,|X_1|`$ at any node (harmonic truncation), or when the dense HB Jacobian exceeds `MAX_DENSE_UNKNOWNS_WARNING = 1500` unknowns. Above `MAX_DENSE_UNKNOWNS = 4000` unknowns (128 MB of Jacobian) the run is refused before it allocates anything, asking for fewer harmonics.
- **Stopping:** `HarmonicBalanceConfig::ShouldStop` is asked before every Newton iteration, so the Stop button of imcsim ends a long run between iterations; once it asks for a stop, the source- and gmin-stepping fallbacks do not start.

---

## 2. Algorithms and Mathematical Formulation

### 2.1 Real Fourier Expansion & Autonomous Radix-2 FFT (`FftPlan`)
Each MNA unknown $`x_u(t)`$ over one fundamental period $`[0, T_0)`$ is represented by a truncated real cosine/sine series up to harmonic $H$:

```math
x_u(t) = a_{u,0} + \sum_{k=1}^{H} \bigl(a_{u,k}\cos(k\omega_0 t) + b_{u,k}\sin(k\omega_0 t)\bigr), \qquad \omega_0 = 2\pi f_0
```

which maps to peak complex phasors $`X_{u,0} = a_{u,0}`$ and $`X_{u,k} = a_{u,k} - j\,b_{u,k}`$ ($k \ge 1$). Total Harmonic Distortion (`ComputeThd`) is evaluated as:

```math
\text{THD} = \frac{\sqrt{\sum_{k=2}^{H} |X_k|^2}}{|X_1|}
```

The FFT engine in [`fft.cpp`](../../nodalys/src/linear/fft.cpp) uses pure C++23 with precomputed bit-reversal indices and twiddle factors (`FftPlan`):
- `HarmonicsToReal` ($\Gamma^{-1}$): reconstructs $M$ uniform time samples $t_m = m T_0 / M$ from $`[a_0, a_1, b_1, \dots, a_H, b_H]`$.
- `RealToHarmonics` ($\Gamma$): recovers DC + $H$ harmonic $`(a_k, b_k)`$ pairs from $M$ time samples via an $M$-point real-to-complex FFT.
- `RealToNormalizedSpectrum`: computes $1/M$-normalized complex DFT coefficients for differential conductance and capacitance traces used in the harmonic conversion Jacobian.

### 2.2 Linear / Nonlinear Partitioning & AFT Residual
`ValidateAndPartitionDevices` splits the compiled circuit once into **linear/source devices** ($`\mathbf{G}_{\text{lin}}, \mathbf{C}_{\text{lin}}`$) and **nonlinear elements** (`DiodeDevice`, `BjtDevice`, `MosfetDevice`, smooth logic macromodels). Note that switches without state hysteresis or linear dependent sources stay in the linear MNA partition.

Assembling the frequency-domain balance equation yields the real system $`\mathbf{F}(\mathbf{X}) = \mathbf{0}`$ of dimension $`N_{\text{MNA}} \times (2H + 1)`$:

```math
\mathbf{F}(\mathbf{X}) = \mathbf{Y}_{\text{lin}}\,\mathbf{X} + \Gamma\,\mathbf{f}_{\text{nl}}(\Gamma^{-1}\mathbf{X}) + \Omega\,\Gamma\,\mathbf{q}_{\text{nl}}(\Gamma^{-1}\mathbf{X}) - \mathbf{B} = \mathbf{0}
```

where:
1. **Linear & excitation assembly (pure frequency domain):** For every harmonic $k \ge 1$, the real $2\times 2$ MNA block is stamped directly without time-domain conversion:

   ```math
   \mathbf{Y}_{\text{lin},k} = \begin{bmatrix} \mathbf{G}_{\text{lin}} & k\omega_0\,\mathbf{C}_{\text{lin}} \\ -k\omega_0\,\mathbf{C}_{\text{lin}} & \mathbf{G}_{\text{lin}} \end{bmatrix}
   ```

   and the RHS $\mathbf{B}$ contains sampled-and-transformed periodic source waveforms (`SIN`/`AC`, `PULSE`, `CLOCK`, DC). When no nonlinear devices exist, `SolveLinearCircuit` solves the linear system directly in a single pass.
2. **Alternating Frequency-Time (AFT) nonlinear evaluation:**
   - **IDFT:** `UnpackCoefficientsToSamples` transforms $\mathbf{X}$ into time samples $`\mathbf{x}_m = \Gamma^{-1}(\mathbf{X})`$ for $m = 0 \dots M-1$.
   - **Time-domain point evaluation:** At each sample $m$, every nonlinear device stamps conductive contributions $`\mathbf{G}_{\text{nl}}(\mathbf{x}_m)`$, currents $`\mathbf{f}_{\text{nl}}(\mathbf{x}_m)`$, charges $`\mathbf{q}_{\text{nl}}(\mathbf{x}_m)`$, and differential capacitances $`\mathbf{C}_{\text{nl}}(\mathbf{x}_m)`$ with zero artificial integration history (`TimeContext{}`).
   - **FFT back to frequency:** $`\mathbf{f}_{\text{nl}}`$ and $`\mathbf{q}_{\text{nl}}`$ traces transform back via `RealToHarmonics`; capacitive displacement currents apply the frequency-domain derivative operator $\Omega$ ($`I_{\text{cos},k} = k\omega_0\,Q_{\text{sin},k}`$, $`I_{\text{sin},k} = -k\omega_0\,Q_{\text{cos},k}`$).

### 2.3 Harmonic Conversion Matrix Jacobian & Globalization
When building the Newton Jacobian, `ActiveMatrixTraces` collects only nonzero matrix entries $`(r, c)`$ across nonlinear devices, computes their $1/M$-normalized spectra $`\hat{g}_n = \mathcal{F}\{g_{rc}(t)\}/M`$ and $`\hat{c}_n = \mathcal{F}\{c_{rc}(t)\}/M`$, and stamps $`(2H+1)\times(2H+1)`$ real harmonic conversion blocks (`StampConversionBlock`):
- Each pair $`(k, l)`$ couples frequency bins through sum ($k+l$) and difference ($k-l$, with Hermitian conjugate for $k < l$) convolution coefficients of $`\hat{g}_n`$ and $`\hat{c}_n`$ (the classical real-form Toeplitz + Hankel conversion matrix for cos/sin mixing).
- Reactive blocks pre-multiply rows by $\pm k\omega_0$ ($\Omega$).
- Inside `RunHbNewton`, candidate updates apply time-domain PN-junction / smooth-logic step limiting (`device->Limit`) across the $M$ samples, falling back to backtracking line search when unlimited steps overshoot.

For strongly driven nonlinear circuits where direct Newton from the converged DC operating point fails, `SolveHarmonicBalanceNonlinear` applies sequential homotopy continuation:
1. **`"direct"`:** Full excitation ($\lambda = 1$) seeded from the DC bias solution (`SolveDcBiasForB0`).
2. **`"source stepping"`:** Adaptive continuation scaling all AC harmonic excitations $`\lambda \in (0 \to 1]`$ with step halving down to $10^{-4}$ and growth on fast convergence.
3. **`"gmin stepping"`:** Adds shunt `GMIN_START = 1e-3 S` on all node diagonals during source continuation, then steps `gmin` down by decades (`0.1×`) to `options.Gmin`.

**Nodesets.** The DC bias is the place where a circuit with several stable states gets its state, so `SolveDcBiasForB0` solves it through the same passes as an operating point (`SolveInNodesetPasses()`, shared with `SolveNewton`; see [`dc_analysis.md`](./dc_analysis.md), 1.7): a pulled pass with every `NodesetDevice` stamped into the DC system, a released pass from the point it found, and the plain solve when either finds nothing. The nodesets act on that bias only, not in the harmonic Newton: it starts from the bias and, released, would converge to the state nearest it anyway, whereas a held pull would change the balance itself. A tone small enough to keep the states apart is then solved around the state the nodesets picked (tested on a bistable with each guess), and a tone large enough to merge the states solves to the one periodic response there is. A circuit with no nodeset is solved as before.

Finally, `BuildHarmonicBalanceResult` reconstructs one-cycle waveforms for every circuit node and probes component terminal currents (combining `TerminalCurrent` and $`\Omega\,\mathcal{F}\{\text{TerminalCharge}\}`$ for nonlinear devices, or DC + `AcTerminalCurrent` for linear elements).

### 2.4 Two-Tone Quasi-Periodic Balance (`hb_mixing`)

When `HarmonicBalanceConfig::SecondTone` is set (`HarmonicBalanceTone`), [`hb_mixing.cpp`](../../nodalys/src/analyses/hb/hb_mixing.cpp) maps the kept mixing products $`m_1 f_1 + m_2 f_2`$ (one representative of each $`\pm`$ pair plus DC) bijectively onto the positive integers $`1 \dots K`$ via **Artificial Frequency Mapping (AFM)**, $`k = \lambda_1 m_1 + \lambda_2 m_2`$:
- **Diamond truncation (`MixingTruncation::DIAMOND`):** $|m_1| + |m_2| \le N$, with $`(\lambda_1, \lambda_2) = (N, N + 1)`$ and $`K = N(N + 1)`$ artificial harmonics ($`1 + N(N + 1)`$ products including DC).
- **Box truncation (`MixingTruncation::BOX`):** $|m_1| \le N_1$ and $|m_2| \le N_2$, with $`(\lambda_1, \lambda_2) = (1, 2 N_1 + 1)`$ and $K = 2 N_1 N_2 + N_1 + N_2$ artificial harmonics.

Because AFM is linear, memoryless nonlinearities ($`i(v), q(v)`$) mix the products in artificial time $\tau$ through the unchanged 1-D radix-2 FFT (`FftPlan`) and harmonic conversion blocks (`StampConversionBlock`). Only the charge derivative $\Omega$, linear admittances $`\mathbf{G}_{\text{lin}} + j \omega_k \mathbf{C}_{\text{lin}}`$ (with Hermitian conjugation $`H(-\omega) = \overline{H(|\omega|)}`$ on `FrequencyStamp`, AC solves and linear current readouts when $\omega_k < 0$), and result reconstruction read the real signed angular frequency $`\omega_k = 2\pi(m_1 f_1 + m_2 f_2)`$. Each independent source follows the tone its frequency is a harmonic of (preferring $f_1$ when commensurate), sampled over one period of its own tone up to $N_i$ so higher harmonics of pulsed LOs never fold onto the other tone's bins. Output spectra (`Frequencies`, `Products`, `NodePhasors`, `CurrentPhasors`) are sorted from DC up in positive physical frequency $|m_1 f_1 + m_2 f_2|$ with $m_1 f_1 + m_2 f_2 \ge 0$, and time waveforms are evaluated over one beat period $1 / |f_1 - f_2|$. Load-pull still refuses a second tone explicitly, while power sweep accepts it for equal-tone IM3 and IP3 extraction.

---

## 3. SPICE Syntax, CLI & `imcsim` Integration

- **Netlist directive:** `.hb <f0> <harmonics> [samples=<M>]` (optionally sets `FundamentalFrequency`, `Harmonics`, and optional `Samples`).
- **CLI & exporters:** `nodalys -a hb` (target `nodalys-cli`) runs Harmonic Balance and exports harmonic spectra and reconstructed time waveforms in CSV, JSON, and RAW formats.
- **`imcsim` exclusive support:** `AnalysisKind::HARMONIC_BALANCE` is registered solely in `NodalysBackend::GetCapabilities()`; `NgspiceBackend` leaves it disabled, and `imcsim` locks the Harmonic Balance controls with an explanatory tooltip when `ngspice` is active.
- **UI & user preference:** Settings panel provides Fundamental frequency (with a `"From sources"` suggestion button via `Core::SuggestHarmonicBalanceSettings`), Harmonics (`1..64`), Samples (`Auto` or powers of two up to `65536`), and an optional **Second tone** (`HarmonicBalanceSettings::SecondTone`, saved in `harmonic_balance.second_tone` with `frequency`, `truncation` `"diamond"`/`"box"`, and `harmonics`; combinable with power sweep, exclusive with load-pull). Output displays a Peak vs. RMS toggle synced to `Preferences::HarmonicAmplitudes`, Linear / dB / dBc stem spectrum plot (with `(m1, m2)` labels and carrier-referenced dBc in two-tone mode), 1–3 period periodic waveform or configurable two-tone **Window** (defaulting to one beat period $1 / |f_1 - f_2|$), Summary (including IM3 in two-tone mode), Harmonics/Products (spur) tables, Two-tone measurements (mixer conversion gain and single-point IM3/IIP3/OIP3 via `two_tone_measures.cpp`), plus SVG/CSV export.

### 3.1 Power Sweep (`ComputeHarmonicBalancePowerSweep`)

[`hb_power_sweep.cpp`](../../nodalys/src/analyses/hb/hb_power_sweep.cpp) and [`hb_power_measures.cpp`](../../nodalys/src/analyses/hb/hb_power_measures.cpp) sweep the input power of a two-port (`PowerSweepConfig`, `PowerSweepResult`):

- **Ports:** the `CircuitPort`s of the configuration, or of the circuit, checked as the S-parameter analysis checks them ([`circuit_ports.cpp`](../../nodalys/src/analyses/common/circuit_ports.cpp)). Port 1 is the input and port 2 the output; every port is terminated by its reference impedance $`Z_0`$ for the sweep.
- **Drive:** port 1 gets a Norton current $2 a_1 / \sqrt{Z_{01}}$ on the cosine of the fundamental, so the incident peak power wave $a_1$ is real and sets the zero of phase. The available power is $P_{\text{in}} = |a_1|^2 / 2$, so $a_1 = \sqrt{2 P_{\text{in}}}$. The excitation of the circuit's own sources stays as it is.
- **Measures (peak power waves):** port 2 has only its termination outside, so $b_2 = V_2 / \sqrt{Z_{02}}$ and $P_{\text{out}} = |b_2|^2/2$ at the fundamental; $S_{21} = b_2 / a_1$, the gain $20 \log_{10} |S_{21}|$ (the transducer gain, matching `.sp` at small signal), the phase of $S_{21}$ unwrapped along the sweep (AM/PM). $P_{\text{dc}} = -\sum V_{\text{dc}} I_{\text{dc}}$ over the independent sources (DC parts only; a current source's DC current is the mean of its waveform), and $`\text{PAE} = (P_{\text{out}} - P_{\text{in}}) / P_{\text{dc}}`$, none without a supply.
- **Continuation:** the first power is solved like a plain `.hb` (DC bias, direct Newton, source and gmin stepping). Each next power runs Newton from the solution of the one before (`ContinueHarmonicBalance`); when it does not converge, the step in $a_1$ is halved, up to $2^{-8}$ of it, keeping each step that converges (`RampExcitation`, shared with the load-pull). A power that still fails ends the sweep with the points made and a warning.
- **1 dB compression:** measured from the gain of the first point, interpolated linearly in dB between the last point compressed by less than 1 dB and the first at or past it; $`P_{\text{out,1dB}} = P_{\text{in,1dB}} + G_0 - 1`$. Warnings say when the gain changes by more than 0.05 dB between the first two points (not small signal) and when a complete sweep never compresses.
- **Two-tone sweeps & IP3 extrapolation:** when `Balance.SecondTone` is set (with diamond order $\ge 3$ or box orders $\ge 2$ and $`2 f_1 \ne f_2, 2 f_2 \ne f_1`$), port 1 injects two equal-power tones ($P_{\text{in}}$ per tone) and `MeasureTwoTonePowerSweepPoint()` records per-tone output power, lower `(2, -1)` and upper `(-1, 2)` IM3 levels, pointwise IIP3/OIP3, and dual-tone PAE across both tones. `FindThirdOrderIntercept()` extrapolates `PowerSweepResult::ThirdOrderIntercept` (`IIP3`, `OIP3`) from the small-signal pair nearest the $1:1$ fundamental and $3:1$ IM3 slopes (`PowerSweepTab` plots the IM3 curve, $1:1$/$`3:1`$ asymptotes, and IP3 marker).
- **Stopping and streaming:** `ShouldStop` is asked before every Newton iteration and between powers; a stop keeps the points made (`IsComplete` false). `OnPoint` receives each point as it converges, which imcsim uses to plot the sweep as it goes. The 4000 dense unknowns limit applies to each balance.
- **imcsim:** an option of the Harmonic balance settings (`PowerSweepRange`), saved in the schematic file under `harmonic_balance.power_sweep`; `NodalysBackend::RunHarmonicBalancePowerSweep` runs it, and ngspice is refused by the capability check of the Harmonic balance analysis. The per-point results (`Core::PowerSweepPoint`: input power, output power, phase) make the AM/AM-AM/PM table (`Core::BuildAmPmTable`, the phase taken from the first point), which the Harmonic balance tab plots and exports as CSV.
- **Tests:** [`hb_power_sweep_tests.cpp`](../../nodalys/tests/analyses/hb/hb_power_sweep_tests.cpp) checks a memoryless cubic stage $`v_2 = v_1 - 0.1 v_1^3`$ against its closed form ($`S_{21} = 2(1 - 0.075 A^2)`$, P1dB at 5.59 dBm in, PAE with a 0.25 W supply), a diode limiter driven 45 dB past compression with continuation, a stop between points and the refusals.

### 3.2 Load-Pull (`ComputeHarmonicBalanceLoadPull`)

[`hb_load_pull.cpp`](../../nodalys/src/analyses/hb/hb_load_pull.cpp) steps the load of port 2 of a two-port over the Smith chart at one input power (`LoadPullConfig`, `LoadPullResult`):

- **Grid:** [`hb_load_pull_grid.cpp`](../../nodalys/src/analyses/hb/hb_load_pull_grid.cpp) lays `PointsPerSide` × `PointsPerSide` points (3 to 41) evenly across the disc of radius `GridRadius` around `GridCenter` in the plane of $`\Gamma_L`$, against the reference impedance of port 2, and keeps those inside the disc; the disc must stay inside $`|\Gamma_L| \le 0.99`$. Each point keeps its `Row` (imaginary part, from the bottom) and `Column` (real part, from the left), so the result can be traced into contours.
- **Order:** the run starts at the point nearest the center and works outward breadth first over the eight neighbours, so every later load has a neighbour solved before it; its earlier neighbours are listed nearest first, the four beside it before the four on its diagonals.
- **Drive and load:** port 1 is driven as in the power sweep, at a fixed $`a_1 = \sqrt{2 P_{\text{in}}}`$. Every port keeps its reference termination; at the fundamental only, a frequency stamp on the reactive matrix ([`hb_load_termination.cpp`](../../nodalys/src/analyses/hb/hb_load_termination.cpp)) adds $`Y_L - 1/Z_{02}`$ across port 2, with $`Y_L = (1 - \Gamma_L) / (Z_{02} (1 + \Gamma_L))`$. Port 2 therefore sees $`Z_L`$ at the fundamental and $`Z_{02}`$ at DC and at the harmonics. The stamp reads the termination at each call, so moving the load changes only the linear part of the balance, and the linear solve, the residual and the Jacobian all see it.
- **Continuation:** the first load is solved like a plain `.hb`. Each next load copies the solution of its nearest solved neighbour and moves $\Gamma_L$ from the neighbour's value to its own with `RampExcitation`, halving the step when Newton does not converge. A load that still fails, or has no solved neighbour, is left out with a warning (`IsComplete` false) and the run goes on; a later load may start from another neighbour. Only a failure at the first load is an error.
- **Measures:** [`hb_load_pull_measures.cpp`](../../nodalys/src/analyses/hb/hb_load_pull_measures.cpp) gives $`P_{\text{out}} = |V_2|^2 \operatorname{Re}(Y_L) / 2`$ at the fundamental, the transducer gain $`P_{\text{out}} / P_{\text{in}}`$ with $`P_{\text{in}} = |a_1|^2/2`$, $`Z_L`$, $`P_{\text{dc}}`$ and PAE as in the power sweep.
- **Stopping and streaming:** `ShouldStop` is asked before every Newton iteration and between loads; a stop keeps the loads made. `OnPoint` receives each load as it converges.
- **imcsim:** an option of the Harmonic balance settings (`LoadPullGrid`), saved under `harmonic_balance.load_pull`, exclusive with the power sweep; `NodalysBackend::RunHarmonicBalanceLoadPull` runs it. The Harmonic balance tab traces the contours of output power (1, 2 and 3 dB below the peak) and of PAE (5, 10 and 20 points below the peak) by marching squares over the Row/Column grid, with a gap where a load is missing, and marks the loads of the most output power and the best PAE; the optimum is a load of the grid, so it is as accurate as the grid is fine.
- **Tests:** [`hb_load_pull_tests.cpp`](../../nodalys/tests/analyses/hb/hb_load_pull_tests.cpp) checks a series 25 Ω + j50 Ω between two 50 Ω ports against the power a Thevenin source of $`75 + j50`$ Ω delivers into each load (the peak at the conjugate match, within a step of the grid), a diode limiter that follows the linear divider at -30 dBm and compresses at 20 dBm, a stop between loads and the refusals; [`hb_load_pull_grid_tests.cpp`](../../nodalys/tests/analyses/hb/hb_load_pull_grid_tests.cpp) checks the disc, the order and the limits of the grid.

---

## 4. Verification and Benchmark Results: `.tran` Steady-State + FFT vs. `Nodalys` HB

### 4.1 Functional & Cross-Validation Coverage (`hb_analysis_tests.cpp`)
- **Linear parity:** RC low-pass filter, high-$`Q`$ series RLC resonant tank, and multi-tone ($f_0 + 3 f_0$) superposition match `.ac` and closed-form phasors.
- **Nodesets (`nodeset_tests.cpp`):** a cross-coupled bistable with a small tone on its supply, balanced around the state each `.nodeset` picks, the state it always took without one, and a one-state circuit unchanged by a guess.
- **DC degeneracy (`H = 0`):** Reproduces `.op` DC node voltages and currents on nonlinear diode circuits.
- **Nonlinear cross-validation vs. steady-state `.tran` + FFT:**
  - Half-wave diode rectifier with capacitive RC load (DC shift, harmonic magnitudes/phases, diode/source currents, THD).
  - Symmetric anti-parallel diode clipper (confirms suppression of even harmonics).
  - Current-driven parallel diode-RC network and phase-delayed `PULSE` source (modulo-$`T_0`$ periodicity).
  - BJT common-emitter amplifier driven into saturation and harmonic distortion.
  - Level-1 NMOS common-source stage with nonlinear channel + overlap capacitances ($`C_{GS}, C_{GD}`$).
  - Continuous smooth logic inverter (`LogicGateType::NOT`) excited by a periodic `PULSE` train.

### 4.2 Speedup Benchmark vs. Long-Time Transient + FFT (Release `[.benchmark]`)

High-$`Q`$ and slow-decay circuits require simulating hundreds of RF/switching cycles in `.tran` before startup transients decay, whereas Harmonic Balance solves periodic steady state directly in $`\mathcal{O}(\text{Newton iterations})`$ independent of circuit settling time $\tau$:

| Benchmark Circuit | Settling Span Simulated in `.tran` | HB Config ($`f_0, H, M`$) | `.tran` Steady-State + FFT | **`Nodalys` HB** | Speedup | Measured Cross-Check (`Nodalys` HB vs. `.tran`+FFT) |
| :--- | :---: | :---: | ---: | ---: | :---: | :--- |
| **High-$`Q`$ Series RLC + Shunt Diode Limiter** ($`R=1\,\Omega, L=31.831\text{ mH}, C=795.77\text{ nF}, Q=200, \tau=63.66\text{ ms}`$) | `400 ms` ($`400\,T_0`$) | `1 kHz`, `H=8`, `M=64` | 94.613 ms | **0.705 ms** *(10 iters, direct)* | **134.2x** | $`\lvert V_3(f_0)\rvert`$: HB `1.0470 V` vs. Tran `1.0479 V` ($`\Delta = 9.14 \times 10^{-4}\text{ V}`$) |
| **Long-$`\tau`$ Half-Wave Diode Rectifier** ($`R=10\text{ k}\Omega, C=10\,\mu\text{F}, \tau=100\text{ ms}`$) | `500 ms` ($`500\,T_0`$) | `1 kHz`, `H=16`, `M=128` | 104.624 ms | **2.469 ms** *(14 iters, direct)* | **42.4x** | $`V_{\text{DC}}`$: HB `5.3116 V` vs. Tran `5.3107 V` ($`\Delta = 9.02 \times 10^{-4}\text{ V}`$) |
