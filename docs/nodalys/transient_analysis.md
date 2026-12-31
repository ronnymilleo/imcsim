# Time-Domain Transient Analysis (`.tran`)

**Implementation files:**
- [`nodalys/src/analyses/transient/transient_analysis.cpp`](../../nodalys/src/analyses/transient/transient_analysis.cpp) (`ComputeTransient`, `FindNextCorner`)
- [`nodalys/src/analyses/transient/transient_collector.cpp`](../../nodalys/src/analyses/transient/transient_collector.cpp) (`TransientCollector`)
- [`nodalys/src/analyses/transient/transient_events.h`](../../nodalys/src/analyses/transient/transient_events.h) / [`transient_events.cpp`](../../nodalys/src/analyses/transient/transient_events.cpp) (`LocateStepEvent`, `SolvePreEventPoint`, `RestorePostEventPoint`)
- [`nodalys/src/analyses/transient/dense_output.h`](../../nodalys/src/analyses/transient/dense_output.h) / [`dense_output.cpp`](../../nodalys/src/analyses/transient/dense_output.cpp) (`ComputeDenseOutputWeights`, `EvaluateDenseOutput`, `EstimateTruncationRatio`)
- [`nodalys/src/api/live_session.cpp`](../../nodalys/src/api/live_session.cpp) (`LiveSession::ComputeTransient`)
- [`nodalys/src/devices/integration.cpp`](../../nodalys/src/devices/integration.cpp) (`MakeCompanion`, `AdvanceHistory`: Backward Euler, trapezoidal, and Gear-2 formulas)
- [`nodalys/src/devices/passive/passive_devices.cpp`](../../nodalys/src/devices/passive/passive_devices.cpp) and [`nodalys/src/devices/passive/switch_device.cpp`](../../nodalys/src/devices/passive/switch_device.cpp) (`CapacitorDevice::Stamp`, `InductorDevice::Stamp`, `CoupledInductorDevice::Stamp`, `SwitchDevice::HasSwitched`)
- [`nodalys/src/devices/semiconductor_math.h`](../../nodalys/src/devices/semiconductor_math.h) (`ChargeModel` for diode, BJT, and MOSFET junction/diffusion charges)
- [`nodalys/src/devices/sources/waveforms.cpp`](../../nodalys/src/devices/sources/waveforms.cpp) (`SIN`, `PULSE`, `EXP`, `PWL`, `SFFM`, `AM`, `FindNextPulseCorner`)

---

## 1. Algorithms and Mathematical Formulation

### 1.1 Differential-Algebraic Equation (DAE) System
Over the time span $`t \in [0, T_{\text{stop}}]`$, Modified Nodal Analysis yields an index-1 nonlinear Differential-Algebraic Equation (DAE) system:

```math
\mathbf{f}(\mathbf{x}(t)) + \frac{d\mathbf{q}(\mathbf{x}(t))}{dt} = \mathbf{u}(t)
```

where:
- $`\mathbf{f}(\mathbf{x})`$ collects linear conductive branches and static nonlinear semiconductor currents.
- $`\mathbf{q}(\mathbf{x})`$ collects linear capacitor charges $Q = C v$, inductor flux linkages $\Phi = L i$, and nonlinear depletion/diffusion charges $`Q(v)`$ of PN junctions and MOSFET channels.
- $`\mathbf{u}(t)`$ represents time-dependent independent source excitations at time $t$.

### 1.2 Time Discretization: Backward Euler, Trapezoidal Rule and Gear-2
To advance from $t_n$ to $t_{n+1} = t_n + h$, `Nodalys` discretizes each time derivative $\dot{q} = dq/dt$ into an algebraic **Norton companion model** (`ChargeModel`). Every storage element goes through the same formulas (`MakeCompanion`), which write the derivative at the new point as $`i_{n+1} = a\,q_{n+1} + b`$: the capacitor, the inductor (flux $\Phi = L i$, whose derivative is the voltage), the coupled windings (the fluxes of both windings), the junction and diffusion charges of the diode and BJT, the gate capacitances of the MOSFET and the filter capacitance of a smooth logic gate. A device stamps $a$ times its own $dq/dv$ and the offset $b$, which holds the history. The method is picked by `TransientConfig::Method` (`IntegrationMethod`): `TRAPEZOIDAL`, the default, or `GEAR2`.

