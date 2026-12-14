# imcsim user guide

How to read what imcsim measures, plots and exports. The [README](../README.md) covers building and running, and
[Simulation models](models.md) the model behind every part.

## Editing

- **Command bar**: one row under the menu, across the window. Select, Wire (W) and Probe (P), then Undo, Redo and Fit
  on the left, the part search after them, and the analysis, Live and Run (F5) at the right end, where Run stays
  whatever the size of the window. Hover a button for its name and shortcut.
- **Part rail**: the column of part buttons down the left of the schematic, each showing its symbol. The resistor,
  capacitor, inductor, ground and op-amp have a button each; sources, supplies and labels, diodes, transistors,
  controlled sources, adjustable parts, switches, logic inputs and outputs, gates, flip-flops and the ready logic
  blocks share one button per group, marked in its corner: a click places the part last picked, and holding it (or a
  right click) lists the others beside the rail. The button at the bottom goes to the part search.
- **Editing a part**: double-click it, or select it and press Enter, to open its properties at the top of the
  schematic; edits apply as you type, and Enter, Esc or a click outside closes them. With a part selected, typing a
  number starts editing its main value right away: `4k7` and Enter make a resistor 4.7k. Values take SPICE suffixes, and a whole
  number may put its decimals after the suffix, as resistor codes do (`4k7`, `2M2`, `3u3`). The Properties window
  beside Output keeps the same fields docked.
- **Renaming a part**: the Name field of its properties takes a new name when you press Enter or click away. The name
  keeps the letter the part starts with, which tells ngspice what the part is (`R` for a resistor, `X` for a block,
  `U` for a gate), then letters, digits or `_`, such as `RLOAD` or `XCOUNT`; no two parts may share a name, whatever
  its case. A name that cannot be used says why and the part keeps its own. The measured current of the part, a
  controlled source that follows it and the math channels that read `I(name)` follow the new name.
- **Potentiometer**: its properties hold the resistance between its ends and the wiper, a slider from 0% at terminal 1
  to 100% at terminal 2. Move the wiper and run again to see the output change. During a live run, use the mouse wheel
  over the part or its Wiper field to change it while the simulation continues (see Live runs).
- **Initial conditions**: a capacitor and an inductor have an Initial field beside the value, for the voltage the
  capacitor starts charged to or the current the inductor starts carrying; the sign is free. When any part has one,
  the transient runs with `uic`, so the circuit starts from those values without an operating point first, and says so
  as a warning. Capacitors and inductors left empty then start at zero, not at their operating point values, so set
  every part that should start charged. The operating point, the AC sweep and the DC sweep ignore the initial
  conditions.
- **Initial voltage of a node**: the small square on a lead, in the same button as net labels and VCC (search "initial"),
  placed on a wire or a terminal, sets the voltage that node starts a transient at, and reads `IC 2.5V` beside it, the
  voltage being the part's Value. Use it when a circuit has no source to start it, such as an RC network that should
  discharge from a chosen voltage, or when it has a balance point that it would never leave by itself, such as an
  astable multivibrator or a ring oscillator (see the astable multivibrator example). Without initial conditions of
  capacitors or inductors, the node is held at its voltage while the starting point of the transient is found, so every
  other node starts where that is consistent with it (a node of a divider held at 4 V pulls the rest with it), and then
  the node is released and the circuit evolves on its own. With the Initial field of a capacitor or inductor in use,
  the transient has no operating point (`uic`) and a node voltage only reaches the capacitors across that node, which
  start at it; a node with no capacitor on it does not start anywhere in particular. Both engines mean the same. Two
  parts on one node must agree, ground cannot take one, and a node needs a part connected to it. A part inside a block
  body starts that node in every instance of the block; on a pin of the block it starts the net each instance connects
  the pin to, and must agree with a part on that net outside. Only the transient reads it; the operating point, the AC and DC
  sweeps and the other small-signal analyses ignore it, so it never changes their results.
- **Nodeset**: the small diamond on a lead beside the initial voltage in the same button (search "nodeset"), placed on a
  wire or a terminal, reads `NS 2.5V` beside it, the voltage being the part's Value. It is a starting guess for the
  operating point and not a held voltage: the solver first finds the point with the node pulled to the guess, then lets
  go and converges again from there. A circuit with one operating point ends where it always does, whatever the guess;
  a circuit with several, such as a latch, a flip-flop made of transistors or a Schmitt trigger, ends in the stable
  state nearest the guess, so a nodeset on each of two cross-coupled nodes picks which transistor conducts (the
  bistable example shows it). Every analysis that starts from an operating point reads it, the transient included
  (when it starts from one, that is, without the Initial field of a capacitor or inductor in use, which has none to
  guess), and a DC sweep reads it for its first point only, the others continuing from the point before. The harmonic
  balance reads it in the DC bias it starts from, so it runs around the state the nodesets pick. The same rules as the
  initial voltage apply: two on one node must agree, ground cannot take one, a node needs a part connected to it, and
  one inside a block acts on the node of each instance. Both engines mean the same. The Transfer function analysis is
  the one exception: ngspice cannot run it on a circuit with a nodeset, so it is disabled with the reason while
  ngspice is the engine, and Nodalys runs it.
- **Switches**: a switch and a push button have a Closed (or Pressed) box in their properties, and the symbol and a
  label under it show the state. Both start open. Outside a live run, the state holds for the whole simulation. During
  a live run, click a switch to flip it or hold a push button to press it (see Live runs).
- **Switches that follow a voltage**: a voltage-controlled switch has its threshold, hysteresis and resistances in its
  properties, and a relay its coil and contact figures. Both are drawn open, since they open and close during a run.
  The Switching examples use them: a buck converter and a relay driver with a flyback diode.
- **Fuses**: a fuse is in the Switches and fuses group of the part rail. Its properties pick a ready fuse (100 mA, 500 mA,
  1 A and 5 A fast, 1 A slow-blow) or set its rated current, melting I2t and cold and blown resistance, and show the
  cooling time constant they imply. A fuse carries its rated current for ever and blows above it, open for the rest of
  the run: the branch loses its current at that instant, the symbol breaks with a gap, and the Output window warns when
  it blew. A fuse inside a block is simulated, but its blow is not drawn or warned about. Every run starts with a whole fuse, and an operating point, a DC sweep and an AC sweep always see it closed.
  The Protection example compares a fast and a slow-blow fuse (see docs/models.md).
- **IGBTs**: an IGBT is in the Transistors group of the part rail, with the collector on terminal 1, the gate on
  terminal 2 and the emitter on terminal 3, drawn as a bipolar transistor with an insulated gate plate. Its properties
  pick a ready model (600V 30A or 1200V 40A, both with a co-packaged diode) or set the figures of a datasheet: the gate
  threshold, the transconductance, the on-state line V0 + RCE IC, the three capacitances, the share and time constant
  of the tail current that flows on after a turn-off, the forward voltage of the diode (0 leaves it out) and the
  ratings. Only Nodalys simulates it: ngspice refuses a circuit with one, with the reason. The IGBT chopper of the
  Switching examples shows the Miller plateau and the tail (see docs/models.md).
- **Thyristors**: a thyristor (SCR) and a TRIAC are in the Switches and fuses group of the part rail. The SCR has anode
  on terminal 1, cathode on terminal 2, gate on terminal 3; the TRIAC has MT2 on terminal 1, MT1 on terminal 2, gate
  on terminal 3, and conducts both ways. Their properties set the on-state line (V0 and RT), the holding and trigger
  currents, the gate resistance and the breakover voltage; an optional temperature coefficient (IH tempco, Nodalys
  only) scales IH to the temperature of the run. They block until the gate is fired and latch on until the current
  falls below the holding current, and the label above the symbol shows the name and IH, clear of the gate lead. The
  gate drive must be referenced to the cathode (MT1), since the gate current returns through it; a
  TRIAC fires in all four gate quadrants. Only Nodalys simulates the TRIAC; ngspice refuses it with the reason, and runs
  the SCR. The Switching examples drive them: a half-wave controlled rectifier, one with an inductive load and a
  freewheeling diode, a controlled bridge, and a TRIAC light dimmer (see docs/models.md).
- **GTOs**: a GTO (gate turn-off thyristor), in the same group, has the SCR's terminals, anode on terminal 1, cathode on
  terminal 2 and gate on terminal 3, and two arrowheads on its gate lead. It fires and latches like an SCR, and a
  negative gate current of at least IGQ, which its properties set, turns it off while the anode current still
  flows. Its gate figures start as those of a power device (IGT 0.1 A, RG 1 Ohm, IGQ 2 A). Only Nodalys simulates
  it: ngspice refuses a circuit with one, with the reason. The GTO chopper of the Switching examples shows it
  (see docs/models.md).
- **DIACs**: a DIAC, in the same group, is the gate-less trigger diode of a dimmer, MT2 on terminal 1 and MT1 on
  terminal 2. Its properties set the breakover voltage (VBO), the on-state line it snaps back to (V0 and RT), the
  blocking resistance and the holding current, and the label under the symbol shows VBO. It breaks over either way at
  VBO and holds until its current falls below IH. Only Nodalys simulates it: ngspice refuses a circuit with one, with
  the reason. The DIAC-triggered TRIAC dimmer of the Switching examples shows it.
- **Transmission lines**: a transmission line has its own button among the passive parts of the part rail, a coaxial symbol with two
  ports: port 1 on the left (terminal 1 the center conductor, terminal 2 the shield) and port 2 on the right
  (terminals 3 and 4). Its value is the characteristic impedance Z0, and its properties set the delay and the losses
  (DC R, Skin R at Ref freq, DC G and Loss tangent); the label under it shows Z0 and the delay, and the properties show
  the quarter-wave frequency. **From geometry...** in its properties works Z0 and every parameter out from a real
  line: pick a microstrip, a stripline or a coax, type its dimensions in meters with a scale suffix ("1.6m" is
  1.6 mm), the permittivity and loss tangent of the dielectric, the conductivity of the copper and the length, read
  the figures as you type, and Apply sets them on the part. Only Nodalys simulates it: ngspice refuses a circuit with
  one, with the reason. A line
  with all losses at 0 runs in every analysis but pole-zero, a lossy one in all but the transient and pole-zero. The
  Transmission lines examples show reflections on a mismatched line and a quarter-wave transformer (see docs/models.md).
- **Touchstone blocks**: the Touchstone blocks group of the part rail places a one-port (.s1p) or a two-port (.s2p)
  block, a box with port 1 on the left, port 2 on the right on a two-port, and the reference that both ports share
  below. **Load .s2p file...** (or .s1p) in its properties reads the S-parameters of a measured part from a Touchstone
  version 1 file and keeps them in the schematic, so the file is not needed afterwards; the properties show the file,
  its points, its frequency range and Z0, and the file name shows under the symbol. Only Nodalys simulates it: ngspice
  refuses a circuit with one, with the reason. It runs in every analysis but the transient and pole-zero; between the
  points of the file it is interpolated in magnitude and phase, outside them the edge values hold, and the operating
  point takes the real part of the first point (see docs/models.md). The example "Measured filter from a Touchstone
  file" (Examples > Basics) shows it between two ports.
- **PWL sources**: a source with the PWL waveform takes its points as text, or from a file: **Import CSV...** reads a
  table of time and value columns and **Import WAV...** a recording, scaled so its full scale is the **WAV peak**
  field. The points are saved in the schematic, so the file is not needed afterwards; a table of more than 64 points
  shows as a summary with **Reset points** instead of the text (see docs/models.md for what the files may hold).
- **Transformers**: the value of a transformer is its primary inductance, and its properties set the turns ratio, the
  coupling and the resistance of the windings. The secondary needs a path to ground, such as the bridge of the
  Transformers examples.
- **Logic gates and flip-flops**: the part rail has a button for the gates and one for the flip-flops, and the part search finds
  them by name (`nand`, `flip`). A part has a logic level and a delay in its properties; it reads 1 above 70% of its
  level and 0 below 30%, and an input left unconnected reads 0. AND, OR, NAND, NOR, XOR and XNOR also have an
  **Inputs** setting from 2 to 8. The body grows downward, one input at a time, and adding one leaves the wired inputs
  where they are and moves only the output, which stays at the middle of the body, so its wire has to be drawn again.
  Lowering the count removes the last pins and leaves their wires loose on the grid, so delete them or move them to a
  pin that is left. A many-input XOR is high for an odd number of high inputs. The Digital examples show a table of
  gates, the truth table of the basic gates, half and full adders, an SR latch and a ripple counter. In the Output
  window the signals of logic parts plot as lanes, like a logic analyzer's, under the analog traces (see Plots).
- **Clock**: the Sources group has a clock, a pulse source for digital circuits with one terminal, like a supply rail.
  Its properties hold a frequency, a duty cycle (the share of each period that is high, typed in %), a logic level and
  a start delay; it picks its own short rise and fall times, so they stay the same at every frequency. The start delay
  holds the clock low and the first rising edge begins there, so a delay of 0 starts the first edge at t = 0 and a
  nonzero one keeps the clock quiet.
- **Logic input**: a box in the supply row with Ground and VCC drives a net to a defined level. A High box in its
  properties drives the logic level (5 V by default, editable) and leaves it clear to drive 0 V; the symbol shows a 1
  while high and a 0 while low, and both start low. It is a source from its terminal to ground, so it gives a gate
  input or a latch's SET or RESET a defined level to start from. A circuit of only logic parts, clocks, logic inputs and VCC
  runs without a Ground symbol or a load on the outputs; add a Ground as soon as it has any other part.
- **Logic output**: the box beside the logic input, with an arrow on its lead, shows the level of the net it is wired
  to, read as a gate reads it: 1 at 70% of its logic level or above, 0 at 30% or below and X between (5 V by default,
  editable in its properties). It shows the operating point, or the transient at the instant of the time bar, and
  follows a live run; it is empty before there is a result. It takes no part in the simulation, so a digital circuit
  can be tried with logic inputs and outputs alone, with no LED, resistor or Ground.
