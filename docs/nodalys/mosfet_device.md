# MOSFET Device

The MOSFET of `Nodalys` is the SPICE level 1 (Shichman-Hodges) model,
[`MosfetDevice`](../../nodalys/src/devices/semiconductors/mosfet_device.cpp), built with
`CircuitBuilder::AddMosfet(name, drain, gate, source, is_nmos, MosfetParameters)` or from an `M` line whose `.model`
card is `NMOS` or `PMOS`. Its body is tied to the source, as in a discrete part, so there is no body effect, and the
junction from the body to the drain is its body diode. The MOSFETs of `imcsim` reach it through the same builder (see
the MOSFETs section of [`semiconductors_and_opamps.md`](../models/semiconductors_and_opamps.md)).

---

## 1. Model

### 1.1 Channel

The drain current is the square law of level 1, with $`\beta = K_P\, W / L`$:

```math
I_D = \beta \left(v_{ov} v_{ds} - \tfrac{1}{2} v_{ds}^2\right)(1 + \lambda v_{ds}) \text{ for } v_{ds} < v_{ov},
\qquad I_D = \tfrac{\beta}{2} v_{ov}^2 (1 + \lambda v_{ds}) \text{ beyond}
```

where $v_{ov} = v_{gs} - V_{TO}$. When the drain falls below the source (above it for a PMOS), the two swap roles, so
the channel conducts the other way with the same equations. The drain and source resistances `RD` and `RS` sit in
series with the intrinsic terminals, and the overlap capacitances $C_{GSO} W$ and $C_{GDO} W$ are linear.

### 1.2 Body diode

The body diode is a [`DiodeDevice`](../../nodalys/src/devices/semiconductors/diode_device.cpp) the MOSFET owns: from the
external source to the intrinsic drain of an NMOS, from the intrinsic drain to the external source of a PMOS. It is
the diode of `Nodalys` with every figure of `MosfetParameters::BodyDiode`, so it has the Shockley junction, the series
resistance, the depletion charge and the transit-time charge of a `D` element:

```math
I_j = I_S \left(e^{v_j / (N V_t)} - 1\right), \qquad Q = \text{depletion}(C_{JO}, V_J, M) + T_T I_j
```

| Card name | Level 1 alias | Field of `DiodeParameters` | Default |
|---|---|---|---|
| `IS` | | `SaturationCurrent` | 10 fA |
| `N` | | `EmissionCoefficient` | 1 |
| `RB` | | `SeriesResistance` | 0 |
| `CJO` | `CBD` | `JunctionCapacitance` | 0 |
| `VJ` | `PB` | `JunctionPotential` | 0.8 V |
| `M` | `MJ` | `GradingCoefficient` | 0.5 |
| `TT` | | `TransitTime` | 0 |

The names are those of a VDMOS card, since `RS` already names the source resistance of a MOSFET; the level 1 names of
the drain junction are read when the VDMOS ones are absent. The defaults are the drain junction of level 1 in
`ngspice` (`IS`, `PB`, `MJ`), with no breakdown: the body diode has an infinite `BV`, as `ngspice` has none when `BV`
is not given. With the defaults, the junction carries the current of the level 1 junction of `ngspice` at the nominal
temperature; away from it, its saturation current follows the temperature law of section 2.

A series resistance gets an internal node of its own between the junction and the drain (the source of a PMOS); the
compiler allocates it with `CircuitCompiler::PrepareDiodeNodes()`, the same step a diode and the co-packaged diode of an
IGBT take, and marks the junction nodes for the truncation error when the diode stores charge.

### 1.3 Reverse recovery

While the diode conducts $I_F$, the transit time stores the charge $Q = T_T I_F$. When the circuit drives it in reverse,
the current flows backwards until that charge is gone, so a hard turn-off, whose reverse current $I_R$ is much larger
than $I_F$, sweeps out the reverse recovery charge $Q_{rr} \approx T_T I_F$. A softer one recovers less, since the
junction recombines part of the charge while it is still forward biased: the charge control model gives
$`Q_{rr} = T_T I_F - \int I_j\, dt`$ over the recovery.

### 1.4 Readouts, noise and limiting

The MOSFET reports one current per terminal, `name.D`, `name.G` and `name.S`; the diode current adds to the drain and
the source, and its charge to their terminal charges. Newton limiting is that of the diode (`pnjlim` on its junction).
The diode adds no noise, as the level 1 model of `ngspice` (`mos1noi.c`) gives its junctions none: the noise of the
MOSFET is the thermal noise of `RD`, `RS` and the channel.

## 2. Temperature

The channel follows `mos1temp.c`: the mobility falls as $`(T/T_{nom})^{-3/2}`$ and the threshold follows the surface
potential and the band gap. The body diode follows the temperature law of the diode
([`thermal.h`](../../nodalys/src/devices/thermal.h)) with its default `EG` of 1.11 eV and `XTI` of 3: the saturation
current grows as $`\exp\left((T/T_{nom} - 1) E_G / (N V_t) + X_{TI} \ln(T/T_{nom}) / N\right)`$, and the junction
potential and capacitance shift with it. The level 1 junction of `ngspice` follows the band gap of silicon instead; the
two forward drops stay within 2 mV of each other from -40 to 150 °C.

## 3. Verification

[`mosfet_device_tests.cpp`](../../nodalys/tests/devices/mosfet_device_tests.cpp) checks the default junction against
$`I_S (e^{v/V_t} - 1)`$ and its lack of breakdown, the drop of `RB` at 10 A for both polarities, the stored charge
$T_T I_F$ of a conducting diode, the recovered charge of a hard turn-off within 2 % of $T_T I_F$, and that a hot body
diode drops what a diode with the same figures drops. A netlist test reads the body diode from a card in both sets of
names.

## 4. Not modeled

The body diode has no breakdown (`BV`, `IBV`) and no forward recovery; the VDMOS model, with its body diode and the
nonlinear capacitances of a power MOSFET, is a model of its own.