1. **Backward Euler (1st-order, L-stable):** used on the first time step ($t_0 \to t_1$) and on the step that leaves each corner of a source waveform, to damp high-frequency numerical ringing:

   ```math
   i_{n+1} = \frac{q(v_{n+1}) - q(v_n)}{h} \implies G_{\text{eq}} = \frac{C(v^{(k)})}{h}, \qquad I_{\text{eq}} = i_{n+1}^{(k)} - G_{\text{eq}}\,v^{(k)}
   ```

2. **Trapezoidal Rule (2nd-order, A-stable):** used on all subsequent smooth steps; by Dahlquist's Second Barrier Theorem, it is the 2nd-order A-stable linear multistep method with the smallest truncation error constant ($C_{\text{LTE}} = 1/12$):

   ```math
   i_{n+1} = \frac{2}{h}\bigl(q(v_{n+1}) - q(v_n)\bigr) - i_n \implies G_{\text{eq}} = \frac{2\,C(v^{(k)})}{h}, \qquad I_{\text{eq}} = i_{n+1}^{(k)} - G_{\text{eq}}\,v^{(k)}
   ```

3. **Gear-2 (variable-step BDF-2, SPICE `method=gear`):** the derivative at $t_{n+1}$ of the parabola through $q_{n+1}$, $q_n$ and $q_{n-1}$ (Gear, *Numerical Initial Value Problems in Ordinary Differential Equations*, 1971). With $h$ the step, $h_p = t_n - t_{n-1}$ the step before it and $w = h / h_p$:

   ```math
   i_{n+1} = a_0\,q_{n+1} + a_1\,q_n + a_2\,q_{n-1}, \qquad a_0 = \frac{1 + 2w}{(1 + w)\,h}, \quad a_1 = -\frac{1 + w}{h}, \quad a_2 = \frac{w^2}{(1 + w)\,h}
   ```

   so that $`G_{\text{eq}} = a_0\,C(v^{(k)})`$ and $`I_{\text{eq}} = a_0\,q(v^{(k)}) + a_1 q_n + a_2 q_{n-1} - G_{\text{eq}}\,v^{(k)}`$. At a constant step ($w = 1$) this is the familiar $`\dfrac{3\,q_{n+1} - 4\,q_n + q_{n-1}}{2h} = i_{n+1}`$. It needs no current history, only the last two charges (or fluxes). It also starts with Backward Euler on the first step and on the step that leaves a corner, so the history of the second point after a corner holds only points after it.

> [!TIP]
> **Trapezoidal Rule vs. BDF-2 / Gear-2:**
> - The **Trapezoidal Rule** is lossless on the imaginary axis (mapping $j\omega$ onto the unit circle $|z|=1$), preserving amplitude in high-$`Q`$ LC oscillators, but very stiff modes ($\tau \ll h$) exhibit *trapezoidal ringing* ($z \to -1$): the inductor voltage can alternate between roughly $+2LI/h$ and $-2LI/h$ after a switch cuts its current at a fixed step.
> - **BDF-2 / Gear-2** is **L-stable** ($\lim_{h/\tau \to \infty} z = 0$), so it suppresses numerical ringing in stiff switching circuits, at the cost of numerical damping of a lightly damped resonance: with 20 steps per period the principal root has modulus $0.99805$, which leaves 70 % of the amplitude after nine periods.
> - **When Nodalys uses Gear-2:** only when asked. The netlist parser reads `.options method=gear` (and `method=trap` or `method=trapezoidal`, wherever the line stands relative to `.tran`) into every transient it parses. In `imcsim`, the Nodalys backend selects `GEAR2` when `Circuit::HasFuse() || Circuit::HasThyristor()` and the solver Integration setting is Default. Picking Gear asks for Gear-2 on any circuit, and picking Trapezoidal keeps the trapezoidal rule.

### 1.3 Adaptive Time-Step Control via Local Truncation Error (LTE)
After Newton-Raphson converges at $t_{n+1}$, `EstimateTruncationRatio` (`dense_output.*`) estimates the local truncation error from the 3rd divided difference $d_{123}$ over the 4-point history ($`t_{n-2}, t_{n-1}, t_n, t_{n+1}`$), which is $`y^{(3)}/6`$. For the Trapezoidal Rule the error is $`h^3 y^{(3)}/12`$ (Nagel, SPICE2, Eq. 5.26):

