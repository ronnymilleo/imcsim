# OTA Nonidealities Feasibility Study

[OTA Model](ota.md) | [Documentation Hub](../README.md)

This study assesses input offset voltage, broadband noise, temperature drift, and part-to-part parameter variation for the six-terminal `OTA` compact model (`nodalys/src/devices/audio/ota_device.h` / `.cpp`) against the Intersil/Renesas `CA3080` (`FN475`) and TI `LM13700` (`SNOSBW2`) datasheets and the existing **imcsim** simulator infrastructure.

All numerical results come from the purely synthetic 9 V single-supply `CA3080` compressor fixture in `tests/ota_nonidealities_study_tests.cpp` (`[ota][nonidealities]`). No hardware recordings or speculative preset changes are included.

## Current Simulator Coverage

| Capability | Current Status | Source |
| :--- | :--- | :--- |
| Input offset voltage / bias current | Not modeled in `OtaDevice`; `IN+` and `IN-` see only symmetric `InputResistance` | `nodalys/src/devices/audio/ota_device.cpp` |
| AC small-signal noise (`RunNoise`) | `OtaDevice` inherits default `OutputNoiseVariance() == 0.0`; resistors, BJTs, diodes, and op-amp macromodels contribute | `nodalys/src/devices/device.h`, `nodalys/src/analyses/noise/noise_analysis.cpp` |
| Transient stochastic noise (`TRNOISE`) | Available only on independent sources (stepped white, 1024-tap 1/f flicker, telegraph); `OtaDevice` ignores `TimeContext` | `nodalys/src/devices/sources/transient_noise.cpp` |
| Temperature drift | `OtaDevice` does not override `SetTemperature()`; BJTs, diodes, and resistors follow SPICE temperature laws via `ApplyRunTemperature()` | `nodalys/src/devices/thermal.h`, `app-core/backends/nodalys/nodalys_configs.cpp` |
| Monte Carlo spread | Varies only `Component::GetValue()` for `RESISTOR`, `CAPACITOR`, `INDUCTOR`, and DC `VOLTAGE_SOURCE`; skips `OtaParameters` and semiconductor model parameters | `app-core/simulation/monte_carlo.cpp`, `app-core/circuit/components/component.cpp` |

> **Temperature note:** `ApplyRunTemperature()` calls `compiled.SetTemperature(temperature_celsius.value_or(27.0), nominal_celsius)`. Sweeping simulation temperature requires passing `Core::ParameterValue{.Part = "", .Value = temp_c}` (leaving `NominalTemperatureCelsius` at `27.0` C), not mutating `NominalTemperatureCelsius` alone.

## 1. Input Offset Voltage and Trim Authority (`RV3`)

Both `CA3080` (`FN475`) and `LM13700` (`SNOSBW2`) specify typical input offset voltage around `±0.4 mV` and maximum around `±5.0 mV` at nominal dual-supply conditions (`±15 V`). The study injects a series DC source `Vos` directly at `U1.IN+` (leaving the external `RV3`/`R6`/`R7`/`C4` node `OTA_P` intact) and sweeps `RV3` across `{0.0, 0.5, 1.0}`:

| `RV3` | `Vos` (mV) | `V_d` (mV) | `I_ABC` (uA) | `OTA_OUT` (V) | `Q2 Vc` (V) | `Q2 Ve` (V) | `Q2 Vbe` (V) | `Q2 Ic` (uA) |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `0.00` | `-5.000` | `-13.813` | `27.605` | `1.2795` | `8.1485` | `0.6829` | `0.5966` | `68.107` |
| `0.00` | `0.000` | `-8.911` | `27.604` | `1.6741` | `7.7666` | `1.0656` | `0.6085` | `106.287` |
| `0.00` | `+5.000` | `-4.009` | `27.604` | `2.0814` | `7.3686` | `1.4643` | `0.6172` | `146.069` |
| `0.50` | `-5.000` | `-4.902` | `27.604` | `2.0065` | `7.4420` | `1.3908` | `0.6157` | `138.738` |
| `0.50` | `-0.400` | `-0.392` | `27.604` | `2.3860` | `7.0697` | `1.7638` | `0.6223` | `175.951` |
| `0.50` | `0.000` | `0.000` | `27.604` | `2.4191` | `7.0372` | `1.7964` | `0.6228` | `179.203` |
| `0.50` | `+0.400` | `+0.392` | `27.604` | `2.4522` | `7.0046` | `1.8290` | `0.6233` | `182.456` |
| `0.50` | `+5.000` | `+4.902` | `27.603` | `2.8316` | `6.6312` | `2.2031` | `0.6285` | `219.782` |
| `1.00` | `-5.000` | `+4.008` | `27.603` | `2.7567` | `6.7050` | `2.1292` | `0.6275` | `212.410` |
| `1.00` | `0.000` | `+8.910` | `27.603` | `3.1635` | `6.3038` | `2.5312` | `0.6324` | `252.512` |
| `1.00` | `+5.000` | `+13.812` | `27.602` | `3.5574` | `5.9149` | `2.9209` | `0.6365` | `291.391` |

