# Vacuum Tubes

Back to [Simulation Models Overview](overview.md).

**imcsim** simulates vacuum tubes natively in **Nodalys** using the smooth Norman Koren compact model with positive-grid conduction and inter-electrode capacitances. **ngspice** refuses vacuum tube parts with a clear message pointing to Nodalys.

## Triode (`Triode`)

Terminals in component order: **Plate (`P`)**, **Grid (`G`)**, **Cathode (`K`)**. Current probes report `VT1.P`, `VT1.G`, and `VT1.K`, summing the core device and its inter-electrode capacitances.

### Plate Current & Grid Conduction

For $V_{pk} > 0$:

```math
r = \sqrt{K_{vb} + V_{pk}^2}, \qquad
u = K_p \left(\frac{1}{\mu} + \frac{V_{gk}}{r}\right), \qquad
E_1 = \frac{V_{pk}}{K_p}\,\operatorname{softplus}(u)
```

```math
I_p = \frac{2}{K_{g1}} E_1^{E_x} + g_{\min} V_{pk}
```

For $V_{pk} \le 0$, plate current falls smoothly to $g_{\min} V_{pk}$ with $g_{\min} = 10^{-12}\text{ S}$. Grid-to-cathode conduction turns on smoothly above $V_{gk} = 0\text{ V}$ with thermal smoothing width $V_t = 0.05\text{ V}$:

```math
I_g = \frac{V_t\,\operatorname{softplus}(V_{gk} / V_t)}{R_{gi}} + g_{\min} V_{gk}
```

Inter-electrode capacitances $C_{gp}$, $C_{gk}$, and $C_{pk}$ are stamped as linear `CapacitorDevice` elements around the core device, capturing the Miller effect in AC, transient, and harmonic balance runs.

### Noise Model

In `.noise` analyses, the triode adds Van der Ziel equivalent plate shot noise ($`4 k_B T \cdot 2.5\,g_m`$) and thermal noise from the differential grid conductance ($`4 k_B T\,g_{gk}`$).

### Built-In Models

| Model | Equivalent | $\mu$ | $E_x$ | $K_{g1}$ | $K_p$ | $K_{vb}$ | $R_{gi}$ ($\Omega$) | $C_{gp}$ (pF) | $C_{gk}$ (pF) | $C_{pk}$ (pF) | $V_a$ max (V) | $I_a$ max (mA) | $P_a$ max (W) |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `12AX7` | ECC83 | 104.3 | 1.138 | 937.9 | 665.5 | 9332.2 | 2000 | 1.7 | 1.6 | 0.46 | 300 | 8 | 1.2 |
| `12AU7` | ECC82 | 22.0 | 1.325 | 1420.1 | 71.3 | 939.6 | 2000 | 1.5 | 1.6 | 0.40 | 300 | 20 | 2.75 |
| `12AT7` | ECC81 | 60.2 | 1.235 | 525.5 | 503.7 | 10393.5 | 2000 | 1.5 | 2.2 | 0.50 | 300 | 15 | 2.5 |
| `6SN7` | Octal dual triode | 20.1 | 1.290 | 1563.5 | 175.5 | 679.0 | 2000 | 4.0 | 3.0 | 0.70 | 300 | 20 | 5.0 |

The built-in parameters are fitted to manufacturer plate-characteristic curves (Philips 1954 ECC83 and RCA/GE published curves and operating points for 12AU7, 12AT7, and 6SN7).

### Ratings

After `.op` and `.tran`, **imcsim** checks each triode against its peak plate voltage (`Va`), peak plate current (`Ia`), and average plate dissipation (`Pa`).

## Power Pentode / Beam Tetrode (`Pentode`)

Terminals in component order: **Plate (`P`)**, **Control Grid (`G1`)**, **Screen Grid (`G2`)**, **Cathode (`K`)**. Current probes report `VT1.P`, `VT1.G1`, `VT1.G2`, and `VT1.K`, summing the core device and its inter-electrode capacitances.

