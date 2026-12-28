# Linear Regulators & Charge Pumps

[Back to Models Overview](overview.md) | [Documentation Hub](../README.md)

**imcsim** simulates three-terminal linear voltage regulators (`LINEAR_REGULATOR`) and switched-capacitor DC-DC charge pumps (`CHARGE_PUMP`) natively in **Nodalys**. **ngspice** refuses both parts with a message pointing to Nodalys; exported SPICE netlists emit descriptive `imcsim_linear_regulator` and `imcsim_charge_pump` placeholder subcircuits.

## Linear Voltage Regulators (`LINEAR_REGULATOR`)

Three-terminal fixed and adjustable linear regulators modeling positive (`78Lxx`, `78xx`, `LM317`) and negative (`79xx`) supply rails.

### Terminals & Probes

Terminals in component order: **`IN`**, **`REF`** (`GND` on fixed regulators, `ADJ` on adjustable regulators such as `LM317`), and **`OUT`**. Current probes report all three terminals.

### Equations & Behavior

Let polarity $p = +1$ for positive regulators (`RegulatedVoltage > 0`) and $p = -1$ for negative regulators (`RegulatedVoltage < 0`), with nominal magnitude $V_{\text{nom}} = \lvert \text{RegulatedVoltage} \rvert$. Define:

```math
v_{\text{in}} = p\,(V_{\text{IN}} - V_{\text{REF}}), \qquad
v_{\text{out}} = p\,(V_{\text{OUT}} - V_{\text{REF}}), \qquad
k_{\text{psrr}} = 10^{-\text{PSRR}_{\text{dB}} / 20}
```

- **Target Voltage & Dropout:** Inside regulation, the target follows $`v_{\text{reg}} = V_{\text{nom}} + k_{\text{psrr}}(v_{\text{in}} - (V_{\text{nom}} + V_{\text{do}}))`$. A cancellation-free smooth minimum with $v_{\text{in}} - V_{\text{do}}$ (corner width `20 mV`) transitions into dropout, a smooth maximum with `0 V` keeps output nonnegative, and $`\tanh(v_{\text{in}} / 0.2\text{ V})`$ gates turn-on cleanly at zero supply.
- **Load Regulation & Current Limit:** The pass element sources $`i_{\text{raw}} = (v_{\text{target}} - v_{\text{out}}) / R_{\text{out}}`$, softly limited via `tanh` above `90%` of `CurrentLimit` (width `10%`) and below `-5%` (width `5%`, allowing small reverse sink current), plus a `1 nS` leak conductance so the Jacobian remains nonsingular in deep current limit.
- **Quiescent / Adjust Current:** Draws $`I_q \tanh(v_{\text{in}} / 0.5\text{ V})`$ from `IN` to `REF` (scaled by polarity $p$).
- **Adjustable Regulators (`LM317`):** Connect feedback resistor $R_1$ from `OUT` to `ADJ` and $R_2$ from `ADJ` to ground. The regulated output settles at:

```math
V_{\text{OUT}} = 1.25\text{ V} \left(1 + \frac{R_2}{R_1}\right) + I_{\text{ADJ}} R_2
```

- **Newton Step Limiting:** During DC solving, a custom `Limit()` clamp prevents Newton iterates from jumping across the narrow linear regulation band into `tanh` saturation, scaling floating `REF` (`LM317` `ADJ`) proportionally with `OUT`.
- **Supported Analyses:** Operating Point, DC Sweep, AC Sweep, Transient, Noise, Harmonic Balance, and Pole-Zero.
- **Omitted:** Thermal shutdown, foldback current limiting, frequency-dependent PSRR roll-off, output-capacitor stability poles, and regulator broadband noise.

### Built-In Models

| Model | $V_{\text{reg}}$ (V) | Dropout (V) | $R_{\text{out}}$ ($\Omega$) | $I_{\text{limit}}$ (A) | $I_q$ / $I_{\text{ADJ}}$ | PSRR (dB) | Type |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | :--- |
| `78L15` | `+15.0` | `1.7` | `0.25` | `0.10` | `3.5 mA` | `50` | Fixed (`GND`) |
| `78L12` | `+12.0` | `1.7` | `0.20` | `0.10` | `3.5 mA` | `52` | Fixed (`GND`) |
| `78L05` | `+5.0` | `1.7` | `0.10` | `0.10` | `3.0 mA` | `55` | Fixed (`GND`) |
| `7815` | `+15.0` | `2.0` | `0.03` | `1.50` | `5.0 mA` | `60` | Fixed (`GND`) |
| `7812` | `+12.0` | `2.0` | `0.025` | `1.50` | `5.0 mA` | `62` | Fixed (`GND`) |
| `7805` | `+5.0` | `2.0` | `0.015` | `1.50` | `5.0 mA` | `68` | Fixed (`GND`) |
| `7915` | `-15.0` | `2.0` | `0.03` | `1.50` | `3.0 mA` | `60` | Fixed (`GND`) |
| `7912` | `-12.0` | `2.0` | `0.025` | `1.50` | `3.0 mA` | `60` | Fixed (`GND`) |
| `LM317` | `+1.25` | `2.0` | `0.02` | `1.50` | `50 uA` | `65` | Adjustable (`ADJ`) |