- **7-segment display**: the box after the logic output has the inputs a to g down its left side (a the top segment,
  b to f around it clockwise, g across the middle) and lights each segment whose input reads 1, read as the logic output
  reads its node. A segment whose input is between the levels is filled faintly. Like the logic output, it takes no part
  in the simulation; wired to the BCD to 7-segment decoder block, it shows the digit the decoder gets.
- **Standard values**: Standard values in Edit > Preferences restricts resistors, capacitors and inductors to one of
  the E series (E6, E12, E24, E48, E96 or E192, with their tolerances of 20% down to 0.5%), or leaves any value
  allowed, which is the default. With a series chosen, a typed value becomes the nearest one of the series on a log scale (`5000` is
  4.7k in E12), and the arrow buttons beside the value, the up and down keys and the mouse wheel over the field step
  to the next or previous standard value, into the next decade at the ends. A part keeps a value outside the series
  until you edit it, and the sources, gains and parameters of the other parts are never restricted. The choice is a
  preference kept between sessions, not part of the schematic file.
- **Selecting**: click a part or a wire. Shift+click adds an item to the selection or removes it, and a drag on empty
  canvas selects everything the box touches (with Shift, it adds to the selection). A double click on a wire selects
  every wire of its node, and Ctrl+A (Edit > Select All) selects everything. Esc clears the selection.
- **Moving**: drag any selected item and the whole selection moves, with the wires around it following; a click on
  one item of a group without dragging leaves just that item selected. A single wire only slides across itself:
  drag a segment sideways and the wires that meet it stretch or bend to stay connected, as do the parts that touch
  its middle. If you drop a segment on another wire, the two join there, as when drawing a wire. Delete removes the
  whole selection in one step, and Undo brings it back the same way.
- **Copy and paste**: Ctrl+C copies the selection, Ctrl+X cuts it and Ctrl+V pastes (Edit menu too). The copy goes to
  the system clipboard as text in the format of the files, so it pastes into another window of imcsim as well. A paste
  follows the cursor half see-through, held by the middle of the group; R, M and Shift+M turn it, a click places it
  and selects what was placed, and Esc or a right click cancels. Pasted parts take the next free names (R3, C2), so
  a part that points at another by name, such as a current-controlled source, still points at the original. A pasted
  wire or terminal that lands on one already there joins it, as when drawing. Probes stay where they are: a copy
  carries no measurements, and the probes of the schematic you paste into keep following their own nodes.
- **Import**: File > Import... adds the circuit of any `.imcsim` file to the schematic you have open, instead of
  replacing it as Open does. The circuit follows the cursor like a paste (R, M and Shift+M turn it, a click places it,
  Esc cancels), takes the next free part names and is selected once placed. The analysis settings and the probes of
  the file are left behind, and parts that cannot be read are reported and skipped. File > Insert Example does the
  same with an example circuit (both menus sort the examples into submenus by topic), and dropping a `.imcsim` file
  on the window imports it, with nothing replaced and nothing to confirm.
- **Net labels**: the circle button next to Ground and VCC, or L, places a label; its popover opens on the name, so you
  type it and press Enter. Labels with the same name are one node even with no wire between them, which keeps a
  large circuit readable: label the output `OUT` here and again where it is used. Names are 1 to 32 letters, digits,
  `_`, `-` or `.`, are compared without regard to case, and a label named `0` or `GND` is ground, like a Ground symbol, and one named `VCC` joins every VCC supply, so a rail can be labeled
  instead of wired. Do not use that name for supplies of different voltages. A new label starts with the
  name of the last one, so another point of the same net is a click away. A label with no name shows a `?` and joins
  nothing. A node with a label shows its name instead of its number where the plots and probes name it: `V(OUT)`
  rather than `V(3)`, in the legends, the trace lists, the operating point table (as `OUT (3)`), the probe markers
  and the hover. Math channels take the name too, as `V(OUT)`, and find the node again after edits that renumber
  the nodes. Labels are ordinary parts: they select, move, turn, copy and paste like the others, and the netlist has
  no line for them.
- **Rotating and mirroring**: R, M (left to right) and Shift+M (top to bottom) turn the selection about its center;
  with one part selected, that part turns in place. The wires that meet the selection follow it. Hold Alt (Alt+R,
  Alt+M, Alt+Shift+M, or Edit > Keep Wires in Place) to turn the parts and leave every wire where it is, so nothing
  moves out of place; the terminals that no longer meet a wire stay open for you to rewire.
- **Right click**: on a part, its properties, rotate, mirror, flip, measure its current and delete; on a wire,
  measure its voltage and delete; on empty canvas, find a part, run and fit. Right click on an item of a selected
  group keeps the group, and the menu acts on all of it.
- **Fit**: the frame button in the command bar, or Home, shows the whole schematic.
- **Find a part**: press Space over the editor, or click the search field in the command bar, type part of a name
  (`mos`, `zener`, `opamp`, `nmos`, `vcvs`), move through the list below it with Up and Down, and press Enter or click
  a match to start placing it; the editor then takes the keys again, so R turns the part at once. Esc leaves the field.
- **Running**: the ▶ button at the right end of the command bar, or F5, runs the analysis named before Live. That button opens
  the list of analyses (operating point, transient, AC sweep, DC sweep, noise, transfer function, sensitivity, poles and zeros, S-parameters and truth table) and the settings
  of the one picked, saved with the schematic. Suggest fills the transient times (five periods of the slowest source with a waveform, 200
  points in a period of the fastest) or the AC range (two decades past the RC, RL and LC corners and the op-amp
  bandwidths). By default nothing runs by itself: edit the circuit, then run again, or turn on Run again after edits
  in Edit > Preferences. With it on, once you have run the selected analysis, each change to the circuit (a value, a
  part added, moved or deleted, an undo) runs it again once the circuit has stayed unchanged for Wait after an edit
  (half a second unless you change it, from 0.1 to 5 seconds): while a value is being typed or something dragged it
  waits, a burst of edits runs it once, and a run still going on is stopped first.
  Opening another schematic does not run anything, and a live run already follows the parts set by hand. View >
  Analysis Settings keeps the same settings open in a window.
- **Stopping**: a run goes on in the background, so the editor stays usable. The ▶ button becomes a ■ Stop button, and the
  status bar shows the run and, for a stepped analysis or a truth table, how much of it is done. A transient runs in
  chunks: its plot opens in the Output window with the first one and grows as the others arrive, with a Stop button
  and "Running, simulated up to 230ms of 1s" above it. Stop keeps the points made so far ("Stopped, simulated up to
  530ms of 1s", and "Transient stopped" in the status bar). The transient plot shows a window of 10000 points at a time (the
  Plot points field at its top right sets 1000 to 10000; the run itself may have more time steps), so a long run stays quick to draw and to measure: a scroll bar the
  width of the plot, with its time span written above it after Range, moves the window along the run (the plot fits itself to every window), and
  while the run goes on a Follow box keeps the window on the newest points. The schematic plays the same window: its
  time bar, its heat colors and the playhead of the plot all go over the window, and while the window follows a run the
  schematic shows the newest point. The statistics and the cursors work on the
  points in the window. The SVG image is the window; a CSV table can be of the window or of the whole run, as Export
  asks. The math channels are worked out over the whole run, so an integral starts at the start of the simulation, and
  they wait, grayed out, for the end of a run that is still going on. The spectrum uses the whole run too. A single AC
  or DC sweep also grows while it runs: its plot opens with the first points and extends as more arrive, and Stop keeps
  the sweep made so far, the last DC curve possibly partial. The other analyses stop between their steps (the values
  of a stepped analysis, the combinations of a truth table) and drop their result; a Monte Carlo analysis keeps the runs made ("Stopped after 40 of 100 runs"). Editing the circuit also stops the run and drops what it made, since the answer would no longer fit.
- **Status bar**: below the schematic, how the last run went first ("Transient done · 2000 time steps in 41ms", with
  warnings, or failed, followed by the reason, which then takes the whole line), then the keys of the current mode, shortened at a word
  when the window is narrow, and the grid position of the cursor on the right. Click the result for the
  errors, the warnings and the ngspice output. Among the warnings are the safe operating area ones: a diode, LED,
  Zener, transistor, MOSFET, IGBT, thyristor or TRIAC that a run pushes past its ratings (diode average forward current and power,
  the VCE, IC, VDS, VGS, ID and power of transistors, and the VDRM, on-state current, ITSM and I2t of thyristors) is named
  with the value and the rating. Ratings are fields of a part's properties (IF max, the average forward current, P max,
  ...) and are only checked for ready and custom models, not for library ones; a thyristor's ratings start at 0, which
  leaves each unchecked until you set it.
- **Menus**: File (files, import of schematics and of SPICE libraries, examples and the schematic export), Edit (undo,
  redo, changes to the selection, blocks and Preferences) and View (fit, wire colors, live effects, theme, and the windows). On macOS the shortcuts use Cmd where
  this guide says Ctrl: Cmd+S saves, Cmd+Z undoes.
- **Preferences**: Edit > Preferences (Ctrl+,) gathers your own choices, whatever schematic is open: the theme, IEC
  or ANSI symbols, terminal numbers, wire colors, live effects, the series of standard values, whether a new result
  brings the Output window to the front and whether the analysis runs again after edits. A change applies at once and is kept between sessions; Restore Defaults
  sets them all back. Wire colors, live effects and the theme also have shortcuts in the View menu. The choices are
  kept in `preferences.json` in your data folder (`~/.local/share/imcsim` on Linux, `~/Library/Application
  Support/imcsim` on macOS, `%APPDATA%\imcsim` on Windows), which can be copied to another computer or deleted to
  start over; what belongs to a circuit, such as the simulation settings, stays in its file.
- **Themes**: View > Theme switches between nine themes, seven dark (Graphite, the default, Ember, Phosphor,
  Oscilloscope, Cyber Slate, Blueprint and Amber) and two light (Paper and Vintage); [Themes](themes.md) shows each
  one. Node and trace colors keep their hues in every theme: the light themes darken them to read on their
  background, and Phosphor, Oscilloscope, Cyber Slate, Blueprint and Amber brighten them.
- **Output window**: beside the schematic, with a tab for each analysis that has a result and the one you are on;
  the others wait under **More analyses**. A new result turns it to its tab. If you dock Output among other tabs,
  it comes to the front with each result; turn off Bring Output to front in Edit > Preferences to keep the schematic
  in front, and a dot on the Output tab then tells a new result is waiting. The operating point tab lists the node
  voltages and part currents, which also show on the schematic. On the Nodalys backend it also plots the **Newton
  convergence** of the solve: the residual (the largest KCL/KVL mismatch over its row tolerance) and the step (the
  largest change from the previous iterate over its unknown tolerance) per iteration, on a logarithmic axis where 1
  is the convergence tolerance; iterations a device limited are marked. ngspice does not report its iterations, so
  the plot is empty there. Reopen it from View.
- **Window layout**: every window floats or docks. Drag a window by its title (or a docked one by its tab) onto
  the arrows that appear over another window to dock it on that side or as a tab; drop it anywhere else to let it
  float. By default the editor and Output sit side by side, and a column on the right holds Properties over
  Analysis Settings and Netlist, which share it as tabs and open from the View menu; a window opens in its place
  and the others make room, keeping the circuit centered, and every window keeps its share when the main window
  changes size. The layout is kept between sessions, and View > Reset Layout restores the default.

## Blocks

A block groups part of a schematic into a part of its own, with pins, which can be placed as many times as needed. The
schematic file keeps the definition of each block, so it opens anywhere without other files.

- **Pins**: a Block pin marker (in the supplies and labels group of the part rail, or the part search and `pin`) marks a node of the circuit
  as a pin of the block. Its square stands for the edge of the block and its arrow points from that edge into the
  circuit: a marker whose arrow points right puts its pin on the left of the block, one pointing left on the right, one
  pointing down on the top and one pointing up on the bottom. Name it in its properties (a letter or `_`, then letters,
  digits or `_`); two markers with one name do not join, unlike net labels. Each pin needs a node of its own, and not
  ground: the ground of a block is the ground of the whole circuit already, so a pin on it would connect nothing, and
  imcsim refuses it.
- **Making a block**: select the circuit together with its pin markers and pick Edit > Create Block from Selection.
  The dialog names the block, lists the pins in the order of its terminals (Up and Down reorder them) with the edge
  of each, which a choice there turns the marker to, and holds its parameters with their defaults. Create block puts
  one instance where the selection was, moved aside when its box would cover the points where the markers were, and
  wires it to those points. Each wire leaves the box from the edge of its pin and goes around the box, clear of the
  other wires and terminals. Undo takes it back in one step.
- **Parameters**: inside a block, a resistor, capacitor or inductor can take its value from a parameter of the block:
  pick the parameter in Follows, in its properties, and its symbol shows `{R}` instead of a value. Each instance sets
  its own values in its properties, or keeps the defaults, and Reset parameters goes back to them.
- **Placing more**: the part search (Space) lists every block of the schematic as `Block: name`. Copy and paste carry
  the definitions of the blocks they copy, to this schematic or another one; a pasted block that differs from one of
  the same name already there joins under a name of its own, such as `RC_LOWPASS_2`.
- **Editing a block**: double click an instance, or pick Edit > Edit Block Contents, to open its contents in the
  editor, with the path from the schematic down to the block over the corner of the canvas, such as
  `Schematic > AMPLIFIER > STAGE`. Edit > Block Pin and Parameter Settings opens the dialog again, where Apply keeps
  the pin names, edges and parameters. A click on a level of the path, or Edit > Apply Block and Return, applies the
  changes to every instance at once, as one undo step, and Edit > Discard Block Changes leaves the block as it was. A
  pin that keeps its marker, even renamed or on another edge, keeps the wires of its instances, and a pin that moved
  to another edge gets a wire around the box from where its old wire leaves it; the wires of a pin that went away are
  removed. Quitting, or opening an example, applies the open blocks first, so their changes count as
  unsaved changes of the schematic.