- **Trim authority:** Moving `RV3` from `0.0` to `1.0` sweeps `V_d` across `17.821 mV` (`±8.91 mV` around center), which fully nulls both `±0.4 mV` typical and `±5.0 mV` worst-case offsets with roughly `3.9 mV` margin per side.
- **Untrimmed impact:** At `RV3 = 0.5`, `±0.4 mV` shifts `OTA_OUT` by `0.066 V` (`Q2 Ic` `±3.25 uA`). At `±5.0 mV`, `OTA_OUT` shifts by `0.825 V` and `Q2 Ic` swings from `138.738 uA` to `219.782 uA`.
- **Recommendation:** Keep `Vos = 0` as the deterministic default. Because the external circuit already includes `RV3`, an optional `InputOffsetVoltage` parameter is useful primarily for untrimmed worst-case or Monte Carlo runs.

## 2. Noise Spectral Density (`RunNoise` vs `TRNOISE`)

### AC Small-Signal Noise Floor (`20 Hz..20 kHz`)

`Core::RunNoise` (`NodalysBackend::RunNoise`) converges cleanly on the 9 V `CA3080` fixture (`0.093 s` total including the auxiliary `PHASE_E` sweep and AC transfer probe). `U1` (`OtaDevice`) contributes `0.0 uV rms`.

- **`FX_OUT` total noise (`Vin1 -> FX_OUT`):** `67.253 uV rms` (`209.588 uV rms` input-referred).
- **Top contributors:** `U2B` (`66.681 uV rms`, `98.31%`), `U2A` (`8.532 uV rms`, `1.61%`), `RV2` (`1.221 uV rms`, `0.03%`), `RV3` (`0.948 uV rms`, `0.02%`), `R1` (`0.721 uV rms`, `0.01%`), `Q1` (`0.599 uV rms`, `0.01%`).
- **Macromodel finding:** The `OPA2134` Boyle macromodel (`U2A`, `U2B`) dominates `99.92%` of the simulated `FX_OUT` noise variance. Excluding `U2A` and `U2B`, the external passive and BJT noise floor at `FX_OUT` is only `1.940 uV rms`. Ahead of the op-amp macromodels at `PHASE_E`, total noise is `22.038 uV rms` (led by `RV3` at `15.013 uV rms`).

### Analytical OTA Input-Referred Noise Projection

Integrating the simulated small-signal transfer function from a series source `Vos` at `U1.IN+` to `FX_OUT` over `20 Hz..20 kHz` yields an effective noise-bandwidth gain of `194.28 sqrt(Hz)`. Assuming datasheet-level white input-referred noise of `10..30 nV/rtHz` at `I_ABC = 500 uA` scaled as `1 / sqrt(I_ABC)` toward the compressor's low-bias operating region (`8..28 uA`):

| `I_ABC` (uA) | Ref @ `500 uA` (nV/rtHz) | Scaled (nV/rtHz) | OTA Out (uV rms) | RSS Total (uV rms) | vs Current Floor (dB) | vs Passive+BJT Floor (dB) |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `8.00` | `10.0` | `79.06` | `15.36` | `68.98` | `+0.221` | `+18.042` |
| `8.00` | `20.0` | `158.11` | `30.72` | `73.94` | `+0.823` | `+24.011` |
| `8.00` | `30.0` | `237.17` | `46.08` | `81.52` | `+1.671` | `+27.524` |
| `27.60` | `10.0` | `42.56` | `8.27` | `67.76` | `+0.065` | `+12.827` |
| `27.60` | `20.0` | `85.12` | `16.54` | `69.26` | `+0.255` | `+18.675` |
| `27.60` | `30.0` | `127.68` | `24.81` | `71.68` | `+0.554` | `+22.164` |
| `28.00` | `10.0` | `42.26` | `8.21` | `67.75` | `+0.064` | `+12.769` |
| `28.00` | `20.0` | `84.52` | `16.42` | `69.23` | `+0.251` | `+18.614` |
| `28.00` | `30.0` | `126.77` | `24.63` | `71.62` | `+0.547` | `+22.102` |

