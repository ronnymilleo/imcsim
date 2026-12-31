# Local ABX Listening Test Tool

[Back to documentation hub](README.md)

`tools/abx_listening_test.py` is an optional, standalone Python standard-library tool that generates a single-file local HTML page for blind **ABX** listening comparisons between pairs of WAV renders. It has no third-party dependencies and is completely independent of imcsim's CMake build and release packaging.

## Preparing Renders

1. Render both comparison clips (**A** and **B**) from the same input performance and time span.
2. Use the same cabinet impulse response (IR) for both renders so you compare the intended difference rather than cabinet mismatch.
3. Optionally enable **Save render report (.json)** when exporting WAV files (see [Audio Render Report](audio_render_report.md)). When `<wav_stem>.render-report.json` exists alongside both **A** and **B**, the tool checks that `export_settings.ir.applied`, `name`, and `is_built_in` match:
   - Matching reports record IR status as `matched`.
   - Mismatched reports stop with an error unless `--allow-ir-mismatch` is passed (which prints a warning and records `mismatch_allowed`).
   - Missing sidecar reports record IR status as `unverified`.

The tool supports uncompressed mono or stereo **PCM16** and **IEEE float32** WAV files at arbitrary sample rates (including `44.1 kHz` and `48 kHz`), computing exact ITU-R BS.1770-4 K-weighting coefficients for each file's sample rate.

## Loudness Matching

Before embedding audio, each pair is matched to `--target-lufs` (default `-18.0 LUFS`):

- Clips of at least `400 ms` use gated ITU-R BS.1770-4 integrated loudness (`400 ms` blocks, `75%` overlap, `-70 LUFS` absolute gate, `-10 LU` relative gate).
- Clips shorter than `400 ms` fall back cleanly to ungated K-weighted RMS loudness.
- A `-1.0 dBFS` sample-peak headroom cap prevents clipping. If either clip in a pair would exceed the cap at `--target-lufs`, both clips receive the same headroom trim so they stay matched without distortion, and the effective target LUFS is reported explicitly.

## Running the Tool

Using repeatable `--pair` arguments (`"Label|Performance|a.wav|b.wav"`):

```bash
python3 tools/abx_listening_test.py \
  --pair "Version A vs B|Riff 1|renders/a.wav|renders/b.wav" \
  --pair "Version A vs B|Chord 1|renders/c.wav|renders/d.wav" \
  --trials 10 \
  --seed 42 \
  --target-lufs -18.0 \
  --output out/local_abx_test.html
```

Or using a JSON manifest file (relative paths resolve relative to the manifest directory):

```json
{
  "pairs": [
    {
      "label": "Version A vs B",
      "performance": "Riff 1",
      "a": "renders/a.wav",
      "b": "renders/b.wav"
    }
  ]
}
```

```bash
python3 tools/abx_listening_test.py --manifest renders/abx_manifest.json --output out/local_abx_test.html
```

Open the generated HTML file directly in a modern browser. It embeds all loudness-matched audio as base64-encoded PCM16 WAV payloads and loads zero external assets. Keyboard shortcuts during listening:

- `A`, `B`, `X`: switch active playback source on a shared Web Audio API clock with click-free crossfade.
- `Space`: play or pause.

## Conducting Trials and Interpreting Results

1. Choose a **predetermined trial count** (for example, `--trials 10` or `--trials 16`) before you start listening.
2. **Do not stop early** when the running `p`-value looks small. Optional stopping inflates false positives and invalidates the exact binomial probability.
3. For each trial, switch freely between `A`, `B`, and `X`, then commit **X is A** or **X is B**. The identity of `X` remains hidden until you commit.
4. Read the **ABX Identification Score** separately from the **Preference Log**:
   - The ABX table reports `correct / total`, accuracy percentage, and the exact one-sided upper-tail binomial `p`-value under random guessing (`p0 = 0.5`):

```math
p = \sum_{i=k}^{n} \frac{n!}{i!\,(n - i)!}\, 2^{-n}
```

   - The **Preference Log** (`Prefer A` / `Prefer B` / `No preference`) records subjective preference only and never affects ABX identification counts or `p`-values.

## Privacy Reminder

Never commit private audio recordings or generated HTML files containing embedded personal audio to git. Keep generated HTML output in an ignored local directory such as `out/` or a temporary folder outside the repository.
