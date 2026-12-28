# Parts & Configuration

Back to [Editor](editor.md).
For underlying device equations, model cards, and parameter tables, see [Simulation Models](../models/overview.md).

## Component Fidelity (Ideal vs Real)

Diodes, Zener diodes, LEDs, BJTs, MOSFETs/VDMOS, and op-amps support per-part **Real** (default) and **Ideal**
fidelity levels while preserving your chosen model:

- **Switching fidelity**: Toggle **Fidelity** (`Real` / `Ideal`) in the part's properties, or right-click a part
  (or multi-selection) and pick **Switch to Ideal** / **Switch to Real**.
- **Schematic indicator**: Ideal semiconductors display `<model> (ideal)` on the canvas; op-amps switch between the
  ideal single-pole GBW stage and the real Boyle macromodel.
- **What Ideal strips** (while keeping your selected real/library model intact for switching back):
  - *Diodes / LEDs*: strips `RS`, `CJO`, and `TT` with a sharp junction (`N=0.05`). *Zeners* retain `BV` breakdown
    regulation.
  - *BJTs*: strips Early effect (`VAF`), high-current roll-off (`IKF`), `ISE`, terminal resistances, capacitances,
    and `TF`, keeping `IS`, `BF`, and `BR`.
  - *MOSFETs / VDMOS*: strips `LAMBDA`, `RD`/`RS`, gate/Miller/overlap capacitances, `RG`, and body parasitics,
    keeping `VTO` and `KP`.
  - *Op-amps*: strips input bias current, slew rate, output resistance, and current limit, leaving a 100 dB
    single-pole stage with supply-rail clipping and editable **GBW** (`1 MHz` default).

See [Semiconductors & Op-Amps](../models/semiconductors_and_opamps.md) for full parameter tables and ready-model
datasheets.

## Potentiometers & Switches

- **Potentiometer & Dual-Gang Potentiometer**: Value sets total end-to-end resistance per track; **Wiper** slider
  sets tap position from `0%` (terminal 1) to `100%` (terminal 2), and **Taper** selects **Linear (B)**,
  **Logarithmic (A)**, **Reverse-log (C)**, or **S-curve (W)** (shown as `A` / `C` / `W` in the canvas label).
  `DUAL_POTENTIOMETER` provides two matched tracks (`(A1, A2, W1, B1, B2, W2)`) moving together on one shared wiper.
  During a live run, scroll the mouse wheel over the part or its **Wiper** field to step by 5% without stopping the
  simulation.
- **Mechanical Switch & Push Button**: Switches start open with a **Closed** checkbox. Push buttons default to
  **Normally open** and support a **Normally closed** toggle, press-and-hold in live mode, and an optional **Timed
  press** window (`PressTime` / `ReleaseTime`, default `0.05 s` to `0.15 s`) for deterministic transient actuation on
  both Nodalys and ngspice.
- **Changeover Switches (`SPDT` / `DPDT` / `3PDT`)**: Start on **Throw A** and select **Throw A** or **Throw B** in
  properties (all poles switch together). `SPDT` and `DPDT` also offer a **Center-off (`On-Off-On`)** toggle that
  cycles `Throw A -> Off -> Throw B` with both throws open in the middle position; `3PDT` provides three ganged poles
  for true-bypass pedals with status LED switching. During a live run, click the switch on the canvas or change its
  position in properties to flip routing immediately (Nodalys updates contacts in place).
- **Voltage-Controlled Switch & Relay**: Both draw open since they actuate dynamically. Configure threshold,
  hysteresis, and on/off resistances on a V-switch, or coil and contact ratings on a relay. See [Passive Parts &
  Sources](../models/passive_and_sources.md).

## Initial Conditions & Markers

| Feature | Placement & Symbol | Behavior (without `Initial` fields) | Behavior (with `Initial` fields / `uic`) | Analyses Affected |
|---|---|---|---|---|
| **Initial** field (`C` / `L`) | Part property beside value | *(Not active)* | Enables `uic` (skips OP); forces `C` voltage / `L` current; empty `C`/`L` start at `0` | Transient only (logs warning) |
| **Initial Voltage (`IC`)** | Square marker (`IC 2.5V`) | Holds node during initial OP solve, then releases for $t > 0$ | Sets initial voltage on connected capacitors lacking their own `Initial` field | Transient only |
| **Nodeset (`NS`)** | Diamond marker (`NS 2.5V`) | Starting guess for OP Newton solve, then released (picks state in latches/bistables) | Ignored in `uic` transients | OP, non-`uic` transient, DC sweep (1st point), HB, small-signal |