### Plate, Screen & Control-Grid Currents

For $V_{g2k} > 0$:

```math
u = K_p \left(\frac{1}{\mu} + \frac{V_{g1k}}{V_{g2k}}\right), \qquad
E_1 = \frac{V_{g2k}}{K_p}\,\operatorname{softplus}(u), \qquad
I_{g2} = \frac{2}{K_{g2}} E_1^{E_x} + g_{\min} V_{g2k}
```

For $V_{pk} > 0$, plate current adds the smooth pentode knee factor $`\arctan(V_{pk} / K_{vb})`$:

```math
I_p = \frac{2}{K_{g1}} E_1^{E_x} \arctan\!\left(\frac{V_{pk}}{K_{vb}}\right) + g_{\min} V_{pk}
```

For $V_{pk} \le 0$, plate current falls back to $g_{\min} V_{pk}$. For $V_{g2k} \le 0$, both screen and plate collapse to leakage ($g_{\min} V_{g2k}$ and $g_{\min} V_{pk}$). Control-grid conduction between `G1` and `K` uses the same smooth softplus law as the triode.

Inter-electrode capacitances $C_{g1p}$, $C_{g1k}$, $C_{pk}$, and $C_{g2k}$ are stamped as linear `CapacitorDevice` elements around the core device.

### Noise Model

In `.noise` analyses, the pentode adds Van der Ziel equivalent plate shot noise ($`4 k_B T \cdot 2.5\,g_m`$), screen thermal/partition noise ($`4 k_B T\,g_{22}`$), and control-grid thermal noise ($`4 k_B T\,g_{g1k}`$).

### Built-In Models

Calibrated at $V_a = 250\text{ V}$, $V_{g2} = 250\text{ V}$:

| Model | Equivalent | $\mu$ | $E_x$ | $K_{g1}$ | $K_{g2}$ | $K_p$ | $K_{vb}$ (V) | $C_{g1p}$ (pF) | $C_{g1k}$ (pF) | $C_{pk}$ (pF) | $C_{g2k}$ (pF) | $V_a$ max (V) | $V_{g2}$ max (V) | $I_a$ max (mA) | $P_a$ max (W) | $P_{g2}$ max (W) |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `EL34` | 6CA7 | 12.09 | 1.454 | 793.3 | 3522.0 | 46.3 | 37.3 | 1.1 | 15.0 | 8.0 | 1.0 | 800 | 425 | 150 | 25 | 8 |
| `6L6GC` | Beam tetrode | 8.7 | 1.35 | 1642.2 | 15528.5 | 48 | 12 | 0.6 | 10.0 | 6.5 | 1.0 | 500 | 450 | 150 | 30 | 5 |
| `EL84` | 6BQ5 | 19.0 | 1.35 | 711.0 | 4107.2 | 110 | 15 | 0.5 | 10.8 | 5.5 | 1.0 | 300 | 300 | 65 | 12 | 2 |
| `6V6GT` | Beam tetrode | 9.8 | 1.35 | 2184.8 | 14653.6 | 52 | 20 | 0.7 | 9.5 | 7.5 | 1.0 | 315 | 285 | 70 | 12 | 2 |

`EL34` is fitted to digitized Philips 1958 ($V_{g2} = 250\text{ V}$) plate-characteristic curves; `6L6GC` is calibrated at $V_a = V_{g2} = 250\text{ V}$ and verified against GE $V_{g2} = 400\text{ V}$ curves; `EL84` and `6V6GT` are calibrated at $V_a = V_{g2} = 250\text{ V}$ datasheet operating points.

### Ratings

After `.op` and `.tran`, **imcsim** checks each pentode against peak plate voltage (`Va`), peak screen voltage (`Vg2`), peak plate current (`Ia`), average plate dissipation (`Pa`), and average screen dissipation (`Pg2`).
