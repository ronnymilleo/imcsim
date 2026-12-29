# Docs images

Cross-platform offscreen screenshot generator for every image under `docs/images/`, so screenshots and tutorial
overlays can be regenerated on macOS, Linux and Windows without opening an OS window or requiring a specific window
manager, OCR tool or external image editor.

## Prerequisites

- A built `imcsim` binary (`out/release/bin/imcsim` or `out/debug/bin/imcsim`, including the `.app` bundle on macOS and
  `imcsim.exe` on Windows, or set `IMCSIM_BIN`).
- Python 3.10+ (standard library only).

`imcsim --capture-screenshots <manifest.json>` initializes SDL3's GPU device offscreen (`SDL_HINT_MAC_BACKGROUND_APP=1`
with no `SDL_Window`), runs each shot in a clean Dear ImGui layout (`Graphite` theme by default unless overridden per
shot), renders optional declarative tutorial annotations onto `ImGui::GetForegroundDrawList()`, downloads the RGBA
framebuffer via `SDL_DownloadFromGPUTexture`, crops by ImGui window/canvas bounds when requested, and writes PNGs with
`SDL_SavePNG`.

## Running

```bash
python3 tools/docs_images/update_all.py                     # regenerate every image into docs/images/
python3 tools/docs_images/update_all.py --only tutorial     # regenerate only shots matching "tutorial"
python3 tools/docs_images/update_all.py --only theme_ember  # regenerate one theme pair
python3 tools/docs_images/update_all.py --output-dir /tmp/preview
```

Always inspect generated screenshots visually before committing.

## Manifest (`shots.json`)

All shots live in `tools/docs_images/shots.json`:

- **README & showcases** (`1920x1080`, Graphite, clean, side-by-side via `fixtures/split_1920x1080.ini`):
  - `screenshot.png`: Single-ended Class-A tube guitar amplifier (`tube_guitar_amplifier`) on Nodalys with glowing
    12AX7 and EL84 filaments, node/plate waveforms, Listen bar and Copy for AI.
  - `guitar_tone_stacks.png`: Classic Fender, Marshall and Vox passive guitar tone stacks compared in an AC sweep.
  - `load_pull.png`: Harmonic Balance Load-Pull Smith chart contours (`hb_load_pull_amplifier`) on Nodalys.
  - `bode.png`: Small-signal BJT stage alongside its hybrid-pi model (`hybrid_pi_model`).
  - `dc_sweep.png`: Stepped DC sweep output characteristics of a 2N3904 (`bjt_output_characteristics`).
- **Tutorial walkthrough** (`docs/tutorial.md`, side-by-side via `fixtures/split_1920x1080.ini`, with declarative callout badges, arrows, circles and highlight boxes):
  - `tutorial_build.png`, `tutorial_search.png`, `tutorial_properties.png`, `tutorial_probe.png`, `tutorial_run.png`,
    `tutorial_value.png`, `tutorial_cursors.png`, `tutorial_math.png`, `tutorial_xy.png`, `tutorial_heat_map.png`,
    `tutorial_export.png` and `tutorial_bom.png`.
- **Audio WAV tutorial** (`docs/audio_tutorial.md`):
  - `audio_tutorial_pwl.png` and `audio_tutorial_listen.png` (with declarative callout badges, arrows and highlight
    boxes), and `audio_tutorial_export.png` (clean).
- **User guide crops & showcases** (`docs/guide/editor.md`):
  - `blocks_contents.png`, `blocks_dialog.png` and `spice_import.png` (clean).
  - `easy_control_knobs.png` and `easy_control_faders.png` (with declarative callout badges, arrows and highlight
    boxes).
- **Theme gallery** (`docs/themes.md`, `1280x800` using `fixtures/tabs_1280x800.ini`):
  - `theme_<slug>_output.png` and `theme_<slug>_schematic.png` across all 9 built-in themes (`Graphite`, `Ember`,
    `Phosphor`, `Oscilloscope`, `Cyber Slate`, `Blueprint`, `Amber`, `Paper`, `Vintage`).

## Annotation Primitives

Each shot may include an `"annotations"` array of foreground overlay items:

- `"type"`: `"arrow"`, `"box"`, `"circle"` / `"ellipse"`, or `"callout"`.
- Anchors (`"at"`, `"from"`, `"to"`):
  - `{"component": "D1", "rel": [0.5, 0.5], "offset": [0, 0]}` — screen bounds of a schematic component designator.
  - `{"grid": [12.5, 4.0]}` — world schematic grid coordinates mapped through the active canvas transform.
  - `{"window": "Output", "rel": [0.5, 0.5]}` — normalized coordinates inside an active ImGui window or modal.
  - `{"pixel": [171, 55]}` — explicit viewport pixel coordinates.
- Styling: `"number"` (1, 2, 3...), `"label"` (high-contrast pill caption), `"color"` (`"#FF4D4F"` default),
  `"padding"`, `"radius"`, `"size"`, `"thickness"`, `"rounding"`, `"tip_gap"` and `"filled"`.
