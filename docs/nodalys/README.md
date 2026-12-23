# **Nodalys** Technical Documentation

[Documentation Hub](../README.md) · **Release 0.26.0**

**Nodalys** (a contraction of ***nodal** ana**lys**is*) is the clean-room C++23 circuit simulation engine of `imcsim`. It is structured as an autonomous, self-contained library (`nodalys/`) with zero external dependencies, accompanied by a standalone CLI executable (`nodalys`) and an integration bridge connecting it directly into `imcsim` (`app-core/backends/nodalys/`).

---

## Documentation Index

1. **[Architecture Overview & Analysis Comparison (`README.md`)](./README.md)** *(this document)*
2. **[DC Analyses: Operating Point (`.op`) and DC Sweep (`.dc`)](./dc_analysis.md)**
   - Algorithms: DC MNA formulation, dense LU with row equilibration and iterative refinement, damped Newton-Raphson (`pnjlim`, `fetlim`, logic stage damping), *Gmin stepping*, *Source stepping*, and homotopic continuation.
   - Benchmark tables: **Analytical Golden vs. `ngspice` vs. `Nodalys`**.
3. **[Time-Domain Transient Analysis (`.tran`)](./transient_analysis.md)**
   - Algorithms: Norton charge companion models (`ChargeModel`), Backward Euler, Trapezoidal Rule, and Gear-2, adaptive step control via 3rd divided-difference LTE (`dense_output.*`), waveform/device *breakpoints*, Anderson-Björck exact threshold event root finding (`transient_events.*`), cubic dense output, and `LiveSession::ComputeTransient`.
   - Benchmark tables: **Analytical Golden vs. `ngspice` vs. `Nodalys`**.
4. **[Small-Signal AC / Bode Analysis (`.ac`)](./ac_analysis.md)**
   - Algorithms: Exact linearization around the DC operating point, complex MNA solver $`\mathbf{Y}(j\omega)\mathbf{V} = \mathbf{I}_{\text{AC}}`$, $C^1$-continuous depletion capacitance ($`f_1, f_2, f_3`$) and Gummel-Poon diffusion charge ($Q_{DE} = \tau_F I_{\text{fwd}}/q_b$), and phase in $`(-180^\circ, +180^\circ]`$.
   - Benchmark tables: **Analytical Golden vs. `ngspice` vs. `Nodalys`** + all shipped AC examples in `imcsim`.
5. **[Small-Signal DC Transfer Function Analysis (`.tf`)](./tf_analysis.md)**
   - Algorithms: Tangent Jacobian $`\mathbf{J}(\mathbf{x}_{\text{DC}})`$, unit input excitation ($`\delta u_{\text{in}} = 1 \implies \text{Gain}, Z_{\text{in}}`$), and unit output test current injection ($\delta I_{\text{out}} = 1\text{ A} \implies Z_{\text{out}}$).
   - Benchmark tables: **Analytical Golden vs. `ngspice` vs. `Nodalys`**.
6. **[Small-Signal AC Noise Analysis (`.noise`)](./noise_analysis.md)**
   - Algorithms: Transposed complex adjoint solver $`\mathbf{Y}(j\omega)^T \lambda = \mathbf{e}_{\text{out}}`$, thermal ($`4k_BTR, \frac{8}{3}k_BTg_m`$) and shot ($2qI$) noise spectral densities, SPICE3f5 log-log power-law integration (`Nintegrate`), and hierarchical component noise grouping.
   - Benchmark tables: **Analytical Golden vs. `ngspice` vs. `Nodalys`**.
7. **[Small-Signal S-Parameter Analysis (`.sp`)](./s_parameters.md)**
   - Algorithms: Multiport power wave formulation, Norton port excitation ($`I_{s,j} = 2\sqrt{G_j}`$), single-LU multi-RHS factorization, derived RF figures of merit (Return Loss, Insertion Loss, VSWR, Input Impedance, Touchstone export), and the noise parameters of a two-port ($NF$, $F_{\min}$, $R_n$, $\Gamma_{\text{opt}}$ at $T_0 = 290$ K) from the Hillbrand-Russer correlation matrices of the port noise.
   - Benchmark tables: **Analytical Golden vs. `ngspice` vs. `Nodalys`**.
8. **[Small-Signal Pole-Zero Analysis (`.pz`)](./pz_analysis.md)**
   - Algorithms: Generalized eigenvalue problem $`(\mathbf{G}, -\mathbf{C})`$ and Rosenbrock system pencil $`(\mathbf{A}_z, -\mathbf{B}_z)`$ via the Moler-Stewart QZ algorithm, finite root filtering, natural frequency $\omega_0$, quality factor $Q$, and damping ratio $\zeta$.
   - Benchmark tables: **Analytical Golden vs. `ngspice` vs. `Nodalys`** (accuracy and execution time).
9. **[Small-Signal DC Sensitivity Analysis (`.sens`)](./sens_analysis.md)**
   - Algorithms: Converged DC Jacobian adjoint system $\mathbf{J}^T \boldsymbol{\lambda} = \mathbf{d}$ (`MnaSystem::SolveTranspose`), analytical component derivatives ($`\mathcal{O}(1)`$ linear solve per analysis), 100% normalized scale, and hierarchical subcircuit/potentiometer aggregation.
   - Benchmark tables: **Analytical Golden vs. `ngspice` vs. `Nodalys`** (accuracy and execution time).

    - AC form: [Small-Signal AC Sensitivity Analysis (`.sens ... ac`)](./ac_sens_analysis.md), *exclusive to Nodalys*. A transposed complex adjoint solve per frequency $`\mathbf{Y}(j\omega)^T \boldsymbol{\lambda} = \mathbf{d}`$, the bias term of the nonlinear devices through the DC adjoint, and the change of gain and phase for 1 % of each part.

10. **[Harmonic Balance Analysis (`.hb`)](./hb_analysis.md)** *(exclusive to Nodalys)*
    - Algorithms: Alternating Frequency-Time (AFT) Newton-Raphson, internal pure C++23 radix-2 FFT (`FftPlan`), $`(2H+1)\times(2H+1)`$ Toeplitz/circulant harmonic conversion Jacobian, time-domain PN-junction limiting, and source/gmin stepping continuation.
    - Benchmarks: **`.tran` Steady-State + FFT vs. `Nodalys` HB** (`134.2x` speedup on $Q=200$ RLC diode limiter; `42.4x` speedup on $\tau=100\text{ ms}$ half-wave rectifier) and `imcsim` exclusive UI integration.

