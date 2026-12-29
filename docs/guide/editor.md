# Schematic Editor & Workspace

Back to [Documentation Home](../README.md).
See also [Parts](parts.md), [Running & Live Runs](running_and_live.md), [Analyses](analyses.md), and [RF, Plots &
Measurements](rf_and_plots.md).

## Interface & Navigation

- **Command bar**: Sits directly below the menu bar. On the left: **Select**, **Wire (`W`)**, **Bus wire (`B`)**,
  **Probe (`P`)**, **Note (`N`)**, **Undo**, **Redo**, and **Fit (`Home`)**. In the center: part search. On the
  right: analysis selector, **Live**, and **Run (`F5`)** (pinned so Run stays reachable at any window width).
- **Part rail**: Vertical strip of symbols on the left. Resistor, capacitor, inductor, ground, and op-amp have
  dedicated buttons. Grouped buttons (sources, supplies/labels, diodes, transistors, controlled sources, adjustable
  parts, switches, logic I/O, gates, flip-flops, logic blocks, Touchstone) show a corner mark—click to place the
  last-used part, or hold/right-click to pick another. The bottom button opens part search.
- **Part search (`Space`)**: Press `Space` over the canvas (or click the search field), type part of a name (`mos`,
  `zener`, `opamp`, `vcvs`), step through matches with `Up`/`Down`, and press `Enter` or click to place. Editor
  keys like `R` resume at once; `Esc` exits search.
- **Fit (`Home`)**: Zooms and pans to frame the entire schematic.
- **Properties popover & quick values**: Double-click a part or select it and press `Enter` to open its properties
  above the canvas (`Enter`, `Esc`, or clicking outside closes it); the docked **Properties** window shows the same
  fields. With a part selected, typing a number edits its main value immediately (`4k7` + `Enter` sets 4.7 kΩ).
  Values accept SPICE suffixes and decimal-after-suffix codes (`4k7`, `2M2`, `3u3`).
- **Renaming parts**: Names keep their SPICE type prefix (`R` for resistors, `X` for blocks, `U` for gates/op-amps)
  followed by letters, digits, or `_` (`RLOAD`, `XCOUNT`), and must be unique (case-insensitive). Invalid names
  explain why and revert. Renaming updates dependent probes, controlled sources, behavioral expressions, and math
  channels.
- **Status bar**: Bottom strip showing the last run summary (click it for full errors, warnings, and solver
  output), current mode shortcuts, and cursor grid coordinates.
- **Menus & Preferences (`Ctrl+,`)**: On macOS, shortcuts use `Cmd` instead of `Ctrl`. **Edit > Preferences
  (`Ctrl+,`)** saves user choices in `preferences.json` (`~/.local/share/imcsim` on Linux, `~/Library/Application
  Support/imcsim` on macOS, `%APPDATA%\imcsim` on Windows): theme, IEC/ANSI symbols, terminal numbers, wire colors,
  live effects, standard value series, Output auto-focus, backend engine, and auto-rerun on edits. **Restore
  Defaults** resets all preferences.
- **Themes & Output window**: **View > Theme** switches between 9 themes (7 dark, 2 light; see
  [Themes](../themes.md)), preserving node/trace hues. Output holds tabs for active results (others sit under
  **More analyses**); disable **Bring Output to front** in Preferences to keep the schematic focused (a dot marks
  new results).
- **Window layout**: By default, **Schematic**, **Easy Control**, and **Output** share the central area as three
  tabs (**Schematic** opens in front), with **Properties** docked above **Analysis Settings**, **Netlist**, and
  **Explain the solve** on the right. Every pane floats or docks onto side or tab targets (for example, drag
  **Output** beside **Schematic** for a split view on wide screens) and persists across sessions. **View > Reset
  Layout** restores defaults.

## Keyboard & Mouse Shortcuts

| Action | Shortcut | Notes |
|---|---|---|
| New / Open / Save / Save As | `Ctrl+N` / `Ctrl+O` / `Ctrl+S` / `Ctrl+Shift+S` | Use `Cmd` on macOS |
| Quit | `Ctrl+Q` | — |
| Undo / Redo | `Ctrl+Z` / `Ctrl+Y` (or `Ctrl+Shift+Z`) | — |
| Cut / Copy / Paste / Select All | `Ctrl+X` / `Ctrl+C` / `Ctrl+V` / `Ctrl+A` | Clipboard uses portable schematic text |
| Delete selection | `Del` or `Backspace` | Removes selected parts and wires |
| Wire / Bus wire / Probe / Note | `W` / `B` / `P` / `N` | Enters drawing, probing, or text note mode |
| Place Net Label / Bus Tap | `L` / `T` | Opens naming popover immediately |
| Part search | `Space` | Over editor canvas |
| Fit schematic | `Home` | Fits whole circuit in view |
| Run analysis | `F5` | Starts or continues selected analysis |
| Preferences | `Ctrl+,` | Opens global preferences |
| Rotate / Mirror L-R / Flip T-B | `R` / `M` / `Shift+M` | Turns selection or part under placement |
| Turn keeping wires in place | `Alt+R` / `Alt+M` / `Alt+Shift+M` | Turns parts without stretching attached wires |
| Cancel mode / Clear selection | `Esc` | Exits active tool or clears selection |
| Select node / Add to selection | Double-click wire / `Shift+Click` | Box-drag on empty canvas selects touched items |