- **Blocks inside blocks**: a block can hold other blocks. Select them with the rest of the circuit to make a bigger
  block, or place one while a block is open, from the part search or by pasting. Double click a block inside an open
  block to go one level down; the path leads back up a level at a time, each one applied on the way. A block can never
  hold itself, directly or through another block: the part search leaves those out, and a paste or an apply that would
  make one is refused.
- **Ready logic blocks**: the rail button after the flip-flops places one of eight blocks built from the gates and
  flip-flops, the last one picked from its list, and the part search lists them as `Logic block: ...`:
  - a 4-bit counter (a ripple counter whose Q3 Q2 Q1 Q0 count the rising edges of CLK);
  - a 4-bit shift register (each rising edge of CLK moves IN into Q0 and each Q on);
  - a 4-to-1 multiplexer (Y follows the input that S1 S0 select);
  - a 2-to-4 decoder (with EN high, the output that A1 A0 select is high);
  - a 4-bit adder (S3..S0 and COUT are A3..A0 plus B3..B0 plus CIN);
  - a 4-bit comparator (GT, EQ or LT is high as A3..A0 is greater than, equal to or less than B3..B0);
  - a 1-to-4 demultiplexer (D goes to the output that S1 S0 select);
  - a BCD to 7-segment decoder (a to g light the digit D3..D0 reads, 0 to 9; codes past 9 light nothing).

  RESET clears the counter and the shift register. Hovering one in either list tells what it does. Placed, it joins the
  schematic as any block does, so it can be opened to see its gates and changed there. Their logic level is 5 V, and a circuit of them,
  clocks and logic inputs needs no Ground part, as loose gates do not.
- **SPICE libraries**: File > Import SPICE Library reads a vendor's `.lib`, `.mod`, `.sub` or `.cir` file and lists its
  subcircuits and its diode and transistor models.
  - A picked subcircuit becomes a block kept as SPICE text: imcsim simulates its text as it came, with the `.model`,
    `.subckt` and `.param` lines of the file it uses, so the schematic does not need the file afterwards. The dialog
    shows the comment the vendor wrote above it, which usually says what each numbered port is, and asks for the name
    of each pin and the edge it goes on, starting from what the port names suggest (`VCC` on top, `OUT` on the
    right). The block then follows the cursor until a click places it. Double click it for its pins, the defaults of
    its parameters and its text, which can be read but not edited.
  - A picked model joins the schematic and shows in the Model choice of the parts it fits, as `1N4148 (library)`
    after the ready models; a diode model fits diodes, LEDs and Zeners, and a transistor model the transistors of its
    type.
  - `.include` and `.lib` lines are followed, with paths taken from the folder of the file that writes them:
    `.include file` reads the whole file in its place, `.lib file section` reads that section of it, and `.lib file`
    with no section reads the whole file, as LTspice writes it. What a block uses from those files is copied into its
    text, so it needs none of them afterwards. When the file picked has sections of its own, all of them are read and
    the first definition of each name wins. A file that cannot be read, a missing section or a file that includes
    itself is reported with the line that names it. Encrypted models, which only their vendor's simulator reads, are
    left out with a warning.

The RC_LOWPASS block of the Two RC filters example, open in the editor: a pin marker on each side, and a resistor and
a capacitor that follow the parameters R and C:

![The inside of a block: IN and OUT pin markers, a resistor whose value reads {R} and a capacitor whose value reads {C},
with the path Schematic > RC_LOWPASS over the corner of the canvas](images/blocks_contents.png)

Its settings, with the edge of each pin and the defaults of the parameters:

![The block dialog: the name RC_LOWPASS, the pins IN on the left and OUT on the right, and the parameters R = 1000 and
C = 1e-07](images/blocks_dialog.png)

Importing an op-amp from a library: the comment above its `.subckt` line says what each numbered port is, and each
port gets a name and an edge:

![The Import SPICE library dialog with GENERIC_OPAMP picked, the vendor's comment naming its five ports, its
parameters, and the pins INP and INN on the left, VP on top, VN at the bottom and OUT on the
right](images/spice_import.png)

## Wire colors

**View > Wire Colors** picks what the wires show. **Plain** keeps them in the theme color and **Nodes** colors each
wire by its node, numbered on the canvas. **Voltage**, **Current** and **Power** color the wires (Power only the
parts, since wires carry none) on a heat scale, with a legend at the bottom left. They need a result on the schematic:
run an operating point or a transient first, or they have nothing to show. **Sensitivity** colors the parts by their
influence on the output of a sensitivity analysis (see below) and leaves the wires plain, so it needs that analysis
run first.

Over these colors a selected wire gets a halo and a selected part an outline in the selection color, instead of turning that color,
so it does not pass for a value on the scale. The voltage of each node sits beside its wire, under a level one and
right of an upright one, on a small box led by a dot of the node color, so it reads over any wire color. The box
takes the size of the part names, so it follows the zoom, and is left out when zoomed out too far to read it.

- **Voltage** spreads the colors from the lowest to the highest node voltage, ground included.
- **Current** colors wires and parts by the current through them, on a logarithmic scale that reaches four decades
  below the largest current; the legend marks that floor with `<`.
- **Power** colors each part by the power it absorbs, on a logarithmic scale of four decades as well. It adds up the
  voltage of each terminal times the current into it, so a resistor shows its dissipation and a source that delivers
  power shows it too: colors follow the size of the power, and the hover tooltip gives its sign (negative when the part
  delivers power).
- **Sensitivity** colors each part the sensitivity analysis lists by the size of its normalized sensitivity, on a
  logarithmic scale of four decades below the largest one; the legend gives the volts for a 1 % change of the value (titled with
  the output it refers to), and marks the floor with `<`. After an AC sensitivity the scale is three decades and the
  legend gives the percent of the response a 1 % change moves, at the frequency of the marker. Parts the analysis does not list, such as diodes, transistors and ground, keep the theme color.

## Transient on the schematic

After a transient run, the schematic shows the circuit at one instant of it, with the same colors, labels and live
effects as an operating point, and writes that instant at the top left of the canvas. A bar under the transient plot of
the Output window moves it: **Play** plays the whole run in about five seconds (**Loop** starts it over), and the
slider picks any instant and stops the playback where you drop it. The red line on the plot above is the same
instant: drag it to move the schematic, and it moves by itself while the schematic plays.

The colors keep one scale for the whole run, from its lowest to its highest voltage and its largest current and power,
so a value keeps its color from one instant to the next. A new result starts again at the beginning of the run, paused.
The schematic shows the last of the operating point and the transient that ran; the bar is only there for a transient.

## Live runs

The **Live** button beside the analysis turns the next transient into a live run, which plays on the schematic while it
is simulated and goes on until you stop it. It covers the stop time every **Live run** seconds of the transient
settings (10 s at first, from 2 to 60), whatever the circuit: a circuit of a millisecond is slowed down so you can follow
it, and one of a minute is sped up. The stop time is also how much of the run the plot and the schematic show at a time,
the newest stretch, which scrolls as the run goes on.

Only switches, push buttons, logic inputs and potentiometers change during a live run: they are outlined on the
schematic while it lasts. Changing any other part, or the wiring, ends the run, and the properties of a part say so
before you edit it. While it runs:

- A click on a switch or a logic input flips it, a push button is pressed while the mouse button holds it down, and
  the mouse wheel over a potentiometer moves its wiper by 5% a notch. The Closed, Pressed, High and Wiper fields of the
  part's properties do the same. The circuit takes the change a few hundredths of a second later, and the plot shows it
  at the instant it happened.
- The schematic shows the newest point, the status bar reads "Transient live at 12.5ms", and the Output window marks
  its tab with a dot instead of coming to the front, so the schematic stays in view.
- **Stop** pauses the run and keeps every point it made: scroll back through it, play it on the time bar, export it, or
  set switches for when it goes on. **Continue** (the Run button, or F5) takes the run on from where it stopped, at the
  same pace. **Discard**, which takes the place of Live while a live run lasts, ends it and drops what it made; Run then
  starts a new one from zero. The Output window offers the same buttons above the plot.
- Running another analysis ends a paused live run and keeps its points, as a stopped transient. Any other edit ends
  the run and drops it, as it does any run.

A live run stops by itself after an hour on the clock, or sooner when it reaches a million time steps (a small time
step for its stop time), with a warning: ngspice keeps every point of the run and cannot let go of the old ones, so its
memory grows the longer the run goes on.

Live works only for a transient, and not for a stepped one; when it cannot run, the button is grayed out and its
tooltip says why. The result of a live run stays like any other, with the changes made during it, until the circuit is
edited.

## Live effects

**View > Live Effects** turns on effects drawn over any wire coloring, each on its own. Each reads what the schematic
shows, an operating point or an instant of a transient, so they show nothing until one runs.

- **Current Flow** slides arrows along the wires in the direction each current goes: the arrows all look and move the
  same, so they show the direction at a glance, and each takes the heat color of its current, which carries the
  magnitude. Wires whose current is below the heat scale (four decades under the largest) get no arrows, so leakage
  does not draw noise, and in a transient the arrows turn around with the current.
- **LED Glow** lights every LED with forward current in its color (an LED with custom parameters glows warm white). The
  glow grows on a logarithmic scale, from faint around 50 µA to full at 20 mA, the rated current of the ready models.
  On dark themes it adds light to the canvas, like a lit LED; on light themes it is a soft halo instead.
- **Heat Glow** makes every resistor that dissipates power glow orange, bigger and stronger with its power. The
  largest power of the circuit (of the whole run, for a transient) is full brightness, and the glow fades out two
  decades below it, so it shows where the power is lost and, while a transient plays, when.
- **Logic Lights** fills the box of every logic input that is high and every logic output that reads 1 with the
  accent color of the theme, as a lit indicator, and lights the segments of the 7-segment displays in that color too;
  with it off, the lit segments take the color of the symbol.
- **Fuse** bursts a few rays from a fuse for about 150 ms of the screen clock when it blows, as the result on display
  passes the instant it did (a result that is already open when it appears does not flash). It is on for a new user; the
  open symbol, with its gap and the word "blown" under it, shows whether the effect is on or not, and hovering the part
  says when it blew.

## Terminals

Every part with more than one terminal numbers them in the order the SPICE netlist lists them. Turn on
**Terminal numbers** in Edit > Preferences to show the numbers, each beside a small ring at its terminal.

| Part | Terminal 1 | Terminal 2 | Terminal 3 |
|---|---|---|---|
| Resistor, capacitor, inductor | left end, before rotating | right end | |
| Potentiometer | end at the left, before rotating | end at the right | wiper, on top |
| Switch, push button, fuse | left contact, before rotating | right contact | |
| Voltage-controlled switch (S) | contact, top | contact, bottom | control + (4: control -) |
| Relay (K) | contact, top | contact, bottom | coil + (4: coil -) |
| Transformer (T) | primary +, upper left | primary -, lower left | secondary + (4: secondary -), on the right |
| Diode, Zener diode, LED | anode | cathode | |
| Thyristor (SCR) | anode | cathode | gate |
| TRIAC | MT2 | MT1 | gate |
| GTO | anode | cathode | gate |
| DIAC | MT2 | MT1 | |
| Transmission line (TL) | port 1 center, upper left | port 1 shield, lower left | port 2 center, upper right (4: port 2 shield) |
| Touchstone one-port (SNP) | port 1, left | reference, below | |
| Touchstone two-port (SNP) | port 1, left | port 2, right | reference, below |
| Voltage source | positive (+) | negative (-) | |
| Current source | tail of its arrow | head of its arrow | |
| NPN or PNP transistor | collector | base | emitter |
| N- or P-channel MOSFET | drain | gate | source |
| IGBT | collector | gate | emitter |
| VCVS or VCCS (E, G) | output, top of the diamond | output, bottom | control + (4: control -) |
| CCCS or CCVS (F, H) | output, top of the diamond | output, bottom | |
| Behavioral source (B) | +, top of the diamond | -, bottom | |
| Op-amp | output | non-inverting input (+) | inverting input (-) (4: V+, 5: V-) |
| Gate (AND, OR, NAND, NOR, XOR, XNOR) | input A, upper left | input B, lower left | output Y, on the right |
| NOT, buffer | input A, on the left | output Y, on the right | |
| D or T flip-flop | D or T, upper left | CLK, lower left | SET, top (4: RESET, bottom; 5: Q; 6: QN) |
| JK or SR flip-flop | J or S, upper left | K or R, lower left | CLK, middle left (4: SET; 5: RESET; 6: Q; 7: QN) |

Ground, the VCC rail and net labels have a single terminal and no number.

Rotating a part (R) or mirroring it (M, Shift+M) moves its terminals with it, so terminal 1 is not always on the
left or at the top. Terminal numbers show where it ended up.

## Current signs

imcsim reports currents as ngspice computes them:

- **Two-terminal parts** report one current, positive when it flows into terminal 1, through the part, and out of
  terminal 2. A resistor between nodes 1 and 2 reports a positive current when node 1 is at the higher voltage and
  terminal 1 sits on node 1.
- **Current sources** follow the same rule: a source of 2 mA reports +2 mA and pushes that current out of
  terminal 2, into the node there.
- **Voltage sources and the VCC rail** also follow it, which is the SPICE convention: while a source delivers power,
  current leaves it through its positive terminal, so it reports a **negative** current. A 5 V supply feeding
  2.5 mA into a circuit reports -2.5 mA.