11. **[Fuse Device (`fuse`)](./fuse_device.md)**
    - Algorithms: heat equation $`\tau\,\dot h = i^2/I_h^2 - h`$ advanced by its exact solution, blow criterion and latch, a resistance that opens along a smooth step, and the blow predicted as a transient breakpoint.
    - Benchmarks: blow time against the closed form and the `ngspice` subcircuit.

12. **[Behavioral Sources (`B` element)](./behavioral_source.md)**
    - Algorithms: a recursive-descent parser of the `ngspice` expression language into a flat program, forward-mode automatic differentiation for the exact partial derivatives with respect to every node voltage and branch current, and the linearized stamp of a branch (`V=`) or a current (`I=`) at each Newton iterate.
    - Benchmarks: the parity tests against `ngspice` over 29 expressions in both forms and four analyses.

13. **[Subcircuits Kept as SPICE Text](./subcircuit_text.md)**
    - Algorithms: an expansion of the text of a `.subckt` into a `CircuitBuilder` with the scopes of SPICE (parameters, `.model` cards, nested subcircuits), private nodes and element names for each instance, values as expressions of parameters, and a refusal that names the line for everything the engine cannot simulate.
    - Benchmarks: the precision rectifier example, whose op-amp is such a block, against `ngspice`.

14. **[Transmission Lines (`TL` / `T` element)](./transmission_line.md)**
    - Algorithms: voltage-scaled even/odd telegrapher MNA equations free of half-wave singularities, $\sqrt{f}$ skin-effect and $\omega C \tan\delta$ dielectric dispersion across `.ac`, `.sp`, `.noise`, `.sens ... ac`, and `.hb`, Bosma passive two-port thermal noise, and Bergeron characteristic wave propagation with corner breakpoints in `.tran`.

15. **[S-Parameter Blocks (Touchstone data)](./s_parameter_block.md)**
    - Algorithms: the wave form $`(I - S) v - Z_0 (I + S) i = 0`$ that holds for a through, a short and an open, magnitude and unwrapped-phase interpolation with held edges, the real part of the first point at DC, Bosma noise $`kT(I - SS^H)`$, SPICE netlist `S<name> <ports> <ref> FILE=<path>` Touchstone v1 loading, and the refusal of transient and pole-zero.

16. **[Thyristor Device (SCR)](./thyristor_device.md)**
    - Algorithms: a latching switch fired by gate current or forward breakover and held on by its anode current, the on-state datasheet line $V_0 + R_T I$ stamped as a conductance with a threshold source, and the natural commutation predicted as a transient breakpoint.
    - Benchmarks: the half-wave controlled rectifier average against $`V_m(1+\cos\alpha)/(2\pi)`$ and the turn-off against the holding-current crossing.

17. **[IGBT Device](./igbt_device.md)**
    - Algorithms: the smooth minimum of the saturated channel $`K/2\,v_{ov}^2`$ and the on-state line $V_0 + R_{CE} I_C$, the constant capacitances of the datasheet around it, a tail current as a first-order lag on the conduction, and Newton limiting of the collector at the knee (`DEVlimvds` and `pnjlim` style).
    - Verification: the on-state line, the Miller plateau, the tail charge $\alpha I \tau$ and the convergence of the operating point across supplies, loads and gate drives.

18. **[MOSFET Device (level 1, body diode)](./mosfet_device.md)**
    - Algorithms: the Shichman-Hodges square law with the source and drain swapped for a reversed channel, and a body diode that is a diode device of its own inside the MOSFET, with its saturation current, emission coefficient, series resistance, junction capacitance and transit time.
    - Verification: the default level 1 junction, the drop of the series resistance, the reverse recovery charge $T_T I_F$ of a hard turn-off and the temperature law of the diode.
19. **[Behavioral RF IC Block (`RfBlockDevice`)](./rf_block.md)**
    - Algorithms: unilateral three-terminal (`in`, `out`, `ref`) matched port conductances $`G_{\text{in}}, G_{\text{out}}`$, IEEE 290 K two-port noise figure, and smooth $C^\infty$ odd-symmetric compression calibrated to optional input $P_{1\text{dB}}$ and $`\text{IIP}_3`$ for single-tone and two-tone Harmonic Balance.
    - Verification: S-parameter gain/isolation/match, two-port noise extraction across 1/3/6 dB, single-tone HB $P_{1\text{dB}}$ sweep, two-tone HB $`\text{IIP}_3`$ sweep, and transient compression.

20. **[Transfer-Function Sources (`LAPLACE` $`H(s)`$ and `ZDOMAIN` $`H(z)`$)](./transfer_function_sources.md)**
    - Algorithms: controllable canonical MNA state-space realization for proper rational $`H(s)`$ across DC, AC, SP, Noise, Pole-Zero, Harmonic Balance, and Transient (Trapezoidal and Gear-2), plus zero-order hold Direct Form II Transposed $`H(z)`$ blocks with sample-instant breakpoints and step-rejection rollback.
    - Verification: analytical 1st/2nd-order filters, closed-loop integrators, Nyquist frequency response, step-rejection invariance, and SPICE `LAPLACE`/`ZDOMAIN` netlist and subcircuit parsing.

---

## Architecture & Modular Layout

