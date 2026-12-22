# S-Parameter Blocks (Touchstone Data)

**Implementation files:**
- [`nodalys/src/devices/passive/s_parameter_block_device.h`](../../nodalys/src/devices/passive/s_parameter_block_device.h) / [`s_parameter_block_device.cpp`](../../nodalys/src/devices/passive/s_parameter_block_device.cpp) (`SParameterBlockDevice`)
- [`nodalys/src/devices/passive/s_parameter_table.h`](../../nodalys/src/devices/passive/s_parameter_table.h) / [`s_parameter_table.cpp`](../../nodalys/src/devices/passive/s_parameter_table.cpp) (interpolation, edge rule, DC matrix)
- [`nodalys/src/compiler/circuit_lowering.cpp`](../../nodalys/src/compiler/circuit_lowering.cpp) (`Lower(const SParameterBlockSpec &)`)
- [`nodalys/src/parser/syntax/touchstone_parser.h`](../../nodalys/src/parser/syntax/touchstone_parser.h) / [`touchstone_parser.cpp`](../../nodalys/src/parser/syntax/touchstone_parser.cpp) (standalone Touchstone version 1 parser in `Nodalys`)
- [`nodalys/src/parser/netlist/netlist_elements.cpp`](../../nodalys/src/parser/netlist/netlist_elements.cpp) (`S<name> ... FILE=<path>` netlist element parsing)
- [`app-core/simulation/touchstone_import.cpp`](../../app-core/simulation/touchstone_import.cpp) / [`touchstone_export.cpp`](../../app-core/simulation/touchstone_export.cpp) / [`touchstone_format.cpp`](../../app-core/simulation/touchstone_format.cpp) (Touchstone version 1 reader, writer and the format they share, in `imcsim`)
- [`nodalys/tests/devices/s_parameter_block_tests.cpp`](../../nodalys/tests/devices/s_parameter_block_tests.cpp)
- [`nodalys/tests/parser/touchstone_netlist_tests.cpp`](../../nodalys/tests/parser/touchstone_netlist_tests.cpp)

---

## 1. Formulation

An $N$-port block holds a table of scattering matrices $`S(f_k)`$ at increasing frequencies $f_k$, every port referred to
one real impedance $Z_0$ and to one shared reference terminal. It is added with
`CircuitBuilder::AddSParameterBlock(name, port_nodes, reference, params)` or in a SPICE netlist as:

```spice
S<name> <p1> [<p2> ... <pN>] <ref> FILE=<path>
```

Lines starting with `S` are disambiguated from voltage-controlled switches (`S<name> a b cp cn <model>`) by the
presence of a `FILE=` token (case-insensitive key, with optional single or double quotes around `<path>`). Relative
paths resolve against the netlist file's directory when parsed from a file via `ParseNetlist(..., base_directory)` or
the `nodalys` CLI. The Touchstone version 1 parser (`ParseTouchstone` in `touchstone_parser.cpp`) reads `.s1p`,
`.s2p` (`S11 S21 S12 S22` mapped to row-major), and `.sNp` ($N \ge 3$) files with option line
`# [HZ|KHZ|MHZ|GHZ] [S] [MA|DB|RI] [R <ohms>]` (defaults `GHZ S MA R 50`), strips `!` comments, skips trailing
two-port Touchstone v1 noise rows, and rejects non-`S` parameters, Touchstone 2.0 `[...]` keywords, port-count
mismatches against the `.sNp` extension, non-positive reference impedances, and non-increasing or negative frequencies.
The matrices are stored row by row.

The device allocates one branch current $i_k$ per port, positive into its positive terminal. With the power waves
$`a = (v + Z_0 i)/(2\sqrt{Z_0})`$ and $`b = (v - Z_0 i)/(2\sqrt{Z_0})`$, the definition $b = S a$ gives one row per port:

```math
(I - S)\,v - Z_0\,(I + S)\,i = 0
```

Unlike $`Y = (I - S)(I + S)^{-1}/Z_0`$ or $`Z = Z_0 (I + S)(I - S)^{-1}`$, this form exists for every matrix: an ideal
through ($S_{21} = S_{12} = 1$), a short ($S_{11} = -1$) and an open ($S_{11} = 1$) give a regular MNA matrix. Measured
filters come close to a through in their pass band, where an admittance stamp would be ill-conditioned.

## 2. Frequency Rule

| Frequency | Matrix used |
|---|---|
| between two points | each entry interpolated linearly in magnitude and in phase, the phase taking the shorter way around (unwrapped) |
| below the first point (in AC, S-parameters, noise, HB harmonics) | the first matrix, held |
| above the last point | the last matrix, held |
| DC (operating point, DC sweep, `.tf`, `.sens`, HB DC term) | $`\operatorname{Re} S(f_1)`$, the real part of the first matrix |

Magnitude and phase interpolation keeps the magnitude of a delay-like entry between points, which interpolating real
and imaginary parts would shrink. Holding the edges keeps harmonic balance usable when harmonics pass the end of the
table. A real DC matrix is required by the real DC solve; the real part is the measured DC when the table starts at
0 Hz, and otherwise the nearest real network (a series capacitor's $S_{21}$ near $90^\circ$ falls toward zero).

The DC stamp uses $`\operatorname{Re} S(f_1)`$; `StampFrequencyDelta()` adds $`-(S(\omega) - S_{\text{DC}})`$ on the
voltage columns and $`-Z_0 (S(\omega) - S_{\text{DC}})`$ on the branch columns, so `.ac`, `.sp`, `.noise`, `.sens ... ac`
and `.hb` all see the exact interpolated matrix at their frequency.

## 3. Noise

The block adds the thermal noise of a passive network at the run temperature (Bosma): the noise waves have correlation
$`k T\,(I - S S^H)`$ per hertz, enter row $k$ as $`2\sqrt{Z_0}\,b_k`$, and give the output density

```math
S_{v,\text{out}} = 4 k T Z_0\; \lambda^T (I - S S^H)\, \overline{\lambda}
```

with $\lambda$ the adjoint at the port rows. Slightly active measured data, where the form is negative, adds none.

## 4. Refusals

- **Transient** refuses the block (`TransientUnsupportedReason()`): a frequency table has no time-domain model without a
  rational fit or a convolution, which this block does not attempt.
- **Pole-zero** refuses it (`SupportsPoleZero()` is false): tabulated data has no finite set of poles and zeros.
- `Build()` refuses a table without points, with frequencies that are negative or do not increase, with matrices that do
  not have $N^2$ entries, with non-finite values, or with a reference impedance that is not positive.

## 5. Verification

[`s_parameter_block_tests.cpp`](../../nodalys/tests/devices/s_parameter_block_tests.cpp) checks that a block made from
the `.sp` sweep of an LC low-pass gives the sweep back at its points (within $10^{-9}$), the interpolation across a phase
wrap and the held edges, $S_{21}$ in an AC sweep, the DC rule, a through, a short and an open at DC, the noise of a
resistive T attenuator against its resistors (within $10^{-9}$ relative), harmonic balance at each harmonic against
$b_2 = S_{21} a_1$ with a diode clipping the input, and the refusals.