## Easy Control

The **Easy Control** tab (also toggleable via **View > Easy Control**) collects every top-level interactive part in
the active schematic—potentiometers (single and dual-gang), switches, `SPDT`/`DPDT`/`3PDT` changeover switches (including
`On-Off-On` center-off), momentary push buttons, and logic inputs—into one front-panel view so you can dial in values
without hunting for parts on the schematic.

![Easy Control panel in Knobs style on the guitar distortion pedal, showing style switcher, Customize, Reset all, Run, and Locate](../images/easy_control_knobs.png)

- **Automatic discovery**: Interactive parts appear automatically as soon as you place them, grouped under
  **Controls** until you organize them. Rename a part on the schematic and its Easy Control layout entry follows
  automatically (undo and redo stay in sync).
- **Control styles**: Switch between **Knobs** (default), **Vertical**, and **Horizontal** faders from the top
  toolbar. Each potentiometer card displays its percentage readout, designator, resistance, short taper code (`B`
  linear, `A` logarithmic, `C` reverse-log, `W` S-curve, plus `Dual` for dual-gang pots), and **Locate**.
  - Drag a knob vertically (or drag a fader along its track) to adjust the wiper; hold **`Shift`** for fine control.
  - Scroll the mouse wheel over a knob or fader for **5%** steps.
  - Double-click a knob or fader to reset the wiper to **50%** (`+0%` in bipolar mode).
- **Switches, push buttons & logic inputs**: Toggle **Open / Closed** switches, **Throw A / Throw B** (or **A / Off /
  B** on `On-Off-On` switches), and **High (1) / Low (0)** logic inputs. Un-timed push buttons act as **Hold** momentary
  switches during **Live** runs and **Pressed / Released** toggles when stopped; timed push buttons appear as disabled
  **Timed** indicators.
- **Customize mode**: Click **Customize** to reveal **Show groups**, **Show hidden**, and per-card editing fields for
  friendly **Label**, **Group**, **`<` / `>`** order, **Hide / Show** (useful for hiding internal bias or clock
  trimpots), and **Bipolar** (`-100%` to `+100%` display centered at `50%`).
- **Actions & persistence**:
  - **Reset all** resets every *visible* control to its default (`50%` wiper, open switch, `Throw A`, released button,
    low logic input) without touching hidden trimpots.
  - **Locate** focuses the **Schematic** tab and frames that part.
  - **Run** (`F5`, becoming **Stop** or **Continue** during runs) sits on the right side of the toolbar so you can
    tweak settings while stopped and re-simulate directly from the panel.
  - All layout settings (style, grouping, labels, order, hidden flags, and bipolar mode) are saved in the `.imcsim`
    file's optional `"easy_control"` block. Built-in audio pedal examples ship with curated layouts—for instance, the
    **Boss GE-7** graphic EQ uses bipolar vertical faders for its seven EQ bands and output level.

![Easy Control panel in Vertical fader style on the 7-band graphic EQ pedal, highlighting bipolar EQ faders and the 18 V / 9 V headroom switch](../images/easy_control_faders.png)

## Selection, Editing & Net Labels

- **Selecting & moving**: Click an item, `Shift+Click` to toggle, drag a box on empty canvas, or double-click a
  wire to select its entire node. Dragging moves the group with attached wires following; dragging a single wire
  segment slides it sideways and stretches connected wires, joining if dropped onto another wire.
- **Copy, cut & paste**: Copies as text to the system clipboard (works across windows). Pasted groups float on the
  cursor (`R`, `M`, `Shift+M` turn them), take the next free names (`R3`, `C2`), and leave dependent references
  pointing to originals. Probes are never copied.
- **Import & examples**: **File > Import...**, **File > Insert Example**, or dropping a `.imcsim` file onto the
  window places that circuit on the cursor without replacing the current schematic (analysis settings and probes in
  the imported file are left out).
- **Text notes (`N`)**: Click the **Note** toolbar button, choose **Edit > Add Note**, press `N`, or right-click empty
  canvas to place a free-form annotation snapped to the grid. Notes support multiline text and adjustable scale (0.5x
  to 4.0x), can be selected, box-selected, dragged, copied/pasted, deleted, and undone, and are saved in `.imcsim`
  files and included in SVG exports. Double-click a note (or select it and press `Enter`) to edit it; notes are purely
  visual and emit nothing in the SPICE netlist or simulation.
- **Net labels (`L`)**: Join distant points by name without drawing wires. Names take 1–32 characters (`A–Z`,
  `0–9`, `_`, `-`, `.`), case-insensitive. `0` and `GND` act as ground; `VCC` joins all VCC symbols (avoid `VCC`
  for distinct supply rails). New labels default to the last entered name; unnamed labels show `?` and connect
  nothing. Named nets appear as `V(OUT)` in probes, plots, operating point tables (`OUT (3)`), and math channels,
  surviving node renumbering.