```
├── nodalys/                           Autonomous simulation engine (static lib & CLI)
│   ├── include/nodalys/               Public C++23 API (zero project dependencies)
│   │   ├── nodalys.h                  Umbrella header including all public headers
│   │   ├── analyses.h                 Analysis configs, options, and Compute* entry points
│   │   ├── results.h                  Analysis result structures and accessors
│   │   ├── large_signal_results.h     Harmonic balance, power sweep, and load-pull result types
│   │   ├── types.h                    Component parameters, units, Newton trace, and enums
│   │   ├── semiconductor_types.h      Diode, BJT, MOSFET, VDMOS, JFET, MESFET, Thyristor, and IGBT parameters
│   │   ├── vacuum_tube_types.h        Norman Koren triode and pentode parameters
│   │   ├── version.h                  Library version constants
│   │   ├── waveform_types.h           Source waveform and random-source parameter structs
│   │   ├── circuit.h                  Opaque Circuit handle
│   │   ├── live_session.h             Kept-model session: value changes, OP/DC/AC warm starts, ComputeTransient
│   │   ├── circuit_builder.h          Fluent CircuitBuilder for components & models
│   │   ├── explain.h                  Classroom MNA matrix stamps and first-step companion introspection
│   │   ├── expression.h               Expression of voltages, currents and time with exact derivatives
│   │   ├── netlist_parser.h           SPICE netlist parser and ParseSpiceNumber
│   │   ├── subcircuit_text.h          SPICE-text .subckt expander API
│   │   ├── exporters.h                CSV, JSON, SPICE Raw, and Touchstone exporters
│   │   └── logic_bridge.h             Logic level conversion helpers, groundwork for co-simulation
│   └── src/
│       ├── api/                       CircuitBuilder implementation, Circuit internals, Explain, and LiveSession
│       ├── analyses/                  Solvers: .op, .dc, .tran (transient_events.*, dense_output.*), .ac, .tf, .noise, .sp, .stb, .pz, .sens (DC/AC), .hb
│       ├── bridge/                    Logic level conversion helpers (groundwork for external RTL co-simulation)
│       ├── cli/                       Standalone CLI binary entry point (`nodalys`)
│       ├── compiler/                  CircuitDescription, CircuitCompiler, macromodels, and CompiledCircuit
│       ├── devices/                   Device roles (EventDevice, LiveEditableDevice, TransientDevice) & circuit models
│       ├── digital/                   Event-driven DigitalEngineDevice with A2D/D2A bridges and rollback
│       ├── export/                    CSV, JSON, SPICE Raw, and Touchstone multi-format exporters
│       ├── expression/                Parser, evaluation and derivatives of behavioral source expressions
│       ├── linear/                    BasicSparseLu (Gilbert-Peierls + AMD), BasicDenseMatrix, FFT, and QZ eigensolver
│       ├── mna/                       MnaSystem (real and complex matrix assembly) and the batched sparse solve
│       ├── newton/                    Damped Newton-Raphson, Gmin/Source stepping, and NewtonIteration trace
│       ├── parallel/                  Per-batch std::jthread worker team for independent indexed items
│       ├── parser/                    SPICE netlist parser, and the expansion of subcircuits kept as SPICE text
│       └── text/                      SPICE number and case-insensitive text helpers
└── app-core/backends/nodalys/         imcsim Integration Bridge
    ├── compiler.h / .cpp              Translates Core::Circuit to Nodalys::Circuit
    ├── compiler_context.h             Shared probe planning and node/parameter helpers
    ├── compiler_parts.h / .cpp        Passives, sources, Ideal/Real semiconductors, switches, fuses, and op-amps
    ├── compiler_logic.h / .cpp        Continuous and event-driven logic gates and flip-flops
    ├── model_parser.h / .cpp          SPICE .model card parsing into Nodalys parameters
    ├── parameter_conversion.h / .cpp  Component parameter mapping
    ├── spice_block_check.h / .cpp     Pre-run validation for SPICE-text blocks
    ├── nodalys_configs.h / .cpp       Translates Core analysis settings into Nodalys configs
    ├── nodalys_results.h / .cpp       Translates Nodalys results (including NewtonTrace) to Core result types
    ├── nodalys_monitors.h / .cpp      Bridges Core run monitors to Nodalys monitors (live transient, sweeps)
    ├── nodalys_unsupported_parts.h / .cpp  Registers unsupported-part diagnostics per backend
    ├── session_cache.h / .cpp         Per-thread LiveSession cache with potentiometer and netlist-complete cold reuse
    └── nodalys_backend.h / .cpp       Core::SimulationBackend implementation (NodalysBackend)
```

### 1. Autonomous Engine Modules (`nodalys/`)

| Module / Directory | Responsibility |
| :--- | :--- |
| `include/nodalys/` | Public C++23 interface exporting `CircuitBuilder`, `Circuit`, `LiveSession`, `explain.h`, `AddSubcircuitText`, `ParseNetlist`, and free analysis functions in [`analyses.h`](../../nodalys/include/nodalys/analyses.h) (`ComputeOperatingPoint`, `ComputeTransient`, `ComputeDCSweep`, `ComputeACSweep`, `ComputeTransferFunction`, `ComputeNoise`, `ComputeSParameters`, `ComputeLoopStability`, `ComputePoleZero`, `ComputeSensitivity`, `ComputeAcSensitivity`, `ComputeHarmonicBalance`, `ComputeHarmonicBalancePowerSweep`, `ComputeHarmonicBalanceLoadPull`). |
| `src/mna/` | Real and complex Modified Nodal Analysis (MNA) matrix assembly, transpose solve, dynamic $G_{\min}$ stabilization, residual verification, and the batched sparse solve (`batched_solve.h`): many systems sharing one sparsity pattern factored on a worker team with one symbolic ordering (plus one union ordering on pattern drift) and per-worker numeric workspaces. |
| `src/linear/` | Gilbert-Peierls sparse LU (`BasicSparseLu`) with AMD ordering, `BasicDenseMatrix<Scalar>`, Moler-Stewart QZ generalized eigenvalue solver (`ComputeGeneralizedEigenvalues`), and internal radix-2 Cooley-Tukey FFT (`FftPlan`, `RealToHarmonics`, `HarmonicsToReal`). |
| `src/newton/` | Damped nonlinear Newton-Raphson driver with semiconductor junction damping (`pnjlim`, `fetlim`), logic output limiting, fallback homotopy strategies (*Gmin stepping* and *Source stepping*), and optional `NewtonIteration` tracing (`ConvergenceOptions::Trace`). |
| `src/parallel/` | `RunBatch`, a per-batch team of `std::jthread` workers running independent indexed items over a deterministic static partition with cancellation and progress; used by the batched sparse solve and AC frequency sweeps. |
| `src/devices/` | Device models and role interfaces (`EventDevice`, `LiveEditableDevice`, `TransientDevice`): passives, coupled inductors, transmission lines, independent/controlled/behavioral/`LAPLACE`/`ZDOMAIN` sources, hysteretic switches, relays, fuses, RF blocks, ideal & Boyle op-amps, semiconductors (diode, BJT, Level-1 MOSFET, VDMOS, JFET, MESFET, Thyristor/TRIAC/DIAC/GTO, IGBT), vacuum tubes (`TriodeDevice`, `PentodeDevice`), and smooth continuous logic gates. |
| `src/digital/` | Event-driven `DigitalEngineDevice` with hysteretic A2D and Thevenin D2A bridges, discrete scheduler, and `EventDevice` root-finding rollback (`HoldDiscreteState`). |
| `src/expression/` | Behavioral source language: recursive-descent parser to a flat program, forward-mode automatic differentiation, and value/partial derivatives ([`behavioral_source.md`](./behavioral_source.md)). |
| `src/analyses/` | Complete numerical solvers for `.op`, `.dc` (1D/2D), `.tran` (including `transient_events.*` and `dense_output.*`), `.ac`, `.tf`, `.noise`, `.sp`, `.stb`, `.pz`, `.sens` (DC and AC), and `.hb` (1-tone/2-tone, power sweep, load-pull). |
| `src/bridge/` | Groundwork for external co-simulation: voltage/logic-level conversion (`0`, `1`, `X`, `Z`), $C^\infty$ `tanh` ramp, and `CoSimPin` descriptor; no external Verilog/Verilator engine is attached yet. |
| `src/parser/` & `src/export/` | SPICE netlist parser (`1k`, `100n`, `4.7u`), `.subckt` / `X` expansion ([`subcircuit_text.md`](./subcircuit_text.md)), and multi-format export (CSV, JSON, SPICE Raw, Touchstone). |
| `src/cli/` | Standalone CLI tool (`nodalys`) processing netlists from files or `stdin` (`--analysis`, `--format`, `--output`). |