```math
\text{LTE}_{\text{trap}} \approx \frac{1}{2}\,h^3\,\bigl|d_{123}\bigr|
```

For variable-step BDF-2, the error of the derivative of the parabola at $t_{n+1}$ is $`h(h + h_p)\,d_{123}`$, and dividing by $a_0$ gives:

```math
\text{LTE}_{\text{gear2}} \approx \frac{(1 + w)^2}{w\,(1 + 2w)}\,h^3\,\bigl|d_{123}\bigr|
```

which is $`\tfrac{2}{9} h^3 |y^{(3)}|`$ at a constant step. Both are $`\mathcal{O}(h^3)`$, so step scaling follows $h_{\text{new}} = h \cdot \text{ratio}^{-1/3}$, bounded above by `TransientConfig::MaxStep` (defaulting to `TimeStep` when non-positive, further clamped by `FindMaxDeviceStep`). If Newton-Raphson fails to converge, `Nodalys` restores device states (`RejectDeviceStep`), cuts $h \leftarrow h/10$, and retries down to $10^{-15}\text{ s}$.

The compiler marks capacitor-related voltages and inductor winding currents for LTE control. Each estimate is divided
by the sum of its relative allowance and the absolute tolerance for its quantity, `VoltageAbsTol` for voltages and
`CurrentAbsTol` for currents, with the existing LTE tolerance multiplier. The largest ratio guides the next step.
For inductive circuits the initial step fraction is the square root of the larger of `RelTol` and
`CurrentAbsTol` divided by the largest absolute initial winding current. If all windings start at zero, the
reference current is 1 A. This lets absolute-only tolerances avoid a numerically ill-conditioned first step.
The fraction cannot exceed one. Backward Euler's first-step
local error is quadratic, and the divided difference needs two accepted steps before it can estimate the error.

### 1.4 Breakpoints, Exact Event Root Finding, and Cubic Dense Output
- **Waveform & State-Dependent Breakpoints:** sources report upcoming corners via `NextBreakpoint` (edges of `PULSE`/clock, `PWL` vertices, `EXP`/`AM` delays), and stateful devices (such as [`fuse_device.md`](./fuse_device.md) and [`thyristor_device.md`](./thyristor_device.md)) predict threshold instants dynamically and report missed crossings (`FindMissedBreakpoint`). Each corner is landed on, recorded, and left with Backward Euler and a fresh history.
- **Exact Threshold Event Root Finding (`transient_events.*`):** devices with discrete mode transitions (`SwitchDevice`, `ThyristorDevice`, `DigitalEngineDevice`) implement `EventDevice`, exposing signed threshold indicators (`EventCount`, `EvaluateEvent`: `< 0` pre-event, `0` at threshold, `>= 0` crossed). When a step flips a discrete state or crosses an indicator, `LocateStepEvent` holds committed discrete states via `TimeContext::HoldDiscreteState = true` and locates the earliest root $`t^*`$ with safeguarded **Anderson-Björck** bracketing down to `EventTimeTolerance`. The step retries to land on $`t^*`$; `SolvePreEventPoint` evaluates the held pre-event branch for any uniform grid points strictly before $`t^*`$, `RestorePostEventPoint` restores the post-switch state at $`t^*`$, and `TransientCollector::AppendCorner` records the exact transition corner. Steps that flip a device below $`10^{-6}\,h_{\max}`$ are accepted and restart Backward Euler so threshold jumps never collapse the step.
- **Cubic Dense Output (`dense_output.*`):** `TransientCollector::AppendSegment` maps adaptive steps onto the uniform `TimeStep` grid using continuous Lagrange interpolation (`ComputeDenseOutputWeights`, `EvaluateDenseOutput`) up to cubic degree over `(Older, Old, Start, End)` smooth step history (degree 1, 2, or 3 as smooth steps accumulate). This preserves waveform accuracy even when `TransientConfig::MaxStep > TimeStep`. At every corner or switching event, smooth step history resets to linear across the discontinuity, and monotone clamping plus a `wild_overshoot` guard fall back to linear interpolation to prevent polynomial ringing.