- **Transistors** report one current per terminal, `I(Q1.C)`, `I(Q1.B)` and `I(Q1.E)`, each positive into its
  terminal. The three always add up to zero. An IGBT reports `I(Q1.C)`, `I(Q1.G)` and `I(Q1.E)` the same way; the
  collector current includes its co-packaged diode, which carries it backward.
- **Potentiometers** report one current per terminal, `I(RV1.A)` for the first end, `I(RV1.B)` for the second and
  `I(RV1.W)` for the wiper, each positive into its terminal. The three always add up to zero.
- **Switches and push buttons** report one current like a two-terminal part, positive from terminal 1 to terminal 2;
  an open one carries picoamperes.
- **Fuses** report one current like a switch, positive from terminal 1 to terminal 2; a blown one carries nanoamperes.
- **Relays** report two currents, `I(K1.S)` into the first contact terminal and `I(K1.C)` into the coil +. A
  voltage-controlled switch reports the current into its first contact terminal, like a two-terminal part.
- **Thyristors** report one current per terminal, `I(SCR1.A)`, `I(SCR1.K)` and `I(SCR1.G)` for an SCR and
  `I(TR1.MT2)`, `I(TR1.MT1)` and `I(TR1.G)` for a TRIAC and `I(GTO1.A)`, `I(GTO1.K)` and `I(GTO1.G)` for a GTO,
  each positive into its terminal. The three add up to zero.
- **DIACs** report one current like a two-terminal part, `I(DIAC1)`, positive from MT2 to MT1.
- **Transmission lines** report `I(TL1.P1)` into the center of port 1 and `I(TL1.P2)` into the center of port 2,
  each positive into its terminal; the shield of each port carries the same current back.
- **Touchstone blocks** report `I(SNP1.P1)` into port 1 and, on a two-port, `I(SNP1.P2)` into port 2, each positive
  into its terminal; the reference carries their sum back.
- **Transformers** report `I(T1.P)` into the primary + and `I(T1.S)` into the secondary +, each positive into its
  terminal. With a load on the secondary the two have opposite signs, in the ratio of the turns.
- **Controlled and behavioral sources** report the current of their output like a two-terminal part; the control pins
  of a controlled source carry no current. A VCCS, CCCS or behavioral current source pushes its current from terminal 1 to terminal 2 through itself, as its arrow shows, so
  into a load on terminal 1 it drives the load negative.
- **Op-amps** report the current into their output, which returns through ground. An ideal op-amp draws no input
  current, and its supply pins only carry a small current while the output saturates; a macromodel draws its bias
  current at the inputs and its supply current at the supply pins.

On the schematic, a measured current is an arrow on the lead of its terminal, pointing into the part: the direction
the current flows when its trace is positive. If a trace comes out negative, the current flows against the arrow.

## Controlled sources and op-amps

A controlled source multiplies a voltage or a current elsewhere in the circuit by its gain, which may be negative:

| Source | Output | Gain unit |
|---|---|---|
| VCVS (E) | voltage between its outputs = gain x voltage between its control pins | V/V |
| VCCS (G) | current through it = gain x voltage between its control pins | A/V |
| CCCS (F) | current through it = gain x a current of the circuit | A/A |
| CCVS (H) | voltage between its outputs = gain x a current of the circuit | V/A |

Two examples show them at work: **Small-signal model of a BJT** replaces a transistor stage by its hybrid-pi model, a
resistor and a VCCS, and **Ideal transformer** builds a 1:2 transformer from a VCVS and a CCCS.

A CCCS or CCVS follows a current picked in Properties among those the plots offer, such as `I(R1)` or `I(Q1.C)`,
with the sign that current has in the results. Simulating one without a current, or with a current whose part was
deleted, stops with a message.

A **behavioral source**, in the same menu, drives a free expression instead of a gain: a voltage from its + to its -,
or a current through itself from + to -. Type it in Properties, such as `V(IN)*V(LO)` for a multiplier,
`1m*tanh(V(IN)/26m)` for a soft limiter or `10m*V(TEMP)` for a sensor. It names voltages by net label, `V(OUT)` or
`V(IN, OUT)`, so put a label on every net it reads (`0` and `GND` are ground), and currents as the plots name them,
`I(R1)` or `I(Q1.C)`. Numbers take SPICE suffixes, and the functions and operators are those of ngspice: `tanh()`,
`exp()`, `abs()`, `min()`, `max()`, comparisons with `a ? b : c`, `time` and `temper`. With the Nodalys engine, an
expression that uses what ngspice reads and Nodalys does not (`limit()`, which is a random function in ngspice, the
random functions, `hertz`) is refused before the run with its name; `min(max(x, low), high)` clamps on both.
Properties says at once what is wrong, a net no label names, a current the circuit lacks or a parenthesis that does not close, and keeps the last
expression that read until the new one does; ngspice reports the rest when it runs. The schematic labels it as
`V=...` or `I=...`, cut after 24 characters. Renaming a part it reads renames it in the expression too. In an AC
sweep it is linearized at the operating point (see the models page).

An op-amp starts **Ideal**: no input current, no output resistance and 100 dB of gain, so its feedback network sets
the closed-loop gain. Its gain rolls off at the gain-bandwidth product (GBW, 1 MHz unless set in Properties): an
amplifier with a gain of 10 keeps its gain up to about GBW / 11. Its output cannot go past the voltages of its V+
and V- pins: connect them to supplies, and it clips within about 10 mV of them. It has no slew rate.

The **uA741**, **LM358**, **TL072**, **NE5532** and **OP07** models, or **Custom** specifications, make it a real part, simulated with the
Boyle macromodel that SPICE simulators have used since 1974: a transistor input pair draws the bias current and limits
the slew rate, the
output swings short of the supplies by its headrooms and limits its current at the short-circuit current, and the
part draws its supply current. The macromodel is built from datasheet values (open-loop gain, GBW, slew rate, phase
margin, bias current, CMRR, output resistance, short-circuit current, headrooms and supply current), so a datasheet
is enough to model another part; its GBW comes out about 10% low. The input pair is NPN in the uA741, PNP in the
LM358, whose inputs and output go down to V- on a single supply, and a JFET pair in the TL072, which draws picoamperes.
Each ready part carries the typical input offset of its datasheet at its + input, from 60 µV for the OP07 to 3 mV for the
LM358 and TL072, and a Custom part picks its input stage and its input offset voltage (VOS). It still leaves out
noise densities, temperature, the common-mode input range and the supply rejection, and its output current returns
through ground.

The Op-amps examples are an inverting and a non-inverting amplifier, an integrator, a Schmitt trigger and a
Sallen-Key low-pass filter.

## Measuring

Plots start empty; pick what to measure in either place:

- **Probe tool** (command bar button or P): click a wire to measure the voltage of its node, a part to measure its current,
  or a transistor near one of its terminals to measure that terminal's current. Clicking a measured item again stops
  measuring it.
- **Trace list** in the Output window: check voltages `V(n)` and currents `I(name)`, or use All and None.

Measured items are marked on the schematic, in the colors of their traces:

- a dot on the first wire of a node for each measured voltage, labeled `V(n)` above or left of the wire;
- an arrow on a terminal lead for each measured current, labeled `I(name)` below or right of it.

The trace list is the only control for what the plots show, so the plots, their statistics and the exports always
agree. It is also their legend: each row shows its trace's color and line style (solid for a voltage, dashed for a
current, heavier for a math channel), faded while the trace is off, so the plots carry no legend over the curves.
Only the noise and S-parameter plots, whose curves the list does not hold, keep one.

## Plots

- Voltages are solid lines on the left axis, in the color of their node, the same color as in the editor.
- Currents are dashed lines on the right axis.
- The transient plots the measured nodes that gates and flip-flops are connected to, directly or through the pins of a
  block that holds them, as lanes of their own, in a plot under the analog traces with the same time axis, cursors and
  playhead. Each lane is named at its left, high is the upper level and low the lower, and a voltage between 30% and
  70% of the logic level, which a gate reads as unknown, is drawn halfway. Hovering a lane reads its state and voltage,
  such as `1 (4.72V)`. The Bit values box, off by default, divides the lanes into cells as wide as the shortest steady
  stretch of any of them, which is half a period
  when there is a clock, starting at the first change, and writes 0, 1 or X in a box at the middle of each cell that has
  room for it at the current zoom. A stretch that lasts several cells reads `1 1 1`, and a glitch inside a cell does not
  show. The Logic lanes box on the line over the statistics turns the lanes off, which draws every voltage on the analog
  axis again. The plot is left out when only logic signals are measured. The SVG export has the same panels and bit
  labels; the CSV lists the voltages.
- A logic bus reads several logic signals as one number, as a logic analyzer does, so a counter reads 0, 1, 2...
  instead of a lane per bit. Buses, under Math in the trace list when the circuit has logic parts, adds one and opens
  its editor: its name, its format (bin, hex or dec) and its bits, the most significant first, picked from the signals
  of the logic parts and moved with Up and Down. Each shown bus takes a lane over the others, drawn as a band that
  pinches at every change of its value, with the value written in it where it fits; a value is X while any of its
  bits is unknown. A bit names its net, such as `V(Q0)`, so the bus survives edits of the circuit, and buses are saved
  with the file. The SVG export draws them the same way, and the CSV lists their values as numbers.
- Math channels are heavier lines; volts and amperes share the axes above, any other unit or none goes on a third
  axis. Their trace pickers offer a labeled node by its name, and a typed expression may name it as `V(OUT)` or
  `V(OUT, IN)`; a name of digits alone, such as `V(3)`, is a node number. The channels are saved with the schematic,
  like the measured traces, but adding or editing one is not an unsaved change. A channel that names a net no label
  has any longer keeps its expression and reads in red, with the reason in its tooltip and above the plot, instead
  of disappearing.
- On an AC sweep a math channel works on the complex values of the traces, rebuilt from their magnitude and phase, and
  plots as a magnitude in dB on the magnitude plot and a phase in degrees on the phase plot. `V(OUT)/V(IN)` so reads
  the gain and the phase shift between two nodes, on the voltage axis, which reads as gain, and `V(IN)/I(V1)` the
  impedance a source sees, in ohms on the third axis. The magnitude is 20·log10 of the value relative to 1 of its unit, whatever that unit, as for every trace of
  the sweep. `ddt()` multiplies by jω and `integ()` divides by it, which is what they do to a sine, and `abs()` keeps
  the magnitude with a phase of 0. A value of zero, or one with no finite magnitude such as `integ()` at 0 Hz, leaves
  a gap. The channels are worked out on the step shown, and the statistics read their response like any other trace.
- The AC sweep is a Bode plot: magnitude in dB and phase in degrees, relative to the AC magnitude of the sources.
  That magnitude is set in Properties apart from the amplitude of the sine, as in SPICE, and is 1 by default, so
  the plot reads as gain while a transient uses the small amplitude a real circuit would see.
- A stepped DC sweep draws one curve per step, labeled with the step value where the curves part most, and lists
  every curve in the statistics, named by its step value.
- The statistics sit under the plots, one table with a row per reading and a column per trace, so two traces
  compare across a row; every reading has four significant digits. The transient, AC sweep and DC sweep have
  **Cursors** at the right of the line over their plot. Turning them on places two draggable vertical lines, whose
  positions show in a small Cursors table beside the statistics (under them when the panel is narrow); the table then
  measures every shown trace between them, or over the visible range when they are off. The transient reads peak-to-peak, mean, RMS and frequency, and the value at each cursor with
  the change and the time between them; the AC sweep reads the gain and phase at each cursor and its response over
  the whole sweep; the DC sweep reads the value at each cursor, the change and the slope between them, and the
  minimum, maximum and mean over the span. The slope is in the unit of the trace over that of the sweep: a voltage
  over a swept voltage is a gain (V/V), and a current over a swept voltage a conductance (A/V), whose resistance
  (the inverse) is shown beside it, as `open` rather than an infinite value when the slope is zero.

## Stepping a parameter

The operating point, the transient, the AC sweep and the DC sweep can run once per value of a parameter, as SPICE's
`.step`: set **Run mode** to **Step a parameter** under their settings, then pick:

- **Parameter**: the temperature, or a resistor, capacitor or inductor (shown with its value). Picking a part starts
  the range at half its value and ends it at twice its value.
- **Range** (start, stop and step, which may be negative to step downward) or **List** (values such as
  `1k, 2.2k, 4.7k`). A list starts from the values of the range. Up to 50 values; the line below tells how many runs
  that makes.

The part keeps its value in the schematic and in the Netlist window; each run simulates a copy at the step value.

Results:

- The transient and the AC sweep plot every step: one **shown step** in full colors, picked above the plot, and the
  others faint. Each trace the steps change is labeled with the step values. The statistics, the spectrum, the
  schematic and its playback read the shown step. The AC export includes every step (`V(4) at C1=22nF` columns);
  the transient export has the shown step only, since each step has its own time points.
- The DC sweep draws one curve per step, as when stepping a second source, so only one of the two can be on.
- The operating point picks its **shown step** at the top of its tab; the schematic (voltages, currents, wire colors,
  heat map) and the tables below read that step. Above the tables, a plot draws every measured voltage and current
  against the step value, with a marker at each step, so `V(OUT)` against R1 from 1k to 10k reads at once; measure the
  traces with the Probe tool or in the trace list, which lists the nodes and currents of the steps.
- ngspice's output lists each step under a `Step R1=10kOhm` line. A step that fails stops the run and names the
  step.

### Stepping two parameters

With **Step a parameter** on, **Step a second parameter, one run per pair** adds a second dimension: pick another
part (or the temperature) and its range or list, and the analysis runs once per pair of the two parameters' values,
a grid of up to 50 × 50 runs. The two parameters must differ; the line below the second dimension tells how many
runs the grid makes. The first parameter changes slowest: every value of the second runs before the first moves on.