- **Placement rules**: Ground cannot take `IC` or `NS`, each marker requires a connected part, and two markers on
  the same node must agree. Inside a block body, a marker applies to every instance; on a block pin, it applies to
  the external net.
- **Engine note**: Both engines interpret `IC` and `NS` identically, except ngspice disables **Transfer function**
  on circuits containing a `Nodeset` (Nodalys runs it).

## Power Semiconductors & Fuses

- **Fuses**: Choose a preset (`100 mA`, `500 mA`, `1 A`, `5 A` fast, `1 A` slow-blow) or set rated current, melting
  $I^2t$, cold/blown resistance, and cooling time constant. Fuses start closed in OP, AC, and DC sweeps; during a
  transient, exceeding the thermal limit opens the fuse permanently, draws a break gap on the symbol, and logs the
  blow time (fuses inside blocks still simulate, without canvas breaks/warnings).
- **JFET (`NJF` / `PJF`)**: Drain (`1`), Gate (`2`), Source (`3`). Ships with `J201`, `2N5457`, `2N5458`, and
  `BF245B` (`NJF`) plus `J175` and `2N5460` (`PJF`), supports custom Shichman-Hodges parameters and **Ideal** / **Real**
  fidelity on both Nodalys and ngspice, and probes `J1.D`, `J1.G`, and `J1.S`.
- **IGBT**: Collector (`1`), Gate (`2`), Emitter (`3`). Includes `600V 30A` and `1200V 40A` presets (with
  co-packaged diode) or custom datasheet values ($`V_{GE(\text{th})}`$, $g_{fs}$, $V_0 + R_{CE} I_C$, capacitances,
  tail share/$`\tau`$, diode $V_F$).
- **Vacuum tube triode (`VT`)**: Plate (`1`), Grid (`2`), Cathode (`3`). Uses the Norman Koren model natively on
  Nodalys with `12AX7`, `12AU7`, `12AT7`, and `6SN7` presets or custom parameters ($\mu$, $E_x$, $K_{g1}$, $K_p$,
  $K_{vb}$, $R_{gi}$, $C_{gp}$, $C_{gk}$, $C_{pk}$), smooth positive-grid conduction, warm filament glow overlay, and
  probes `VT1.P`, `VT1.G`, and `VT1.K`.
- **Vacuum tube pentode (`VT`)**: Plate (`1`), Control Grid (`2`), Screen Grid (`3`), Cathode (`4`). Uses the Norman
  Koren pentode / beam-tetrode model natively on Nodalys with `EL34`, `6L6GC`, `EL84`, and `6V6GT` presets or custom
  parameters ($\mu$, $E_x$, $K_{g1}$, $K_{g2}$, $K_p$, $K_{vb}$, $R_{gi}$, $C_{g1p}$, $C_{g1k}$, $C_{pk}$, $C_{g2k}$),
  plate knee roll-off, warm filament glow overlay, and probes `VT1.P`, `VT1.G1`, `VT1.G2`, and `VT1.K`.
- **SCR, TRIAC, GTO & DIAC**: Reference gate drives to **cathode / MT1** so gate current returns properly. TRIACs
  fire in all four quadrants; GTOs also turn off on negative gate current $\ge I_{GQ}$; DIACs break over
  symmetrically at $V_{BO}$. Optional `IH tempco` (Nodalys only) scales holding current with temperature.

| Part | Terminals (`1` / `2` / `3`) | Nodalys | ngspice | Model Reference |
|---|---|---|---|---|
| **Fuse** | Contact / Contact | Supported | Supported | [Passive & Sources](../models/passive_and_sources.md) |
| **JFET (`NJF` / `PJF`)** | Drain / Gate / Source | Supported | Supported | [Semiconductors & Op-Amps](../models/semiconductors_and_opamps.md) |
| **IGBT** | Collector / Gate / Emitter | Supported | Refused | [Semiconductors & Op-Amps](../models/semiconductors_and_opamps.md) |
| **Triode (`VT`)** | Plate / Grid / Cathode | Supported | Refused | [Vacuum Tubes](../models/vacuum_tubes.md) |
| **Pentode (`VT`)** | Plate / Control Grid / Screen Grid / Cathode | Supported | Refused | [Vacuum Tubes](../models/vacuum_tubes.md) |
| **SCR** | Anode / Cathode / Gate | Supported | Supported | [Semiconductors & Op-Amps](../models/semiconductors_and_opamps.md) |
| **TRIAC** | MT2 / MT1 / Gate | Supported | Refused | [Semiconductors & Op-Amps](../models/semiconductors_and_opamps.md) |
| **GTO** | Anode / Cathode / Gate | Supported | Refused | [Semiconductors & Op-Amps](../models/semiconductors_and_opamps.md) |
| **DIAC** | MT2 / MT1 | Supported | Refused | [Semiconductors & Op-Amps](../models/semiconductors_and_opamps.md) |

