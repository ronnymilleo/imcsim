# Simulating Audio with WAV Files

This tutorial walks through running a real audio recording through an **imcsim** circuit, auditioning the dry and
processed signals inside the app, shaping the output with a guitar cabinet impulse response (IR), and exporting the
result as a WAV file.

For reference details on every waveform, plot control and model, see the [documentation hub](README.md),
[Passives & Sources](models/passive_and_sources.md), and [RF, Plots & Measurements](guide/rf_and_plots.md).

## 1. Prepare a WAV clip

The **PWL** importer accepts uncompressed **RIFF/WAVE** files (`.wav`):

- **Supported encodings**: `8`, `16`, `24`, or `32`-bit PCM, `32` or `64`-bit IEEE float, and
  `WAVE_FORMAT_EXTENSIBLE` wrappers for those PCM/float formats. Compressed files (such as MP3, FLAC, or ADPCM) are
  rejected.
- **Channels**: Mono and multi-channel files are both accepted. Multi-channel recordings are averaged to mono without
  changing overall amplitude.
- **Amplitude normalization**: PCM samples are decoded into `[-1, 1]` and float samples keep their file-native
  values (which must be finite). The **Peak** field multiplies the reconstructed values.
- **Hard limits**: At least `2` native frames and at most `10,000,000` PWL points. This allows up to
  `10,000,000` native frames with **Linear** reconstruction and `2,500,000` with **Band-limited (4x)**.

> **Recommended clip length**: Use a **`0.5`–`3 s`** clip while tweaking circuits. Each PWL point occupies a JSON
> entry inside the `.imcsim` file, and each point after the start can be a simulation breakpoint.

If you do not have a WAV clip handy, the **Load preset...** menu in the **PWL** editor includes three built-in test
signals scaled by the same **Peak** field:

- **Guitar chord (A major)** — synthesized damped A2–E4 chord (`0.25 s` at `16 kHz`)
- **Guitar note (A3, 3 s)** — recorded clean electric guitar note (`3.0 s` at `44.1 kHz`, CC0)
- **Log chirp (80 Hz - 8 kHz)** — Hann-faded logarithmic sweep (`0.20 s` at `16 kHz`)

## 2. Load an audio example and import your WAV

Open one of the ready-made circuits from **File > Examples > Audio**:

- **`Guitar distortion pedal`** — A 9 V single-supply overdrive/distortion pedal with a `2N5458` JFET buffer, op-amp
  clipping stage, **Drive** (`RV1`), **Tone** (`RV2`) and **Level** (`RV3`) potentiometers, a silicon diode / LED
  selector (`SW2`), and a DPDT true-bypass switch (`SW1`). Runs on both **Nodalys** and **ngspice** (Nodalys lets
  you adjust pots and switches live).
- **`Single-ended Class-A tube guitar amplifier`** — A `12AX7` triode preamp driving an `EL84` power pentode into a
  25:1 output transformer and 8 Ω speaker load. Runs natively on **Nodalys** only (`ngspice` refuses vacuum tubes).

Other circuits under **File > Examples > Audio** work the same way, including `Guitar tone stacks (Fender, Marshall,
Vox)`, `Guitar BBD chorus pedal`, `Guitar BBD analog delay pedal`, `Guitar BBD flanger pedal`, `Guitar phaser pedal
(MXR Phase 90)`, and `Guitar 7-band graphic EQ pedal (Boss GE-7)`.

To replace the built-in test sine wave with your audio clip:

1. Double-click the input voltage source **`Vin1`** (or select it and press `Enter`) to open its properties.
2. Switch the waveform radio button from **AC** to **PWL**.
3. Set the **Peak** field *before* importing so the samples are scaled to a realistic circuit level (the default is
   `1 V`, and the value must be positive):
   - **Passive guitar pickup (soft to hard picking)**: `0.1` to `0.5 V` (`100m` to `500m`). The distortion pedal
     starts with a `0.35 V` sine and the tube amp starts with a `0.1 V` sine.
   - **Consumer line level (`-10 dBV`)**: ~`0.45 V` peak.
   - **Professional line level (`+4 dBu`)**: ~`1.74 V` peak.
4. Choose **WAV reconstruction**. **Linear** uses one point per native WAV frame and is the initial default.
   **Band-limited (4x)** uses a windowed-sinc filter and adds three points per interval while keeping the clip
   duration. It can reduce reconstruction error at high audio frequencies, with larger tables and more work for
   the solver. The **Audio quality** preset can set this choice. Use **Linear** with a long or high-rate WAV if the
   expanded table exceeds the PWL point limit, or trim the clip before import.