- **Rotating & mirroring**: `R`, `M`, and `Shift+M` turn the selection around its center with connected wires
  following. Hold `Alt` (`Alt+R`, `Alt+M`, `Alt+Shift+M`, or **Edit > Keep Wires in Place**) to turn parts while
  leaving wires stationary.
- **Right-click menu**:
  - *On a part*: properties, rotate, mirror, flip, `Switch to Ideal` / `Switch to Real` (for diodes, BJTs, MOSFETs,
    and op-amps), measure current, delete.
  - *On a wire*: measure voltage, delete.
  - *On a note*: edit note, delete.
  - *On empty canvas*: find a part, add note, run, fit. Right-clicking an item in a selection acts on the whole group.

## Standard Values

In **Edit > Preferences > Parts**, **Standard values** restricts resistors, capacitors, and inductors to an
E-series (`E6` 20%, `E12` 10%, `E24` 5%, `E48` 2%, `E96` 1%, `E192` 0.5%) or leaves **Any value** (default). When
active:

- Typed values snap to the nearest series entry on a log scale (`5000` → `4.7k` in E12).
- Field arrow buttons, `Up`/`Down` keys, and mouse wheel step across standard values into adjacent decades.
- Existing parts keep out-of-series values until edited; sources, gains, and non-passive parameters are unaffected.

## Blocks

Hierarchical blocks group part of a schematic into a reusable component stored inside the `.imcsim` file.

- **Pins**: Place **Block pin** markers (search `pin`) on nodes that become external terminals. The marker's arrow
  points from the block edge inward: right → left edge, left → right edge, down → top edge, up → bottom edge. Names
  start with a letter or `_`, followed by letters, digits, or `_`. Unlike net labels, two pin markers with the same
  name do not merge. Ground cannot be a pin—all blocks share circuit ground automatically.
- **Creating a block**: Select the circuit with its pin markers and choose **Edit > Create Block from Selection**.
  Set the block name, pin order (`Up`/`Down`), pin edges, and block parameters with defaults. One instance replaces
  the selection with wires routed cleanly around the box (single-step undo).
- **Parameters**: Inside a block, a resistor, capacitor, or inductor can pick a block parameter in **Follows**
  (displaying `{R}` on the symbol). Each instance sets its own values in Properties or reverts via **Reset
  parameters**.
- **Editing & nested blocks**: Place additional instances via part search (`Block: name`) or copy/paste.
  Double-click an instance (or **Edit > Edit Block Contents**) to edit inside it; the breadcrumb path (`Schematic >
  AMPLIFIER > STAGE`) shows nesting depth. Click a breadcrumb level or **Edit > Apply Block and Return** to update
  all instances at once (**Edit > Discard Block Changes** reverts). Blocks can nest, but cyclic self-containment is
  rejected.
- **Ready logic blocks**: The part rail provides 8 editable logic blocks (`Logic block: ...`, 5 V level): 4-bit
  counter, 4-bit shift register, 4-to-1 multiplexer, 2-to-4 decoder, 4-bit adder, 4-bit comparator, 1-to-4
  demultiplexer, and BCD to 7-segment decoder.
- **SPICE library import**: **File > Import SPICE Library...** reads `.lib`, `.mod`, `.sub`, and `.cir` files,
  resolving relative `.include` and `.lib` directives:
  - *Subcircuits (`.subckt`)* become read-only SPICE-text blocks embedded in the schematic; map each numbered port
    to a pin name and edge using the vendor header comment.
  - *Device models (`.model`)* join the schematic's **Model** dropdown as `<name> (library)` for diodes, LEDs,
    Zeners, BJTs, or MOSFETs. Encrypted models are skipped with a warning.

![Block contents with IN and OUT pin markers and parameterized {R} and {C} parts](../images/blocks_contents.png)

![Block settings dialog showing pin edges and default parameter values](../images/blocks_dialog.png)

![Import SPICE library dialog mapping numbered subcircuit ports to named pins and edges](../images/spice_import.png)

## Exports

- **Schematic SVG**: **File > Export Schematic...** saves a cropped SVG with the active symbol style (IEC/ANSI),
  names, values, optional terminal numbers, and probe markers. **Light** darkens bright colors to match print plot
  exports; **As on screen** preserves the active theme.
- **Plot SVG & CSV**: Click **Export...** on the right of the Output tab bar. SVG exports redraw sharp vector
  graphics of the visible X range (**Light** or **Dark**); CSV exports all samples of active traces and math
  channels (or S/Z/Y real/imaginary tables).
- **Touchstone (`.sNp`)**: In the S-parameters tab, **Save Touchstone...** writes Touchstone v1
  (`Hz`/`kHz`/`MHz`/`GHz` in `RI`, `MA`, or `DB`) when all ports share the same `Z0`.