### 2. imcsim GUI & Model Bridge (`app-core/backends/nodalys/`)

| File | Responsibility |
| :--- | :--- |
| [`compiler.h`](../../app-core/backends/nodalys/compiler.h) / [`compiler.cpp`](../../app-core/backends/nodalys/compiler.cpp) | Translates `Core::Circuit` components, hierarchical subcircuits, parameter expressions, Ideal/Real component fidelity (`compiler_parts.cpp`), and logic parts into `Nodalys::CircuitBuilder`. |
| [`nodalys_backend.h`](../../app-core/backends/nodalys/nodalys_backend.h) / [`nodalys_backend.cpp`](../../app-core/backends/nodalys/nodalys_backend.cpp) | Implements `Core::SimulationBackend`, executing analyses (including `.stb` and `LiveSession::ComputeTransient`) with chunk streaming, live pacing, and diagnostic forwarding. |
| [`nodalys_monitors.h`](../../app-core/backends/nodalys/nodalys_monitors.h) / [`nodalys_monitors.cpp`](../../app-core/backends/nodalys/nodalys_monitors.cpp) | Bridges `Core::RunMonitor` to `Nodalys::RunMonitor`: live pacing and switch/potentiometer aliases for transient, partial-result conversion for sweeps. |
| [`session_cache.h`](../../app-core/backends/nodalys/session_cache.h) / [`session_cache.cpp`](../../app-core/backends/nodalys/session_cache.cpp) | Keeps one `Nodalys::LiveSession` per thread across `.op`/`.dc`/`.ac`/`.tran`, reusing the compiled model for R, C, L, DC voltage sources, switches, logic inputs, and potentiometers (`R=` / `WIPER=`), with netlist-complete cold reuse across batch runs. |

### 3. Parallel Execution Model

Batched analyses run on a **per-batch team of `std::jthread` workers** (`src/parallel/parallel_batch.h`), the same shape
`app-core` already uses for truth tables, parameter steps and Monte Carlo (`simulation/parallel_runs.h`). The team splits
the items into contiguous static ranges, one per worker, so the partition is a pure function of the item count and the
team size; a team of one runs serially on the calling thread. The batched sparse solve (`src/mna/batched_solve.h`) is the
first user: it solves many systems that share one sparsity pattern, computing the fill-reducing symbolic ordering once
and giving each worker its own numeric LU and row-scaling workspace, so no mutable factorization state is shared. The AC
frequency sweep runs on it: the operating point and reactive system are built serially, the DC and reactive matrices are
assembled once and shared read-only, and each frequency assembles its complex matrix into its own worker workspace and
factors and solves with the shared ordering, writing results by frequency index.

A sweep started from an item of an outer batch (a parameter step, a step grid, a Monte Carlo draw) keeps its own team
serial: `Core::RunBatch` marks its worker threads (`IsInsideConcurrentBatch()`), the backend passes the bound through
`RunMonitor::MaxThreads`, and the sweep honors it. The outer team already occupies the cores, so a team per item would
oversubscribe them; a lone stepped run, whose outer batch is serial, still sweeps its frequencies on all cores.

The standard alternatives were weighed and rejected for this codebase. The C++17 parallel algorithms (PSTL) are not
usably shipped by two of the three CI toolchains: Apple's libc++ gates them behind `-fexperimental-library` and the
`libc++experimental.a` static library (whose dispatch backend objects are built for a macOS newer than the project's 26.0
deployment target), and libstdc++'s parallel backend requires oneTBB, an external dependency the CI does not install and
that Nodalys's zero-dependency rule forbids; only MSVC ships PSTL natively. PSTL also offers no cancellation or progress
hooks and reports failures through exceptions, which the solver avoids in favor of `std::expected`. The sender/receiver
`std::execution` (P2300) is a **C++26** feature, not C++23, with uneven early support across the three toolchains, and it is
a low-level async framework that would take more code than a `jthread` team to express a cancellable, progress-reporting
batch.

A **persistent thread pool** was deferred rather than chosen: spawning a team per analysis costs tens of microseconds per
thread, negligible beside the hundreds of LU factorizations a sweep performs, while a pool adds lifetime/shutdown
complexity and risks oversubscription alongside the teams `app-core` already runs. A pool becomes worth it when many small
batches run per second (interactive live AC re-runs, or the batched solve API driving many short sweeps), or
when a single shared scheduler should cap total concurrency across `app-core` runs and Nodalys internals. The static
partition is what guarantees identical numbers on any core count: each frequency is an independent solve
written back by index, so the result is bitwise identical regardless of scheduling, as the AC equivalence tests assert.

### Reproducibility

On one platform, the same inputs and the same seed give **bitwise identical results on any core count**, for stable and
drifting sparsity patterns alike:

- The batch runner splits items into contiguous static ranges and every result is written by index; nothing is
  accumulated in completion order. The `app-core` runners (truth table, parameter step, Monte Carlo) take items from an
  atomic counter but fold their outcomes in index order, so their tables, messages and statistics do not depend on the
  schedule either.
- The batched sparse solve derives its orderings from the batch alone: the shared ordering from system 0's pattern, and
  one ordering from the **union of all patterns** for systems of the shared size whose pattern drifts (a system whose
  size differs gets an ordering of its own pattern). An ordering is only a column permutation and the factorization
  reads the matrix's own structure, so the superset ordering stays correct. Every system is assembled into a fresh
  matrix, so no worker history leaks into its factorization. `SymbolicAnalysisCount` reports the orderings computed:
  1 without drift, 2 with drift, independent of the partition.
- Random streams are seeded per run: Monte Carlo run *k* draws from `MixSeed(seed, k)` (SplitMix64-style), independent
  of scheduling, and transient `TRNOISE`/`TRRANDOM` sources draw from a `std::mt19937_64` seeded by
  `TransientConfig.Seed`. **Seed 0 means a fresh transient noise sequence on every run**; reproducible noise needs a
  nonzero seed.