Two consequences follow directly from these numbers:

1. **Op-amp macromodel noise masks OTA noise today:** Against the current `67.253 uV rms` floor dominated by `U2B`, OTA noise shifts total output noise by only `+0.065..+1.671 dB`. Against the real external passive/BJT floor (`1.940 uV rms`), however, OTA noise dominates by `+12.8..+27.5 dB`.
2. **AC `RunNoise` vs transient `TRNOISE`:** `ComputeNoise()` solves the adjoint network at a single fixed DC point `x_dc` and therefore reports only stationary small-signal noise. In a real compressor, `I_ABC(t)` sweeps dynamically during attack and release, modulating both gain and shot-noise density ("noise pumping" / breathing). Capturing that in audio exports requires an opt-in seeded stochastic source (`TRNOISE`) coupled to transient solving, kept **disabled by default** so deterministic audio regressions remain exact.

## 3. Temperature Drift (`0`, `27`, `50` C)

The study compares current simulator behavior (BJT, diode, and resistor thermal laws active; OTA temperature-independent) against an estimate adding:

- `k_gm(T) = k_gm * (T_nom / T)`, representing `q / (2 k_B T)` (`-0.33%/K` near `300.15 K`, or `21.10 -> 17.83 1/V` over `0..50 C`).
- `BiasPinDrop(T) = 0.65 - 2.0 mV/K * (T - 27 C)`, representing a single-`Vbe` `CA3080` bias mirror pin.

| Mode | `T` (C) | `VDD` (V) | `Q1 Vbe` (V) | `Q2 Ic` (uA) | `I_ABC` (V) | `I_ABC` (uA) | `OTA_OUT` (V) | `k_gm` (1/V) | `g_m` (mS) | Gain 1 kHz (dB) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `Current_sim` | `0.0` | `8.7382` | `0.6673` | `171.98` | `0.5930` | `27.082` | `2.3962` | `19.20` | `0.5200` | `-5.203` |
| `Current_sim` | `27.0` | `8.8292` | `0.6173` | `179.20` | `0.5936` | `27.604` | `2.4191` | `19.20` | `0.5300` | `-5.051` |
| `Current_sim` | `50.0` | `8.9057` | `0.5743` | `185.37` | `0.5940` | `28.046` | `2.4384` | `19.20` | `0.5385` | `-4.925` |
| `BJT+OTA_est` | `0.0` | `8.7382` | `0.6673` | `171.98` | `0.6469` | `26.888` | `2.3962` | `21.10` | `0.5673` | `-4.453` |
| `BJT+OTA_est` | `27.0` | `8.8292` | `0.6173` | `179.20` | `0.5936` | `27.604` | `2.4191` | `19.20` | `0.5300` | `-5.051` |
| `BJT+OTA_est` | `50.0` | `8.9057` | `0.5743` | `185.37` | `0.5482` | `28.210` | `2.4384` | `17.83` | `0.5031` | `-5.510` |

- **Current simulator:** `VDD` rises `+167.5 mV` across `0..50 C` (Schottky `D3` drop falls), nudging `I_ABC` up `+3.6%` and `1 kHz` gain up **`+0.278 dB`**.
- **With unmodeled OTA drift:** `BiasPinDrop(T)` has minor leverage because `R17 + RV1` (`277 kOhm`) feeds `I_ABC` as a stiff current source (`+4.9%` vs `+3.6%`). In contrast, `k_gm(T) = 1/T` **reverses the net sign**, pulling `g_m` down `-11.3%` and `1 kHz` gain down **`-1.057 dB`** — a **`1.335 dB`** error across `0..50 C` relative to the current model.

## 4. Part-to-Part Parameter Spread

Sweeping `Core::OtaParameters` on `CA3080` via `SetCustomParameters` compares DC bias, quiescent `1 kHz` small-signal gain, and a `10 ms` transient window (`0.15 V pk`, `440 Hz`; only partially compressed because `C8` is `10 uF`):