### 1.5 Initial Conditions: the Start of the Transient
The transient starts from one of two solves at $t = 0$, as in SPICE:

- **Operating point (default):** DC solution with capacitors open and inductors shorted. A node `.ic` (`CircuitBuilder::SetInitialVoltage()`) is held at $`t = 0`$ by a stiff Norton source ($`10^9\text{ S}`$), while `.nodeset` acts as a released initial guess ([`dc_analysis.md`](./dc_analysis.md), 1.7).
- **Initial conditions (`uic`):** skips the operating point; capacitors and inductors start from their `IC` values (or node `.ic` differences via `CapacitorDevice::TakeInitialVoltageFrom()`), and uninitialized reactive elements start at zero.

### 1.6 Kept-Model Live Transient (`LiveSession::ComputeTransient`)
`LiveSession::ComputeTransient` executes transient runs directly on the kept `CompiledCircuit` without recompiling. When starting without `uic` and a prior operating point (`LastSolution`) exists, it seeds the $t = 0$ operating-point solve from that solution (`initial_op`). On entry and exit (`TransientSessionGuard`), `TransientDevice::ResetTransientState()` restores clean integration, latching, and history state across all devices, and `TransientSessionGuard` restores the pre-run values of any `LiveEditableDevice` altered mid-run via `RunMonitor::TakeLiveChanges`, leaving `LastSolution` and the kept model consistent with the circuit.

---

## 2. Benchmark Tables: Analytical Golden vs. `ngspice` vs. `Nodalys`

### 2.1 Step Responses of RC, RL, and Underdamped Series RLC Circuits
- **[`rc_step.csv`](../../tests/reference/rc_step.csv):** $`0 \to 5\text{ V}`$ step into $`R = 1\text{ k}\Omega`$, $`C = 1\text{ }\mu\text{F}`$ ($`\tau = RC = 1\text{ ms}`$, $`\Delta t = 20\text{ }\mu\text{s}`$):

  ```math
  v_C(t) = V_s\left(1 - e^{-t/\tau}\right), \qquad i_C(t) = \frac{V_s}{R}\,e^{-t/\tau}
  ```

- **[`rl_step.csv`](../../tests/reference/rl_step.csv):** $`0 \to 1\text{ V}`$ step into $`R = 10\text{ }\Omega`$, $`L = 10\text{ mH}`$ ($`\tau = L/R = 1\text{ ms}`$, $`\Delta t = 20\text{ }\mu\text{s}`$):

  ```math
  i_L(t) = \frac{V_s}{R}\left(1 - e^{-t/\tau}\right), \qquad v_L(t) = V_s\,e^{-t/\tau}
  ```

- **[`rlc_underdamped.csv`](../../tests/reference/rlc_underdamped.csv):** $`0 \to 10\text{ V}`$ step into $`R = 20\text{ }\Omega`$, $`L = 10\text{ mH}`$, $`C = 1\text{ }\mu\text{F}`$ ($`\alpha = 1000\text{ s}^{-1}`$, $`\omega_0 = 10000\text{ rad/s}`$, $`\omega_d = \sqrt{\omega_0^2 - \alpha^2}`$, $`\Delta t = 10\text{ }\mu\text{s}`$):

  ```math
  v_C(t) = V_s\left[1 - e^{-\alpha t}\left(\cos(\omega_d t) + \frac{\alpha}{\omega_d}\sin(\omega_d t)\right)\right], \qquad i_L(t) = \frac{V_s}{L\omega_d}e^{-\alpha t}\sin(\omega_d t)
  ```