The operating point, the transient and the AC sweep keep the whole grid. Above the plot, an **Outer step** selector
picks the value of the first parameter and the **Inner step** selector the value of the second; the statistics, the
spectrum, the schematic and its playback read the selected pair. The inner pick is kept when the outer value
changes, so a frequency response can be followed across bias values without picking the trace again. The output
lists each run under a `Step R1=10kOhm, C1=22nF` line; a run that fails stops the grid and names the pair, and a
stop keeps none of the results, as a one-dimensional step.

The DC sweep draws one family of curves instead: step a single parameter, or sweep a second source with **Step a
second source**, which already gives a curve per value. The grid settings are saved with the schematic.

### Heat map of a stepped AC sweep

A stepped AC sweep also reads as a **Heat map** on its tab (the view button beside Bode, Nyquist and Polar): one
trace's gain in dB or phase in degrees as a color grid, a column per frequency and a row per step value, with a
scale bar beside it. Pick the **Trace** (a node voltage or a component current) and the quantity above the grid.

With two stepped parameters the grid holds three dimensions — frequency and the two parameters — and the heat map
shows a plane of it: **Frequency x outer**, **Frequency x inner** or **Outer x inner**, with a picker for the value
of the third dimension every cell holds. Gain against frequency and bias so reads at once: pick the bias parameter
as one dimension, the frequency as the other, and slide the third.

The grid runs on every core: the pairs of the step spread across a team of threads, and each AC sweep solves its
frequencies through the batched solver with one shared symbolic ordering. Inside the outer team a sweep keeps its
own solve serial, so the cores are never oversubscribed. The heat map reads the whole grid, not only the selected
pair; the Bode view keeps showing the pair the step selectors name.

## Monte Carlo

Real parts are not exact: a 1k resistor with a 5 % tolerance may be anything from 950 to 1050 ohm. A Monte Carlo
analysis runs the operating point, the transient, the AC sweep or the DC sweep once with every value as it is (the **nominal** run) and then
once per **run**, each with the values of the parts drawn within their tolerances, and shows how a result spreads.

**Setting it up**

1. Give the parts a tolerance: select a resistor, capacitor, inductor or DC voltage source and fill **Tolerance** (in
   percent, above 0 and up to 50) in its properties. With a series picked in Preferences (E12, E24...), the properties
   offer **Use E24 (5%)**, the tolerance of that series. An empty field means the part keeps its value in every run.
   In the analysis settings, **Tolerance of all** gives every resistor, capacitor or inductor one percent at once, and
   **Clear all** takes the tolerances away. A source only varies while it is a DC one.
2. Pick the operating point, transient, AC sweep or DC sweep and set **Run mode** to **Monte Carlo** (the other modes are **Single
   run** and **Step a parameter**; only one is on). Live mode and a second stepped source of the DC sweep do not go
   with it.
3. Set **Runs** (2 to 1000, 100 at first), the **Distribution**, the **Sampling** and the **Seed**, and run.

**Distribution.** *Gaussian* takes the tolerance as three standard deviations and never draws a value beyond it, so
most parts land near their value; *uniform* draws any value within the tolerance with the same chance. Every part is
drawn on its own, unless a match group ties parts together.

**Sampling.** *Random* draws each run on its own. *Latin hypercube* splits the tolerance space of each dimension into
as many strata as there are runs and places one run in each, so the runs cover the spread evenly: fewer runs give the
same confidence, and the extremes are reached sooner. A dimension is a part, or a match group whose parts draw
together. The strata of a seed are fixed, so any run can still be made alone, and the results stay identical on any
thread count. Changing the run count changes the strata, so a Latin hypercube of 100 runs is not the first 100 of one
of 200.

**Seed.** The same seed draws the same values, on any computer, and run 17 of a seed is the same whether or not the
runs before it were made. **New seed** picks another one. The seed is saved with the schematic, so a saved analysis can
be repeated.

**Match groups.** Parts with the same **Match group** name in their properties (beside the tolerance) draw together:
they take the same underlying draw, each scaled by its own tolerance, so matched parts — a divider's two resistors,
the devices of one die — move together while keeping their own spreads. An empty name draws alone. The group is saved
with the part.

**On the Nodalys backend**, when the circuit is made of resistors, capacitors, inductors, sources, switches and logic
inputs, the draws of a run reuse one compiled model per worker thread: each draw applies its values to the kept model
instead of recompiling the circuit, and starts from the same cold state, so the results are identical on any thread
count. A circuit with other parts (diodes, transistors, blocks) compiles per draw, as before.

**Yield.** On the Monte Carlo tab, tick **Yield**, pick the measured column and set **Min** and **Max**: the tab counts
the drawn runs whose measurement falls between the bounds, both included, and shows the share that passes — the yield
against that specification. The nominal run is never counted; a run that failed to converge, or that lacks the
measurement, never passes. The specification is saved with the schematic.

**Blocks.** The parts inside a block are not varied yet: a block with a toleranced part refuses the run and names the
block and the parts; clear their tolerance, or take the parts out of the block.

**Results.** The transient and the AC sweep plot the runs as the stepped ones are plotted: the **shown step** is
**Nominal** or **Run n**, in full colors, and the others are faint; the DC sweep draws one curve per run. Only the
first 100 runs keep their curves (or, for the operating point, their values to show on the schematic), since a thousand transients would not fit in memory; every run keeps its
measurements. Runs that fail to converge are skipped, and a warning counts them and lists the first ones; the nominal
run has to work. Stop keeps the runs made.

The **Monte Carlo** tab of the Output window shows:

- a **histogram** of one quantity measured on one node in every run, with a line at the nominal value. The quantities
  are the ones the statistics of the other tabs read: for a transient the mean, RMS, peak to peak and frequency; for
  an AC sweep the upper and lower -3 dB frequency, peak gain, unity-gain frequency and phase margin; for a DC sweep the
  minimum, maximum and mean. An operating point measures the DC voltage of every node and the DC current of every
  part, so the first list offers the currents, such as `I(R1)`, after the nodes;
- on the right, the nominal reading and, over the drawn runs, their count, mean, standard deviation (with n - 1),
  minimum, maximum and the 1 % and 99 % percentiles;
- a **table of runs** with the value each part took and the quantity shown; click a header to sort, which puts the
  worst case first, and click a row to show that run in the operating point, transient or AC sweep tab and on the schematic (a row beyond the first 100
  runs has no curve to show);
- **Export runs...** saves every run, the values of the parts and all the measurements as a CSV table.

## Spectrum

The Spectrum tab shows the frequency content of the measured transient traces, as a spectrum analyzer would, and
measures their harmonic distortion.

- It covers the same stretch as the transient statistics: between cursors A and B when they are on, otherwise the
  time the transient plot shows. Zoom past the start-up of the circuit, or place the cursors on the steady state,
  before reading distortion.
- Amplitudes are peaks in dB relative to 1 V (dBV) or 1 A (dBA), on the axes the traces use in the transient; a
  sine of 1 V peak reads 0 dBV. The mean is left out of the plot and shown in the panel instead.
- The panel gives, for each trace, its mean, the frequency and peak amplitude of its fundamental (its strongest
  tone), the THD (total harmonic distortion: the root sum of squares of harmonics 2 to 10 over the fundamental), and
  each harmonic in dB below the fundamental (dBc). Dots on the plot mark the harmonics.
- **Hann** window (default): suits any stretch, but needs at least 5 periods of the fundamental in it.
  **Rectangular**: sharper peaks, and works from 3 periods, but only reads right over a whole number of periods,
  such as cursors placed exactly some periods apart; otherwise each tone leaks across the spectrum.
- A trace with no tone standing out of the floor around its strongest peak (at least 20 dB above the median of the
  bins next to it) is read as noise: the panel then gives its **Density** and **Noise** instead of a fundamental, THD
  and harmonics, and asks for no periods. The **Noise density** checkbox, which opens by itself when every trace is
  noise (and then also turns the frequency axis logarithmic), plots the spectrum of the noise traces as a density in
  V/√Hz (A/√Hz) on logarithmic axes; traces with a tone have no density and are left out of that view. The density
  does not depend on the stretch or the window; hover the plot for the density at a frequency.
- The resolution is one over the stretch: 10 ms resolves 100 Hz. The transient is read between its points by
  straight lines, which leaves a floor around -130 dB for a sine at 200 points per period; a smaller time step
  lowers it.

### Noise and random sources

A voltage or current source set to **Noise** adds noise to a transient on top of its Offset, and one set to
**Random** makes random values. Both show up in the Spectrum tab as a floor.

- **White rms** is the rms of the Gaussian white noise and **Sample step** the time between its samples; the output is
  a straight line between them. The line under the fields gives the density, the white rms times the square root of
  twice the step (`rms * sqrt(2 * step)` in V/√Hz or A/√Hz), and says it is flat up to `1 / (2 * step)`. For 100 mV
  and 10 us that is 447 uV/√Hz up to 50 kHz.
- The dB plot shows the floor as the peak of a sine per bin, so it depends on the stretch: with the Hann window a bin
  of width `df` reads `sqrt(2 * density^2 * 1.5 * df)`, and a longer stretch lowers the floor. The tab does the
  division for you, `density = amplitude / sqrt(2 * 1.5 * df)` (1 in place of 1.5 for the Rectangular window): its
  **Density** is the level of the floor over the frequencies the plot shows (the band is cut in up to 8 slices,
  and the middle of the medians of the slices within 3 dB of the highest one is the level, so a part of the band past
  where the noise rolls off does not pull it down; the first bins, where the
  window spreads the mean, are left out), and **Noise** the rms of the noise over the whole band, which does
  include that part. The noise example's input is a flat 1 mV/√Hz, and its Density reads a little under that (about
  0.7 to 1 mV/√Hz), since the straight lines between the samples already take some off from 4 kHz.
- **1/f amplitude** with an **exponent** between 0 and 2 (both excluded) adds flicker noise, which falls 10 dB per
  decade of frequency at an exponent of 1. **Telegraph** adds a signal that jumps between 0 and its amplitude, staying
  up **Capture time** and down **Emission time** on average. An amplitude of 0 turns the part off.
- The step also steps the simulation: ngspice computes a point at each sample, so a step much shorter than the time
  step gives many points. A run that would span more than a million points is refused, noise steps included.
- The noise changes on each run. The **Seed** of the transient settings (0 draws new ones) makes the Random sources and
  the telegraph part repeat, but never the white and 1/f noise, which ngspice does not seed. A seeded Gaussian
  Random source repeats only every other run in one session, since ngspice keeps half of its last pair of Gaussian
  values for the next run; the other distributions repeat every run. With the Nodalys engine, a seed repeats the whole
  run, white and 1/f noise included, though the values drawn differ from those of ngspice.
- **Random** holds a new value every **Sample step**, after the **Delay**, from a distribution whose two parameters
  are called after it: uniform (range around the offset), Gaussian (standard deviation, mean), exponential (mean,
  offset) or Poisson (lambda, offset).
- A source has one waveform, so noise on top of a sine or a pulse takes a second Noise source in series with the
  first.
- The AC sweep, operating point and DC sweep see only the offset. The noise analysis is separate: it computes the
  noise of the parts and ignores these sources.

## Noise

The Noise analysis computes the random noise of the circuit at one node across frequency, as ngspice's `.noise`
does. Pick it beside Run, then set:

- **Output**: the node whose noise is measured. It starts on the first measured voltage that no voltage source holds
  (a node a source holds has no noise), and follows its node through edits.
- **Input**: a voltage or current source set to AC. Its AC magnitude does not matter: it only defines the gain from
  the input to the output.
- **Start**, **Stop** and **Points per decade**, as in an AC sweep; Suggest picks the same range.

The Noise tab of the Output window plots, on logarithmic axes:

- the noise density at the output in V/√Hz, in the color of the output node;
- the input-referred noise, dashed: the output noise divided by the gain from the input source, so the noise a
  source at the input would need to cause it. It shares the axis with the output for a voltage source and has its
  own axis in A/√Hz for a current source. It climbs where the gain falls, as above the corner of a filter.

The panel gives the RMS noise over the whole range at the output and at the input, then the share of every part in
the output noise, largest first, as RMS and as a percentage of the noise power (the percentages add up to 100).
Check a part to plot its share; parts whose noise does not reach the output are left out.

The Noise example (Examples > Basics) is a 10k and 10n low-pass with the analysis saved: its output noise totals the
sqrt(kT/C) of the capacitor, whatever the resistor.

When the input source hardly reaches the output (a gain under -120 dB, as through a logic gate), its input-referred
noise would only grow without meaning, so it is left out and the tab says why. When no noise reaches the output at
all, as on a node an ideal source holds, the tab says so instead of an empty plot. [Simulation models](models.md) lists which parts add noise.

## Transfer function

The Transfer function analysis reads the small-signal DC gain from one source to one node, and the resistances seen
at both ends, as ngspice's `.tf` does. It is instructive for amplifiers: it gives the gain, the input impedance the
source sees and the output impedance looking back into the output, without a frequency sweep. Pick it beside Run,
then set:

- **Output**: the node the gain is measured at, picked as in the noise analysis and kept by a point of its node.
- **Input**: a voltage or current source, VCC, clock or logic input. It needs no AC setting and no particular value:
  ngspice only uses it to define the gain from it to the output, so a plain DC source works.

The Transfer function tab of the Output window is a table of three values:

- **Gain**: the output over the input. It is dimensionless (V/V) for a voltage source and a transimpedance (V/A) for
  a current source.
- **Input impedance**: the resistance the source sees, in Ohm.
- **Output impedance**: the resistance looking back into the output node, in Ohm.

An output an ideal voltage source holds has an output impedance of 0 Ohm, and an input path held open reads as
`open` rather than a giant number. The table is a readout like the operating point, so it is not exported.