5. Click **Import WAV...** and choose your `.wav` file, or click **Load preset...** and select **`Guitar note (A3,
   3 s)`** or **`Guitar chord (A major)`**.

To apply a different **Peak** or **WAV reconstruction** setting to a loaded file, import the WAV again. **Peak**
also applies when you load a preset.

![PWL source properties with Peak scaling, presets, summary readout, and WAV import](images/audio_tutorial_pwl.png)

### How PWL audio is stored in `.imcsim`

Imported points are embedded directly inside the schematic file as a JSON `"pwl"` array of `{"time", "value"}` pairs,
so the schematic does not depend on the original `.wav` file afterward.

When a source holds **`64` points or fewer**, you can edit them directly in the **Points** text field. Once a source
exceeds `64` points, the editor collapses the list into a compact summary (for example, `44100 points (0 to 1s, -0.35
to 0.35V)`) and shows a **Reset points** button. Clicking **Reset points** clears the imported audio and restores the
default three-point PWL waveform so you can start over cleanly.

## 3. Configure Transient analysis for audio

Click the analysis button in the command bar (before **Live** and **Run**), select **Transient**, and configure:

- **`Stop time`**: Click **Suggest** to match the full span of the imported PWL clip automatically, or enter a
  shorter duration (such as `0.25`–`1` s) while dialing in gain and tone.
- **`Audio quality`**: Apply a starting point for the maximum solver step, the next WAV import, and the output filter.

  | Preset | Maximum time step | Next WAV import | Listen and WAV export default |
  | --- | ---: | --- | --- |
  | Draft | 20 µs | Linear | Anti-alias off |
  | High Quality | 5 µs | Band-limited (4x) | Anti-alias on |
  | Reference | 1.25 µs | Band-limited (4x) | Anti-alias on |

  Edit **Time step**, **WAV reconstruction** in the source editor, or **Anti-alias** in the Listen strip to
  customize these settings. The selector shows **Custom** when the values differ from all three presets. The
  schematic saves the chosen values, including manual edits. Existing schematics keep their saved step and PWL
  points. Rerun after a step change to get new simulation points. Reimport the WAV after a reconstruction change
  if you want new PWL points. You can audition or export the current trace with a different output filter without
  rerunning.

  The presets are starting points for audio-band gain and distortion. Faster circuit transitions, high-frequency
  content, and different solver tolerances can require a smaller step. For a BBD with internal VCO clock bleed, use
  the step in the **Transient** warning to inspect clock feedthrough. A balanced tap mix can cancel the bleed, and
  a coarse step can still follow audio modulation. Output filtering cannot recover transitions the solver missed.
- **Engine choice**:
  - Use **Nodalys** for vacuum tube amps, BBD pedals, or whenever you want live knob/switch tweaking during playback.
  - Both **Nodalys** and **ngspice** run the `Guitar distortion pedal` example.
- **Probes for dry/wet A/B**: Both examples already probe **`IN`** (dry) and **`OUT`** (wet). Press `P` to add extra
  node voltage probes on intermediate stages (for example **`CLIP`** on the distortion pedal or **`PRE_OUT`** on the
  tube amp) so you can compare them directly in the audio strip.

Press `F5` (or click **Run**) to simulate.