Across platforms (Linux, Windows, macOS) the `mt19937_64` bits and the hand-written draw arithmetic
([`random_draws.cpp`](../../nodalys/src/devices/sources/random_draws.cpp),
[`monte_carlo.cpp`](../../app-core/simulation/monte_carlo.cpp)) are fixed; only the last digit of `log`, `sqrt` and `cos`
may differ between math libraries. Solver convergence tolerances (`ConvergenceOptions`) are unchanged by any of this.

### Live Simulation Base, Introspection, and Component Fidelity

[`LiveSession`](../../nodalys/include/nodalys/live_session.h) keeps one compiled circuit and its last operating point in
memory across analyses. `ApplyChanges` updates `LiveEditableDevice` values in the kept model without recompiling;
`ComputeOperatingPoint` warm-starts Newton from the previous solution (reusing the symbolic ordering when the sparsity
pattern is unchanged); `ComputeDCSweep` and `ComputeACSweep` seed their first solve from `LastSolution` (restoring
swept sources afterward); and `ComputeTransient` runs transient analyses directly on the kept model, seeding the
$t = 0$ OP when available while `TransientSessionGuard` calls `TransientDevice::ResetTransientState()` and restores any
`LiveEditableDevice` values mutated mid-run via `RunMonitor::TakeLiveChanges`. `ForgetSolution` drops `LastSolution`
so parallel or batched value-only runs start cold and stay order-independent.

In `imcsim`, [`session_cache.cpp`](../../app-core/backends/nodalys/session_cache.cpp) keeps one warm interactive session
cache on the simulation worker and one per-thread cold cache (`ColdSessionCache()`) for batch runs (Monte Carlo draws,
2-D/3-D parameter step grids). A line-by-line netlist diff (including temperature) reuses the kept model when only the
value token of a resistor, capacitor, inductor, DC voltage source, switch, or logic input changes, or when a
potentiometer's `R=` / `WIPER=` metadata changes (mapped to `R-<name>a` and `R-<name>b`); any topology, waveform, or
model parameter change triggers a clean rebuild. Because the netlist carries every compile-relevant figure of every
part, the earlier value-only circuit restriction on cold caches is lifted: Monte Carlo and stepped runs across full
semiconductor circuits reuse the kept model per worker thread and start every draw cold.

- **Explain Mode ([`explain.h`](../../nodalys/include/nodalys/explain.h)):** `ExplainOperatingPointMatrix` returns the
  labeled MNA system, right-hand side, solution, and isolated per-device stamps; `ExplainFirstStepCompanions` reports the
  first-step Backward Euler companion model of each capacitor ($G = C/h$, $I_{\text{eq}} = -C v_0 / h$).
- **Convergence View (`NewtonIteration` in `types.h`):** When `ConvergenceOptions::Trace` is supplied, each Newton
  iterate records its normalized residual (`MnaSystem::ResidualNorm`), step norm, and limiting state across fallback
  passes into `OperatingPointResult::NewtonTrace`, feeding `imcsim`'s logarithmic convergence plot.
- **Component Fidelity (`ComponentFidelity::IDEAL` / `REAL`):** Diodes, Zeners, LEDs, BJTs, MOSFETs, and op-amps in
  `imcsim` can switch individually between Ideal and Real fidelity (`compiler_parts.cpp`), stripping or keeping parasitic
  resistances, capacitances, and second-order limits consistently across both `Nodalys` and `ngspice`.

---

## Feature & Analysis Comparison: `ngspice` vs. `Nodalys`

### 1. Core Analyses (`SimulationBackend` / `simulator.h`)