The Transfer function example (Examples > Basics) is a resistive attenuator whose gain of 0.5 and impedances of
20 kOhm and 5 kOhm can be checked by hand.

## Sensitivity

The Sensitivity analysis tells which parts matter most for one node voltage: ngspice's `.sens` changes the value of
every part a little, one at a time, around the DC operating point, and reports how much the voltage of the output moves.
Pick it beside Run, then set **Output**, the node whose voltage is measured, picked as in the noise analysis and kept by
a point of its node. A circuit with logic gates or flip-flops cannot run it (ngspice cannot recover from it), and the
analysis is disabled with that reason as its tooltip.

The parts listed are resistors, capacitors, inductors, voltage and current sources and supply rails (their DC value),
and the gain of controlled sources. A potentiometer counts as its total resistance, the sum of its two halves. A block
is listed by the element inside it that matters most, named as `X2.R1`. Diodes, transistors, op-amps, switches, relays,
fuses, transformers and logic parts are not listed, and the model parameters of diodes and transistors are not shown:
ngspice reports them, but unreliably.

The Sensitivity tab of the Output window is a table sorted by influence, with a click on a row selecting the part:

- **Value**: the value of the part, when the result carries it (not for an element inside a block).
- **Absolute**: the change of the output voltage per unit of the value, in V/Ohm, V/F, V/H or V/V.
- **Per 1 %**: the change of the output voltage, in volts, for a value 1 % higher. This normalized sensitivity compares
  parts of different kinds, which the absolute one does not, and it is what the colors follow.
- **Share of largest**: the size of the part's normalized sensitivity as a share of the largest one.

The sign says the direction: negative means a higher value lowers the output voltage, positive that it raises it. A
voltage source's row is the share of the output it gives, and a capacitor, which is open at DC, reads zero.

It is a small-signal DC analysis at the operating point, so a circuit driven only by AC sources has no DC output to
move and reads zero everywhere; give it a DC level, or use the AC sweep instead. The table is a readout like the
operating point, so it is not exported. To see the same values on the schematic, tick **Color the schematic** at the top of the tab, which is the same as
**View > Wire Colors > Sensitivity**; untick it to go back to plain wires. The legend then reads "Change of V(out) per
1 %", with the volts for a 1 % change at its two ends. A supply rail is named in the table as on the schematic, such
as `VCC 12V`; clicking its row still selects it.

### The AC kind

**Kind** at the top of the settings is **DC**, as above, or **AC**: how much the gain and the phase at the output change
with the value of each part, across frequency. It answers questions such as which part sets the corner of a filter, and
which one to trim to move it. The AC kind runs on the Nodalys engine only (ngspice's own AC sensitivity is wrong for
circuits with forward-biased diodes and transistors); with ngspice it is disabled, with that reason as its tooltip.

Set **Output** as for the DC kind, **Input** to the source that drives the circuit (a voltage or current source set to
AC, picked as in the noise analysis), and the frequency range, **Start**, **Stop** and the points per decade, with a
Suggest button as in the AC sweep. A transistor counts through its operating point: a part that sets the bias, such as
a divider resistor or the supply, moves the gain through the bias too, and the result includes that. The parts listed
are the ones of the DC kind, with a potentiometer as its total resistance and a block by the element inside it that
moves the response most.

The Sensitivity tab then has two plots over a logarithmic frequency axis: the change of the **gain**, in dB, and of the
**phase**, in degrees, for a value 1 % higher, one curve for each part that is checked. The five most influential parts
are checked at first; tick or untick the others in the table, or use All and None. A gap in a curve is a
frequency where the output is almost zero (a notch), whose relative change means nothing; a warning above the plots says
so.

The table below ranks every part at the frequency of the marker, the vertical line in both plots, which starts at
the **-3 dB point** of the response, so the table answers which part sets the corner. Drag the marker to read another
frequency, or use **Go to the -3 dB point**. The columns are the value, the change of the gain and of the phase for 1 %,
and the **share of largest**: how much of the response a 1 % change of the part moves, gain and phase together, as a
share of the part that moves it most. A negative gain change means a higher value lowers the gain at that frequency. A
click on a part selects it in the editor.

**Color the schematic** colors the parts by the same share at the marked frequency, so dragging the marker shows what
matters at the corner, at the passband or in the stopband; the legend gives the change of the response in percent for 1 %
of the value. The plots export as SVG or CSV like the other plots (gain and phase panels, with the checked parts); the
table is a readout. The Sallen-Key sensitivity example (Examples > Op-amps) shows it on a second-order filter.

## Poles and zeros

The Poles and zeros analysis finds where the transfer function from a source to a node has its poles and zeros, which
say how the circuit responds: poles set the corners of a Bode plot and its resonances, zeros its notches and where it
turns up. Pick it beside Run, then set **Output**, the node whose voltage is measured, and **Input**, the source that
drives the circuit, both picked as in the Transfer function analysis. A voltage source (or supply rail, clock or logic
input) gives the voltage gain from it to the node, and a current source the transimpedance in ohms.

The roots belong to the circuit linearized at its DC operating point and only to the part between the input and the
output, with the source's other terminal and every supply rail taken as AC ground. A circuit with no capacitor or
inductor between them has none, which reads as an error. Circuits with logic gates or flip-flops cannot run it, and the
analysis is disabled with that reason as its tooltip.

The Poles and zeros tab of the Output window has the s-plane at the top, with the table under it. Real parts run across and imaginary parts up,
both in rad/s, with a **×** for each pole and a **○** for each zero; a complex pair is drawn as its two members.
The axes are symmetric logarithmic, so roots decades apart stay visible (they start at 10 rad/s, with 0 in the middle),
and **Linear axes** shows their true spacing.
Hover a mark to read its kind and frequency. A root in the right half-plane is drawn and listed in the warning color:
it means the circuit is unstable at its operating point, or that ngspice's solver got it wrong; compare it with an AC
sweep.

The table has one row per real root and per complex pair:

- **Real** and **Imaginary**: the root in rad/s; a pair reads `+/-` before its imaginary part.
- **Frequency**: the natural frequency, the size of the root over 2π, in Hz. For a first-order pole it is the corner of
  the Bode plot.
- **Q** and **Damping**: the quality factor, the size of the root over twice its real part, and the damping ratio, one
  over twice Q, for complex pairs; a real root reads a dash, and a pair on the imaginary axis an infinite Q.

A pole and a zero at the same place cancel, so they are left out and the note under the plot counts them: ngspice
reports such pairs for parts the signal never reaches. A warning above the plot says when ngspice gave up searching for
some roots, so some may be missing; Nodalys gives one when its roots do not rebuild the circuit's own response.

To compare with the Bode plot, run the AC sweep too and tick **Show poles and zeros** on its tab: each pole and zero is
a dashed vertical line at its natural frequency on both plots, colored as in the s-plane, and labelled on the magnitude
plot (`p 5.03k` for a pole, `z` for a zero). A second-order low-pass reaches
its -3 dB point near its natural frequency, a little above it when Q is over 0.71.

ngspice's pole-zero solver is not reliable on every circuit. It can find nothing without saying why, as with some ideal
op-amp circuits at certain gain-bandwidth products (try another product or a real op-amp model), and it may leave out
roots or return wrong ones; treat the result as a check on the AC sweep rather than as the last word. The Nodalys
engine does not have these limits: it finds every root of those circuits, and it says so when an output does not respond
to the input (a diode that is off), when the transfer is a constant gain, or when its roots fail its own check against the
AC response. Pick it in Edit > Preferences to run the analysis there; imcsim never switches engine for you. The table is a
readout like the operating point, so it is not exported.

## S-parameters

The S-parameters analysis measures how a circuit scatters a signal between its ports, as a network analyzer does:
S11 is the share of the wave sent into port 1 that comes back (the reflection), and S21 the share that arrives at
port 2 (the transmission). Waves are normalized to the reference impedance of each port, 50 ohm by default, so an S11
of 0 is a perfect match and an S21 of 0 dB passes everything.

**Ports**: the ports are Block pin markers of the top-level schematic. Select a marker, turn on **S-parameter port**
in its properties, and set its **Number** and **Z0**. A new port takes the lowest number no other marker uses; the
numbers must run from 1 to N with no gap and no repeat, in whatever order the markers sit, and the symbol reads `P1`,
`P2 (OUT)`. A marker that is not a port does nothing here, and a port is invisible to every other analysis: only in an
S-parameter run does imcsim put a source and the reference impedance at its node. Inside a block, port settings are
kept and ignored. The analysis needs a Ground in the circuit, at least one port with Nodalys (two with ngspice), a node
of its own for each port (not ground, not shared) and a Z0 above zero; imcsim says which is wrong before it runs.

**Measuring a one-port**: with Nodalys, a single port is enough: S11 is the reflection of the circuit, and the readings
under the pointer and the Touchstone file (`.s1p`) work as with more ports. ngspice refuses a single port, and the
message says so and that Nodalys takes one; to measure a one-port on ngspice, add a second port on an isolated node,
with nothing connected to it: S11 is then the reflection of the first port, and S22 reads 1.

**Bias**: a port holds its node at 0 V in DC and loads the circuit with its reference impedance, so a node that has a
bias belongs behind a capacitor (or an inductor, for a port on a supply line), as the bias tee of a network analyzer
does. The circuit's own sources keep their DC value and are AC ground for the measurement.

**Settings**: pick S-parameters beside Run, then the **Start** and **Stop** frequencies (1 MHz to 1 GHz by default),
the **Sweep** type and the points: log with points per decade (100 by default), or linear with the number of points in all (at least 2
with Nodalys, and at least 3 with ngspice, which gives a single point for two; the field follows the engine in use). The settings are saved with the schematic. Circuits with logic gates or
flip-flops cannot run it, and the analysis is disabled with that reason as its tooltip.

The **S-parameters** tab of the Output window has:

- **Entries shown**: a checkbox for every entry S(row, column) of the matrix. Each view keeps its own choice: the
  Smith chart is for reflections, so it starts with S11, S22... checked and no transmission, while the magnitude and
  phase plots start with S11 and S21. Check S21 on the chart too if you want it.
- **Smith chart**: each checked entry is a curve of its reflection coefficient over the circles of constant resistance
  (0.2, 0.5, 1, 2 and 5 times the reference) and the arcs of constant reactance (labelled `+j0.5`, `-j2`...), on
  equal axes; a dot marks the first frequency. A point inside the chart is passive; an S21 above 1 leaves the outer
  circle, and the chart grows to show it.
- **Magnitude and phase**: the checked entries in decibels (20 log |S|) over their phase in degrees, on a logarithmic
  frequency axis shared by both plots.
- **Readings**: hover a curve for its frequency, magnitude in decibels and angle. A reflection (S11, S22...) also reads
  the impedance the port sees, absolute and normalized, computed from S as Z0 (1 + S) / (1 - S), the VSWR,
  (1 + |S|) / (1 - |S|), and the return loss, -20 log |S| (positive when the port absorbs power); an open circuit or a
  perfect match reads infinite.

**Quantity: S, Z or Y.** The **Quantity** choice at the top of the tab switches the matrix shown. S is the default.
Z, the impedance matrix (the voltage at a port per current into another, the other ports left open), and Y, the
admittance matrix (the current at a port per voltage on another, the others shorted), come from the Nodalys engine
only; with ngspice the two choices are grayed out and their tooltip says so. They exist where the circuit has a finite
matrix: Z is absent for two ports joined only by a series element with nothing to ground, Y for ports that are one wire
with only elements to ground. At a frequency where it is absent the curve has a gap, and the line under the controls
counts them; when it is absent at every frequency the plot area says why instead of drawing. With Z or Y the entries
read Z11, Z12... (or Y...), the plot is magnitude and phase only, the magnitude in ohms or siemens on a logarithmic
axis (an entry that is exactly 0 cannot be drawn there and leaves a gap), and the Smith chart choice is grayed out,
since a Smith chart plots reflections. Each quantity keeps its own checked entries, and S comes back with the view you
had. Touchstone files are S only.

**Stability of a two-port.** With exactly two ports and S chosen, the **Stability** view tells whether the circuit can
oscillate when connected to passive terminations. Under the controls, a sentence says it in words, such as
"Potentially unstable up to 292.9MHz (K < 1); lowest K is 0.0666 at 10MHz. Unconditionally stable elsewhere in the
sweep." The plots are K and mu against frequency, with a dashed line at 1 above which the circuit is unconditionally
stable, and the gain bound in decibels, one curve in two kinds.

Why a circuit that runs can still be called unstable: an amplifier passes some of its output back to its input
(S12 is not 0), so what the input looks like depends on what is connected to the output. For some loads the input
reflects more than it receives, more power coming back than went in. That is a negative resistance, and a negative
resistance beside any resonance is an oscillator. "Potentially unstable" means that such a load, or such a source for
the output, exists among the passive ones; with the 50 Ohm ports of the analysis the circuit may be perfectly quiet.
The risk comes with a filter, an antenna or a mismatched cable, whose impedance wanders over the chart with frequency.
"Unconditionally stable" means that no passive termination can do it.

The definitions, from the S matrix and with Delta = S11 S22 - S12 S21:

- **K** (Rollett) = (1 - |S11|^2 - |S22|^2 + |Delta|^2) / (2 |S12 S21|).
- **mu** (Edwards and Sinsky) = (1 - |S11|^2) / (|S22 - Delta S11*| + |S12 S21|), the distance from the center of the
  chart to the nearest unstable load. Above 1, that load lies outside the chart, where no passive load is, so mu above
  1 is the one test of unconditional stability (K above 1 with |Delta| below 1 says the same), and the smaller mu is,
  the closer the trouble comes to a matched load. mu' is the same from the source side. A lossless filter has mu = 1
  exactly and counts as stable.
- **MAG**, the maximum available gain, |S21/S12| (K - sqrt(K^2 - 1)), where the circuit is unconditionally stable: the
  most power gain a conjugate match of both ports gives.