> **Tip — Dialing in pedal settings with Easy Control**: Switch to the **Easy Control** tab next to **Schematic** to
> tweak **Drive**, **Tone**, **Level**, EQ faders, and switches from one front panel without hunting through the
> schematic, then click **Run** (`F5`) in the toolbar to re-simulate your WAV clip. All built-in pedal examples ship
> with curated labels and hidden internal trimpots (see [Easy Control](guide/editor.md#easy-control)).

![Easy Control panel in Knobs style on the guitar distortion pedal, with style switcher, Customize, Reset all, Run, and Locate](images/easy_control_knobs.png)

### What the presets measured

These Nodalys checks isolate the solver step using the same 1 kHz sine input and solver tolerances for every run.
The measurements use linearly interpolated traces on a common 0.25 µs grid, before output filtering. Gain uses the
fundamental, THD covers harmonics 2 through 15, and RMS error includes all differences on the grid. The compressor
measurement covers 2–6 ms during its opening envelope. The clocked example uses one BBD tap with 6 mV of feedthrough.
Times are solver durations from one Debug run. Repeat with `out/debug/bin/imcsim-tests '[audio_presets]'`.

| Fixture | Maximum step | Gain (dB) | THD (%) | RMS error (mV) | Time (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Diode clipper | 20 µs | −6.666 | 23.9813 | 2.727 | 11.5 |
| Diode clipper | 5 µs | −6.667 | 24.2761 | 0.172 | 36.7 |
| Diode clipper | 1.25 µs | −6.667 | 24.2960 | 0.0101 | 138 |
| Diode clipper | 0.3125 µs comparison | −6.667 | 24.2971 | — | 516 |
| OTA compressor | 20 µs | −6.398 | 0.9792 | 0.113 | 483 |
| OTA compressor | 5 µs | −6.392 | 0.9939 | 0.0105 | 791 |
| OTA compressor | 1.25 µs | −6.391 | 0.9949 | 0.00122 | 2,343 |
| OTA compressor | 0.3125 µs comparison | −6.391 | 0.9950 | — | 8,668 |
| BBD, 100 kHz clock | 20 µs | −0.553 | 0.0081 | 8.572 | 6.9 |
| BBD, 100 kHz clock | 5 µs | −0.541 | 0.0082 | 7.402 | 27.0 |
| BBD, 100 kHz clock | 1.25 µs | −0.540 | 0.0756 | 3.171 | 111 |
| BBD, 100 kHz clock | 0.125 µs comparison | −0.541 | 0.0082 | — | 1,070 |
| BBD, 400 kHz clock | 20 µs | −0.544 | 0.0081 | 8.492 | 6.9 |
| BBD, 400 kHz clock | 5 µs | −0.540 | 0.0082 | 8.491 | 26.9 |
| BBD, 400 kHz clock | 1.25 µs | −0.538 | 0.0823 | 6.120 | 107 |
| BBD, 400 kHz clock | 0.125 µs comparison | −0.540 | 0.0082 | — | 1,076 |

High Quality reduced raw waveform error appreciably for both the clipper and compressor. For the clocked case,
audio-band gain was close at every step, while several millivolts of error remained even at 1.25 µs. Inspecting
clock bleed needs its own step check. For a fast nonlinear circuit or a different input, compare the trace with a
shorter step over the segment you intend to export.

## 4. Audition directly in the app

After the transient finishes, use the audio audition strip directly beneath the transient playback bar on the
**Transient** tab:

- **Listen / Stop**: Plays the selected trace at `1.0x` real-time speed through SDL3 audio. Playback resamples to
  `44.1 kHz` mono float, uses linear interpolation, removes the DC offset, and peak-normalizes to `-1.0 dBFS`.
- **Trace selector**: Pick any measured voltage, current, or math channel (for example `V(IN)` vs `V(OUT)`). Switch
  traces *while playing* to restart immediately on the new node for dry/wet A/B comparison.
- **Span selector**: Choose **`Whole run`** or **`Visible / cursor`**. Zoom into a riff or place cursors A & B to
  audition just that section; switching spans while playing updates playback right away.
- **Loop**: Repeats the selected span continuously and can be toggled live without restarting.
- **Mute**: Silences the output immediately while keeping playback and the playhead running.
- **Volume slider (`0%`–`100%`)**: Adjusts output level live.
- **Peak readout**: Displays the pre-normalization AC peak and target headroom (for example `Peak 1.2V -> -1 dBFS`, or
  `Silent` for a flat trace).
- **Playhead tracking**: While audio plays, the shared transient playhead moves across the plot and schematic in sync
  with the audio stream. Playback stops automatically if you start a new simulation or replace the transient results.

![Transient output with Listen audition controls, playhead, and Cab IR convolution](images/audio_tutorial_listen.png)

## 5. Apply Cabinet / Amp IR convolution

The second row of the audition strip adds optional impulse response convolution—ideal for taming harsh diode clipping
or direct tube power-amp output across a speaker load resistor:

- **When to use it**: Turn **Cab IR** on when listening to direct distortion/overdrive outputs or the 8 Ω load of the
  tube amp, where a real guitar speaker cabinet rolls off fizzy highs and shapes the midrange. Leave it off when
  checking pure circuit behavior, clean buffers, or delay/chorus timing.
- **Bundled default**: **imcsim** ships with a CC0 1.0 **`4x12 British (Greenback SM57)`** cabinet IR (`48 kHz`,
  24-bit mono PCM, ~`199 ms`). It starts **loaded and bypassed** (`Cab IR` unchecked) so circuits sound uncolored
  until you enable it.
- **Controls**:
  - **Cab IR**: Enables or bypasses convolution. Toggle it *while playing* for instant dry/wet comparison.
  - **Load IR...**: Loads any custom uncompressed mono or stereo `.wav` impulse response (`8`/`16`/`24`/`32`-bit PCM
    or `32`/`64`-bit IEEE float, including `WAVE_FORMAT_EXTENSIBLE`).
  - **Default**: Restores and enables the bundled `4x12 British (Greenback SM57)` IR (disabled when the built-in IR
    is already active).
  - **Clear**: Unloads the IR completely and plays dry.
- **Processing & limits**:
  - IRs must be non-silent, contain only finite samples, have at least `1` frame, and be at most **`2.0 s`** long
    (and at most `10,000,000` frames).
  - When an IR's sample rate differs from the playback or export rate, it is resampled using Blackman-windowed sinc
    interpolation that preserves DC gain and passband magnitude `|H(f)|`.
  - Convolution runs via overlap-add FFT *after* DC offset removal and *before* peak normalization or scaling, and is
    truncated to the original trace length so timing and playhead alignment never drift.

## 6. Export processed audio (`Export...` > `Save WAV...`)

On the **Transient** tab, click **Export...** at the right of the Output tab bar and choose **Save WAV...** to open
the **Export WAV audio** modal:

![Export WAV audio dialog with sample rate, bit depth, normalization, and Cab IR options](images/audio_tutorial_export.png)

| Control | Options / Default | What it does |
| :--- | :--- | :--- |
| **Trace** | Any probed voltage, current, or math channel | Selects the trace to render into a mono `.wav` file |
| **Span** | **Whole run** (default) or **Visible / cursor span** | Exports the entire transient or only the zoomed/cursor region |
| **Sample rate** | **`44.1 kHz`** (default) or **`48 kHz`** | Uniform output sample rate |
| **Bit depth** | **`16-bit PCM`** (default) or **`32-bit float`** | Integer PCM for broad compatibility, or float for headroom and DAW post-processing |
| **Interpolation** | **`Linear`** (default) or **`Cubic`** | Resamples the non-uniform solver timeline; **Cubic** uses monotone PCHIP slopes to avoid overshoot |
| **Remove DC offset** | Checked by default | Subtracts the resampled mean before convolution and scaling |
| **Anti-alias filter (8x)** | Initialized from the schematic's **Anti-alias** setting | Filters before decimation to the output sample rate. The export checkbox can override the default for this export |
| **Apply cabinet IR** | Initialized from the audition strip's **Cab IR** toggle | Convolves the export with the currently loaded IR (disabled when **No IR loaded**) |
| **Scaling** | **Peak normalize** (default) or **Fixed full scale** | Normalizes the trace peak or divides by a fixed voltage/current reference |
| **Headroom (dBFS)** | Default **`-1.00`** (`Peak normalize`) | Target peak level in dBFS; must be finite and `<= 0` |
| **Full scale (`<unit>`)** | Default **`1.0`** (`Fixed full scale`) | Value that maps to `0 dBFS`; samples outside `[-1, 1]` are clamped and counted |

Before saving, the modal shows a live preview of the output sample count (or a red warning such as `Warning: N of M
samples will clip` under **Fixed full scale**). Exported files are mono RIFF/WAVE and share the `10,000,000` sample
limit (and the standard 4 GiB RIFF size limit). Click **Save WAV...** to choose the output path.

## 7. Practical tips & troubleshooting

- **Long clips and large `.imcsim` files**: Because every PWL point is stored inline as JSON, a 1 s `44.1 kHz` stereo
  clip averaged to mono creates `44,100` JSON entries with **Linear** and `176,397` with **Band-limited (4x)**.
  Trim clips to the phrase you need (`0.5`–`3 s`) or downsample to `16`–`22.05 kHz` if you are testing
  bass/midrange circuits and want smaller schematic files.
- **DC offset on biased nodes**: Single-supply pedal nodes such as `CLIP` or `PRE_OUT` sit on top of a DC bias (for
  example `4.5 V` or `120+ V`). Keep **Remove DC offset** checked during WAV export (it is always on in **Listen**)
  so bias voltage does not consume all headroom or produce a click at playback start/end.
- **Clipping and headroom**: Use **Peak normalize** with `-1.00 dBFS` headroom for everyday renders. Switch to **Fixed
  full scale** only when you want to compare absolute output levels between multiple exports (for example before and
  after toggling `SW2` from silicon diodes to LEDs); watch the modal's clipping warning and raise **Full scale** if
  needed, or export as **32-bit float**.
- **Pair with the Spectrum tab**: Open the **Spectrum** tab after running a transient to inspect the harmonic profile
  and **THD** of the exact same probed trace over the visible or cursor span. Compare `V(IN)` vs `V(OUT)` on the
  distortion pedal or tube amp to see how even and odd harmonics develop as you raise **Peak** or **Drive**.
- **Missing audio output in Listen**: If **Listen** is disabled, hover it to view the tooltip (for example, no audio
  playback device detected, a simulation is currently running, or no trace is measured).
