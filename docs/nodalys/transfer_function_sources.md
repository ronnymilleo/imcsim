# Transfer-Function Sources (`LAPLACE` $`H(s)`$ and `ZDOMAIN` $`H(z)`$)

**Implementation files:**
- [`nodalys/include/nodalys/types.h`](../../nodalys/include/nodalys/types.h) (`LaplaceSourceParameters`, `ZDomainSourceParameters`)
- [`nodalys/include/nodalys/circuit_builder.h`](../../nodalys/include/nodalys/circuit_builder.h) / [`circuit_builder_transfer_functions.cpp`](../../nodalys/src/api/circuit_builder_transfer_functions.cpp) (`AddLaplaceVoltage`, `AddLaplaceCurrent`, `AddZDomainVoltage`, `AddZDomainCurrent`)
- [`nodalys/src/devices/sources/laplace_device.h`](../../nodalys/src/devices/sources/laplace_device.h) / [`laplace_device.cpp`](../../nodalys/src/devices/sources/laplace_device.cpp) (`LaplaceSourceDevice`)
- [`nodalys/src/devices/sources/z_domain_device.h`](../../nodalys/src/devices/sources/z_domain_device.h) / [`z_domain_device.cpp`](../../nodalys/src/devices/sources/z_domain_device.cpp) (`ZDomainSourceDevice`)
- [`nodalys/src/parser/syntax/laplace_expression.h`](../../nodalys/src/parser/syntax/laplace_expression.h) / [`laplace_expression.cpp`](../../nodalys/src/parser/syntax/laplace_expression.cpp) (`ParseLaplaceExpression`)
- [`nodalys/src/parser/syntax/transfer_function_parser.h`](../../nodalys/src/parser/syntax/transfer_function_parser.h) / [`transfer_function_parser.cpp`](../../nodalys/src/parser/syntax/transfer_function_parser.cpp)
- [`nodalys/src/parser/sources/transfer_function_sources.h`](../../nodalys/src/parser/sources/transfer_function_sources.h) / [`transfer_function_sources.cpp`](../../nodalys/src/parser/sources/transfer_function_sources.cpp)
- [`app-core/circuit/components/transfer_function_block.h`](../../app-core/circuit/components/transfer_function_block.h) / [`transfer_function_block.cpp`](../../app-core/circuit/components/transfer_function_block.cpp) (`LaplaceBlock`, `ZDomainBlock` in `imcsim`)
- [`nodalys/tests/devices/laplace_device_tests.cpp`](../../nodalys/tests/devices/laplace_device_tests.cpp), [`z_domain_device_tests.cpp`](../../nodalys/tests/devices/z_domain_device_tests.cpp), [`transfer_function_parser_tests.cpp`](../../nodalys/tests/parser/transfer_function_parser_tests.cpp)

---

## 1. Continuous-Time Laplace Sources $`H(s)`$

A Laplace transfer-function source implements a linear voltage-controlled voltage (`E`) or current (`G`) source governed by a proper rational transfer function in ascending powers of $s$:

```math
H(s) = \frac{\sum_{k=0}^{m} b_k s^k}{\sum_{k=0}^{n} a_k s^k}, \qquad m \le n, \; a_n \ne 0.
```

At compile time (`CircuitCompiler::Lower`), trailing exact zeros are stripped from the denominator, improper transfer functions ($m > n$) are refused with a clear diagnostic, and the monic normalized form separates the direct feedthrough $d = b_n / a_n$:

```math
H(s) = d + \frac{\sum_{k=0}^{n-1} c_k s^k}{s^n + \sum_{k=0}^{n-1} \tilde{a}_k s^k}, \qquad c_k = \frac{b_k}{a_n} - d\,\tilde{a}_k.
```

### Controllable Canonical MNA State-Space Realization

For $n \ge 1$, the device allocates $n$ internal MNA state unknowns $`x_0, \dots, x_{n-1}`$:

- **State derivative rows ($`k = 0, \dots, n-2`$):** $`\dot{x}_k - x_{k+1} = 0`$
- **Input row ($k = n - 1$):** $`\dot{x}_{n-1} + \sum_{k=0}^{n-1} \tilde{a}_k x_k - (v_{\text{ctrl+}} - v_{\text{ctrl-}}) = 0`$
- **Output:** $`y = d (v_{\text{ctrl+}} - v_{\text{ctrl-}}) + \sum_{k=0}^{n-1} c_k x_k`$

Because each $`\dot{x}_k`$ stamps directly via `MakeCompanion` / `AdvanceHistory` in `.tran` (supporting Backward Euler, Trapezoidal, and Gear-2 with step rollback) and stamps `1.0` on `(state_unknown[k], state_unknown[k])` in `StampAc`, `LaplaceSourceDevice` is exact in **DC**, **AC**, **S-Parameters**, **Noise**, **Pole-Zero** (placing exact complex poles and zeros), **Harmonic Balance**, and **Transient**. Closed-loop integrators ($a_0 = 0$) solve DC cleanly whenever embedded in feedback.

### SPICE Netlist & Subcircuit Syntax

Both netlists (`ParseNetlist`) and `.subckt` text (`AddSubcircuitText`) accept `E`/`G` `LAPLACE` in either form, supporting `s`, `s^k`, `s**k`, `+`, `-`, `*`, `/`, parentheses, SPICE engineering suffixes (`1k`, `10n`, `1meg`), and `.param` substitution:

```spice
E1 out+ out- LAPLACE {V(in+, in-)} = {1 / (1 + s/1k)}
E2 out+ out- in+ in- LAPLACE {(s + 100) / (s^2 + 2*s + 100)}
G1 out+ out- in+ in- LAPLACE {1m / (1 + s/10k)}
```

---

## 2. Discrete-Time Z-Domain Sources $`H(z)`$

A Z-domain source implements a discrete-time rational transfer function sampled at uniform rate $f_s = 1 / T_s$ with zero-order hold (ZOH):

```math
H(z) = \frac{\sum_{k=0}^{m} b_k z^{-k}}{\sum_{k=0}^{n} a_k z^{-k}}, \qquad a_0 \ne 0.
```

- **DC:** Evaluates $`H(1) = \sum b_k / \sum a_k`$ (or uses the un-divided branch relation when $\sum a_k = 0$, allowing closed-loop discrete accumulators to solve DC while open-loop accumulators fail cleanly).
- **Frequency Domain (AC, SP, Noise, HB):** `StampFrequencyDelta` stamps $`H(e^{j\omega T_s}) - H(1)`$ with $z^{-1} = e^{-j\omega T_s}$ (including exact Nyquist behavior at $f = f_s / 2$).
- **Transient:** Schedules exact breakpoints at sample instants $t_k = k T_s$, evaluates a Direct Form II Transposed difference equation at each sample instant, holds the output with zero-order hold between samples, and commits/rolls back state only via `AcceptStep` / `RejectStep` so rejected Newton or adaptive LTE steps never corrupt filter history.
- **Pole-Zero:** `SupportsPoleZero()` returns `false` because discrete-time $z$-plane systems have no finite $s$-plane eigenvalue pencil.

### SPICE Netlist Syntax

```spice
E1 out+ out- in+ in- ZDOMAIN FS=10k NUM=(0.5, 0.5) DEN=(1)
G1 out+ out- in+ in- ZDOMAIN FS=10k NUM=(0.2m) DEN=(1, -0.8)
```