- **MSG**, the maximum stable gain, |S21/S12|, where it is not: the gain bound with the amplifier made stable by
  resistive loading. Both gains are power ratios, so 10 log of them in decibels.

A circuit with S12 = 0 is unilateral: K is infinite, stability needs only |S11| and |S22| below 1, and the gain shown is
the unilateral power gain, which the sentence says. A circuit with S21 = 0 transmits nothing and has no gain to bound.
The formulas read power waves, so ports of different reference impedances need no conversion; each circle lives in the
reflection plane of its own port.

On the Smith chart, with two ports, the **Stability circles** checkbox draws the source and the load stability circle at
one frequency, set with **Circles at** (it starts where mu is lowest, the worst case, each time a new result arrives;
**Worst case** goes back there). The chart's top-left corner says which frequency the circles are drawn at and the mu
found there. They answer one question: which terminations may be connected without the circuit
oscillating?

Every point of the chart is an impedance: the center is the reference impedance, the upper half is inductive, the lower
half capacitive, and the rim holds the purely reactive ones. The **load stability circle** is the edge, among the loads,
where the reflection seen at the input is exactly 1: loads on one side of it leave the input well behaved, and loads on
the other make it a negative resistance. The **source stability circle** is the same the other way round, the sources
that make the output reflect more than it receives. The hatched side is the unstable one, so the chart reads as a map of
loads (or sources) to avoid: a termination inside the hatching can make the circuit oscillate. Hatching over the upper
half, for example, says that an inductive, strongly reflecting termination is the dangerous one at that frequency.

A circle that lies wholly outside the chart draws nothing, and a note says that the whole chart is stable (or unstable)
there for that source or load. The circles show one frequency at a time; K and mu in the Stability view sum up the
same for every frequency, and the frequency where mu is lowest is where the hatching comes closest to the center.

The Stability view links to the circles: a vertical line on the K and mu plot and on the gain plot marks the frequency
of the circles, and a click on either plot (not a drag, which pans it) moves it and the circles to the swept frequency
nearest to the pointer, so you can pick a frequency by looking at where K or mu dips and then read the circles there on
the Smith chart.

**Noise of a two-port.** With the Nodalys engine, the Stability view adds a third plot: the **noise figure** NF of the
two-port with a source of the reference impedance of port 1 (port 1 is the input, port 2 the output), and **Fmin**, the
lowest noise figure any source can give, both in decibels against frequency. The noise figure is how much the two-port
worsens the signal-to-noise ratio of what it receives, 10 log F, where F is the noise at the output over the part of it
that the source makes. It is referred to a source at the standard temperature of 290 K, as the IEEE defines it; the
parts of the circuit make their noise at the temperature of the run (27 C unless the circuit sets another), so a
resistive attenuator of loss L reads exactly L in decibels only when the run is at 290 K (16.85 C), and a little more at
27 C. The noise comes from the same sources as in the noise analysis: the thermal noise of resistors, of the
resistances inside transistors and diodes and of the channel of MOSFETs, and the shot noise of the junctions. The load is not counted, as a noise
figure measurement leaves it out.

Four numbers describe the noise of a two-port at a frequency, as a transistor datasheet gives them: **Fmin**, the
optimum source reflection **Gamma opt** (and its impedance Zopt) that gives it, and the noise resistance **Rn**, which
says how fast the noise figure grows as the source moves away from the optimum. With them, the noise figure with any
source reflection Gamma s is

F = Fmin + (4 Rn / Z0) |Gamma s - Gamma opt|^2 / ((1 - |Gamma s|^2) |1 + Gamma opt|^2)

where Z0 is the reference impedance of port 1. A lossless network, such as an LC filter, adds no noise: NF is 0 dB with
any source, and Rn is 0. Hover any of the three plots for NF, Fmin, Rn and Gamma opt at the nearest frequency, with the
stability figures. Where nothing reaches port 2 from port 1 there is no noise figure, and the curves have a gap.

On the Smith chart, the **Noise circles** checkbox draws the circles of constant noise figure at the frequency of the
circles (the same **Circles at** as the stability circles): one for each of 0.5, 1 and 2 dB above Fmin, with a dot at
the optimum source. Every source on a circle gives the same noise figure, the circles shrink toward the dot as the
figure falls to Fmin, and the corner of the chart reads NF and Fmin there. Together with the stability circles they
show where to put the source of a low-noise amplifier: close to the dot, and away from the hatching.

ngspice does not give the noise of a two-port: its noise analysis reads one output for one input source, while the
noise parameters need how the noise at the two ports is correlated. With ngspice the noise plot is left out, a line
under the summary says why, and the **Noise circles** checkbox is grayed out with the same reason as its tooltip.

**Readings** in the Stability view: hover for K, |Delta|, mu, mu' and the gain bound at the nearest frequency, and with
Nodalys also NF, Fmin, Rn and Gamma opt.

**Exports**: Export... saves the plot shown as an SVG image (the Smith chart, with the stability and noise circles when
shown, the magnitude and phase panels or the stability panels with the noise panel, redrawn from the data, in the light
or dark theme) or as a CSV table with the frequency and the real and imaginary parts of each checked entry of S, Z or Y
(empty cells where Z or Y is absent; the Stability view lists K, mu, mu', |Delta| and the gain instead, then NF, Fmin,
Rn and the magnitude and angle of Gamma opt with Nodalys, and a Smith chart with circles adds a table of them below,
the noise circles in a table of their own with the optimum source as a point of radius 0). **Save Touchstone...** opens a small popup for the frequency unit and format, then writes the whole
matrix as a Touchstone version 1 file, `.sNp` for N ports, in the frequency unit (Hz, kHz, MHz or GHz) and format you
pick there: RI (real and imaginary parts), MA (magnitude and angle in
degrees) or DB (decibels and angle in degrees). The default, the one most tools write, is `# GHz S MA R 50`. A two-port
lists its entries as S11 S21 S12 S22, as the format says, which is not the order of the matrix; larger matrices go row
by row, four pairs to a line. The file holds one reference impedance, so ports with different Z0 cannot be exported
and the message names them.

The S-parameters example (Examples > Basics) is a T low-pass of two 8 uH inductors and a 3.18 nF capacitor between two
50 ohm ports: S11 starts at the center of the chart, matched, and sweeps out to the rim as the inductors block the
signal, while S21 stays near 0 dB up to about 1 MHz. A filter like it is unconditionally stable; the example with an
active two-port is "Stability of a common-emitter amplifier" (Examples > Transistors): a 2N3904 stage that can oscillate
below about 290 MHz, for the Stability view and the circles.

A measured part enters the analysis as a Touchstone block, loaded from its `.s1p` or `.s2p` file (see Touchstone blocks
under Editing). "Measured filter from a Touchstone file" (Examples > Basics) is the same low-pass as .s2p data between
two ports: run it on Nodalys and the sweep gives the file back at its points and interpolates between them.

## Truth table

The Truth table analysis builds the truth table of a digital circuit: it sets the logic inputs to every combination,
runs an operating point for each and reads the outputs, so nobody has to flip the inputs by hand. Pick it beside Run,
then choose:

- **Inputs to vary**: a checkbox per Logic input, all of them by default. At least one stays, and at most 10 (1024
  combinations) are allowed. A Logic input left unchecked keeps the High or Low it has in the schematic for every row.
- **Outputs**: the voltages you already measure with the Probe tool; the popover lists them. The table needs at least
  one.

The Truth table tab of the Output window lists one row per combination in counting order, the first input being the
most significant bit: the inputs as 0 and 1, then each output as 0, 1 or X. An output reads 1 above 70% of its logic
level and 0 below 30% of it, as the logic parts do; between them, or when ngspice found no operating point for the
combination, it reads X. The row the inputs have in the schematic right now is highlighted, and Copy as Markdown puts
the table on the clipboard.

Each row is an independent operating point, so the table describes combinational circuits. A latch or flip-flop whose
outputs depend on its history has no operating point for the combinations that hold its state; those rows read X and
the Run report says how many. The table is not exported as a figure, like the operating point.

## Choosing the simulation engine

imcsim solves circuits with one of two engines, picked in Edit > Preferences > Simulation (the **Backend** choice):

- **ngspice** is the reference simulator, the open-source successor of Berkeley SPICE, used as a shared library. Logic
  gates and flip-flops run as its digital models, with X states, and its results are the ones the rest of this guide
  describes.
- **Nodalys** is the solver built into imcsim, and the default. It reads the circuit directly, with no netlist, and runs every analysis
  of ngspice plus the harmonic balance and the AC kind of the sensitivity, which ngspice cannot. Its logic gates and flip-flops are continuous (a smooth
  step of the inputs, with no X states), so an AC sweep or a noise analysis sees through them, and a run is repeatable
  from its seed even for white and 1/f noise.

Pick ngspice when you want the established reference, an X state in a latch, or a library model that holds more than
Nodalys reads (see below). Pick Nodalys for the harmonic balance, for an AC sweep or a noise analysis of a circuit with logic gates, or to
compare the two engines on a circuit: a difference between them is worth a second look at the circuit. Both use the
same part models (see the models page, which lists where Nodalys differs). For poles and zeros, prefer Nodalys: ngspice
can return nothing, drop roots or return right-half-plane roots that are not real on some circuits.

What an engine cannot run is said, not guessed at:

- An analysis the engine cannot run on the circuit is grayed out in the analysis list, and its tooltip gives the
  reason. This covers analyses and the kinds of parts on the schematic: the harmonic balance with ngspice (the AC kind
  of the sensitivity is disabled in its settings, with the same kind of reason), a
  voltage-controlled switch or a relay in the harmonic balance, and logic gates and flip-flops in the sensitivity,
  pole-zero and S-parameters analyses with either engine (and with ngspice also in any analysis when its digital
  models, `digital.cm`, are missing).
- The S-parameters analysis asks for different things of the ports and the sweep: ngspice needs at least two ports and
  three points of a linear sweep, and Nodalys takes one port and two points. The refusal says which, and that the other
  engine takes it. Only Nodalys gives the impedance (Z) and admittance (Y) matrices and the noise of a two-port (NF,
  Fmin, Rn, Gamma opt and the noise circles) in the S-parameters tab; with ngspice those choices are grayed out, and
  the stability factors and circles, worked out from S, work on both.
- Other limits depend on what a part holds, so they show when you run, as an error with the reason: on Nodalys, a
  behavioral source whose expression uses something it does not read (`limit()`, the random functions, `hertz`, or
  `time` in the harmonic balance), a MOSFET model that is not level 1, and a block imported from a library, which is
  kept as SPICE text, when its text holds something Nodalys cannot simulate. Nodalys reads the resistors, capacitors,
  inductors, DC and AC sources, controlled and behavioral sources, diodes, bipolar and level 1 MOSFET transistors,
  switches and nested subcircuits of such a text, with its `.param` lines, `{expressions}` and `.model` cards; it
  refuses the rest by name, such as a JFET, a `.func` or a transmission line, and says so before
  the run. A model parameter its devices do not read, such as a junction capacitance of a substrate, is named in a
  message of the run.

A run keeps the engine it started on, a paused live run too. If you change the engine in Preferences meanwhile, the
change takes effect once no run is using it, that is, once the run ends, or its paused live run is ended or
discarded.
Results already in the Output window stay as they are until you run again.

## Solver options

Every analysis shares a few numerical options, at the end of the analysis settings, in the **Solver** section (closed
until opened, since the defaults suit most circuits). They are saved with the schematic and honoured by both engines:

- **Rel. tolerance** (`reltol`, default 1m, 1n to 0.1): how close two iterations of the solver must be, relative to the
  value, and how fast a transient may change its step. A smaller value gives more exact results, and a transient on
  ngspice more points; a larger one is faster and less exact.
- **Current tolerance** (`abstol`, default 1p, 1a to 1u) and **Voltage tolerance** (`vntol`, default 1u, 1p to 10m):
  the smallest current and voltage that count next to the relative tolerance. They matter for circuits with tiny
  signals, where the default can be coarse.
- **Integration** (`method`): how a transient steps capacitors and inductors in time. Default keeps what imcsim always
  did: the trapezoidal rule, or Gear when the circuit has a fuse, whose cut inductor makes the trapezoidal rule ring.
  Trapezoidal and Gear fix it for every circuit; picking Trapezoidal on a circuit with a fuse is allowed, and may ring.
  Gear damps the ringing that the trapezoidal rule leaves after a sudden change, at a little more error.
- **Nominal temp.** (`tnom`, default 27 C, -200 to 500 C): the temperature the model parameters of diodes and
  transistors are given at. A run is at 27 C unless you step the temperature, so a model given at another temperature
  behaves as that model scaled from there: a diode of a datasheet measured at 77 C drops more at 27 C. It does not
  change the temperature of the run.

A value outside its range is not applied while you type it, the field turns red, and a file that holds one is read with
the defaults and a warning. Reset to defaults puts all of them back. ngspice reads them as one `.options` line of the
netlist, which the Netlist window shows when any is changed, and Nodalys takes them as its convergence options, its
integration method and its nominal temperature.

## Harmonic balance

The Harmonic balance analysis finds the periodic steady state of a circuit driven at one fundamental frequency and its
harmonics, without waiting out the startup a transient goes through: a rectifier with a large filter capacitor, for
one, settles in seconds of simulated time, which harmonic balance skips. It runs on Nodalys only (Edit > Preferences >
Simulation); with ngspice it is disabled, with the reason as its tooltip. Pick it beside Run, then set:

- **Fundamental**: every sine, AC, pulse and clock source must run at a whole multiple of it, up to the number of
  harmonics; other waveforms are refused. **From sources** takes the fundamental and the harmonics from the periodic
  sources of the circuit.
