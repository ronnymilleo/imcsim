# Audio Render Report

[Back to documentation hub](README.md)

The optional **audio render report** is a local sidecar JSON file that records the exact simulation provenance, export settings, impulse-response state, and pre-IR electrical levels used to render a mono WAV file. It leaves both the exported WAV bytes and `.imcsim` schematic files completely unchanged.

## Enabling the Report

1. Run a transient simulation and open the **Output** window on the **Transient** tab.
2. Click **Export...** → **Save WAV...**.
3. Check **Save render report (.json)** (off by default).
4. Choose a destination WAV path and confirm.

When saving succeeds, imcsim writes `<wav_stem>.render-report.json` alongside `<wav_stem>.wav` in the same folder. If writing the WAV file fails, no sidecar report is created.

- **No private paths:** Directory prefixes and Windows drive letters are stripped from circuit and IR labels (`SanitizeReportLabelPath`), so absolute user paths are never written to the report.
- **No WAV modification:** No custom RIFF chunks are added; the WAV file is bit-for-bit identical whether the report is enabled or not.
- **No `.imcsim` format change:** PWL WAV import provenance (`WavPeakScale`, `WavSampleRateHz`) is held strictly in memory for the current session and is omitted when saving schematics.

## Comparing Two Renders

When comparing two audio exports (for example, **fixed full-scale** vs **peak-normalized**, or **dry** vs **cabinet IR**):

1. Check `circuit.name`, `trace.label`, `simulation.backend`, `simulation.transient_settings`, and `simulation.export_from_time_seconds` / `export_to_time_seconds` to confirm both renders come from the same simulation run and span.
2. Compare `electrical_levels.raw_pre_ir_peak` and `electrical_levels.raw_pre_ir_rms`. These are measured on the uniform resampled trace *before* DC removal and IR convolution, so they remain identical across scaling modes and across dry vs IR exports of the same trace.
3. Compare `electrical_levels.pre_ir_ac_peak`, `electrical_levels.pre_ir_ac_rms`, and `electrical_levels.dc_offset_removed` to verify whether DC removal matched between runs.
4. Inspect `export_settings.scaling_mode`, `export_settings.target_headroom_db`, `export_settings.full_scale_voltage`, `electrical_levels.scale_factor`, and `electrical_levels.clipped_samples` to separate intentional gain/normalization differences from actual circuit behavior.
5. Check `export_settings.ir` (`applied`, `name`, `is_built_in`, `native_sample_rate_hz`, `tap_count`) to see whether cabinet convolution was applied and with which impulse response.
6. Inspect `unavailable_provenance` before trusting a missing field—unknown provenance is always reported explicitly as `null` and listed by key rather than fabricated.

## Report Sections

| Section | Key Fields | Meaning |
| :--- | :--- | :--- |
| `schema_version` | Integer (`1`) | Format version of the sidecar JSON document. |
| `circuit` | `name` | Sanitized circuit filename/basename only, or `null` when unsaved. |
| `trace` | `label`, `unit`, `node_index` | Exported trace label, electrical unit (`V`, `A`, etc.), and schematic node index for voltage traces. |
| `simulation` | `backend`, `transient_settings`, `export_from_time_seconds`, `export_to_time_seconds`, `source_sample_count`, `source_effective_rate_hz` | Simulation engine, solver stop time / max step / seed, export time span, and raw transient knot count and mean effective rate in that span. |
| `pwl_sources` | `source_name`, `point_count`, `duration_seconds`, `measured_peak`, `measured_rms`, `import_peak_scale`, `import_sample_rate_hz` | Summary of each PWL source in the schematic. `import_peak_scale` and `import_sample_rate_hz` are populated only for sources imported from WAV in the current session. |
| `export_settings` | `output_sample_rate_hz`, `bit_depth`, `interpolation`, `remove_dc_offset`, `anti_alias_filter`, `scaling_mode`, `target_headroom_db`, `full_scale_voltage`, `ir` | Exact audio export configuration and impulse-response metadata (`applied`, `name`, `is_built_in`, `native_sample_rate_hz`, `tap_count`). |
| `electrical_levels` | `raw_pre_ir_peak`, `raw_pre_ir_rms`, `pre_ir_ac_peak`, `pre_ir_ac_rms`, `dc_offset_removed`, `scale_factor`, `output_sample_count`, `clipped_samples` | Electrical levels measured before DC removal (`raw_pre_ir_*`), after optional DC removal and before IR convolution (`pre_ir_ac_*`), the gain applied to reach audio range, output sample count, and clipped sample count under fixed scaling. |
| `unavailable_provenance` | String array | Explicit list of unavailable provenance keys (such as `"circuit_identity"`, `"backend"`, `"transient_settings"`, `"source_effective_rate"`, `"pwl_import_scaling"`, or `"ir_identity"`). |

## Anti-Alias Filter Option

The `export_settings.anti_alias_filter` boolean records whether the opt-in decimation filter was enabled during resampling:

- **`false` (default):** Legacy direct uniform resampling, kept bit-for-bit identical to prior exports.
- **`true`:** Oversamples `8x` in bounded chunks (`4096` output samples per chunk, constant `260 KiB` scratch memory including filter taps), applies a symmetric 257-tap 4-term Blackman-Harris windowed-sinc low-pass FIR (`fc = 0.374 * fs_out`, `~16.5 kHz` at `44.1 kHz` and `~18.0 kHz` at `48 kHz`), and decimates with zero group-delay shift.

Measured on a converged `1.25 us` antiparallel `1N4148` clipper (`3.5 kHz`, `2.5 V` peak, `44.1 kHz` output) with the bundled CC0 4x12 British cabinet IR, enabling `anti_alias_filter` suppresses `H11` (`5.6 kHz` fold) from `-41.0 dBc` to `-171.5 dBc` and `H13` (`1.4 kHz` fold) from `-43.4 dBc` to `-178.5 dBc` (and rejects a jittered `7 kHz + 35 kHz` probe's `9.1 kHz` fold to `-139.6 dBc` with `< 0.02 dB` passband error). In a Debug build at `44.1 kHz`, filtering takes `~51 ms` for a `1 s` clip and `~257 ms` for a `5 s` clip with constant `260 KiB` scratch memory.

## What Cannot Be Inferred from a WAV File Alone

Standard RIFF/WAVE files only store normalized audio samples, sample rate, channel count, and bit depth. From a `.wav` file alone you **cannot** recover:

- **Original electrical voltage/current scale:** Samples are normalized to `[-1, 1]`, so the circuit peak voltage, RMS voltage, and `full_scale_voltage` / `scale_factor` are lost.
- **Pre-IR peak and RMS levels:** Once cabinet IR convolution and scaling run, the dry electrical levels before the IR cannot be reconstructed reliably from the wet output.
- **DC offset removed:** Subtracting the mean before convolution/scaling permanently discards the original DC operating point.
- **PWL input import scaling:** A WAV exported from the output does not record the `Peak` amplitude or native sample rate used when importing a stimulus WAV into a PWL source.
- **Simulation backend and solver step settings:** Neither the engine (`nodalys` / `ngspice`), maximum transient step, random seed, nor raw non-uniform knot rate are encoded in WAV headers.
- **IR identity and bypass state:** You cannot tell from the WAV header whether a cabinet IR was applied, which IR was used, whether it was built-in, or its native sample rate and tap count.
- **Clipping before normalization or fixed-scale clamping:** A flat top at `±1.0` does not reveal how far past full scale the circuit signal actually went or how many samples were clamped during fixed full-scale export.