Select **`Custom`** in the part editor to override voltage, dropout, output resistance, current limit, quiescent current, PSRR, or the adjustable flag.

## DC-DC Charge Pumps (`CHARGE_PUMP`)

Five-terminal switched-capacitor voltage converters used in 9 V to 18 V headroom pedals and bipolar split-rail supplies.

### Terminals, Topologies & Simulation Modes

Terminals in component order: **`VDD`**, **`GND`**, **`CAP_P`** (`C+`), **`CAP_N`** (`C-`), and **`VOUT`**.

| Option | Values | Behavior |
| :--- | :--- | :--- |
| **Topology** | `DOUBLER` (default) | Voltage doubler targeting $`V_{\text{OUT}} \approx 2 V_{DD} - 2 V_D`$ (e.g., ~17 V from a 9 V supply) |
| | `INVERTER` | Voltage inverter targeting $`V_{\text{OUT}} \approx -V_{DD}`$ |
| **Simulation Mode** | `FAST_AVERAGED` (default) | Continuous averaged model with no switching overhead; ideal for multi-second audio WAV runs, AC sweeps, Harmonic Balance, and Pole-Zero |
| | `SWITCHED` | Two-phase internal oscillator at `SwitchingFrequencyHz` driving external flying and reservoir capacitors with exact half-period breakpoints |

Changing **Topology** or **Simulation Mode** keeps the selected built-in IC model active without switching to `Custom`.

### Model Equations

- **Fast Averaged Mode (`FAST_AVERAGED`):** Uses turn-on gate $`g = \tanh(V_{DD} / 0.2\text{ V})`$ (zero for $V_{DD} \le 0$). The doubler computes a softplus target above `0 V` for $2 V_{DD} - 2 V_D$; the inverter targets $-g V_{DD}$. Current leaves `VOUT` through `OutputResistance`, smoothly limited between `+0.90` and `-0.05` of `MaxOutputCurrent` (plus a `1 nS` leak conductance), and reflects onto `VDD` with factor `2` (doubler) or `1` (inverter) plus quiescent current $`I_q \tanh(V_{DD} / 0.2\text{ V})`$. Unused flying-capacitor pins carry a `1 uS` bleed conductance to `GND`.
- **Switched Mode (`SWITCHED`):** Flips phase every $`T / 2 = 1 / (2 f_{\text{sw}})`$ using exact transient breakpoints. In `DOUBLER` mode, two smooth rectifier diodes (`DiodeDrop`, on-resistance `SwitchResistance`) charge `C+` and `VOUT` while `C-` alternates between `GND` and `VDD`. In `INVERTER` mode, `C+` switches between `VDD` and `GND` while `C-` alternates between `GND` and `VOUT`. Off switches and unloaded `VOUT` bleed use `1e-7 S`. External flying and reservoir capacitors are required for energy transfer and ripple smoothing.
- **Analysis Compatibility:** `FAST_AVERAGED` supports OP, DC, AC, Transient, Noise, Harmonic Balance, and Pole-Zero. `SWITCHED` supports OP, DC, AC (frozen at phase `0`), Transient, and Noise, and is refused by Harmonic Balance and Pole-Zero.
- **Omitted:** External oscillator sync/shutdown pins, capacitor ESR effects inside the IC model, thermal limits, and switching EMI radiation.

### Built-In Models

| Model | $f_{\text{sw}}$ (kHz) | $R_{\text{out}}$ ($\Omega$) | $R_{\text{sw}}$ ($\Omega$) | $V_D$ (V) | $I_q$ | $I_{\max}$ (mA) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `LT1054` | `25` | `15` | `4` | `0.45` | `2.5 mA` | `100` |
| `TC1044SCPA` | `10` | `65` | `20` | `0.35` | `160 uA` | `25` |
| `MAX1044` | `10` | `75` | `25` | `0.35` | `200 uA` | `20` |

Select **`Custom`** in the part editor to override oscillator frequency, averaged output resistance, switch resistance, diode drop, quiescent current, or maximum output current.