| Analysis (`AnalysisKind`) | SPICE Command | `ngspice` | `Nodalys` | `Nodalys` Implementation & Notes |
| :--- | :---: | :---: | :---: | :--- |
| **Operating Point** | `.op` | ✅ | ✅ **Ready** | [`dc_analysis.cpp`](../../nodalys/src/analyses/dc/dc_analysis.cpp) — Newton-Raphson + `pnjlim`/`fetlim` + *Gmin stepping* + *Source stepping* + bistable logic damping. |
| **DC Sweep** (1D & 2D) | `.dc` | ✅ | ✅ **Ready** | [`dc_analysis.cpp`](../../nodalys/src/analyses/dc/dc_analysis.cpp) — 1-source or 2-source (`Swept` + `Stepped`) sweep with homotopic warm-start continuation, plus 2-D/3-D parameter step grids in `imcsim`. |
| **Transient** | `.tran` | ✅ | ✅ **Ready** | [`transient_analysis.cpp`](../../nodalys/src/analyses/transient/transient_analysis.cpp) — Backward Euler, Trapezoidal, and Gear-2, 3rd divided-difference LTE, Anderson-Björck exact event root finding (`transient_events.*`), cubic dense output (`dense_output.*`), and kept-model `LiveSession::ComputeTransient`. |
| **AC Sweep (Bode)** | `.ac` | ✅ | ✅ **Ready** | [`ac_analysis.cpp`](../../nodalys/src/analyses/ac/ac_analysis.cpp) — Operating point linearization + parallel complex MNA solver $`\mathbf{Y}(j\omega)\mathbf{V} = \mathbf{I}`$ (`dec`/`oct`/`lin`), with stepped 2-D/3-D AC heat map view in `imcsim`. |
| **Transfer Function** | `.tf` | ✅ | ✅ **Ready** | [`tf_analysis.cpp`](../../nodalys/src/analyses/tf/tf_analysis.cpp) — Small-signal DC gain ($`A_v`$ or $`R_m`$), input impedance $`Z_{\text{in}}`$, and output impedance $`Z_{\text{out}}`$. |
| **Noise Analysis** | `.noise` | ✅ | ✅ **Ready** | [`noise_analysis.cpp`](../../nodalys/src/analyses/noise/noise_analysis.cpp) — Adjoint complex solver $`\mathbf{Y}(j\omega)^T \lambda = \mathbf{e}_{\text{out}}`$, input/output spectral densities ($`\text{V}/\sqrt{\text{Hz}}`$), log-log RMS integration, and per-component noise shares, `dec`, `oct` or `lin` sweep. |
| **S-Parameters** | `.sp` | ✅ | ✅ **Ready** | [`sp_analysis.cpp`](../../nodalys/src/analyses/sp/sp_analysis.cpp) — Multiport scattering matrix $`\mathbf{S}(j\omega)`$ from one port up, single-LU multi-RHS solve, exact $`\mathbf{Z}`$ and $`\mathbf{Y}`$ matrices (absent where the circuit has none), Return Loss, Insertion Loss, VSWR, Input Impedance, 2-port stability ($`K`$, $`\mu`$, $`\mu'`$, circles) & noise ($`NF`$, $`F_{\min}`$, $`R_n`$, $`\Gamma_{\text{opt}}`$), and Touchstone export. |
| **Loop Stability** | `.stb` | ❌ | ✅ **Ready** | [`stb_analysis.cpp`](../../nodalys/src/analyses/stb/stb_analysis.cpp) — Bilateral dual-injection return ratio $`T(j\omega)`$, phase margin, and gain margin across a `0 V` loop probe without disturbing DC bias or loading. |
| **Pole-Zero** | `.pz` | ✅ | ✅ **Ready** | [`pz_analysis.cpp`](../../nodalys/src/analyses/pz/pz_analysis.cpp) — Generalized eigenvalue solver $`(\mathbf{G}, -\mathbf{C})`$ and Rosenbrock pencil $`(\mathbf{A}_z, -\mathbf{B}_z)`$ via pure C++23 QZ algorithm, after balancing and exact removal of algebraic rows ([`pencil_reduction.cpp`](../../nodalys/src/linear/eigen/pencil_reduction.cpp)), with the checks of [`pz_checks.cpp`](../../nodalys/src/analyses/pz/pz_checks.cpp). |
| **Sensitivity** | `.sens` | ✅ | ✅ **Ready** | [`sens_analysis.cpp`](../../nodalys/src/analyses/sens/sens_analysis.cpp) — Transposed adjoint solve $`\mathbf{J}^T \boldsymbol{\lambda} = \mathbf{d}`$, analytical device derivatives, 100% normalized scale, and subcircuit/potentiometer aggregation. |
| **AC Sensitivity** | `.sens ... ac` | ❌ (wrong with forward-biased devices) | ✅ **Ready** | [`ac_sens_analysis.cpp`](../../nodalys/src/analyses/ac_sens/ac_sens_analysis.cpp) — Transposed complex adjoint solve per frequency, the bias term of the nonlinear devices through the DC adjoint, and the change of gain and phase for 1 % of each part, read from `.sens <out> ac dec|oct|lin <np> <fstart> <fstop>` by the netlist parser and the CLI ([`ac_sens_analysis.md`](./ac_sens_analysis.md)). |
| **Harmonic Balance** | `.hb` | ❌ | ✅ **Ready** | [`hb_analysis.cpp`](../../nodalys/src/analyses/hb/hb_analysis.cpp) — Exclusive AFT Newton-Raphson solver (1-tone and 2-tone mixing, power sweep / $`P_{1\text{dB}}`$ / PAE / LSSP, and load-pull contours) with pure C++23 radix-2 FFT and source/gmin stepping continuation. |
| **Truth Table** | Multiple `.op` | ✅ | ✅ **Ready** | Fully supported natively in imcsim UI without ngspice via smooth continuous logic macromodels ($C^\infty$). |

---

### 2. Device Modeling & Component Support

| Category | Components / Models | `ngspice` | `Nodalys` | Notes |
| :--- | :--- | :---: | :---: | :--- |
| **Passives** | Resistor, Capacitor, Inductor, Mutual Inductance (`K`) | ✅ | ✅ **Ready** | Exact companion models; Norton charge integration with initial conditions (`uic`); N-winding `MutualInductorDevice` supporting pairwise `K` coupling across DC, AC, transient, pole-zero, and harmonic balance with PSD coupling-matrix validation. |
| **Transmission Lines** | Lossless & Dispersive Lossy (`TL` / `T`) | Lossless `T` / `LTRA` (no skin/$`\tan\delta`$ HB) | ✅ **Ready** | Telegrapher model with $`\sqrt{f}`$ skin effect and $`\tan\delta`$ dielectric loss in DC/AC/SP/Noise/AC-Sens/HB, plus Bergeron transient for lossless lines ([`transmission_line.md`](./transmission_line.md)). |
| **Sources** | DC/AC Voltage & Current, Clock, Pulse, Sine, EXP, PWL, SFFM, AM | ✅ | ✅ **Ready** | Waveform generators; the transient lands on the corners of each. |
| **Noise & Random Sources** | `TRNOISE`, `TRRANDOM` | ✅ | ✅ **Ready** | Held at their DC level outside a transient; in a transient, white, $`1/f`$ and telegraph noise and the uniform, Gaussian, exponential and Poisson draws from a `std::mt19937_64` seeded by the run seed. The draws are written out in [`random_draws.cpp`](../../nodalys/src/devices/sources/random_draws.cpp) (top 53 bits for the uniform number, Box-Muller, inversion, Knuth), not taken from the standard distributions, so a seed gives the same run on Linux, Windows and macOS up to the last digit of `log` and `cos`. The values differ from those of `ngspice`. |
| **Behavioral Sources** | `B` element | ✅ | ✅ **Ready** | An expression of node voltages, currents and time with exact derivatives for Newton, the operators and functions of `ngspice`; what `ngspice` reads and `Nodalys` does not (`limit`, the random functions, `hertz`) is refused by name before the run ([`behavioral_source.md`](./behavioral_source.md)). |
| **Transfer-Function Sources** | `LAPLACE` $`H(s)`$, `ZDOMAIN` $`H(z)`$ | `LAPLACE` (convolution) | ✅ **Ready** | Controllable canonical state-space $`H(s)`$ (DC, AC, SP, Noise, PZ, HB, Transient) and zero-order hold $`H(z)`$ (DC, AC, SP, Noise, HB, Transient) ([`transfer_function_sources.md`](./transfer_function_sources.md)). |
| **Fuses** | `imcsim_fuse` subcircuit | ✅ | ✅ **Ready** | Native device with a thermal state and a latch, with the blow time of `ngspice` within 3 % ([`fuse_device.md`](./fuse_device.md)). |
| **Controlled Sources** | VCVS, VCCS, CCCS, CCVS | ✅ | ✅ **Ready** | Stamped into linear MNA system; zero-voltage current probes handled natively. |
| **Semiconductors** | Diode, Zener, LED, BJT, MOSFET, VDMOS, JFET, MESFET | ✅ | ✅ **Ready** | Shockley diode, Gummel-Poon BJT, Shichman-Hodges Level-1 MOSFET with body diode ([`mosfet_device.md`](./mosfet_device.md)), VDMOS, JFET, and MESFET; per-part Ideal/Real fidelity in `imcsim`. |
| **Vacuum Tubes** | Triode (`12AX7`, `12AU7`, `12AT7`, `6SN7`), Pentode (`EL34`, `6L6GC`, `EL84`, `6V6GT`) | ❌ | ✅ **Ready** | Norman Koren `TriodeDevice` and `PentodeDevice` with smooth positive-grid conduction, inter-electrode capacitances, Van der Ziel noise, and filament glow ([`vacuum_tubes.md`](../models/vacuum_tubes.md)). |
| **Power Switches** | SCR, TRIAC, DIAC, GTO, IGBT | ❌ (subckt) | ✅ **Ready** | Native [`ThyristorDevice`](./thyristor_device.md) (with `EventDevice` root-found commutation and $`dv/dt`$ / $`t_q`$ / temperature $`I_H`$) and datasheet [`IgbtDevice`](./igbt_device.md) with turn-off tail. |
| **Macromodels** | Ideal Op-Amp, Boyle Op-Amp (LTC AN48) | ✅ | ✅ **Ready** | Datasheet-level macromodel with CMRR, slew rate, finite gain-bandwidth, output clamp, and Ideal/Real fidelity toggle. |
| **Continuous & Event-Driven Logic** | Gates, Schmitt Trigger, Latches, Flip-Flops | ✅ (`digital.cm`) | ✅ **Ready** | Smooth $C^\infty$ tanh macromodels plus event-driven `DigitalEngineDevice` (`src/digital/`) with A2D/D2A bridges and `EventDevice` root-found rollback. |
| **Verilog / RTL Co-Simulation** | External digital simulator bridge | ❌ | Planned *(groundwork only)* | Voltage/logic level helpers and `CoSimPin` exist in `src/bridge/`; attaching an external Verilog/Verilator runtime remains planned. |

