# Simulation models in imcsim

What each part is simulated with, which parameters it takes, and what it leaves out. The
[user guide](user_guide.md) covers how to read results; this page covers what is behind them.

## How circuits are simulated

imcsim writes the circuit as a SPICE netlist (shown in the Netlist window) and runs it through
[ngspice](https://ngspice.sourceforge.io/), the open-source successor of Berkeley SPICE. Every part maps to SPICE
elements, so the results are those of ngspice with the models below. Some things hold for every part:

- Everything is simulated at 27 °C, unless a stepped analysis steps the temperature: ngspice then adjusts diodes and
  transistors (saturation currents, junction voltages) by their built-in laws, while resistors, capacitors and
  inductors keep their values, since no part sets a temperature coefficient.
- Values are exact: there are no tolerances, aging or Monte Carlo spread; a stepped analysis can try a list of
  values instead.
- In a noise analysis, resistors add thermal noise (4kTR); diodes and bipolar transistors the shot noise of their
  currents, MOSFETs the thermal noise of their channel, and all three the thermal noise of their series
  resistances. Flicker (1/f) noise is off, since no model sets KF.
  Sources, controlled sources, capacitors, inductors and the ideal op-amp add none, and an op-amp macromodel adds
  the noise of its internal parts, which does not follow its datasheet (see below).
- A transfer function analysis linearizes the circuit at its DC operating point and reports the DC gain from an
  independent source to an output node, with the resistance seen by the source and the resistance looking back into
  the output. It is the same small-signal model an AC sweep uses, so the gain agrees with what the sweep would show
  at 0 Hz.
- A sensitivity analysis is ngspice's DC `.sens`: it differentiates the voltage of one node with respect to the value
  of each element at the DC operating point. imcsim lists the value of resistors, capacitors, inductors, sources and
  supply rails, the gain of controlled sources, the two halves of a potentiometer together (the sum of their normalized
  sensitivities, which is the sensitivity to its total resistance), and for a block its most influential element.
  Parts that are several elements in the netlist, such as op-amps, fuses, relays and transformers, distributed
  transmission lines, and parts with no value, such as switches, are not listed. ngspice also reports model parameters of diodes and transistors, but most
  read the same meaningless number or nan, so they are left out. Logic parts are refused, since ngspice cannot recover
  from a sensitivity analysis that holds them. The AC form of ngspice's `.sens` is not used: it leaves the small-signal
  conductance of forward-biased diodes and transistors out of it, and gives a wrong current for a resistor, so it is
  wrong for nonlinear circuits. The AC kind of the sensitivity analysis runs on Nodalys only, which differentiates the
  small-signal response with an adjoint solve per frequency and adds the effect of the bias point on the
  conductances and capacitances of the nonlinear parts; it lists the same parts as the DC kind.
- A pole-zero analysis is ngspice's `.pz`: it finds the poles and zeros of the small-signal transfer function from an
  independent source to the voltage of a node, with the circuit linearized at its DC operating point, so a diode or
  transistor contributes its bias-point conductance and capacitances. The input port is the source's terminals, and
  the kind of source sets the transfer: a voltage source gives a voltage gain (ngspice's `vol`) and a current source a
  transimpedance (`cur`), since poles and zeros depend on whether the port is held to a voltage or a current. ngspice
  accepts a voltage source as the input only when it has an AC magnitude, so imcsim sets it to 1 for the run, which
  changes nothing else. The run leaves out the 0 V current probes, whose extra branch equations make the solver lose
  the poles of fast parts. Roots are in rad/s; a pole and a zero that coincide within a thousandth of the larger are
  dropped as cancelling, since ngspice reports them for parts the signal never reaches. Pole-zero relies on ngspice's
  root-finding, which has known failures: it can find nothing without saying why (the ideal op-amp Sallen-Key at
  gain-bandwidth products around 10 kHz to 30 kHz and 500 kHz to 1 MHz, for one; a uA741 or another product works), it
  can stop early with "iteration limit reached", which the tab shows as a warning that some roots may be missing, and
  it can return a wrong list with no warning, such as a ladder of right-half-plane poles for a rectifier at its
  unbiased operating point. `.options` do not help, and imcsim does not retry or work around it. Circuits with logic
  parts are refused, since the digital models leave the solver nothing to follow.
- An S-parameter analysis is ngspice's `.sp`. Each pin marker set as a port becomes a 0 V source from its node to
  ground with a port number and a reference impedance, which `.sp` reads: the source has the reference impedance in
  series, so it loads the circuit (and holds the node at 0 V in DC), which is why the ports are written for this run only
  and no other analysis sees them. ngspice's S parameters are power waves, so ports with different references give,
  for a series resistor R between them, S11 = (R + Z2 - Z1) / (R + Z1 + Z2) and S21 = 2 sqrt(Z1 Z2) / (R + Z1 + Z2).
  imcsim checks the ports before the run, because ngspice stops for good, for the rest of the session, when it finds
  fewer than two, says nothing when two ports share a node, and gives misleading fatal errors for ports numbered with a
  gap, a repeat or a Z0 of zero; it also gives one point for a linear sweep of two, and no result and no message when
  the stop frequency is below the start. The impedance, VSWR and return loss are computed from S, not read from the Z
  matrix of ngspice, which is meaningless (around 1e17 ohm) when the circuit has no finite impedance matrix, as for a
  series resistor. Logic parts are refused, since the digital models of ngspice are fixed levels in a small-signal
  analysis. Nodalys has none of these limits: it takes a single port and a linear sweep of two points, reports a wrong
  port or frequency range in words, and also works out the impedance (Z) and admittance (Y) matrices of the ports from
  S, each absent at a frequency where the circuit has no finite one (the Z of two floating ports joined by a series
  element, the Y of a port shorted to ground). Ports numbered with a gap or a repeat are refused on both engines, since
  the matrix and the Touchstone file index the ports by number.
- A truth table runs one operating point per combination of the chosen logic inputs, each on a copy of the circuit
  with the inputs set, so a row never depends on the one before it. That describes combinational logic; a latch or
  flip-flop that holds its state has no operating point for those combinations, and the row reads X.
- To report terminal currents in every analysis, the netlist adds a 0 V source in series with diodes, transistors,
  potentiometers, switches, relays, fuses, transformers, controlled sources, op-amp outputs and the outputs of logic parts. It does not change the circuit; the Netlist window leaves it out unless a
  current-controlled source needs it.

- The power shown on the schematic is what a part absorbs: the sum over its terminals of the node voltage times the
  current into the terminal, at the operating point or at one instant of a transient. It is positive when the part
  dissipates power and negative when it delivers it. An op-amp reports a current only at its output, so its power is
  that of its output stage and leaves out what its supply pins give or take.

### Nodalys

Edit > Preferences > Simulation picks the engine. Nodalys, the default, is the solver built into imcsim
([its documentation](nodalys/README.md)), which takes the circuit directly, with no netlist, and runs the same
analyses plus the harmonic balance (the user guide has a section on choosing the engine). It simulates the parts with
the same models as above (Shockley diode, Gummel-Poon transistor, level 1 MOSFET, ideal and Boyle op-amps), and differs
in these points:

- Logic gates and flip-flops are continuous: each output follows a smooth tanh step of its inputs around half the
  logic level, over a tenth of it, behind 50 Ohm and a delay of the part's propagation delay, and each input has
  1 GOhm to ground. There are no X states and no `digital.cm`, so an AC sweep or a noise analysis sees through
  them (the sensitivity, pole-zero and S-parameters analyses still refuse them), and a flip-flop is built from such
  gates, as the classic 7474: its asynchronous SET and RESET (active high, through an inverter each) feed the gates that
  hold the state, so a reset overrides the clock, as a decade counter needs.
- Temperature works as in ngspice: a stepped temperature scales the saturation currents and junction voltages of
  diodes and transistors, while resistors, capacitors and inductors keep their values.
- A behavioral source is a native device that evaluates the same expression language with exact derivatives, and
  refuses before the run what ngspice reads and Nodalys does not, such as `limit()`, the random functions and `hertz`;
  see Behavioral sources. A fuse is a native device with the same thermal equation and blow level as the ngspice
  subcircuit; see Fuses.
- A noise or random source holds its DC level (the offset, or the mean of a random source) in the operating point,
  the sweeps and the small-signal analyses, as in ngspice. A transient draws it, from a generator Nodalys seeds, so
  the seed of the transient settings repeats the whole run, white and 1/f noise included; the values differ from those
  of ngspice, which draws its own.
- A block imported from a library, which imcsim keeps as SPICE text, runs on Nodalys as on ngspice: the engine reads
  its elements (R, C, L, V, I, E, G, H, F, B, D, Q, M, S, T and nested blocks), `.param` lines, `{expressions}`, `.model`
  cards and nested `.subckt` definitions (see [`nodalys/subcircuit_text.md`](nodalys/subcircuit_text.md)). What it holds
  that Nodalys cannot simulate (a JFET, a `.func`, a model of a type or level it lacks) is refused
  with the line, before the run, and a model parameter its devices do not read is named in a message of the run.
  A MOSFET model of a level other than 1 is refused with the reason, and the harmonic balance also refuses
  voltage-controlled switches and relays.
- A transmission line (`TL`) is simulated natively on Nodalys only; see Transmission lines below.
- A Touchstone block (`SNP`) is simulated natively on Nodalys only; see Touchstone blocks below.
- An RF IC block (`RF`) is simulated natively on Nodalys only; see RF IC blocks below.
- The transient lands a time point on every corner of a source waveform (each edge of a pulse or clock, each point of
  a piecewise linear source, the delays of the exponential and AM sources) and keeps it in the results, so a pulse
  narrower than the time step still shows; ngspice does the same with its breakpoints.
- The harmonic balance solves a dense system of the circuit's unknowns times 2 H + 1 for H harmonics; past 4000
  unknowns it is refused, asking for fewer harmonics.

## Passive parts

| Part | SPICE element | Value |
|---|---|---|
| Resistor | `R` | resistance, positive |
| Capacitor | `C` | capacitance, positive |
| Inductor | `L` | inductance, positive |
| Potentiometer | two `R` | resistance between its ends, positive |

All three are ideal:

- A resistor has no parasitic inductance or capacitance, no temperature coefficient and no power rating.
- A capacitor has no series resistance (ESR), leakage, voltage rating or dielectric effects. It may carry an initial
  voltage, written as `IC=` on its line: a transient then runs with `uic`, which skips the operating point and starts
  the capacitor from that voltage, so an RC circuit discharges from it. The run applies to the whole circuit: every
  capacitor and inductor without an initial condition then starts at zero. When no part has one, a transient starts
  from the DC operating point and the capacitor is charged to its voltage there.
- An inductor has no winding resistance, core losses or saturation, and is not coupled to other inductors; the
  transformer part below is. It may carry an initial current the same way, which a transient with `uic` starts from; left
  without one, it starts at zero in such a run and from the DC operating point otherwise.
- A potentiometer is two resistors that meet at the wiper, terminal 3: the first end to the wiper is the value times the
  wiper position, and the wiper to the second end is the rest. Position 0 puts the wiper on terminal 1 and position 1
  on terminal 2; at an end the nearest half is 1 mOhm, since SPICE rejects 0 Ohm. The track is linear, so there is
  no log taper, no wiper resistance and no power rating, and the wiper moves only by editing the part, not during a
  run.

### Tolerance and Monte Carlo

A resistor, capacitor, inductor or DC voltage source may carry a tolerance in percent, which does nothing in an
ordinary run: the part is as ideal as before, at exactly its value. In a Monte Carlo analysis each run simulates a copy
of the circuit in which every toleranced part takes its value times a factor drawn within the tolerance, so the
spread of a result comes from the values alone:

- The Gaussian factor is `1 + t * z / 3`, with `t` the tolerance and `z` a normal number drawn again whenever it
  passes 3 in size; the uniform factor is `1 + t * (2u - 1)` with `u` from 0 up to 1.
- The numbers come from a Mersenne Twister (64 bits) started from the seed and the run number, a Box-Muller
  transform and the top 53 bits for `u`, written here instead of taken from the C++ distributions, whose results
  differ between standard libraries. The generator is exact everywhere; the logarithm and cosine of the transform may
  differ from platform to platform in the last digits.
- Only the main value varies: not the initial conditions, the model parameters of diodes and transistors, nor
  the parts inside blocks, which refuse the run. Parts are independent; there is no matching or correlation between
  two resistors of the same lot, and no temperature coefficient.
- ngspice runs one simulation at a time, so the runs are made one after the other.

## Switches and push buttons

A switch and a push button are the same part for the simulation: a resistor, `R-SW1` in the netlist, of 1 mOhm when
closed and 1 TOhm when open. A push button is closed while it is pressed. Both start open.

- The state is set in the properties and holds for the whole run; nothing opens or closes a contact during a
  transient. A contact that follows a voltage is a part of its own.
- The open resistance is high but not infinite, so an open switch leaks a few picoamperes at a few volts. There is
  no bounce, contact capacitance or voltage rating.

## Voltage-controlled switches and relays

A voltage-controlled switch is the SPICE `S` element, with its own `.model` line. It closes when the voltage between its
control pins, terminals 3 (+) and 4 (-), rises past the threshold plus the hysteresis, and opens when it falls below the
threshold minus the hysteresis. The parameters are the threshold (2.5 V), the hysteresis (0.1 V), the closed resistance
(10 mOhm) and the open resistance (1 GOhm); the control pins carry no current.

A relay is a coil and a normally open contact. The coil is its resistance in series with its inductance, written as
`R-K1coil` and `L-K1coil`, and the contact is an `S` element controlled by the voltage on the resistance, which is
the coil current times the resistance. So the contact closes when the current has built up to the pull-in value and
opens when it has died away to the drop-out value, a time of about L over R after the coil is switched, and a flyback
diode across the coil makes the opening later. The figures are the coil resistance (70 Ohm), the coil inductance
(50 mH), the pull-in voltage (3.5 V), the drop-out voltage (1 V) and the contact resistance (50 mOhm); the open
contact is 1 GOhm.

- A relay is a model of the coil and the contact, not of the mechanism: there is no contact bounce, travel time or
  coil heating, and the pull-in and drop-out voltages are steady-state ones.
- A switch or a relay that is open or closed at the operating point stays so in an AC sweep, since the sweep is
  linear around it. Fast switching can fail to converge in a transient; a smaller time step helps.

## Fuses

A fuse is a low resistance that opens for good once the current has run through it long enough. It is written as an
instance of the subcircuit `imcsim_fuse`, defined once in the netlist, and has two parts: a resistance between its
terminals, and a thermal state that decides it. You set the figures a datasheet gives, and the model derives the rest.

- **Rated current** (`Ih`, 1 A): the largest current the fuse carries for ever. It never blows below it.
- **Melting I2t** (`I2t`, 1.045 A2s): the current squared times the time that melts the element in a short overload.
- **Cold resistance** (96.4 mOhm) and **blown resistance** (1 GOhm).
- The **cooling time constant** `tau = I2t / Ih^2` follows from the two ratings, and the part editor shows it as a
  read-only line (1.045 s for the 1 A fast fuse).

The element heats with the square of the current and loses its heat with the time constant `tau`:
`dT/dt = (i^2 / Ih^2 - T) / tau`, with `T` in units of the melting point, so the fuse melts when `T` reaches 1. In
steady state `T = i^2 / Ih^2`, so a current below the rated one never melts it, and a short overload (much shorter than
`tau`) melts it when the integral of `i^2` over time reaches `Ih^2 tau`, the melting I2t. In between, the time to blow
is `-tau ln(1 - Ih^2 / i^2)`: 0.32 s at 1.96 A for the default fuse. Each overload leaves heat that the fuse loses
again with `tau`, so overloads spaced several time constants apart do not add up, and overloads close together do. In
the netlist `T` is the voltage of a capacitor of 1 F with a resistor of `tau` across it, charged by a behavioral
current source.

When `T` passes 1.015 a second node, the latch, starts to charge. It has no discharge path, so the fuse cannot close
again, and once it is under way it keeps charging by itself, since the open fuse stops carrying current and `T`
falls. The latch sets the resistance, from the cold to the blown value, through an exponential, so the resistance
changes by parts per million where the latch is far from its steps and the transition converges in ngspice. The part
blows when the heat reaches 1.015, a margin above the 1 that the rated current settles at, so a 1 A fuse carries
1 A for ever, and the time to blow and the melting I2t come out about 1.5% longer than the figures above.

- **The branch really opens**: the blown resistance goes into the same run, so the current in the branch and the
  voltages around it change from that instant, and the Output window warns "FU1 blew at 176ms". The instant is read
  from the results as the first point where the voltage across the fuse over its current is above the geometric mean of
  the cold and blown resistances.
- **Every run starts with a whole fuse**: the thermal state is not saved with the file nor kept from one run to the
  next, and there is no replace action. A gate source inside the model is 0 in an operating point, a DC sweep and an
  AC sweep, so they always see a whole fuse, even at a current far above its rating, and rises a nanosecond into a
  transient. A stepped transient or AC sweep starts each step whole. In a live run the fuse blows when the circuit
  makes it, and stays open until the run ends.
- **Inductive loads**: the open fuse cuts an inductor current at once, which the trapezoidal integration of ngspice
  turns into an oscillation that never dies. A circuit with a fuse, in a block or not, therefore writes
  `.options method=gear` once, and the Gear integration settles the node. Gear damps fast ringing a little, so a lightly
  damped resonance in the same circuit loses some of its ring.
- **The ready fuses** are 5x20 mm glass fuses of Littelfuse, with the nominal melting I2t and cold resistance of their
  datasheets: the 100 mA, 500 mA, 1 A and 5 A fast fuses of the 217 Series (0.0026, 0.215, 1.045 and 42.8 A2s; 5.70 Ohm,
  207, 96.4 and 13.7 mOhm) and the 1 A slow-blow of the 218 Series (6.73 A2s, 61.3 mOhm). A datasheet measures the
  melting I2t at ten times the rated current; the model takes it as the adiabatic limit of a short overload.
- **Nodalys** runs the same model as one device with a thermal state instead of a subcircuit, so it needs no latch node
  or sigmoid: the heat follows the equation above exactly, the fuse opens when it reaches 1.015, and the resistance
  goes from cold to blown over a ten-thousandth of `tau`. Its blow time matches the closed form, and ngspice sits within
  3% of it, up to 1.7% earlier close to the threshold, where the sigmoid of its latch starts to open the fuse a little
  before 1.015. A circuit with a fuse runs with the Gear integration on both. The "blew at" warning is read from the
  results, so both engines give it, and the schematic and its flash read the blow from the results the same way.
- A fuse is a model of the thermal state, not of the arc: there is no breaking capacity, arc voltage or voltage rating,
  no temperature dependence of the cold resistance, and the part carries a current through its probe like a switch.
  In a noise analysis the model adds none.
- The blown state is read from the voltage across the fuse and its current, so a fuse inside a block is simulated, but
  its blow is not shown on the schematic or warned about; the fuses of the main schematic are.

## Thyristors

A thyristor (SCR) is a latching switch: it blocks forward voltage until gate current fires it, then stays on with the
gate removed until the anode current falls below the holding current. Terminal 1 is the anode, terminal 2 the cathode
and terminal 3 the gate. The part has no value; you set the figures a datasheet gives.

- **On-state line** `VTM = V0 + RT*IT` (**V0** 0.8 V, **RT** 10 mOhm): what it drops while conducting.
- **Holding current** (`IH`, 5 mA): below it, with the gate off, the latch releases.
- **Gate trigger** (**IGT** 1 mA behind **VGT** 0.8 V and **RG** 100 Ohm): the gate current that fires it. The gate
  current returns through the cathode, so the gate drive is referenced to the cathode.
- **Off resistance** (1 GOhm) and **forward breakover** (`VBO`, 0 = disabled): the voltage that fires it without a
  gate, which a correctly driven thyristor never reaches.
- **Critical `dv/dt`** (0 = disabled, in V/s): a rate of rise of the anode voltage faster than this fires a blocking
  device without a gate, as the displacement current through the junction capacitance fires a real one.
- **Turn-off time** (`tq`, 0 = disabled): after the latch releases, the device recovers for this long; a forward
  voltage re-applied inside the window fires it again, which is the commutation failure of a forced-commutated
  circuit. A voltage already applied when the device releases does not re-fire it, so the natural commutation of a
  rectifier still lands.
- **IH temperature coefficient** (`IH tempco`, 0 = constant, in 1/K): the holding current given at the nominal
  temperature (`TNOM` in the solver options) follows the temperature of the run as `IH * exp(tempco * (T - TNOM))`.
  Datasheets show it falling as the device heats, roughly halving from 25 to 125 C, which about -7m/K reproduces; a
  run stepped over temperature then releases a hot device at a lower current than a cold one.
- **Ratings** (0 = not checked, the default): the repetitive peak off-state voltage `VDRM`, taken as `VRRM` too and
  checked on the peak either way; the on-state current **IT max**, the average forward current `IT(AV)`; the
  non-repetitive surge `ITSM`, checked on the peak of the anode current; and the `I2t` for fusing, checked on the
  largest integral of the squared anode current over any 10 ms of the run (one half-cycle of 50 Hz mains, which a
  datasheet gives it over; a run shorter than that is judged whole, and an operating point has none). No engine
  reads them: imcsim checks the results of an operating point or a transient against them, on both engines, and
  warns "SCR1 exceeds its IT(AV) rating: 12A against 8A". The surge rating is a single-event limit, so a circuit
  that only reaches it once at start-up still earns the warning.

Nodalys simulates it as one device whose state is a latch, so every figure is a parameter and the commutation is
landed on exactly. ngspice runs the `imcsim_scr` subcircuit, a PNP and an NPN with the collector of each into the
base of the other: the pair regenerates once the gate drives the base of the NPN, which is the PNPN structure of the
real device. Two diodes of a vanishing drop keep the pair's base current from leaking out of the gate, and the drive
of a reverse-biased thyristor from finding a path through it to the anode, as the junctions of a real device block.
`RG` and `RT` are parameters of the instance; the holding current, the trigger current and the on-state threshold
emerge from the transistors, close to the figures of Nodalys. There is no breakover on ngspice: the pair blocks
whatever forward voltage the circuit puts on it. Neither the critical `dv/dt`, the turn-off time nor the temperature
coefficient of the holding current reach it: the emitter junctions of the pair have a fixed capacitance that softens
the switching, the collector junctions have none, so a fast-rising anode voltage fires nothing, and it recovers its
blocking as soon as the current releases.

- **The engines agree on the rectification**: the half-wave controlled rectifier of the example, fired at 60 degrees
  into 100 Ohm, averages the same 2.2 V on both, its anode current matches within 1 %, and the bridge example
  matches to 0.3 %. A circuit with a thyristor runs on the Gear integration, as one with a fuse does: the
  trapezoidal rule rings for ever on an inductor whose current the release of the latch cuts. The difference that
  remains is listed and bounded in the cross-validation test: the figures that divide by the gain through a blocked
  thyristor, such as its input-referred noise, mean nothing on either engine.
- **The latching current is not modeled separately** from the holding current: the gate sustains conduction whatever
  the anode current, and the latch holds above `IH` once it is gone.
- **The `dv/dt` firing and the `tq` recovery are Nodalys-only**, as the breakover is. Nodalys reads the rate of rise
  from the last accepted time point to the step being solved, and a device that fires on it stays fired for the rest
  of that step, as the displacement current drives it while the voltage moves. The recovery re-fires on a voltage
  that rises back past the on-state threshold, so a voltage already present at the release does not re-fire it;
  while the window runs the device has not regained its blocking, and the holding-current release waits for it to
  close. There is no reverse recovery and no re-applied-voltage rating.
- **The temperature coefficient of the holding current is Nodalys-only** too. It follows the temperature of the run,
  not a junction temperature, so the device does not heat itself; the other figures do not move with temperature. On
  ngspice the holding current of the pair moves only as far as the transistor models do.
- Every run starts blocking, and the circuit fires it. In the small-signal analyses the state is frozen at the
  operating point; a harmonic balance and a pole-zero are refused with the reason, as they are for the hysteretic
  switch, since the roots through a blocking state are numerically meaningless.

### TRIACs

A TRIAC is a thyristor that conducts both ways: terminal 1 is MT2, terminal 2 MT1 and terminal 3 the gate, and the
same figures as the SCR set it. It blocks voltage of either sign until the gate fires it, then latches on until the
magnitude of the main current falls below the holding current, whichever way the current flows. The gate fires it in
all four quadrants (MT2 positive or negative, gate positive or negative relative to MT1), and the gate drive is
referenced to MT1, through which the gate current returns. The breakover voltage, when set, applies to either sign.

Nodalys simulates it as the same latching device with a bidirectional flag, so the on-state line and the gate junction
mirror about zero and every figure is a parameter. Between -V0 and +V0 a conducting TRIAC carries only its off-state
current, as a real one does before its junction drop is overcome, so a main current that crosses zero passes through
that gap and the device follows the voltage onto the other half of its line. **ngspice refuses the TRIAC**, with the
reason, as it does the DIAC and the GTO. The Netlist window and the export still write a TRIAC as an instance of the
`imcsim_triac` subcircuit: two SCR pairs of the `imcsim_scr` kind anti-parallel between MT2 and MT1 and a gate stage
referenced to MT1 that fires them in all four quadrants. It ran on ngspice until the TRIAC became a Nodalys part, and
it has no breakover, dv/dt firing or turn-off time.

- **The light dimmer** of the example, fired at 60 degrees into 100 Ohm, chops both half-cycles to the same peaks. A
  circuit with a TRIAC runs on the Gear integration, as one with a thyristor or a fuse does.
- The same figures as the SCR set it, and the critical `dv/dt` and the turn-off time apply to the magnitudes: a
  fast voltage change of either sign fires a blocking TRIAC, and a voltage of either sign re-applied inside the
  recovery window re-fires it, and the temperature coefficient scales its holding current as it does an SCR's. The
  other limits also apply: no separate latching current, no reverse recovery and no self-heating. Every run starts
  blocking, and a harmonic balance and a pole-zero are refused with the reason.
- **Ratings** are those of the SCR, but the on-state current **IT max** is `IT(RMS)`, the time-weighted RMS of the MT2
  current over the run, since a current that flows both ways averages near zero; `VDRM`, `ITSM` and `I2t` read the
  magnitude, whichever way it flows.

### GTOs

A GTO (gate turn-off thyristor) is an SCR that the gate can also turn off: terminal 1 is the anode, terminal 2 the
cathode and terminal 3 the gate, and the same figures as the SCR set it, plus **IGQ**, the negative gate current that
turns it off. It fires on a gate current of at least IGT with a forward voltage and latches on, as the SCR does, but a
conducting GTO whose gate draws a negative current of magnitude IGQ or more releases at once, whatever its anode
current, where an SCR waits for the current to fall below IH. That is what makes a chopper or a forced-commutated
converter out of it: a firing pulse switches the load on, a turn-off pulse switches it off with the supply still driving
it. A negative gate never fires it, and one below IGQ leaves it on. The gate drive is referenced to the cathode, which
the gate current returns through, and the gate junction conducts both ways, with the same threshold VGT and resistance RG
either way, so the turn-off current is $(|v_G| - V_{GT}) / R_G$: choose the pulse and RG to draw more than IGQ. A new GTO
starts with figures of a power device, IGT of 0.1 A, RG of 1 Ohm and IGQ of 2 A, a fifth of the 10 A it switches. IGQ
is a GTO figure only: the SCR and the TRIAC have none, and a GTO with IGQ at 0 has no gate turn-off, so it
runs as an SCR with the gate of a power device.

Nodalys simulates it as the SCR's latching device with a positive gate turn-off current, which mirrors the gate
junction about zero and adds the release on the negative gate current; the next turn-off is predicted from the gate
current as the commutation is from the main one, so the transient lands on it. The turn-off time tq, when set, opens
the same recovery window after a gate turn-off. **ngspice refuses the GTO**, with the reason: its two-transistor pair
has no turn-off to model, and a subcircuit of one has not been tuned. The Netlist window and the export still show a
GTO as an instance of an `imcsim_gto` subcircuit, the SCR's pair with a path that pulls the base of the NPN out through
a negative gate, which no run checks. A harmonic balance and a pole-zero are refused as for the SCR.

- **The GTO chopper** of the Switching examples switches 9.9 A of a 100 V supply into 10 Ohm at 1 kHz with two 20 us
  gate pulses, +5 V to fire and -15 V to turn off, which draw 4.2 A and 14.2 A through the 1 Ohm gate.
- The limits are those of the SCR. The turn-off here is instantaneous: there is no storage time, no tail current and
  no turn-off snubber loss, and the on-state line is not slowed by the gate. **Ratings** are those of the SCR.

### DIACs

A DIAC is the trigger diode of a light dimmer: two terminals, MT2 (terminal 1) and MT1 (terminal 2), and no gate. It
blocks either way until the magnitude of its voltage reaches the breakover voltage `VBO`, then snaps back onto the
on-state line `V0 + RT * I`, mirrored about zero, and holds until the magnitude of its current falls below the holding
current `IH`. The datasheet snapback `dV` is `VBO - V0`. The defaults are those of a DB3: 32 V breakover, a 5 V
snapback (`V0` = 27 V), `RT` = 10 Ohm, 1 mA holding and 1 GOhm blocking. The figures must keep the release,
`V0 + RT * IH`, below the breakover, so the device snaps back when it fires.

Nodalys simulates it as the latching device of the TRIAC with its gate tied to MT1, so only the breakover fires it,
and it reports one current, into MT2, as a two-terminal part does. **ngspice refuses it**: the netlist writes it as the
`imcsim_diac` subcircuit (a switch with hysteresis on the magnitude of the voltage that turns the on-state line on and
off), which the Netlist window shows and exports, but the TRIAC that a DIAC triggers does not block at mains voltage on
ngspice. A harmonic balance and a pole-zero are refused as for the TRIAC.

- **The DIAC-triggered TRIAC dimmer** of the Switching examples runs on a 120 V, 60 Hz line: R2 and C1 across the
  TRIAC delay the voltage the DIAC sees, the DIAC breaks over at 32 V and dumps a pulse of the capacitor's charge into
  the gate, and the TRIAC fires at the same angle of both half-cycles, about 2.7 ms after each zero crossing.
- An oscillator built on a DIAC has no operating point, since the DIAC fires and releases around it: start its supply
  from 0 V, with a pulse or a ramp, as the examples do.

## Transformers
A transformer is two inductors coupled by a SPICE `K` element: `L-T1p` and `L-T1s`, each behind a resistor for its
winding (`R-T1p`, `R-T1s`). Its value is the primary inductance; the secondary's is that divided by the square of the
turns ratio, primary turns over secondary turns, so a 100 mH primary at 2:1 has a 25 mH secondary. The other figures are
the turns ratio (1), the coupling (0.999) and the resistance of each winding (0.1 Ohm). The dotted terminals, the +
ones, move together.

- The coupling must stay below 1, which SPICE rejects. The leakage inductance that a coupling under 1 gives is what
  makes the secondary sag under load.
- There is no core: no saturation, hysteresis, core loss, capacitance between windings or isolation rating. The
  magnetizing current is that of the primary inductance, so a small value draws a large no-load current.
- A DC source across a primary is only limited by the winding resistance, since an inductor passes DC.

## Transmission lines

A transmission line (`TL1`, `TL2`...) is a two-port distributed line between port 1 (`1+`, `1-` on the left) and port 2
(`2+`, `2-` on the right), simulated natively by **Nodalys** (`ngspice` refuses the part; switch to Nodalys in
Edit > Preferences > Simulation). Its main value is the lossless characteristic impedance `Z0` (50 Ohm by default), and
its properties hold the electrical delay and optional frequency-dependent losses:

| Parameter | Meaning | Default |
|---|---|---|
| `Z0` | nominal lossless characteristic impedance | 50 Ohm |
| `Delay` (`Td`) | one-way propagation delay (`L_tot = Z0 * Td`, `C_tot = Td / Z0`) | 1 ns |
| `DC R` (`R_DC`) | total series DC loop resistance along the line | 0 Ohm |
| `Skin R` (`R_skin`) | additional conductor skin-effect resistance at `Ref freq`, scaling as `sqrt(f / f_ref)` | 0 Ohm |
| `Ref freq` (`f_ref`) | reference frequency for `Skin R` | 1 GHz |
| `DC G` (`G_DC`) | total shunt DC leakage conductance between the conductors | 0 S |
| `Loss tangent` (`tan delta`) | dielectric loss tangent, giving `G_diel(f) = 2 * pi * f * C_tot * tan delta` | 0 |

The part editor also shows the lossless quarter-wave frequency `1 / (4 * Td)` (250 MHz at 1 ns) as a read-only line,
and `Suggest` on an AC sweep extends the stop frequency past it. **From geometry...** works the value and parameters out
from a physical line with closed-form formulas, within a few percent in the usual ranges:

| Cross-section | Z0 and effective permittivity | Conductor resistance per meter |
|---|---|---|
| Microstrip | Hammerstad and Jensen, the width widened by the copper thickness (Wheeler) | `2 Rs / W`, trace and plane (Pozar) |
| Stripline (centered) | Cohn's formula as Pozar gives it, thin strip; `eeff = er` | `Rs / W`, both faces and both planes |
| Coax | `eta0 ln(D/d) / (2 pi sqrt(er))`; `eeff = er` | `Rs (1/a + 1/b) / (2 pi)` |

The delay is `length * sqrt(eeff) / c`, the skin resistance is given at `Ref freq` from the surface resistance
`Rs = sqrt(pi f mu0 / sigma)`, the DC resistance counts the trace (the inner conductor of a coax) only, and the loss
tangent of a microstrip is scaled by its filling factor `er (eeff - 1) / (eeff (er - 1))`, since part of its field runs
in air. Rough copper, copper thinner than the skin depth and coupled (differential) lines are not modeled. Currents are reported into the positive pin of each
port as `TL1.P1` and `TL1.P2` (with the return pins `1-` and `2-` carrying the opposite current of their port).

- **Lossless lines** (`DC R`, `Skin R`, `DC G` and `Loss tangent` all 0) run in every analysis except Pole-Zero: at DC
  they pass voltage and current straight through (`V1 = V2`, `I1 + I2 = 0`); in AC, S-parameters, AC sensitivity, noise
  (adding 0 thermal noise) and harmonic balance they follow the exact telegrapher equations without singularities at
  quarter-, half- or full-wavelength resonances; and in **transient** they propagate waves and reflections exactly by
  Bergeron's method of characteristics (`V1(t) - Z0 * I1(t) = V2(t - Td) + Z0 * I2(t - Td)`), scheduling arrival
  breakpoints `Td` after source corners so fast edges are preserved.
- **Lossy or dispersive lines** (any loss parameter above 0) include conductor skin effect `sqrt(f)` and dielectric loss
  tangent `f` across **Operating Point, DC Sweep, AC Sweep, Transfer Function, S-Parameters, Noise** (exact passive
  two-port Bosma thermal noise), **AC Sensitivity** and **Harmonic Balance** (at every harmonic `k * f0`, with nonlinear
  parts attached). **Transient refuses a lossy line** before the run with a clear message: causal time-domain
  dispersion requires impulse-response convolution rather than Bergeron's lossless delay equations, so set the four loss
  fields to 0 for time-domain reflections or use AC, S-parameters or Harmonic Balance for dispersive lines.
- **Pole-Zero refuses every transmission line**, lossless or lossy, because a distributed delay element has infinitely
  many poles and zeros rather than a finite rational transfer function.
- Inside a block kept as SPICE text (or a netlist fed to the `nodalys` CLI), `T` lines are read with `Z0=` (or `ZO=`)
  and either `TD=` or `F=` with `NL=` (`TD = NL / F`, `NL` defaulting to `0.25`), plus optional `RDC=`, `RSKIN=`,
  `GDC=`, `TAND=` and `FREF=` (see [`nodalys/transmission_line.md`](nodalys/transmission_line.md)).

## Touchstone blocks

A Touchstone block (`SNP1`, `SNP2`...) is a linear one-port or two-port given by measured S-parameters, such as a filter,
an antenna or an amplifier measured on a network analyzer. **Touchstone one-port (.s1p)** has port 1 on the left and
the reference below; **Touchstone two-port (.s2p)** adds port 2 on the right. Both ports are referred to the reference
terminal, as a Touchstone file is to ground. **Load .s1p file...** (or **.s2p**) in its properties reads a Touchstone
version 1 file; the S-parameters are kept in the schematic, so the file is not needed afterwards, and its name is only
shown under the symbol.

What the file may hold:

- The option line `# <unit> S <MA|DB|RI> R <Z0>`: the frequency unit (Hz, kHz, MHz or GHz), the number format
  (magnitude and angle, decibels and angle, or real and imaginary parts) and the reference impedance, with the defaults
  of the format (`# GHz S MA R 50`) for what it leaves out. Only the first option line counts. Files of Y-, Z-, H- or
  G-parameters and Touchstone 2.0 keywords (`[Version]` and the like) are refused with the reason.

## RF IC blocks

An RF IC block (`RF1`, `RF2`...) is a three-terminal (`IN`, `OUT`, `REF`) behavioral model of an LNA, driver, power
amplifier, or mixer specified directly from datasheet figures:

- **Gain (dB)**, **Input Z (Ω)**, **Output Z (Ω)**: matched input and output conductances with non-inverting
  unilateral forward transconductance giving $S_{11} = S_{22} = S_{12} = 0$ and $S_{21} = +10^{G_{\text{dB}}/20}$ when
  terminated in $Z_{\text{in}}$ and $Z_{\text{out}}$.
- **Noise figure (dB)**: excess output current noise at $T_0 = 290\text{ K}$, matching both `.noise` and two-port
  S-parameter noise extraction ($NF$, $F_{\min}$, $R_n$, $\Gamma_{\text{opt}}$).
- **Input P1dB (dBm)** and **Input IIP3 (dBm)** (both optional): calibrate a smooth $C^\infty$ odd-symmetric compression
  curve so single-tone Harmonic Balance hits exact 1 dB gain compression at `Input P1dB` and two-tone Harmonic Balance
  recovers `Input IIP3` (leave both blank for a purely linear block).
- **LO phase noise (dBc/Hz)**, **LO offset (Hz)**, and **Supply current (A)**: datasheet fields carried into the
  system-level **Link Budget** window (`Import from schematic`), which sums total DC supply current and reports the
  worst LO phase noise alongside the Friis cascade.

Presets (**LNA**, **Wideband Driver**, **Power Amplifier**, **Mixer**) populate typical values; ngspice refuses the part.
- Comments after `!`, anywhere.
- One frequency per point, increasing; a two-port lists S11 S21 S12 S22, as the format says. The noise parameters some
  two-port files add after the S-parameters are skipped.
- At most 100 000 frequencies.

How the block is simulated (Nodalys only; ngspice has no element for measured data and refuses the part):

- **Between the points of the file** each S-parameter is interpolated linearly in magnitude and in unwrapped phase
  over frequency, so a delay keeps its magnitude between points, where interpolating the real and imaginary parts
  would shrink it.
- **Below the first point and above the last one** the edge values hold. This keeps the harmonic balance usable when
  harmonics pass the end of the file, but the values out there are a guess: sweep within the file to read it.
- **Operating point, DC sweep, transfer function and DC sensitivity** take the real part of the S-parameters of the
  first point, which is the measured DC when the file starts at 0 Hz and otherwise the nearest real network: an entry
  that has turned little keeps its magnitude, one near 90 degrees (the transmission of a DC block) falls toward zero.
- **AC sweep, S-parameters, noise, AC sensitivity and harmonic balance** read the interpolated matrix at each frequency,
  each harmonic in the harmonic balance. The block is stamped as `(I - S) v - Z0 (I + S) i = 0`, which holds for any
  matrix, so an ideal through, a short or an open need no special case (the admittance or impedance matrix would not
  exist for them).
- **Noise**: the block adds the thermal noise of a passive network at the run temperature, with the noise waves of
  correlation `k T (I - S S^H)` (Bosma); where measured data is slightly active, the block adds none.
- **Transient and pole-zero refuse the block** before the run: a table of measured S-parameters has no time response
  and no poles and zeros to place.

A block with no file loaded yet is refused by every analysis, naming it. Currents are reported into each port as
`SNP1.P1` and `SNP1.P2`; the reference carries their sum back.

## Logic gates and flip-flops

The gates are AND, OR, NOT, NAND, NOR, XOR, XNOR and a buffer, with two inputs each by default (one for NOT and the
buffer; the others take from 2 to 8, set in the part's properties), and the flip-flops are D, JK, T and SR, each with a clock, asynchronous SET and RESET inputs (active high), a Q output
and its inverse QN. They run as the digital code models of ngspice's XSPICE (`d_and`, `d_dff` and the like), which only
meet digital nodes, so each part is written with bridges around it:

- each input goes through an analog-to-digital bridge (`adc_bridge`) that reads a voltage above 70% of the part's
  logic level as 1 and one below 30% as 0, and a voltage between them as unknown;
- each output leaves through a digital-to-analog bridge (`dac_bridge`) that swings between 0 V and the logic level,
  or to half of it while the output is unknown, behind a 50 Ohm resistor that is the output resistance of the family;
- each input also has a 1 GOhm resistor to ground, so an unconnected input, such as the SET and RESET of a flip-flop
  that uses neither, reads 0.

A gate of several inputs is the same code model with a longer input vector: AND is high when every input is, OR when
any is, NAND and NOR are their inverses, XOR is high for an odd number of high inputs (the parity) and XNOR for an even
number. Each input has its own bridge and pull-down, named after its letter (`A`, `B`, `C`...).

The figures of a part are its logic level (5 V) and its propagation delay (10 ns), from every input to every output.
A flip-flop changes on the rising edge of its clock and starts with Q at 0. The currents reported are those of the
outputs: a gate's `U1`, and `U1.Q` and `U1.QN` of a flip-flop, positive into the output, so a part that drives its load
reports a negative current.

- The levels come from the part, not from a supply pin: a gate has no VCC or ground terminal, and drawing power from a
  supply is not modeled. Connecting parts of different logic levels works as the thresholds above say.
- The digital nodes inside a part are not shown. Only the outputs, which are analog voltages, appear in the plots and
  can be probed, so a logic signal is a trace that swings between 0 V and the logic level. The transient plot of the Output window
  stacks them as lanes.
- The parts need the `digital.cm` code model library of ngspice. The Windows zip, the macOS app and the AppImage carry
  it, and a system ngspice loads its own. Without it, simulating a circuit with a logic part stops with a message.
- A loop that holds two states, such as a latch, has no state to start from while both of its inputs are idle, so it
  has no operating point: ngspice gives up with "Too many analog/event-driven solution alternations", which imcsim
  reports as a message. A transient then starts from 0 V on every node instead of the operating point, as a circuit
  does at power-up, and says so with a warning: the loop toggles for a moment and settles into the state that small
  differences in its loads favor. To start it in a known state, assert one input at first, as the SR latch example
  does with its S input.
- Delays are fixed per part: there is no spread between the rise and fall delays, no setup or hold time, and no
  metastability from violating them. Operating point and DC sweep results read the digital outputs as they settle, and an AC sweep treats
  them as constants.

## Clock and logic input

A **clock** drives a digital circuit and is written as a SPICE pulse source from its terminal to ground, like a
supply rail:

```
V1 out 0 DC 0 PULSE(0 <level> <delay> <edge> <edge> <width> <period>)
```

- Its figures are a frequency, a duty cycle, a logic level (5 V) and a start delay. The period is 1 over the
  frequency and the clock swings between 0 V and the logic level.
- The part picks its own rise and fall times, each a fixed 0.1% of the period, so the user
  never sets them and the shape is the same at every frequency. The flat top is the duty share of the period less one
  edge, since half of the rising and half of the falling edge lie above half the level; a duty share smaller than one
  edge is clamped, so the clock then only shows the edge itself. The duty cycle is therefore exactly the share of each
  period the clock reads as high at half the logic level.
- The start delay holds the clock at 0 V, which is also its operating point value, and the first rising edge begins
  there: a delay of 0 puts the first edge at t = 0, while a nonzero one keeps the clock quiet until then. The delay is
  an absolute time, so it does not change with the frequency.
- It is an ideal voltage source: it has no output resistance and delivers any current the circuit asks for. It is not
  an AC source, so an AC sweep is not excited by it and a noise analysis cannot refer to it.

A **logic input** is a constant voltage source from its terminal to ground, written `V1 out 0 DC 5` when high and
`V1 out 0 DC 0` when low. High drives the logic level (5 V by default, editable) and Low drives 0 V; both start low,
so an unconnected net reads 0. It is the natural way to give a gate or a latch a defined level to start from, such as
the SET or RESET input of a flip-flop, and it holds that level for the whole run.

A circuit made only of logic parts, clocks, logic inputs and VCC supplies needs no Ground: the clocks, the inputs,
the supplies and the bridges of the logic parts all refer to node 0 in the netlist, so the reference exists without
the symbol, and the gate outputs need no load. Any other part brings the rule back: a resistor or an analog source
would have no node to return to, so the run stops with "The circuit has no ground".

A **logic output** has no model: it writes no netlist line and only reads the voltage of its node from the result,
against its own logic level, as a gate input would (1 at 70% of the level or above, 0 at 30% or below, unknown in
between). It loads nothing and needs no Ground. A **7-segment display** is the same with one input per segment.

## Independent sources

**Voltage source** (`V`, named Vin) and **current source** (`I`) take one of nine waveforms:

| Waveform | Transient | Operating point and DC sweep | AC sweep |
|---|---|---|---|
| DC | the value | the value | not excited |
| AC | `SIN(offset amplitude frequency)` | the offset | the AC magnitude |
| Pulse | `PULSE(low high delay rise fall width period)` | the low level | not excited |
| EXP | `EXP(v1 v2 td1 tau1 td2 tau2)` | v1, the value it starts from | not excited |
| SFFM | `SFFM(vo va fc mdi fs)` | vo, the offset | not excited |
| AM | `AM(vo 0 va mf fc td)` | vo, the offset | not excited |
| PWL | `PWL(t1 v1 t2 v2 ...)` | v1, the first point | not excited |
| Noise | `TRNOISE(na nt alpha namp rtsam capt emt)` | the offset | not excited |
| Random | `TRRANDOM(type ts td p1 0)` | the offset or mean | not excited |

- The AC magnitude is set apart from the sine amplitude, as in SPICE, and is 1 by default so a Bode plot reads as
  gain. The sine has no phase, delay or damping.
- Every waveform writes the value it starts from as the DC value, so the operating point and a DC sweep match the
  beginning of the transient, as the low level of a pulse does.
- The exponential `EXP(v1 v2 td1 tau1 td2 tau2)` starts at v1, rises towards v2 with time constant tau1 from td1 on,
  then decays back towards v1 with time constant tau2 from td2 on. It defaults to 5 V (1 mA for a current source),
  rising from 1 ms to a 0.5 ms time constant and falling from 5 ms with a 1 ms time constant, all within the default
  10 ms transient.
- The single-frequency FM `SFFM(vo va fc mdi fs)` is vo plus va times a carrier at fc whose phase swings by mdi
  times a sine at fs. It defaults to a 1 kHz carrier of 1 V (1 mA) with a modulation index of 5 and a 100 Hz signal.
- The amplitude modulation `AM(vo 0 va mf fc td)` is vo plus va times a sine at mf times a sine at fc, both from td
  on, and holds 0 until td. The `0` is the modulation offset of ngspice, so the carrier is suppressed and the
  waveform is the offset plus the two sines; a nonzero offset vo shows the carrier on a level instead, and is also
  the operating point value. It defaults to 0 V and 1 V (1 mA), a 100 Hz modulation on a 1 kHz carrier without
  delay.
- The piecewise linear `PWL(t1 v1 t2 v2 ...)` holds v1 before t1, joins the points with straight lines and holds the
  last value after the last point. It defaults to `0 0, 1m 5, 2m 0` (1 mA instead of 5 for a current source). The
  points are edited as one text of "time value" pairs in the part editor; at least two are needed, times are not
  negative and strictly increase. **Import CSV...** reads them from a table of two columns, time then value, split by
  commas, semicolons, tabs or spaces, with SPICE scale suffixes allowed, one header row, empty lines and `#` or `//`
  comments skipped. **Import WAV...** reads an uncompressed WAV file (PCM of 8, 16, 24 or 32 bits, or float of 32 or
  64 bits) as one point per sample from 0 s, the channels averaged to mono and full scale set to the **WAV peak**
  field. The points are stored in the schematic, so the file is not needed again; a table of more than 64 points
  shows as a summary (count, span and range) with **Reset points** in place of the text. Both engines run the
  imported points as any PWL; Nodalys finds the segment of each time by bisection, so a recording of a million
  samples costs little per step.
- The noise source `TRNOISE(na nt alpha namp rtsam capt emt)` is `DC offset` plus transient noise: Gaussian white
  noise of rms na with a new sample every nt (the output is a straight line between samples, so its rms over time is
  sqrt(2/3) of na and its density is na times sqrt(2 nt) per root hertz, flat up to 1 / (2 nt)), 1/f noise of
  amplitude namp with the exponent alpha, and a telegraph signal between 0 and rtsam with mean capture and emission
  times capt and emt. A part whose amplitude is 0 is written as 0, and nt is 0 when the white and 1/f parts are both
  off, which ngspice then ignores. nt must be positive otherwise: a negative one makes ngspice loop forever, so it never
  reaches it, and alpha must be between 0 and 2. It defaults to 100 mV rms (100 uA for a current source) at 10 us, with
  the 1/f and telegraph parts off. ngspice 47 does not seed the white and 1/f noise, so they change on each run; the
  telegraph part follows the seed.
- The random source `TRRANDOM(type ts td p1 0)` holds a value for ts, from td on: type 1 is uniform (p1 the range
  either side of the offset), 2 Gaussian (p1 the standard deviation), 3 exponential (p1 the mean) and 4 Poisson (p1
  lambda). The offset or mean is the DC value of the source, since ngspice adds that to what TRRANDOM gives, and it is
  what the source holds before td. It defaults to a Gaussian with 100 mV at 10 us. The seed option makes it repeat.
- Both stop the transient at every sample, so a transient may not span more than a million points counting the
  finest step of a noise or random source, and a live run's stop time is cut to keep within it. The Seed of the
  transient settings is written as `.options seed=N` only when it is not 0. ngspice draws the Gaussian values in
  pairs and keeps the second across runs, so a seeded Gaussian random source repeats only every other run in one
  session; the uniform, exponential and Poisson ones, and the telegraph signal, repeat every run.
- Both sources are ideal: a voltage source has no internal resistance and a current source no output resistance,
  so they deliver any current or voltage the circuit asks for.
- A current source pushes its current from terminal 1 to terminal 2 through itself, into the node at terminal 2.

**VCC** is a DC voltage source from its terminal to ground, with the same limits. **Ground** is node 0, the
reference of every voltage; it is not an element and carries no current of its own. A **net label** is no element
either: it only joins the nodes of every point with the same name, compared without regard to case, so the netlist
has no line for it and the nodes are numbered as if those points were wired together. A net named `0` or `GND` is ground, and one named `VCC` joins every VCC supply, so two supplies of different
voltages must not share that name.

An **initial voltage** is no element either: it sets the voltage its node starts a transient at, and the netlist has
one line for it, `.ic V(node)=value`, with no element. Its value is that voltage, in volts and of either sign. Only
the transient reads it:

- Without a capacitor or inductor that has an initial condition, the transient starts from an operating point, and the
  node is held at the voltage in that solve, as ngspice does with `.ic` and Nodalys does with a stiff source that it
  removes afterwards. The rest of the circuit starts at the point that is consistent with the held node, the
  capacitors charged to it, and the node is released when the transient begins at t = 0. A divider whose middle node is
  held at 4 V, over two equal resistors, starts its lower node at 2 V.
- With such a part, the transient runs with `uic` and has no operating point to hold the node in. The voltage then only
  sets the starting voltage of the capacitors that have no initial condition of their own and sit across the node, as
  in SPICE (a capacitor to ground starts at the node voltage, one between two nodes at their difference); a node with
  no capacitor on it has nothing to start from and is solved as usual. Nodalys follows the same rule, so the two
  engines agree.
- The operating point, the DC sweep, the AC sweep and the other small-signal analyses leave it out of the circuit.
- Two parts on one node need the same voltage. A part on ground or on a node nothing is connected to is refused with a
  message. A circuit of only an initial voltage and parts that tie themselves to ground needs no Ground.
- A part inside a block body starts the node of each instance of the block, and the instances of blocks inside it too.
  ngspice does not read `.ic` inside a `.subckt`, so the netlist writes one line per instance at the top, named by the
  instances down to the node (`.ic V(X1.X2.5)=value`); Nodalys gives the initial condition to the node it makes for each
  instance. A part on a pin of the block sets the outer node that instance connects the pin to, so it must agree with a
  part on that net outside, and is refused when the instance connects the pin to ground.

A **nodeset** is no element either, and writes one line, `.nodeset V(node)=value`. Its value is a voltage, in volts and of
either sign, and it is a starting guess and not a held value, unlike an initial voltage:

- Every solve of an operating point starts with the node pulled to the voltage by a stiff conductance, and then lets it
  go and converges again from the point it found, as SPICE does. A circuit with one operating point ends there
  whatever the guess; a circuit with several ends in the one nearest it. ngspice does this natively, and Nodalys does
  it in `SolveNewton`: a first pass with the `NodesetDevice` stamped, a second without it, and a plain solve if the
  first finds nothing.
- Every analysis that starts from an operating point reads it: the operating point, the DC sweep (for its first point;
  the next points start from the one before, so a sweep through a hysteresis loop keeps its branch), the AC sweep, the
  transfer function, the noise, sensitivity, pole-zero and S-parameter analyses, and the transient that starts from an
  operating point. A transient with `uic` has no operating point to guess, so it ignores it. The harmonic balance
  reads it in the DC bias that its Newton starts from, so a circuit with several states runs its balance around the
  one the nodesets pick.
- It adds nothing to the circuit once released, so it never changes the result of a circuit that has one operating
  point, and a nodeset and an initial voltage on one node may differ.
- The checks are those of the initial voltage: two different voltages on one node, ground and a node no part touches
  are refused with a message, and a part in a block body acts on the node of each instance (`.nodeset V(X1.X2.5)=value`
  at the top of the netlist, since ngspice does not read it inside a `.subckt`).
- ngspice 47 crashes in a transfer function (`.tf`) when the netlist has a `.nodeset` card, with or without a nonlinear
  device (an initial voltage, `.ic`, is fine, and so is every other analysis). imcsim does not work around it: the
  transfer function is refused on ngspice for a circuit with a nodeset, in a block body included, with the reason as
  the tooltip of the disabled analysis, and Nodalys runs it.

## Solver options

The tolerances, the integration method and the nominal temperature of a run are options of the schematic, in the Solver
section of the analysis settings. Both engines read them:

| Option | ngspice | Nodalys | Default |
|---|---|---|---|
| Relative tolerance | `.options reltol=` | `ConvergenceOptions::RelTol` | 1e-3 |
| Current tolerance | `.options abstol=` | `ConvergenceOptions::CurrentAbsTol` | 1e-12 A |
| Voltage tolerance | `.options vntol=` | `ConvergenceOptions::VoltageAbsTol` | 1e-6 V |
| Integration method | `.options method=trap\|gear` | `TransientConfig::Method` (trapezoidal or Gear-2) | trapezoidal |
| Nominal temperature | `.options tnom=` | the nominal temperature of `Circuit::SetTemperature()` | 27 C |

The netlist writes one `.options` line with the options that are not the default, so a circuit that leaves them alone has
no line. A circuit with a fuse that leaves the method to the program writes `.options method=gear` on a line of its own,
once (a fuse in a block too), and an explicit method replaces it, so the method is never written twice; Nodalys follows
the same rule. The ranges are checked before a run: reltol 1e-9 to 0.1, abstol 1e-18 to 1e-6 A, vntol 1e-12 to
1e-2 V, tnom -200 to 500 C. The nominal temperature is where the parameters of the diode, BJT and MOSFET models are
given; the run itself is at 27 C unless the temperature is stepped, so a model that says it was extracted at 77 C and
is simulated at 27 C has a lower saturation current than its parameters say.

## Controlled sources

| Part | SPICE element | Output | Gain unit |
|---|---|---|---|
| VCVS | `E` | voltage = gain x control voltage | V/V |
| VCCS | `G` | current = gain x control voltage | A/V |
| CCCS | `F` | current = gain x control current | A/A |
| CCVS | `H` | voltage = gain x control current | V/A |

They are linear and ideal: no output resistance, no input loading on the control pins, no bandwidth limit and no
saturation, so their output can reach any value. A current-controlled source follows a current through a voltage
source, as ngspice requires: the source itself for a voltage source or VCC, or a 0 V probe that imcsim adds in
series with the controlling part.

## Behavioral sources

A behavioral voltage or current source is an ngspice `B` element whose output is an expression: `B1 n+ n- V=...` or
`I=...`. imcsim writes each `V(NET)` as `v(node)`, `V(A, B)` as `v(a,b)`, and each `I(R1)` as the current of the voltage
source ngspice follows it through, the part's own or a 0 V probe in series with it, as for a current-controlled source.
Everything else, numbers with SPICE suffixes, operators, comparisons, the ternary `a ? b : c` and functions such as
`tanh`, `exp`, `abs`, `min`, `max`, `time` and `temper`, reaches ngspice as written and follows its rules.

- The output is ideal, as for the controlled sources: no output resistance and no limit, so an expression that grows
  without bound, such as `exp(V(IN))`, can stop the solver.
- In `.ac` and `.noise` the source is linearized at the operating point: `V(IN)*V(IN)` has the gain `2*V(IN)` there,
  and nothing at all around 0 V. A behavioral source adds no noise.
- `time` is 0 in `.op`, `.dc` and the small-signal analyses; a transient follows it. ngspice has a defect here: in a
  `.dc` it sets `time` to the previous point of the sweep, which Nodalys does not copy, so avoid `time` in a DC sweep.
- Inside a block, the expression reads the nets and currents of the block.
- Nodalys runs the same language, with the semantics ngspice has (checked against ngspice 47): `log` is the natural
  logarithm, `^` and `**` group from the left and give 0 for a negative base to a fractional power, `pwr(x, y)` is the
  sign of `x` times `|x|^y`, `u(0)` is 0.5 and `nint` rounds a half to the even integer. It refuses, with the name in the
  message and before the run, what ngspice reads and Nodalys does not: `limit()` (a Monte Carlo function in ngspice,
  not a clamp, so write `min(max(x, low), high)`), `atan2()` (ngspice has none either), the random functions and
  `hertz`. A time-dependent expression is also refused in the harmonic balance. See
  [`nodalys/behavioral_source.md`](nodalys/behavioral_source.md) for the grammar and the table of every function.

## Diodes, Zener diodes and LEDs

All three use the SPICE diode model (`D`), with these parameters:

| Parameter | Meaning |
|---|---|
| IS | saturation current |
| N | emission coefficient |
| RS | series resistance |
| BV, IBV | reverse breakdown voltage, and the current at which it is reached |
| CJO, VJ, M | zero-bias junction capacitance, junction potential and grading coefficient |
| TT | transit time, which sets the reverse recovery charge |
| IF max, P max | datasheet average forward current and power dissipation, which are not part of the SPICE model |

Ready models:

| Kind | Models |
|---|---|
| Diode | 1N4148 (small-signal switching, 100 V), 1N4007 (rectifier, 1000 V 1 A), 1N5819 (Schottky, 40 V 1 A) |
| Zener | 5V1, 3V3, 12V (named after their breakdown voltage) |
| LED | Red (1.85 V at 20 mA), Green (2.2 V at 20 mA), Blue (3.3 V at 20 mA), the typical values of their Kingbright datasheets |

Any of them can switch to **Custom** and edit the parameters, starting from the model it replaces.

- A Zener regulates at BV in reverse. For the other diodes and LEDs, BV is their rating: the simulation still
  conducts in breakdown, as ngspice does, and imcsim warns when the reverse voltage reaches it.
- The ratings (forward current, power) are checked after each simulation, as for transistors: the forward current
  and the power on their average over the run (the forward current is the datasheet IF(AV), so a rectifier that peaks
  above it into a capacitor is fine; only the forward part of the current counts), the voltages and currents of
  transistors at their peak, with the same warnings. A Zener regulating in reverse is judged
  on power alone, since its rating is the dissipation. A diode imported from a library has no ratings. The ready
  models carry the values of a named datasheet (for example 200 mA and 500 mW for the 1N4148 from onsemi, 1 A and
  1.25 W for the 1N4007 from Diodes Inc, 30 mA and 75 mW for the red LED from Kingbright), listed in
  [Datasheets of the ready models](#datasheets-of-the-ready-models), and a custom diode starts from those of the model it replaces; files saved before the
  ratings existed take them from the default model.
- An LED is a diode whose parameters give its forward voltage; light output is not modeled.
- Not modeled: temperature, forward recovery and package parasitics. The gradual knee of a real Zener at low
  current is only approximated, through BV and IBV.

## Bipolar transistors

NPN and PNP transistors use the SPICE Gummel-Poon model (`Q`), with these parameters:

| Parameter | Meaning |
|---|---|
| IS | saturation current |
| BF, BR | forward and reverse current gain |
| VAF | forward Early voltage (0 turns the Early effect off) |
| IKF | knee current where the gain rolls off at high current (0 turns it off) |
| ISE, NE | base-emitter leakage, which lowers the gain at low current |
| RB, RC, RE | base, collector and emitter resistances |
| CJE, CJC | base-emitter and base-collector junction capacitances |
| TF | forward transit time, which sets the high-frequency limit |

Ready models: 2N3904, 2N2222A and BC547B (NPN), 2N3906, 2N2907A and BC557B (PNP). Custom parameters start from the
model they replace.

- The effective gain depends on the current: with ISE, a 2N3904 between 0.7 and 1.4 mA has a gain of about 140 to
  150, well below its BF of 416.
- The datasheet ratings (VCEO, IC max, P max) are not part of the SPICE model: imcsim checks the results against
  them and warns. Voltages and currents are checked at their peak, power on its average over the run.
- Gummel-Poon parameters not listed above (reverse Early voltage, reverse knee current, base-collector leakage,
  excess phase, substrate capacitance) stay at their ngspice defaults, which turn them off. Temperature and
  quasi-saturation, which Gummel-Poon does not describe, are not modeled.

## MOSFETs

N- and P-channel MOSFETs use the SPICE level 1 model (`M`), the Shichman-Hodges square law, with these parameters:

| Parameter | Meaning |
|---|---|
| VTO | threshold voltage, negative for P-channel |
| KP | transconductance parameter; the drain current is KP/2 x W/L x (VGS - VTO)² in saturation |
| LAMBDA | channel-length modulation |
| RD, RS | drain and source resistances |
| CGSO, CGDO | gate-source and gate-drain overlap capacitances |
| W, L | channel width and length |
| IS, N | saturation current and emission coefficient of the body diode |
| RB | series resistance of the body diode |
| CJO, VJ, M | zero-bias junction capacitance, junction potential and grading coefficient of the body diode |
| TT | transit time of the body diode, which sets its reverse recovery |

Ready models: 2N7000, BS170 and IRF540N (N-channel), BS250 and IRF9540N (P-channel).

- The body is tied to the source, as in a discrete MOSFET, so there is no body effect.
- The body diode runs from the source to the drain of an N-channel part (the other way for a P-channel one) and is
  the diode of Nodalys with the figures above, so it behaves as a diode part with the same IS, N, RS, CJO, VJ, M and
  TT would, without breakdown. Its defaults are the level 1 drain junction of ngspice (IS 10 fA, N 1, VJ 0.8 V, M 0.5,
  nothing else), which the ready models keep: it conducts in reverse, but drops about 0.9 V at 30 A where an IRF540N
  drops about 1.3 V at 16 A, and has no reverse recovery. RB adds its drop at high current, and TT stores the charge
  TT x IF while it conducts IF, which a hard turn-off sweeps out as the reverse recovery charge.
- **On ngspice, N, RB and TT are left out**: the level 1 model has a drain junction, which the netlist (and so the
  Netlist window and the export) gives IS, CJO, VJ and M of the part as its IS, CBD, PB and MJ, the same figures in the
  same units, but it has no emission coefficient, series resistance or transit time. When a part sets N, RB or TT away
  from its default, a run on ngspice warns that it leaves them at the default; Nodalys simulates the whole body diode.
  A library `.model` card may give the figures under these names, or under the level 1 names of the drain junction
  (CBD for CJO, PB for VJ, MJ for M), and when a card has both, these win; ngspice reads such a card itself, and its
  level 1 model takes IS, CBD, PB and MJ but not N, RB or TT.
- When a stepped analysis steps the temperature, Nodalys moves the body diode by the temperature law of a diode
  (EG 1.11 eV, XTI 3), whose forward drop stays within 2 mV of the level 1 junction of ngspice from -40 to 150 °C.
  Like the level 1 junction of ngspice, it adds no noise. See [`nodalys/mosfet_device.md`](nodalys/mosfet_device.md).
- Like transistors, the ratings (VDS, VGS, ID, P max) are checked after each simulation, except for a model imported
  from a library (see [Blocks and library models](#blocks-and-library-models)).
- Not modeled: subthreshold conduction, velocity saturation and other short-channel effects, the nonlinear gate
  capacitances of power MOSFETs, and temperature. Level 1 is fine for switching and biasing studies, rough for
  precise analog work.

## IGBTs

An IGBT is the MOS-gated bipolar switch of power converters: terminal 1 is the collector, terminal 2 the gate and
terminal 3 the emitter. Its model takes the figures a datasheet gives:

| Figure | Meaning |
|---|---|
| VGE(th) | gate voltage the channel opens at |
| gfs, gfs at IC | transconductance and the collector current it is given at; the channel carries K/2 (VGE - VGE(th))² with K = gfs² / (2 IC) |
| V0, RCE | the on-state line VCE(sat) = V0 + RCE × IC of the conducting part |
| Cies, Coes, Cres | input, output and reverse transfer capacitances, constant |
| Tail share, tail tau | the tail current of a turn-off: a share of the current that fell, decaying with tau |
| Diode VF | forward voltage of the co-packaged diode at the rated current; 0 leaves the diode out |
| VCES, VGES, IC max, P max | ratings, checked after each simulation |

Ready models: 600V 30A and 1200V 40A, typical figures of two classes of trench IGBT with a co-packaged diode rather
than of one part number (the 1200 V one has the longer tail).

**Only Nodalys simulates the IGBT**; ngspice refuses it with the reason. The Netlist window and the export write it as
an instance of an `imcsim_igbt` subcircuit, the classic picture of an N-channel MOSFET driving the base of a PNP, which
no run checks. Nodalys runs it as one device whose current is the smaller of the channel and the on-state line, blended
smoothly so every analysis can linearize it, with the three capacitances around it and the diode from emitter to
collector ([`nodalys/igbt_device.md`](nodalys/igbt_device.md)):

- **Switching**: the gate-collector capacitance Cres makes the Miller plateau, where the gate holds while the collector
  swings, so a gate resistor sets the switching speed. At turn-off the collector current does not stop with the
  channel: a tail of its share of the current flows on and decays with tau, which is where an IGBT loses its switching
  energy.
- **The IGBT chopper** of the Switching examples switches 200 V into a 1 mH, 10 Ohm load at 10 kHz with a freewheeling
  diode, and shows the tail at each turn-off.
- **Ratings**: VCE and VGE are checked at their peak, IC at its peak (the co-packaged diode counts, as the package
  carries it), and power on its average over the run.
- Not modeled: capacitances that fall with the collector voltage, a tail that depends on the voltage or the
  temperature, avalanche, latch-up, short-circuit withstand and temperature. The reverse blocking is the leakage alone,
  without breakdown. Every analysis takes it, the harmonic balance and the pole-zero included, since it has no latch.

## Op-amps

Terminals: output, non-inverting input (+), inverting input (-), V+ and V-. An op-amp is either ideal or a Boyle
macromodel.

### Ideal

A transconductance drives a resistor and a capacitor, then a unity-gain buffer drives the output:

- 100 dB of open-loop gain, with one pole set by the gain-bandwidth product (GBW, 1 MHz by default).
- No input current and no output resistance.
- The output saturates within about 10 mV of the V+ and V- pins, through two sharp diodes that clamp the internal
  node. The supply pins carry only that clamp current, while the output saturates.

It has no slew rate, offset or current limit, and its output current returns through ground rather than through
the supply pins. It is noiseless: its internal resistor is marked `noisy=0`, and only the leakage of its clamp diodes
remains, picovolts per root hertz, which the noise analysis lists at 0.00%.

### Boyle macromodel (uA741, LM358, TL072, NE5532, OP07 and Custom)

The macromodel of G. Boyle, B. Cohn, D. Pederson and J. Solomon (IEEE Journal of Solid-State Circuits, 1974), the
basis of most SPICE op-amp models from vendors for decades:

1. **Input stage**: a differential pair with resistive loads and a tail current. It sets the input bias current,
   and with the compensation capacitor, the slew rate and the gain-bandwidth product. The pair is NPN (the uA741),
   hanging from V+, or PNP (the LM358) or P-channel JFET (the TL072), hanging from V- with its tail current from V+,
   which lets the inputs go down to V-. A source in series with the non-inverting input adds the input offset
   voltage.
2. **Gain stage**: a transconductance into a 100 kΩ resistor, with a 30 pF Miller capacitor, plus a second
   transconductance from the common-mode voltage that sets the CMRR.
3. **Output stage**: a transconductance into the output resistance, and the voltage and current limiters of Linear
   Technology's macromodels, which steal drive from the gain stage instead of clamping the output with large
   internal currents.
4. **Supply current**: a current source between the supply pins draws the rest of the quiescent current.

Its element values are worked out from datasheet specifications with the equations of Linear Technology's
application note AN48:

| Specification | Sets |
|---|---|
| Slew rate | tail current, IEE = SR x C2 |
| Gain-bandwidth product | load resistances, RC = 1 / (2π x GBW x C2) |
| Input bias current | transistor gain, β = IEE / 2 / IB; for a JFET pair, the gate leakage IS = IB / 2 |
| Phase margin | excess-phase capacitor, C1 = C2 / 2 x tan(90° - PM) |
| Open-loop gain | second-stage gain, GB = Avol / (GA x R2 x RO2) |
| CMRR | common-mode transconductance, GCM = GA / CMRR |
| Output resistance | RO2 |
| Short-circuit current | threshold of the current limiter |
| Headrooms | how close the output gets to V+ and V- |
| Supply current | the quiescent current source |

**uA741** uses typical datasheet values (106 dB, 1 MHz, 0.5 V/µs, 80 nA of bias current, 90 dB of CMRR, 75 Ω,
25 mA, an output 1 V short of each supply, 1.7 mA of supply current) and an assumed 60° of phase margin. Simulated, it gives
105.9 dB, 0.505 V/µs, 13.98 V of swing from ±15 V into 10 kΩ and 24.7 mA into a short. **LM358** (PNP input) and
**TL072** (JFET input) take the typical values of their TI datasheets, SLOS068AB and SLOS080W: 100 dB, 0.7 MHz,
0.3 V/µs, 20 nA, an output 1.5 V short of V+ and 5 mV short of V- for the LM358, and 106 dB, 5.25 MHz, 20 V/µs, 56°,
65 pA, an output 1.5 V short of each supply for the TL072. **NE5532** (SLOS075K: 100 dB, 12 MHz, 5 V/µs, 200 nA, 38 mA)
and **OP07** (SLOS099H, the OP07C: 112 dB, 0.6 MHz, 0.3 V/µs, 1.8 nA, 120 dB of CMRR) are NPN parts, both with an
output 2 V short of each supply. Every ready model carries the typical input offset of its datasheet, as a positive
voltage at its + input (0.3 mV for the uA741, 3 mV for the LM358 and TL072, 0.5 mV for the NE5532, 60 µV for the OP07):
a datasheet gives its typical size, not its sign, so a real part may have it either way, and an amplifier with a gain
of 11 shows eleven times it at its output. **Custom** takes the same specifications from any datasheet, with the input
stage and an input offset voltage.

Limitations:

- Its GBW comes out about 10% low, since the equations leave out the second pole that sets the phase margin.
- The JFET pair sets its gain through BETA with no source resistors, so its gain-bandwidth product holds at small
  signals; its transconductance falls when a large step steers the tail current, which the slew rate covers.
- The LM358 output is a plain class AB stage here: its crossover distortion and the weak sinking near V- of the real
  part are not modeled. Its output gets within about 50 mV of V- into 10 kΩ, not the 5 mV of the datasheet, since the
  diodes of the voltage limiter turn on gradually.
- Not modeled: input offset current, temperature, the common-mode input range, power supply
  rejection, more than two poles, and an output current drawn from the supply pins (it returns through ground).
- Noise comes from its input transistors and internal resistors, so it has the right shape (shot and thermal noise
  of the input pair) but not the voltage and current noise densities of a datasheet.

## Datasheets of the ready models

The ratings imcsim checks the results against, and the specifications of the ready op-amps and fuses, come from these
datasheets:

| Part | Datasheet | Figures |
|---|---|---|
| 1N4148 | onsemi 1N914/D Rev. 6 | 200 mA, 500 mW |
| 1N4007 | Diodes Inc DS28002 Rev. 11 | 1 A; 1.25 W from 100 K/W to ambient and a 150 °C junction |
| 1N5819 | onsemi 1N5817/D | 1 A; 1.25 W from 80 °C/W and a 125 °C junction |
| Zeners (3V3, 5V1, 12V) | Vishay BZX55, document 85604 Rev. 2.0 | 500 mW; 200 mA forward, where its forward voltage is specified |
| Red, green and blue LEDs | Kingbright WP7113SRD/D V.9A, WP7113SGD V.11B, WP7113QBC/D V.18B | 30 mA and 75 mW, 25 mA and 62.5 mW, 30 mA and 120 mW; 1.85, 2.2 and 3.3 V typical at 20 mA |
| 2N3904, 2N2222A, BC547B, 2N3906, 2N2907A, BC557B | onsemi 2N3904/D Rev. 3, P2N2222A/D Rev. 7, BC546/D Rev. 8, 2N3906/D Rev. 4, P2N2907A/D Rev. 6, BC556B/D Rev. 3 | VCEO and IC of each; 625 mW in TO-92 |
| 2N7000 | onsemi 2N7000TA/D Rev. 1 | 60 V, 30 V, 200 mA, 400 mW |
| BS170 | onsemi BS170/D Rev. 7 | 60 V, 20 V, 500 mA, 350 mW |
| IRF540N | Fairchild IRF540N Rev. C | 100 V, 20 V, 33 A, 120 W |
| BS250 | Philips BS250, April 1995 | 45 V, 250 mA, 830 mW |
| IRF9540N | International Rectifier PD-91437B | 100 V, 20 V, 23 A, 140 W (not checked against a copy) |
| LM358 | TI SLOS068AB, October 2024 | table 5.7 |
| TL072 | TI SLOS080W, July 2025 | tables 5.8 and 5.9 (TL07xC and TL07xI); short-circuit current of the TL07xH |
| NE5532 | TI SLOS075K | tables 5.5 and 5.6; no output swing in this revision, so 2 V from the ±13 V common-mode range |
| OP07 | TI SLOS099H, March 2023 | table 6.5, OP07C |
| uA741 offset | TI SLOS094H, February 2026 | 0.3 mV typical |
| Fast fuses | Littelfuse 217 Series, revised 10/30/20 | nominal melting I2t and cold resistance |
| 1 A slow-blow fuse | Littelfuse 218 Series, revised 02/23/15 | 6.73 A2s, 61.3 mOhm |

The uA741 keeps the classic typical values of the part. TI's revision of February 2026 (SLOS094H) describes a newer
die, with 0.13 mA of supply current and picoamperes of bias current, which is not the part most circuits were drawn for.

## Blocks and library models

- A block is written as a `.subckt` with one X line per instance. Its node numbers are its own, so two blocks or two
  instances never share an inner node, but node 0 inside a block is the ground of the whole circuit. Its parameters
  go on its `.subckt` line as `params:`, with their defaults, and an instance writes only the values it overrides.
- The `.model` lines inside a block are renamed after it (`imcsim_RC_LOWPASS_...`), since ngspice keeps model names
  global and two blocks with a custom part of the same name would otherwise share one model.
- A block kept as SPICE text is written as it came from its library, between a `.subckt` line with its own ports and
  `.ends`; imcsim reads none of it for ngspice, which simulates whatever the vendor modeled, and Nodalys reads it with
  its own subcircuit reader, which refuses what its devices cannot simulate.
- The ready logic blocks are ordinary blocks of the gates and flip-flops above, at a 5 V logic level and a 10 ns
  propagation delay per part. They inherit the timing of their parts: the 4-bit counter is a ripple counter, so its
  outputs change one after another and pass through other values for a few tens of nanoseconds, which a bus lane shows
  as a short sliver; the adder's carry ripples through its four stages in the same way.
- A library model is written once as `LIB_` and its name, which no ready model uses. imcsim does not read its
  parameters: a part with one gets no rating warnings, since a `.model` holds no datasheet ratings, and a MOSFET with
  one takes its channel width and length from the model, or the ngspice defaults, instead of the W and L of the
  custom fields. An LED with a library model glows a warm white, since the model says nothing of its color.

## References

- ngspice manual: [ngspice.sourceforge.io/docs.html](https://ngspice.sourceforge.io/docs.html), for every SPICE
  element and model parameter above.
- G. Boyle, B. Cohn, D. Pederson, J. Solomon, "Macromodeling of Integrated Circuit Operational Amplifiers", IEEE
  Journal of Solid-State Circuits, vol. SC-9, no. 6, December 1974.
- W. Jung, "Using the LTC Op Amp Macromodels", Linear Technology Application Note 48, 1991.
- B. Baker, "Operational Amplifier Macromodels: A Comparison", Burr-Brown Application Bulletin AB-046 (TI SBOA027),
  1993.