| Circuit / Time | Quantity | Golden (Analytical) | `ngspice` | `ngspice` Error | **`Nodalys`** | **`Nodalys` Error** | Closer to Golden |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | :--- |
| **RC Step** ($t = 1\text{ ms} = 1\tau$) | $`V_C\text{ (V)}`$ | `3.16060279` | `3.16059543` | `7.36e-06` | `3.16029981` | `3.03e-04` | `ngspice` |
| **RC Step** ($t = 2\text{ ms} = 2\tau$) | $`V_C\text{ (V)}`$ | `4.32332358` | `4.32334343` | `1.98e-05` | `4.32323468` | `8.89e-05` | `ngspice` |
| **RC Step** ($`t = 5\text{ ms} = 5\tau`$) | $`V_C\text{ (V)}`$ | `4.96631027` | `4.96631582` | `5.56e-06` | **`4.96630920`** | **`1.06e-06`** | **`Nodalys` (5.2× more accurate)** |
| **RL Step** ($t = 1\text{ ms} = 1\tau$) | $`V_L\text{ (V)}`$ | `0.36787944` | `0.36788595` | `6.51e-06` | `0.36794004` | `6.06e-05` | `ngspice` |
| **RL Step** ($t = 1\text{ ms} = 1\tau$) | $`I_L\text{ (A)}`$ | `0.06321206` | `0.06321141` | `6.51e-07` | `0.06320600` | `6.06e-06` | `ngspice` |
| **RL Step** ($`t = 5\text{ ms} = 5\tau`$) | $`V_L\text{ (V)}`$ | `0.00673795` | `0.00673717` | `7.79e-07` | **`0.00673816`** | **`2.11e-07`** | **`Nodalys` (3.7× more accurate)** |
| **RL Step** ($`t = 5\text{ ms} = 5\tau`$) | $`I_L\text{ (A)}`$ | `0.09932621` | `0.09932628` | `7.79e-08` | **`0.09932618`** | **`2.11e-08`** | **`Nodalys` (3.7× more accurate)** |
| **RLC Underdamped** ($t = 0.31\text{ ms}$, peak) | $`V_C\text{ (V)}`$ | `17.28041170` | `17.27384181` | `6.57e-03` | `17.24243422` | `3.80e-02` | `ngspice` |
| **RLC Underdamped** ($`t = 1.00\text{ ms}`$) | $`V_C\text{ (V)}`$ | `13.36851681` | `13.38489402` | `1.64e-02` | **`13.37265394`** | **`4.14e-03`** | **`Nodalys` (4.0× more accurate)** |
| **RLC Underdamped** ($t = 2.50\text{ ms}$) | $`I_L\text{ (A)}`$ | `-0.00210537` | `-0.00227594` | `1.71e-04` | **`-0.00227580`** | **`1.70e-04`** | Tie (`1.7e-4 A`) |

> [!NOTE]
> **Physical and numerical interpretation of the transient results:**
> - Immediately after the $t = 0$ step ($t = 1\tau$), `ngspice` takes dozens of nanosecond sub-steps across the `PULSE` rise ramp, whereas `Nodalys` takes its initial step in Backward Euler to damp the impulse discontinuity before switching to the 2nd-order Trapezoidal Rule.
> - In the settling and intermediate oscillation regimes ($t = 5\tau$ in RC and RL, and $t = 1.0\text{ ms}$ in the underdamped RLC), **`Nodalys` is 3.7× to 5.2× closer to the closed-form analytical solution** than `ngspice`.

---

### 2.2 Order of Accuracy and Damping of the Two Methods ([`transient_analysis_tests.cpp`](../../nodalys/tests/analyses/transient_analysis_tests.cpp))

With the step held at the output step, halving it divides the error of the RC discharge by about four for both
methods. On a lossless LC ($L = 1\text{ mH}$, $`C = 1\,\mu\text{F}`$), the trapezoidal rule preserves the amplitude.
Gear-2 damps it, leaving about 70 % after nine periods with a step of one twentieth of a period. The adaptive default
takes smaller steps and damps it less. With a switch of $1\text{ G}\Omega$ cutting a 1 A inductor current
($L = 1\text{ mH}$, $`h_{\max} = 1\,\mu`$s), both methods settle the inductor voltage below 1 mV after the switching
transient.

---

### 2.3 Execution Performance ([`nodalys_benchmark_tests.cpp`](../../tests/nodalys_benchmark_tests.cpp))

| Circuit | Nodes | `ngspice` | **`Nodalys`** | Speedup |
| :--- | ---: | ---: | ---: | :---: |
| **RC Ladder (100 nodes, 50 us)** | 101 | 2.297 ms | 8.930 ms | 0.26x *(dense LU)* |
| **RLC Line (50 stages, 100 ns)** | 101 | 2.597 ms | 39.878 ms | 0.07x *(dense LU)* |
| **Ring Oscillator (31 smooth gates)** | 31 | N/A | **69.954 ms** | Autonomous |