---

### 3. Cross-Cutting Modes & CLI Tooling

| Feature / Tool | Status in `Nodalys` | Description |
| :--- | :---: | :--- |
| **Standalone CLI (`nodalys`)** | ✅ **Ready** | Command-line tool accepting standard SPICE netlists from arguments or `stdin` (`--analysis` includes `op`, `tran`, `dc`, `ac`, `tf`, `noise`, `sp`, `pz`, `sens`, `hb`, `stb`). |
| **Multi-Format Export** | ✅ **Ready** | Standalone exporter formatting results into CSV, JSON, SPICE Raw, and Touchstone (`.sNp`), including two-port `.sp` noise parameters, `.stb`, and AC sensitivity. |
| **2-D / 3-D Parameter Sweeps & AC Heat Map** | ✅ **Ready** | Multi-dimensional stepped grids across `.tran`, `.ac`, and `.dc` with nested-batch `MaxThreads` budgeting and `imcsim` 2-D AC gain/phase heat map slices. |
| **Advanced Monte Carlo & Cold Cache Reuse** | ✅ **Ready** | Parallel seeded draws (`MixSeed`) with component match groups, Latin hypercube sampling, yield evaluation, and netlist-complete cold `LiveSession` reuse per worker thread. |
| **Convergence View & Explain Mode** | ✅ **Ready** | Logarithmic `NewtonTrace` iteration plot (`ConvergenceOptions::Trace`) plus classroom MNA matrix stamp and first-step capacitor companion breakdown (`explain.h`). |
| **Component Fidelity Levels** | ✅ **Ready** | Per-component `Ideal` / `Real` toggle on diodes, BJTs, MOSFETs, and op-amps (`ComponentFidelity`) mapped consistently across `Nodalys` and `ngspice`. |
| **Live Simulation Mode** | ✅ **Ready** | Clock-paced live transient running on kept `LiveSession::ComputeTransient`, with mid-run `LiveEditableDevice` updates (including potentiometers) and automatic pre-run restore. |
| **Fourier / Spectrum Analysis** | ✅ **Ready** | High-resolution FFT post-processed over `ComputeTransient` waveforms. |
| **Temperature Sweep ($`T`$)** | ✅ **Ready** | `Circuit::SetTemperature()` applies SPICE temperature laws of the diode, BJT, MOSFET, and thyristor $`I_H(T)`$ relative to $`T_{\text{nom}} = 27\,^\circ\text{C}`$, plus `temper` in expressions. |
| **Initial Conditions (`.ic`, `.nodeset`)** | ✅ **Ready** | Element `uic`, node `.ic` ([`transient_analysis.md`](./transient_analysis.md)), and `.nodeset` two-pass pull/release ([`dc_analysis.md`](./dc_analysis.md), 1.7). |
| **Gear-2 / BDF-2 Integration** | ✅ **Ready** | Variable-step Gear-2 beside Trapezoidal and Backward Euler, picked by `TransientConfig::Method` or solver options (auto-selected on circuits with a fuse or thyristor). |
| **Vendor SPICE `.subckt` Parsing** | ✅ **Ready** | `AddSubcircuitText()` and `ParseNetlist()` expand `.subckt` / `X` blocks with parameters, `{expressions}`, `.model` cards, and nested blocks ([`subcircuit_text.md`](./subcircuit_text.md)). |

---

### 4. Performance Benchmark Summary ([`nodalys_benchmark_tests.cpp`](../../tests/nodalys_benchmark_tests.cpp))

Measured on one development machine with `./out/release/bin/imcsim-tests "[.benchmark]"` (the benchmarks are hidden from the default run). The times depend on the machine and its load, so read the ratios as a rough guide, not as a guarantee:

| Circuit | Analysis | Nodes | `ngspice` | **`Nodalys`** | Speedup |
| :--- | :--- | ---: | ---: | ---: | :---: |
| **RC Ladder (100 nodes)** | DC OP | 101 | 0.910 ms | **0.236 ms** | **3.86x** |
| **RC Ladder (500 nodes)** | DC OP | 501 | 6.172 ms | **4.949 ms** | **1.25x** |
| **Diode Ladder (30 diodes)** | DC OP | 31 | 0.388 ms | 0.976 ms | 0.40x |
| **Full Adder Truth Table (8 rows)** | DC OP ×8 | 8 | N/A | **0.110 ms** | Autonomous |
| **BJT Cascaded Amp (4 stages)** | DC Sweep | 14 | 0.335 ms | **0.216 ms** | **1.55x** |
| **RC Ladder (100 nodes, 50 us)** | Transient | 101 | 2.297 ms | 8.930 ms | 0.26x |
| **RLC Line (50 stages, 100 ns)** | Transient | 101 | 2.597 ms | 39.878 ms | 0.07x |
| **Ring Oscillator (31 smooth gates)** | Transient | 31 | N/A | **69.954 ms** | Autonomous |
| **RC Filter (100 nodes, AC 350 pts)** | AC Sweep | 101 | 19.878 ms | 58.571 ms | 0.34x |
| **BJT Emitter Follower** | Transfer | 4 | 0.072 ms | **0.004 ms** | **18.62x** |
| **BJT CE Amp (41 pts)** | Noise | 5 | 0.226 ms | **0.079 ms** | **2.87x** |
| **3-Port Splitter (18 pts)** | S-Params | 4 | 0.186 ms | **0.014 ms** | **13.21x** |
| **Twin-T Notch Filter** | Pole-Zero | 4 | 0.171 ms | **0.008 ms** | **22.19x** |
| **BJT Cascaded Amp (4 stages)** | Sensitivity | 14 | 1.367 ms | **0.030 ms** | **44.84x** |
| **RC Ladder (100 nodes)** | Sensitivity | 101 | 10.334 ms | **0.430 ms** | **24.03x** |
| **RC Ladder (500 nodes)** | Sensitivity | 501 | 139.776 ms | **7.662 ms** | **18.24x** |
| **Diode Ladder (30 diodes)** | Sensitivity | 31 | 6.359 ms | **1.013 ms** | **6.28x** |