| Corner | `I_ABC` (uA) | `OTA_OUT` (V) | `Q2 Ic` (uA) | Quiescent Gain 1 kHz (dB) | `Wet` RMS (V) | `FX_OUT` RMS (V) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Nominal` | `27.604` | `2.4191` | `179.20` | `-5.051` | `0.7520` | `0.0497` |
| `k_gm -15%` | `27.604` | `2.4191` | `179.20` | `-6.443` | `0.6514` | `0.0433` |
| `k_gm +15%` | `27.604` | `2.4191` | `179.20` | `-3.843` | `0.8515` | `0.0559` |
| `Vbias -0.1V` | `27.962` | `2.4191` | `179.20` | `-4.940` | `0.7629` | `0.0504` |
| `Vbias +0.1V` | `27.246` | `2.4191` | `179.20` | `-5.164` | `0.7411` | `0.0490` |
| `Rout 25M` | `27.604` | `2.4255` | `179.83` | `-5.064` | `0.7500` | `0.0495` |
| `Rout 100M` | `27.604` | `2.4160` | `178.89` | `-5.045` | `0.7525` | `0.0497` |

- **`TransconductancePerAmp` (`k_gm ±15%`) dominates:** `2.600 dB` quiescent gain spread and `2.218 dB` transient output spread.
- **`BiasPinDrop` (`±0.1 V`):** `±1.3%` `I_ABC` spread and `0.224 dB` quiescent gain spread (buffered by `R17 + RV1`).
- **`OutputResistance` (`25..100 MOhm`):** `9.5 mV` DC output shift and `0.019 dB` gain spread (swamped by `R8 = 150 kOhm`).

## Missing / Unspecified Datasheet Data

- **Low-bias curves (`I_ABC < 10 uA`):** Neither `CA3080` (`FN475`) nor `LM13700` (`SNOSBW2`) publishes full noise spectral density or input offset curves below `10 uA`, where deep compression operates in pedals.
- **`9 V` single-supply thermal drift:** Datasheet tables characterize `±15 V` dual-supply operation; `9 V` single-supply `BiasPinDrop(T)`, input bias current drift, and headroom drift are not directly tabulated.
- **Flicker (`1/f`) noise corner vs `I_ABC`:** Datasheets quote spot/wideband noise figures at higher bias currents without characterizing the `1/f` corner scaling down to `8..28 uA`.
- **Statistical `k_gm` distribution:** Datasheets give typical and min/max transconductance limits, not Gaussian variance or correlation between `k_gm` and `BiasPinDrop` across wafers.

## Ranked Follow-Up Proposals

Ranked by measurable impact versus implementation cost, keeping all deterministic defaults unchanged:

1. **Override `OtaDevice::SetTemperature()` for `k_gm(T) = k_gm * T_nom / T` (and optional `BiasPinDrop` diode slope):** Low implementation cost (~15 lines in `ota_device.cpp`), eliminates the `1.335 dB` sign-reversed thermal error across `0..50 C`, and is an exact no-op at nominal `27 C`.
2. **Audit/quiet op-amp Boyle macromodel noise before adding OTA noise to `RunNoise`:** Medium cost. Until `U2B` (`66.681 uV rms`, `98.31%` share) is brought closer to real `OPA2134` datasheet noise, any OTA noise term added to `OtaDevice::OutputNoiseVariance()` will be masked down to `0.06..1.67 dB` in full-pedal `RunNoise` plots.
3. **Add `OtaDevice::OutputNoiseVariance()` using physical shot-noise scaling (`1 / sqrt(I_ABC)`), opt-in via noise parameters:** Low-to-medium cost once op-amp macromodel noise is accurate; clearly exposes the `+12.8..+27.5 dB` dominance over the external passive/BJT floor during AC noise analysis.
4. **Extend Monte Carlo (`app-core/simulation/monte_carlo.cpp`) to `OtaParameters` (`TransconductancePerAmp`, `BiasPinDrop`) and optional `InputOffsetVoltage`:** Medium cost; unlocks realistic untrimmed offset and gain-spread sweeps beyond passive components.
5. **Opt-in seeded transient noise (`TRNOISE` coupling) on `OtaDevice` for gain-modulated noise pumping:** High cost; defer until AC noise calibration and low-bias (`< 10 uA`) datasheet/bench data exist. Keep off by default to preserve deterministic transient renders.