## Transformers, Transmission Lines & Touchstone

- **Transformers**: Main value sets primary inductance; properties configure turns ratio, coupling $k$, and winding
  resistances. Give the secondary winding a DC path to ground so the solver remains non-singular. See [Passive &
  Sources](../models/passive_and_sources.md).
- **Transmission lines**: Four-terminal coaxial symbol (Port 1: center `1`, shield `2`; Port 2: center `3`, shield
  `4`). Properties set $Z_0$, delay, and loss terms (DC $R$, skin $R$ at reference frequency, DC $G$, loss tangent)
  and show the quarter-wave frequency. Click **From geometry...** to calculate all parameters from microstrip,
  stripline, or coax dimensions (`1.6m` = 1.6 mm), $\varepsilon_r$, $\tan\delta$, $\sigma$, and length. *Nodalys
  only*: lossless runs in all analyses except pole-zero; lossy skips transient and pole-zero.
- **Touchstone blocks (`.s1p`, `.s2p`)**: Click **Load .s1p/.s2p file...** to embed Touchstone v1 S-parameters
  inside the schematic (no external file needed afterward). *Nodalys only*: runs in all analyses except transient
  and pole-zero, interpolating magnitude and phase between points, holding edge values outside the band, and using
  the real part of the first point at DC. See [RF & Digital](../models/rf_and_digital.md).

## Sources & Digital Parts

- **PWL sources**: Enter `(time, value)` points as text or click **Import CSV...** / **Import WAV...** (scaled to
  **Peak**). Points save inside the schematic; tables over 64 points summarize with **Reset points**. See
  [Passive & Sources](../models/passive_and_sources.md) and the [Audio WAV Tutorial](../audio_tutorial.md).
- **Logic gates & flip-flops**: Thresholds are 70% (high) and 30% (low) of **Logic level**; unconnected inputs read
  `0`. `AND`, `OR`, `NAND`, `NOR`, `XOR`, and `XNOR` support **Inputs** from `2` to `8`. Increasing inputs extends
  the body downward and shifts the centered output pin (redraw its wire); decreasing removes bottom pins and leaves
  loose wires. Multi-input `XOR` is high for an odd number of high inputs.
- **Clock**: One-terminal pulse source (frequency, duty cycle `%`, logic level, start delay). Automatically chooses
  sharp rise/fall edges across frequencies; nonzero start delay holds the clock low until the first rising edge.
- **Logic input / output & 7-segment display**: **Logic input** (`High` checkbox) drives a net to logic level or `0
  V`. **Logic output** and **7-segment display** (`a–g` clockwise + center) read net levels (`1`, `0`, or `X`
  between 30%–70%) without loading the circuit.
- **Groundless digital circuits**: Circuits built solely from logic gates, flip-flops, logic blocks, clocks, logic
  inputs/outputs, 7-segment displays, and `VCC` simulate without a Ground symbol or output load; add Ground once
  any analog part is present. See [RF & Digital](../models/rf_and_digital.md).

## Ready Analog Blocks

- **Operational transconductance amplifier (`OTA`)**: Six-terminal current-output amplifier (`IN+`, `IN-`, `I_ABC`,
  `VDD`, `VEE`, `OUT`) simulated natively on **Nodalys** (`ngspice` refuses it). Ships with `LM13700`, `CA3080`, and
  `CA3094` presets plus `Custom` parameters. Toggle **Linearizing diodes** to widen the linear input range by ~3x
  without leaving the selected preset. See [Operational Transconductance Amplifiers](../models/ota.md).