#### Harmonic Balance vs. Steady-State `.tran` + FFT *(Exclusive to Nodalys)*

| Benchmark Circuit | `.tran` Steady-State + FFT | **`Nodalys` HB** | Speedup | Cross-Validation |
| :--- | ---: | ---: | :---: | :--- |
| **High-$`Q`$ RLC + Diode Limiter ($`Q=200`$)** | 94.613 ms *(400 ms span)* | **0.705 ms** *(H=8, M=64)* | **134.2x** | $`\lvert V_3(f_0)\rvert`$: `1.0470 V` vs. `1.0479 V` |
| **Long-$`\tau`$ Half-Wave Rectifier ($`\tau=100\text{ ms}`$)** | 104.624 ms *(500 ms span)* | **2.469 ms** *(H=16, M=128)* | **42.4x** | $`V_{\text{DC}}`$: `5.3116 V` vs. `5.3107 V` |

---

### 5. Roadmap

`Nodalys` is the default simulation backend of `imcsim`. Through Release `0.26.0`, core SPICE parity, sparse LU solving, RF/large-signal analyses, classroom introspection, and live kept-model transients have shipped; the sections below separate shipped milestones from remaining future work.

#### Done (through 0.26.0)

| Milestone | Scope | Notes |
| :--- | :--- | :--- |
| **Core & RF Analyses** | `.op`, `.dc`, `.tran`, `.ac`, `.tf`, `.noise`, `.sp`, `.stb`, `.pz`, `.sens` (DC & AC), `.hb` | Includes 2-port RF stability & noise, bilateral `.stb` loop stability, 1-tone/2-tone `.hb`, power sweep ($P_{1\text{dB}}$, PAE, LSSP), and load-pull contours. |
| **Sparse MNA & Parallelism** | `BasicSparseLu`, `batched_solve.h`, `parallel_batch.h` | Gilbert-Peierls sparse LU + AMD ordering, batched symbolic reuse, and per-batch `std::jthread` workers with nested-batch `MaxThreads` budgeting. |
| **0.21–0.22 Foundations** | Gear-2, `B` elements, `.subckt`, `.ic`/`.nodeset`, `TRNOISE`/`TRRANDOM`, `LAPLACE`/`ZDOMAIN`, `TL`, RF blocks, IGBT, SCR/TRIAC/DIAC/GTO, VDMOS/JFET/MESFET | Native datasheet/behavioral device library and SPICE-text subcircuit expansion with deterministic seeded draws (`MixSeed`, `TransientConfig::Seed`). |
| **0.23.0 Sweeps, Monte Carlo & Introspection** | 2-D/3-D sweeps & AC heat map, Advanced Monte Carlo, Convergence View, Explain Mode | Stepped parameter grids with AC heat map slices; Monte Carlo match groups, Latin hypercube sampling & yield; logarithmic `NewtonTrace` plot; `explain.h` matrix stamps and capacitor companions. |
| **0.24.0 Transient Precision, Reuse & Fidelity** | Exact events, cubic dense output, `LiveSession::ComputeTransient`, netlist-complete cold reuse, Ideal/Real fidelity | `EventDevice` + Anderson-Björck root finding (`transient_events.*`); cubic dense output (`dense_output.*`); kept-model live transient & potentiometer reuse; `ComponentFidelity::IDEAL` / `REAL`; event-driven `DigitalEngineDevice` (`src/digital/`). |
| **0.25.0 Audio Workflow, Pedal Parts & Vacuum Tubes** | `imcsim` JFET parts, potentiometer tapers & wiper stepping, `SPDT`/`DPDT` switches, WAV export & SDL3 audition, cabinet IR convolution, Norman Koren triodes & pentodes | Leverages `JfetDevice` and in-place live editable resistor/switch updates across the guitar distortion pedal example; adds cabinet/amp IR convolution and native `TriodeDevice` / `PentodeDevice` vacuum tubes with a single-ended Class-A tube guitar amplifier example. |
| **0.26.0 Diagnostics, Usability & Docs Site** | Pre-solve structural diagnostics, Newton worst-residual & step diagnostics, 555 timer macromodel, pinned reference traces, schematic text annotations, Doxygen API site | Adds schematic-pointing structural and convergence diagnostics (`newton_diagnostics.*`, `structural_diagnostics.*`), a behavioral 555 timer ready block, Output reference trace overlays, canvas text notes, Markdown math CI checks, and a modern GitHub Pages Doxygen site. |

#### Planned / Future

| Item | Scope | Why |
| :--- | :--- | :--- |
| **Electrothermal Simulation** | Coupled thermal network | Self-heating power dissipation feeding dynamic junction temperature back into semiconductor and fuse parameters during `.tran` and `.op`. |
| **Verilog / Verilator Co-Simulation** | External RTL bridge | Attaching an external Verilog/Verilator simulation loop to `src/bridge/` (`logic_bridge.h`) and `DigitalEngineDevice`. |
| **Persistent Thread Pool & Heat Map Export** | Scheduler / UI export | Optional shared pool if high-frequency interactive re-runs justify replacing per-batch `std::jthread` teams, plus direct CSV/image export of 2-D/3-D heat map grids. |
| **Long-Term RF & Tolerance Extensions** | On demand | Worst-case (EVA) / RSS tolerance bounds, modal participation factors, HB-AC / PNoise (`PAC`/`PNoise`/`PXF`), automatic `.trannoise`, autonomous oscillator HB, and circuit envelope. |
