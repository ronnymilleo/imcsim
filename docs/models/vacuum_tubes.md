# Vacuum Tubes

Back to [Simulation Models Overview](overview.md).

**imcsim** simulates vacuum tubes natively in **Nodalys** using the smooth Norman Koren compact model with positive-grid conduction and inter-electrode capacitances. **ngspice** refuses vacuum tube parts with a clear message pointing to Nodalys.

## Triode (`Triode`)

Terminals in component order: **Plate (`P`)**, **Grid (`G`)**, **Cathode (`K`)**. Current probes report `VT1.P`, `VT1.G`, and `VT1.K`, summing the core device and its inter-electrode capacitances.

### Plate Current & Grid Conduction

For $V_{pk} > 0$:

$$
r = \sqrt{K_{vb} + V_{pk}^2}, \qquad
u = K_p \left(\frac{1}{\mu} + \frac{V_{gk}}{r}\right), \qquad
E_1 = \frac{V_{pk}}{K_p}\,\operatorname{softplus}(u)
$$

$$
I_p = \frac{2}{K_{g1}} E_1^{E_x} + g_{\min} V_{pk}
$$

For $V_{pk} \le 0$, plate current falls smoothly to $g_{\min} V_{pk}$ with $g_{\min} = 10^{-12}\text{ S}$. Grid-to-cathode conduction turns on smoothly above $V_{gk} = 0\text{ V}$ with thermal smoothing width $V_t = 0.05\text{ V}$:

$$
I_g = \frac{V_t\,\operatorname{softplus}(V_{gk} / V_t)}{R_{gi}} + g_{\min} V_{gk}
$$

Inter-electrode capacitances $C_{gp}$, $C_{gk}$, and $C_{pk}$ are stamped as linear `CapacitorDevice` elements around the core device, capturing the Miller effect in AC, transient, and harmonic balance runs.

### Noise Model

In `.noise` analyses, the triode adds Van der Ziel equivalent plate shot noise ($4 k_B T \cdot 2.5\,g_m$) and thermal noise from the differential grid conductance ($4 k_B T\,g_{gk}$).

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