- **Bucket-brigade delay line (`BBD`)**: Six-terminal analog delay line (`IN`, `CV`/`CLK`, `VDD`, `GND`, `OUT1`,
  `OUT2`) simulated natively on **Nodalys** (`ngspice` refuses it). Ships with `MN3007`, `MN3207`, `MN3005`,
  `MN3205`, `MN3008`, `MN3208`, and `SAD1024` presets plus `Custom` parameters. Supports **Internal VCO (`CV`)**
  mode (control voltage sweeps clock frequency linearly between `MinClockHz` and `MaxClockHz`) and **External
  Clock (`CLK`)** mode (shifts on hysteretic clock edges). Dual outputs alternate phases with opposite-phase clock
  bleed so a trimpot between `OUT1` and `OUT2` cancels feedthrough. Bias `IN` near `BiasRatio * VDD` so the signal
  sits inside the soft-clipping window. See [Bucket-Brigade Delay Lines](../models/bbd.md).
- **BBD clock driver (`BBD_CLOCK_DRIVER`)**: Seven-terminal two-phase clock generator/driver (`OSC`, `MOD`, `VDD`,
  `GND`, `CP1`, `CP2`, `VGG`) simulated natively on **Nodalys** (`ngspice` refuses it). Ships with `MN3101` (PMOS
  BBDs) and `MN3102` (NMOS BBDs) presets plus `Custom` parameters. **Fast CV** mode maps `MOD` to complementary DC
  control voltages on `CP1`/`CP2`; **Two-Phase Clock** mode runs a Schmitt RC oscillator on `OSC` with exact edge
  events. See [Bucket-Brigade Delay Lines](../models/bbd.md).
- **Dual compander (`COMPANDER`)**: Six-terminal gain-control section (`IN`, `CRECT`, `VDD`, `GND`, `OUT`, `VREF`)
  simulated natively on **Nodalys** (`ngspice` refuses it). Ships with `NE570`, `SA571`, and `V571` presets plus
  `Custom` parameters. Switch **Mode** between **Compressor (2:1)** and **Expander (1:2)** without changing the
  selected model; attach an external timing capacitor (typically `1 uF`) from `CRECT` to `GND`. See
  [Bucket-Brigade Delay Lines](../models/bbd.md).
- **Analog voltage comparator (`COMPARATOR`)**: Five-terminal comparator (`IN+`, `IN-`, `VDD`, `VEE`, `OUT`) simulated
  natively on **Nodalys** (`ngspice` refuses it). Ships with `LM311` (open-collector, 165 ns), `LM393` (open-collector,
  300 ns, low power), and `TLV3501` (push-pull, 4.5 ns, 6 mV built-in hysteresis) presets plus `Custom` parameters.
  Toggle **Output stage** between **Open-collector** and **Push-pull** without changing the selected model. See
  [Semiconductors & Op-Amps](../models/semiconductors_and_opamps.md).
- **Linear voltage regulator (`LINEAR_REGULATOR`)**: Three-terminal regulator (`IN`, `GND`/`ADJ`, `OUT`) simulated
  natively on **Nodalys** (`ngspice` refuses it). Ships with fixed positive (`78L15`, `78L12`, `78L05`, `7815`,
  `7812`, `7805`), fixed negative (`7915`, `7912`), and adjustable (`LM317`, pin labeled `ADJ`) presets plus `Custom`
  parameters. See [Power ICs](../models/power_ics.md).
- **DC-DC charge pump (`CHARGE_PUMP`)**: Five-terminal switched-capacitor converter (`VDD`, `GND`, `C+`, `C-`,
  `VOUT`) simulated natively on **Nodalys** (`ngspice` refuses it). Ships with `LT1054`, `TC1044SCPA`, and `MAX1044`
  presets plus `Custom` parameters. Pick **Doubler (2x VDD)** or **Inverter (-VDD)** topology and **Fast Averaged**
  (default for audio/AC/HB) or **Switched (Oscillator)** simulation mode (requires external flying and reservoir
  capacitors). See [Power ICs](../models/power_ics.md).
- **555 timer (`TIMER_555`)**: 8-pin NE555 analog macromodel with `VCC` (top), `GND` (bottom), `TRIG`, `THRES`,
  `CTRL`, `RESET` (left), `OUT`, and `DISCH` (right). Inside, a 3 x 5 kOhm divider sets the 2/3 and 1/3 supply
  thresholds relative to the `GND` pin, two smooth comparators drive an SR latch with active-low `RESET` override
  (threshold 0.7 V above `GND`), and smooth behavioral switches implement the push-pull `OUT` and open-drain `DISCH`
  stages (10 Ohm on, 100 MOhm off). Runs cleanly on both Nodalys and ngspice. In astable circuits, set the timing
  capacitor's **Initial** voltage to `0` so transient runs start cleanly with `uic`.