- **Harmonics**: how many above DC, from 1 to 64. More harmonics follow sharper edges but grow the system with them.
- **Samples**: points per period where the nonlinear parts are evaluated. Auto takes the smallest power of two of at
  least 16 and 4 times the harmonics; a chosen count stays above twice the harmonics, so no harmonic folds onto
  another.

The Harmonic balance tab of the Output window plots the spectrum of each measured voltage and current as stems, in a
linear scale, in dB or in dBc (relative to the fundamental), and the waveform rebuilt from them over 1 to 3 periods.
Amplitudes are peak values or RMS ones, as Preferences > Results > Harmonic amplitudes says (the tab has the same
switch); DC is never scaled. The tables list DC and THD per trace and each harmonic with its phase. The Stop button
ends a long run between its iterations. Export saves the plot as SVG or CSV, and Export CSV... the spectra and the
waveforms together.

The Harmonic balance example (Examples > Diodes) is a half-wave rectifier on a 1 kHz sine, with the analysis saved.

### Two-tone balance

**Second tone** adds a second fundamental frequency to the harmonic balance, for intermodulation products, two-tone
power sweeps, and frequency mixers; the two tones need not share a common period, and **Pull the load** cannot be
enabled together with **Second tone** or **Sweep the input power**:

- **Frequency**: the frequency of the second tone, distinct from **Fundamental**. Every periodic source must sit on an
  integer harmonic of either tone within its kept order. **From sources** suggests a two-tone setup when the periodic
  sources of the circuit have no common fundamental within 64 harmonics.
- **Truncation**: **Diamond** keeps every mixing product `m1 f1 + m2 f2` with `|m1| + |m2| <= N` (`N` is **Harmonics**),
  suited to two equal-strength tones; **Box** keeps `|m1| <= N1` and `|m2| <= N2` (**Harmonics** is `N1` and **Tone 2
  order** is `N2`), suited to a strong local oscillator on Tone 1 and a weak RF signal on Tone 2.

In the Harmonic balance tab, each prominent stem on the spectrum plot carries its `(m1, m2)` label, dBc is taken
against the stronger of the two fundamental carriers `(1, 0)` and `(0, 1)`, the Summary table adds worst-case **IM3**
in dBc (when order-3 products are kept), the **Products** table lists every spur with `(m1, m2)`, its total order
`|m1| + |m2|`, frequency, magnitude, dBc and phase (and **Export CSV...** saves the same spur table), and **Window**
reconstructs the real-time sum of the phasors over any span (by default **Beat**, one period `1 / |f1 - f2|`). Under
**Two-tone measurements**, you can read out **Mixer conversion gain** (voltage conversion gain from an RF tone/source to
the `|f1 - f2|` difference or `f1 + f2` sum IF product) and **Single-point IM3 & IP3** (IIP3/OIP3 referred to a chosen
reference impedance). The Schottky diode mixer example (Examples > Diodes) downconverts a 1.1 MHz RF signal with a 1 MHz
LO to a 100 kHz IF in Box mode.

### Power sweep

**Sweep the input power** turns the harmonic balance into a power sweep of a two-port, for gain compression,
efficiency, and (when combined with **Second tone**) two-tone IM3 and IP3 extraction. The ports are the Block pin markers
set as S-parameter ports, as for the S-parameters analysis: port 1 is the input and port 2 the output, and every port is
terminated by its reference impedance. Port 1 is driven behind its reference impedance by a sine source at the
fundamental (or two equal-power tones at both fundamentals when **Second tone** is on, requiring diamond order >= 3 or
box orders >= 2), whose available power per tone steps from **Start** to **Stop** in steps of **Step**, in dBm (at most
1001 points). Each power is solved from the solution of the one before, so the points far past compression converge too.

- **Input power** is the power available from the source, |a1|²/2 with peak power waves, which a matched
  input would take.
- **Output power** is the power of the fundamental delivered into the reference impedance of port 2,
  |b2|²/2; the **gain** is their ratio, the transducer gain, and |S21|².
- **S21** is the large-signal b2/a1 at the fundamental. The **AM/PM** is its phase shift from the first point,
  taken as small signal: how much more the output lags (negative) or leads (positive) as the drive grows.
- **Supply power** is the DC power the independent sources of the circuit deliver, and the **power-added
  efficiency** is (Pout - Pin) / Pdc, shown only when the circuit has a supply.
- The **1 dB compression point** (P1dB) is where the gain has fallen by 1 dB from the gain at the lowest power,
  interpolated between the two points around it; start the sweep low enough for that point to be small signal, or a
  warning says so.

- **IM3, IIP3 and OIP3** (when **Second tone** is enabled): lower `(2, -1)` and upper `(-1, 2)` third-order intermodulation
  products into port 2 in dBc, pointwise IIP3/OIP3 at each drive level, and the extrapolated third-order intercept
  **(IIP3, OIP3)** from the small-signal 1:1 / 3:1 asymptotes.

The Harmonic balance tab then plots the output power (plus worst-case IM3 and the 1:1 / 3:1 IP3 asymptotes in two-tone
sweeps) and the gain against the input power (the AM/AM), the power-added efficiency, and the AM/PM, with P1dB and IP3
marked. The points show as they converge; Stop keeps the points made. Export saves the plots as SVG or as a CSV table,
one column per curve.

**Export AM/AM-AM/PM table...**, beside the title, saves the table a behavioral model of the amplifier reads, once
the sweep is complete (its tooltip says why it is disabled otherwise). The file is a CSV with two comment lines,
the version and the reference impedance of port 1, then the column names and one row per input power, rising:

```
# imcsim AM/AM-AM/PM table v1
# reference_impedance_ohm=50
input_power_dbm,output_power_dbm,phase_shift_deg
-20,-5.02,0
-10,4.91,-0.35
```

The numbers are unrounded, with "." as the decimal separator. The power sweep example (Examples > Transistors) is a
2N3904 class-A stage with its sweep saved.

### Load-pull

**Pull the load** turns the harmonic balance into a load-pull of a two-port: the output power and efficiency it
gives into each load of a grid over the Smith chart, to find the load that a matching network should present. The
ports are set as for the power sweep, and only one of the two can be on. Port 1 is driven at the fundamental at a
fixed available power, **Input**, in dBm. At the fundamental, port 2 sees loads whose reflection coefficient, against
its reference impedance, steps over a square grid of **Points** by **Points** (3 to 41) across the disc of radius
**Radius** around **Center re** + j **Center im**; the loads outside the disc are left out, and the disc must stay
inside |Gamma| = 0.99. At DC and at the harmonics, port 2 sees its reference impedance. Each load is solved from the
solution of a neighbour of the grid, starting at the center, so a fine grid converges load by load; a load that
does not converge is left out with a warning.

- **Output power** is the power of the fundamental delivered into the load, and the **gain** its ratio to the
  power available at the input, the transducer gain.
- **Power-added efficiency** is (Pout - Pin) / Pdc, as in the power sweep, when the circuit has a supply.

The Harmonic balance tab then draws, on a Smith chart, the contours of output power 1, 2 and 3 dB below the most
output power (blue) and of efficiency 5, 10 and 20 points below the best efficiency (green), with a dot at each load
solved and a marker at the load of the most output power and at the load of the best efficiency. The summary names
both, with their impedance; the optimum is a load of the grid, so a finer grid around it finds it more closely. Hover
over a load to read its reflection coefficient, impedance, output power, gain and efficiency. The contours grow as
the loads converge; Stop keeps the loads made, and a contour has a gap where a load is missing. Export saves the
chart as SVG, or a CSV table with a row per load. The load-pull example (Examples > Transistors) is the class-A stage
of the power sweep example with its load-pull saved.

## Link budget

Tools > Link Budget opens a calculator that answers while you type, with no simulation and no schematic: the cascade
of a chain of RF stages, then the budget of a radio link received through it. Everything is worked out in closed
form, so it is a first estimate to plan a receiver with, before it is drawn and simulated.

**RF chain**: one row per stage, in signal order from the antenna. Each stage has a name, a kind, a gain and a noise
figure, and an IP3 and a P1dB, each given at the input (In: IIP3, IP1dB) or at the output (Out: OIP3, OP1dB), as the
datasheet gives it, or not given (-) for a stage linear enough not to count. A **Passive loss** stage, such as a cable,
a filter or an attenuator, takes its loss as a negative gain (-2 dB for 2 dB of loss); its noise figure is its loss,
as for any passive part at 290 K, and it never compresses. The arrows move a stage towards the input or the output,
x removes it, and Add Stage appends one. The chain lives in the window for the session: it is not saved with the
schematic, since it belongs to none.

The table under it shows the chain from its input up to each stage, and the whole chain in the last row:

- **Gain**: the sum of the gains in dB.
- **NF**: by Friis, F = F1 + (F2 - 1)/G1 + (F3 - 1)/(G1 G2) + ..., with F and G as power ratios. A loss ahead of the
  first amplifier adds its whole loss to the noise figure, which is why the LNA sits at the antenna.
- **IIP3 and OIP3**: 1/IIP3 = 1/IIP3_1 + G1/IIP3_2 + G1 G2/IIP3_3 + ..., in milliwatts, the worst case where the
  intermodulation of every stage adds in phase; OIP3 is IIP3 plus the gain.
- **IP1dB and OP1dB**: the same sum over the compression points, the usual estimate; OP1dB is IP1dB plus the gain
  less 1 dB, the gain lost at that point.
- **Noise share** and **IP3 share**: how much of the noise (F - 1) and of 1/IIP3 of the whole chain each stage sets,
  referred to the input; the shares add up to 100 %, and the stage with the largest is highlighted. They tell which
  stage to improve: a better LNA when it holds the noise, a stronger last stage when it holds the IP3.

A figure no stage limits reads none. A stage that no chain could have, such as a noise figure below 0 dB or a passive
loss with gain, is named in red in place of the table. The gains are small-signal ones and every stage is taken as
matched to the next.

**Link**: the transmitter's power and antenna gain, the path, and the receiver.

- **Path**: Free space works out the loss from the distance and the frequency, L = 20 log10(4 pi d f / c), about
  100 dB over 1 km at 2.4 GHz (it holds many wavelengths away); Given loss takes a loss you have from a measurement or
  a propagation model.
- **Receiver**: the antenna gain, the noise figure (the chain's, unless you clear **Noise figure of the RF chain** and
  type one), the noise bandwidth, the temperature of the antenna's noise (290 K for an antenna that sees the ground,
  less for one that looks at the sky) and the SNR the demodulator needs.

The budget reads:

- **EIRP**: the power plus the transmitting antenna's gain.
- **Received power**: EIRP - path loss + the receiving antenna's gain, at the receiver input.
- **Thermal noise (kTB)**: the antenna's noise in the bandwidth, -174 dBm/Hz at 290 K.
- **Noise floor**: k B (T + (F - 1) 290 K), the antenna's noise and the receiver's own. At 290 K it is kTB + NF; a
  colder antenna lowers it by less than kTB alone suggests, as the receiver's own noise stays.
- **SNR**: received power - noise floor. **Sensitivity**: the noise floor + the required SNR, the weakest signal that
  still works.
- **Margin**: the SNR above the required one, in red with "the link fails" when it is negative.

## Explaining the solve

Tools > Explain the solve opens a classroom window that takes a native solve apart, on the Nodalys backend (ngspice
keeps its internals to itself). It reads three things:

- **Newton iterations** of the last operating point: the residual and the step of each iteration, normalized so 1 is
  the tolerance the convergence test allows, and whether a device limited the step. The same trace the Operating
  point tab plots.
- **The MNA matrix at the operating point**: press **Explain the current circuit** to compile and solve the circuit
  as it stands, and the window shows the assembled matrix with its unknowns labeled (`V(2)` for a node voltage,
  `I(V1)` for a source branch current), its right-hand side and its solution. The picker above the grid switches
  between the whole matrix and **one part's stamp** — what that part alone contributes — so a resistor's four
  conductance entries or a source's branch coupling can be read by themselves. The assembled matrix also carries the
  tiny gmin stabilization conductance on the node diagonals, which no single part stamps. Circuits up to 40 unknowns
  fit the grid; larger ones are left to the netlist.
- **The capacitor companion at the first transient step**: the first step integrates with backward Euler, so a
  capacitor stamps a conductance G_eq = C/h in parallel with a current source I_eq = -C·v0/h, where v0 is its
  operating-point voltage and h the **First step (s)** field. The table lists every capacitor with its C, v0, G_eq
  and I_eq, which is exactly what the transient stamps at that step.

The matrix and the companions are computed when Explain is pressed, from the circuit as it stands; the Newton
iterations come from the last run. Nothing here changes the circuit or the results.

## Exports

**Plots**: Export... on the right of the Output window tabs saves the plot of the current tab.

- **SVG image**: redrawn from the data, not captured from the screen, so it stays sharp at any size. It shows the
  visible X range, so zoom in first to export a detail. Choose its size in pixels and its theme: light for print,
  which darkens trace colors too light for white paper, or dark, in the colors of the Graphite theme.
- **CSV table**: every sample of every measured trace, including math channels, whatever the zoom (the S-parameters
  tab lists the real and imaginary parts of the checked entries, and also saves Touchstone files). The first column
  is the X axis; each header carries its unit, and on a Bode plot its panel (`Magnitude V(2) (dB)`). Missing
  samples, such as a division by zero in a math channel, are empty cells.

**Schematic**: File > Export Schematic... saves the circuit as an SVG image, cropped around it, with the symbol
style shown (IEC or ANSI), part names and values, terminal numbers when they are shown, and the measured voltages
and currents. Light, for print, darkens colors the same way as plot exports, so a probe and its trace keep matching
colors across the two figures; As on screen keeps the colors of the current theme.

The save dialogs suggest a name after the schematic file and the tab, such as `rc_filter-transient.svg` or
`rc_filter-schematic.svg`, next to the schematic.
