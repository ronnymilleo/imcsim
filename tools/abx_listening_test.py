"""Build a self-contained local ABX blind listening test HTML page from WAV pairs.

Uses only the Python standard library. Performs ITU-R BS.1770-4 K-weighted loudness
measurement and matching, optional sidecar `.render-report.json` IR checks, exact
binomial ABX scoring strictly separated from preference votes, and generates a dark
single-file HTML player with synchronized Web Audio API A/B/X switching.
"""

from __future__ import annotations

import argparse
import base64
from dataclasses import dataclass
from fractions import Fraction
import json
import math
from pathlib import Path
import random
import re
import struct
import sys
from typing import Any, Iterable, Sequence

# =============================================================================
# Constants
# =============================================================================

PCM16_FORMAT_TAG = 1
IEEE_FLOAT_FORMAT_TAG = 3
PCM16_FULL_SCALE = 32768.0
PCM16_MAX_INT = 32767
PCM16_MIN_INT = -32768

DEFAULT_TARGET_LUFS = -18.0
DEFAULT_MAX_PEAK_DBFS = -1.0
DEFAULT_TRIALS_PER_PAIR = 10

LOUDNESS_OFFSET_DB = -0.691
ABSOLUTE_GATE_LUFS = -70.0
RELATIVE_GATE_OFFSET_LU = -10.0
BLOCK_DURATION_SECONDS = 0.4
HOP_DURATION_SECONDS = 0.1

# ITU-R BS.1770-4 K-weighting analog prototype parameters for bilinear transform.
HIGH_SHELF_FREQ_HZ = 1681.974450955533
HIGH_SHELF_GAIN_DB = 3.999843853973347
HIGH_SHELF_Q = 0.7071752369554196
HIGH_SHELF_VB_EXPONENT = 0.4996667741545416

RLB_FREQ_HZ = 38.13547087602444
RLB_Q = 0.5003270373238773

VALID_SIDES = ("A", "B")
VALID_PREFERENCES = ("prefer_a", "prefer_b", "tie")
CONTROL_CHAR_RE = re.compile(r"[\x00-\x1f\x7f]")
WINDOWS_DRIVE_RE = re.compile(r"^[A-Za-z]:")


# =============================================================================
# Data Models
# =============================================================================


@dataclass(frozen=True)
class WavAudio:
    """Uncompressed mono or stereo floating-point audio samples normalized to [-1, 1]."""

    sample_rate: int
    channels: tuple[list[float], ...]

    @property
    def num_channels(self) -> int:
        return len(self.channels)

    @property
    def num_frames(self) -> int:
        return len(self.channels[0]) if self.channels else 0

    @property
    def duration_seconds(self) -> float:
        return self.num_frames / self.sample_rate if self.sample_rate > 0 else 0.0


@dataclass(frozen=True)
class BiquadCoeffs:
    """Second-order IIR filter coefficients in Direct Form II transposed convention."""

    b0: float
    b1: float
    b2: float
    a1: float
    a2: float


@dataclass(frozen=True)
class LoudnessMeasurement:
    """Result of ITU-R BS.1770-4 K-weighted loudness and sample-peak measurement."""

    integrated_lufs: float
    sample_peak_linear: float
    sample_peak_dbfs: float
    is_short_clip_fallback: bool


@dataclass(frozen=True)
class MatchedPairAudio:
    """Loudness-matched audio pair together with explicit gain and headroom metadata."""

    audio_a: WavAudio
    audio_b: WavAudio
    lufs_before_a: float
    lufs_before_b: float
    lufs_after_a: float
    lufs_after_b: float
    gain_db_a: float
    gain_db_b: float
    target_lufs: float
    effective_target_lufs: float
    max_peak_dbfs: float
    peak_after_dbfs_a: float
    peak_after_dbfs_b: float
    headroom_trim_db: float
    is_headroom_capped: bool
    is_short_clip_a: bool
    is_short_clip_b: bool


@dataclass(frozen=True)
class IrMetadata:
    """Cabinet impulse-response metadata extracted from a sidecar render report."""

    applied: bool
    name: str | None
    is_built_in: bool | None


@dataclass(frozen=True)
class IrCheckResult:
    """Outcome of comparing optional sidecar `.render-report.json` IR fields for a pair."""

    status: str
    detail: str
    ir_a: IrMetadata | None
    ir_b: IrMetadata | None


@dataclass(frozen=True)
class AbxPairInput:
    """Input definition of a single A/B listening comparison pair."""

    label: str
    performance: str
    path_a: Path
    path_b: Path
    pair_id: str = ""


@dataclass(frozen=True)
class AbxTrial:
    """A scheduled blind ABX trial containing the hidden X identity."""

    trial_index: int
    pair_id: str
    label: str
    performance: str
    x_identity: str

    def to_public_prompt(self) -> dict[str, Any]:
        """Return the public trial prompt without revealing X's identity."""
        return {
            "trial_index": self.trial_index,
            "pair_id": self.pair_id,
            "label": self.label,
            "performance": self.performance,
        }


@dataclass(frozen=True)
class AbxResponse:
    """One committed listener response for a trial, with optional separate preference vote."""

    pair_id: str
    performance: str
    x_identity: str
    guess: str
    preference: str | None = None


# =============================================================================
# Label Sanitization
# =============================================================================


def sanitize_display_label(text: str) -> str:
    """Strip directory prefixes, Windows drive letters, and control characters for safe display."""
    cleaned = CONTROL_CHAR_RE.sub("", text).strip()
    if not cleaned:
        return "untitled"
    parts = re.split(r"[\\/]+", cleaned)
    basename = next((part for part in reversed(parts) if part), "untitled")
    return WINDOWS_DRIVE_RE.sub("", basename) or "untitled"


def sanitize_group_label(text: str) -> str:
    """Remove control characters and collapse whitespace while preserving readable multi-word labels."""
    cleaned = CONTROL_CHAR_RE.sub("", text).strip()
    cleaned = re.sub(r"\s+", " ", cleaned)
    if not cleaned:
        return "Untitled"
    return cleaned


def _make_pair_id(index: int, label: str, performance: str) -> str:
    slug = re.sub(r"[^a-z0-9]+", "-", f"{performance}-{label}".lower()).strip("-")
    if not slug:
        slug = "pair"
    return f"pair-{index + 1}-{slug[:48]}"


# =============================================================================
# WAV I/O
# =============================================================================


def _extract_riff_chunks(data: bytes) -> tuple[bytes, bytes]:
    """Validate the RIFF/WAVE container and return its 'fmt ' and 'data' chunk payloads."""
    if len(data) < 12 or data[0:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("Invalid WAV header: expected RIFF/WAVE container.")

    riff_size = struct.unpack_from("<I", data, 4)[0]
    if riff_size + 8 > len(data):
        raise ValueError("Truncated WAV file: RIFF chunk size exceeds file length.")

    offset = 12
    riff_end = min(len(data), riff_size + 8)
    fmt_chunk: bytes | None = None
    audio_chunk: bytes | None = None

    while offset < riff_end:
        if offset + 8 > riff_end:
            raise ValueError("Truncated WAV chunk header.")
        chunk_id = data[offset : offset + 4]
        chunk_size = struct.unpack_from("<I", data, offset + 4)[0]
        payload_start = offset + 8
        payload_end = payload_start + chunk_size
        if payload_end > riff_end:
            raise ValueError(f"Truncated WAV chunk {chunk_id!r}: size {chunk_size} exceeds bounds.")
        if chunk_id == b"fmt ":
            fmt_chunk = data[payload_start:payload_end]
        elif chunk_id == b"data":
            audio_chunk = data[payload_start:payload_end]
        # RIFF chunks are padded to an even byte boundary when chunk_size is odd.
        offset = payload_end + (chunk_size & 1)

    if fmt_chunk is None or len(fmt_chunk) < 16:
        raise ValueError("WAV file is missing a valid 'fmt ' chunk.")
    if audio_chunk is None:
        raise ValueError("WAV file is missing a 'data' chunk.")
    return fmt_chunk, audio_chunk


def _parse_wav_format(fmt_chunk: bytes) -> tuple[int, int, int, bool]:
    """Validate a RIFF 'fmt ' chunk and return (num_channels, sample_rate, block_align, is_pcm16)."""
    format_tag, num_channels, sample_rate, _byte_rate, block_align, bits_per_sample = struct.unpack_from(
        "<HHIIHH", fmt_chunk, 0
    )
    if num_channels not in (1, 2):
        raise ValueError(f"Unsupported channel count {num_channels}: only mono and stereo are supported.")
    if sample_rate <= 0:
        raise ValueError(f"Invalid WAV sample rate: {sample_rate}.")

    is_pcm16 = format_tag == PCM16_FORMAT_TAG and bits_per_sample == 16
    is_float32 = format_tag == IEEE_FLOAT_FORMAT_TAG and bits_per_sample == 32
    if not (is_pcm16 or is_float32):
        raise ValueError(
            f"Unsupported WAV format (tag={format_tag}, bits={bits_per_sample}): "
            "only uncompressed PCM16 and IEEE float32 are supported."
        )

    expected_block_align = num_channels * (bits_per_sample // 8)
    if block_align != expected_block_align:
        raise ValueError(f"Invalid WAV block alignment {block_align}: expected {expected_block_align}.")
    return num_channels, sample_rate, block_align, is_pcm16


def _decode_wav_samples(
    audio_chunk: bytes, num_channels: int, block_align: int, is_pcm16: bool
) -> tuple[list[float], ...]:
    """Decode interleaved PCM16 or finite IEEE float32 sample bytes into per-channel float lists."""
    if len(audio_chunk) % block_align != 0:
        raise ValueError("Truncated WAV audio data: byte length is not a multiple of block alignment.")

    num_frames = len(audio_chunk) // block_align
    if num_frames == 0:
        raise ValueError("WAV file contains no audio frames.")

    total_samples = num_frames * num_channels
    if is_pcm16:
        raw_samples = struct.unpack(f"<{total_samples}h", audio_chunk)
        scaled = [sample / PCM16_FULL_SCALE for sample in raw_samples]
    else:
        scaled = list(struct.unpack(f"<{total_samples}f", audio_chunk))
        for sample in scaled:
            if not math.isfinite(sample):
                raise ValueError("WAV file contains non-finite IEEE float32 samples.")

    return tuple(scaled[ch::num_channels] for ch in range(num_channels))


def parse_wav_bytes(data: bytes) -> WavAudio:
    """Decode uncompressed mono or stereo PCM16 or IEEE float32 RIFF/WAVE bytes."""
    fmt_chunk, audio_chunk = _extract_riff_chunks(data)
    num_channels, sample_rate, block_align, is_pcm16 = _parse_wav_format(fmt_chunk)
    channels = _decode_wav_samples(audio_chunk, num_channels, block_align, is_pcm16)
    return WavAudio(sample_rate=sample_rate, channels=channels)


def read_wav_file(path: Path) -> WavAudio:
    """Read an uncompressed mono or stereo PCM16 or IEEE float32 WAV file from disk."""
    return parse_wav_bytes(Path(path).read_bytes())


def encode_pcm16_wav_bytes(audio: WavAudio) -> bytes:
    """Encode mono or stereo floating-point audio as uncompressed PCM16 RIFF/WAVE bytes."""
    if audio.num_channels not in (1, 2):
        raise ValueError(f"Unsupported channel count {audio.num_channels}: expected 1 or 2.")
    if audio.sample_rate <= 0:
        raise ValueError(f"Invalid sample rate: {audio.sample_rate}.")

    num_frames = audio.num_frames
    for channel in audio.channels:
        if len(channel) != num_frames:
            raise ValueError("All audio channels must have the same frame count.")

    num_channels = audio.num_channels
    bytes_per_sample = 2
    block_align = num_channels * bytes_per_sample
    byte_rate = audio.sample_rate * block_align
    data_size = num_frames * block_align

    interleaved: list[int] = [0] * (num_frames * num_channels)
    for ch_index, channel in enumerate(audio.channels):
        for frame_index, sample in enumerate(channel):
            if not math.isfinite(sample):
                raise ValueError("Cannot encode non-finite audio sample to PCM16.")
            clamped = max(-1.0, min(1.0, sample))
            quantized = round(clamped * PCM16_MAX_INT)
            interleaved[frame_index * num_channels + ch_index] = max(PCM16_MIN_INT, min(PCM16_MAX_INT, quantized))

    pcm_bytes = struct.pack(f"<{len(interleaved)}h", *interleaved)
    riff_size = 36 + data_size
    header = struct.pack(
        "<4sI4s4sIHHIIHH4sI",
        b"RIFF",
        riff_size,
        b"WAVE",
        b"fmt ",
        16,
        PCM16_FORMAT_TAG,
        num_channels,
        audio.sample_rate,
        byte_rate,
        block_align,
        16,
        b"data",
        data_size,
    )
    return header + pcm_bytes


# =============================================================================
# ITU-R BS.1770-4 Loudness Measurement & Matching
# =============================================================================


def compute_k_weighting_filters(sample_rate: int) -> tuple[BiquadCoeffs, BiquadCoeffs]:
    """Compute exact sample-rate-dependent ITU-R BS.1770-4 K-weighting biquad coefficients."""
    if sample_rate <= 0:
        raise ValueError(f"Sample rate must be positive, got {sample_rate}.")

    # Stage 1: acoustic head high-shelf pre-filter via bilinear transform.
    k_hs = math.tan(math.pi * HIGH_SHELF_FREQ_HZ / sample_rate)
    v_h = 10.0 ** (HIGH_SHELF_GAIN_DB / 20.0)
    v_b = v_h**HIGH_SHELF_VB_EXPONENT
    k_hs_sq = k_hs * k_hs
    a0_hs = 1.0 + k_hs / HIGH_SHELF_Q + k_hs_sq
    high_shelf = BiquadCoeffs(
        b0=(v_h + v_b * k_hs / HIGH_SHELF_Q + k_hs_sq) / a0_hs,
        b1=2.0 * (k_hs_sq - v_h) / a0_hs,
        b2=(v_h - v_b * k_hs / HIGH_SHELF_Q + k_hs_sq) / a0_hs,
        a1=2.0 * (k_hs_sq - 1.0) / a0_hs,
        a2=(1.0 - k_hs / HIGH_SHELF_Q + k_hs_sq) / a0_hs,
    )

    # Stage 2: Revised Low-frequency B-weighting (RLB) high-pass filter.
    # The unnormalized numerator (1, -2, 1) matches the reference BS.1770-4 specification.
    k_rlb = math.tan(math.pi * RLB_FREQ_HZ / sample_rate)
    k_rlb_sq = k_rlb * k_rlb
    a0_rlb = 1.0 + k_rlb / RLB_Q + k_rlb_sq
    rlb_highpass = BiquadCoeffs(
        b0=1.0,
        b1=-2.0,
        b2=1.0,
        a1=2.0 * (k_rlb_sq - 1.0) / a0_rlb,
        a2=(1.0 - k_rlb / RLB_Q + k_rlb_sq) / a0_rlb,
    )
    return high_shelf, rlb_highpass


def _apply_biquad(samples: Sequence[float], coeffs: BiquadCoeffs) -> list[float]:
    b0 = coeffs.b0
    b1 = coeffs.b1
    b2 = coeffs.b2
    a1 = coeffs.a1
    a2 = coeffs.a2
    z1 = 0.0
    z2 = 0.0
    output = [0.0] * len(samples)
    for index, x in enumerate(samples):
        y = b0 * x + z1
        z1 = b1 * x - a1 * y + z2
        z2 = b2 * x - a2 * y
        output[index] = y
    return output


def _linear_to_db(linear: float) -> float:
    return 20.0 * math.log10(linear) if linear > 0.0 else -math.inf


def _energy_to_lufs(weighted_energy: float) -> float:
    return LOUDNESS_OFFSET_DB + 10.0 * math.log10(weighted_energy) if weighted_energy > 0.0 else -math.inf


def _compute_sample_peak(audio: WavAudio) -> float:
    peak = 0.0
    for channel in audio.channels:
        for sample in channel:
            abs_val = abs(sample)
            if abs_val > peak:
                peak = abs_val
    return peak


def _compute_block_mean_squares(filtered_channels: Sequence[Sequence[float]], block_len: int, hop_len: int) -> list[list[float]]:
    num_frames = len(filtered_channels[0])
    num_channels = len(filtered_channels)
    block_energies: list[list[float]] = []

    if block_len == 4 * hop_len:
        num_hops = num_frames // hop_len
        hop_sums = [[0.0] * num_hops for _ in range(num_channels)]
        for ch_index, channel in enumerate(filtered_channels):
            for hop_index in range(num_hops):
                start = hop_index * hop_len
                total = 0.0
                for sample in channel[start : start + hop_len]:
                    total += sample * sample
                hop_sums[ch_index][hop_index] = total
        inv_block = 1.0 / block_len
        for first_hop in range(num_hops - 3):
            energies = [
                (
                    hop_sums[ch][first_hop]
                    + hop_sums[ch][first_hop + 1]
                    + hop_sums[ch][first_hop + 2]
                    + hop_sums[ch][first_hop + 3]
                )
                * inv_block
                for ch in range(num_channels)
            ]
            block_energies.append(energies)
        return block_energies

    inv_block = 1.0 / block_len
    start = 0
    while start + block_len <= num_frames:
        energies = []
        for channel in filtered_channels:
            total = 0.0
            for sample in channel[start : start + block_len]:
                total += sample * sample
            energies.append(total * inv_block)
        block_energies.append(energies)
        start += hop_len
    return block_energies


def measure_loudness(audio: WavAudio) -> LoudnessMeasurement:
    """Measure integrated ITU-R BS.1770-4 LUFS and sample peak for mono or stereo audio."""
    if audio.num_channels not in (1, 2):
        raise ValueError(f"Unsupported channel count {audio.num_channels}: expected 1 or 2.")
    if audio.num_frames == 0:
        raise ValueError("Cannot measure loudness of empty audio.")

    peak_linear = _compute_sample_peak(audio)
    peak_dbfs = _linear_to_db(peak_linear)

    high_shelf, rlb_highpass = compute_k_weighting_filters(audio.sample_rate)
    filtered_channels = [_apply_biquad(_apply_biquad(ch, high_shelf), rlb_highpass) for ch in audio.channels]

    block_len = max(1, round(BLOCK_DURATION_SECONDS * audio.sample_rate))
    hop_len = max(1, round(HOP_DURATION_SECONDS * audio.sample_rate))

    # Mono and stereo channels both carry unit weighting (1.0) in ITU-R BS.1770-4.
    if audio.num_frames < block_len:
        mean_square_sum = 0.0
        for channel in filtered_channels:
            mean_square_sum += sum(sample * sample for sample in channel) / audio.num_frames
        return LoudnessMeasurement(
            integrated_lufs=_energy_to_lufs(mean_square_sum),
            sample_peak_linear=peak_linear,
            sample_peak_dbfs=peak_dbfs,
            is_short_clip_fallback=True,
        )

    block_energies = _compute_block_mean_squares(filtered_channels, block_len, hop_len)
    if not block_energies:
        mean_square_sum = 0.0
        for channel in filtered_channels:
            mean_square_sum += sum(sample * sample for sample in channel) / audio.num_frames
        return LoudnessMeasurement(
            integrated_lufs=_energy_to_lufs(mean_square_sum),
            sample_peak_linear=peak_linear,
            sample_peak_dbfs=peak_dbfs,
            is_short_clip_fallback=True,
        )

    absolute_gated: list[list[float]] = []
    for energies in block_energies:
        if _energy_to_lufs(sum(energies)) > ABSOLUTE_GATE_LUFS:
            absolute_gated.append(energies)

    if not absolute_gated:
        return LoudnessMeasurement(
            integrated_lufs=-math.inf,
            sample_peak_linear=peak_linear,
            sample_peak_dbfs=peak_dbfs,
            is_short_clip_fallback=False,
        )

    num_channels = audio.num_channels
    abs_mean_sum = sum(sum(energies[ch] for energies in absolute_gated) / len(absolute_gated) for ch in range(num_channels))
    relative_threshold = _energy_to_lufs(abs_mean_sum) + RELATIVE_GATE_OFFSET_LU

    relative_gated = [energies for energies in absolute_gated if _energy_to_lufs(sum(energies)) > relative_threshold]
    if not relative_gated:
        return LoudnessMeasurement(
            integrated_lufs=-math.inf,
            sample_peak_linear=peak_linear,
            sample_peak_dbfs=peak_dbfs,
            is_short_clip_fallback=False,
        )

    rel_mean_sum = sum(sum(energies[ch] for energies in relative_gated) / len(relative_gated) for ch in range(num_channels))
    return LoudnessMeasurement(
        integrated_lufs=_energy_to_lufs(rel_mean_sum),
        sample_peak_linear=peak_linear,
        sample_peak_dbfs=peak_dbfs,
        is_short_clip_fallback=False,
    )


def apply_gain(audio: WavAudio, gain_db: float) -> WavAudio:
    """Return a copy of audio scaled by a constant gain in decibels."""
    gain_linear = 10.0 ** (gain_db / 20.0)
    scaled_channels = tuple([sample * gain_linear for sample in ch] for ch in audio.channels)
    return WavAudio(sample_rate=audio.sample_rate, channels=scaled_channels)


def match_pair_loudness(
    audio_a: WavAudio,
    audio_b: WavAudio,
    target_lufs: float = DEFAULT_TARGET_LUFS,
    max_peak_dbfs: float = DEFAULT_MAX_PEAK_DBFS,
) -> MatchedPairAudio:
    """Loudness-match an A/B pair to target_lufs with a common peak-headroom trim if either clip would exceed max_peak_dbfs."""
    if not math.isfinite(target_lufs):
        raise ValueError(f"Target LUFS must be finite, got {target_lufs}.")
    if not math.isfinite(max_peak_dbfs) or max_peak_dbfs > 0.0:
        raise ValueError(f"Peak cap must be finite and <= 0 dBFS, got {max_peak_dbfs}.")

    meas_a = measure_loudness(audio_a)
    meas_b = measure_loudness(audio_b)
    if not math.isfinite(meas_a.integrated_lufs) or meas_a.sample_peak_linear <= 0.0:
        raise ValueError("Clip A is silent or below the absolute loudness gate and cannot be loudness-matched.")
    if not math.isfinite(meas_b.integrated_lufs) or meas_b.sample_peak_linear <= 0.0:
        raise ValueError("Clip B is silent or below the absolute loudness gate and cannot be loudness-matched.")

    raw_gain_a = target_lufs - meas_a.integrated_lufs
    raw_gain_b = target_lufs - meas_b.integrated_lufs
    headroom_a = max_peak_dbfs - meas_a.sample_peak_dbfs
    headroom_b = max_peak_dbfs - meas_b.sample_peak_dbfs

    # Apply the same trim to both clips so A and B stay loudness-matched without clipping.
    headroom_trim_db = min(0.0, headroom_a - raw_gain_a, headroom_b - raw_gain_b)
    applied_gain_a = raw_gain_a + headroom_trim_db
    applied_gain_b = raw_gain_b + headroom_trim_db
    effective_target_lufs = target_lufs + headroom_trim_db

    matched_a = apply_gain(audio_a, applied_gain_a)
    matched_b = apply_gain(audio_b, applied_gain_b)
    post_a = measure_loudness(matched_a)
    post_b = measure_loudness(matched_b)

    return MatchedPairAudio(
        audio_a=matched_a,
        audio_b=matched_b,
        lufs_before_a=meas_a.integrated_lufs,
        lufs_before_b=meas_b.integrated_lufs,
        lufs_after_a=post_a.integrated_lufs,
        lufs_after_b=post_b.integrated_lufs,
        gain_db_a=applied_gain_a,
        gain_db_b=applied_gain_b,
        target_lufs=target_lufs,
        effective_target_lufs=effective_target_lufs,
        max_peak_dbfs=max_peak_dbfs,
        peak_after_dbfs_a=post_a.sample_peak_dbfs,
        peak_after_dbfs_b=post_b.sample_peak_dbfs,
        headroom_trim_db=headroom_trim_db,
        is_headroom_capped=headroom_trim_db < 0.0,
        is_short_clip_a=meas_a.is_short_clip_fallback,
        is_short_clip_b=meas_b.is_short_clip_fallback,
    )


# =============================================================================
# Optional Sidecar Render Report IR Verification
# =============================================================================


def find_render_report_path(wav_path: Path) -> Path:
    """Return the expected `<wav_stem>.render-report.json` path alongside a WAV file."""
    wav = Path(wav_path)
    return wav.with_name(f"{wav.stem}.render-report.json")


def _parse_ir_metadata(report_path: Path) -> IrMetadata:
    try:
        payload = json.loads(report_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ValueError(f"Failed to read render report '{sanitize_display_label(report_path.name)}': {exc}") from exc

    if not isinstance(payload, dict):
        raise ValueError(f"Malformed render report '{sanitize_display_label(report_path.name)}': expected JSON object.")
    export_settings = payload.get("export_settings")
    if not isinstance(export_settings, dict):
        raise ValueError(f"Malformed render report '{sanitize_display_label(report_path.name)}': missing export_settings.")
    ir_obj = export_settings.get("ir")
    if not isinstance(ir_obj, dict):
        raise ValueError(f"Malformed render report '{sanitize_display_label(report_path.name)}': missing export_settings.ir.")

    applied = ir_obj.get("applied")
    name = ir_obj.get("name")
    is_built_in = ir_obj.get("is_built_in")
    if not isinstance(applied, bool):
        raise ValueError(f"Malformed render report '{sanitize_display_label(report_path.name)}': ir.applied must be bool.")
    if name is not None and not isinstance(name, str):
        raise ValueError(
            f"Malformed render report '{sanitize_display_label(report_path.name)}': ir.name must be string or null."
        )
    if is_built_in is not None and not isinstance(is_built_in, bool):
        raise ValueError(
            f"Malformed render report '{sanitize_display_label(report_path.name)}': ir.is_built_in must be bool or null."
        )

    sanitized_name = sanitize_display_label(name) if name is not None else None
    return IrMetadata(applied=applied, name=sanitized_name, is_built_in=is_built_in)


def verify_pair_ir_reports(
    path_a: Path,
    path_b: Path,
    label: str = "",
    allow_ir_mismatch: bool = False,
) -> IrCheckResult:
    """Compare optional `.render-report.json` sidecar IR metadata for an A/B WAV pair."""
    report_a = find_render_report_path(path_a)
    report_b = find_render_report_path(path_b)
    has_a = report_a.is_file()
    has_b = report_b.is_file()

    if not has_a or not has_b:
        if not has_a and not has_b:
            detail = "No sidecar render reports found; IR match is unverified."
        elif has_a:
            detail = "Sidecar render report missing for B; IR match is unverified."
        else:
            detail = "Sidecar render report missing for A; IR match is unverified."
        return IrCheckResult(status="unverified", detail=detail, ir_a=None, ir_b=None)

    ir_a = _parse_ir_metadata(report_a)
    ir_b = _parse_ir_metadata(report_b)
    if ir_a == ir_b:
        if ir_a.applied:
            ir_desc = ir_a.name or "unnamed"
            source_kind = "built-in" if ir_a.is_built_in is True else ("custom" if ir_a.is_built_in is False else "unknown")
            detail = f"Matched cabinet IR '{ir_desc}' ({source_kind})."
        else:
            detail = "Matched dry renders (no cabinet IR applied)."
        return IrCheckResult(status="matched", detail=detail, ir_a=ir_a, ir_b=ir_b)

    pair_note = f" for '{sanitize_group_label(label)}'" if label else ""
    mismatch_detail = (
        f"Cabinet IR mismatch{pair_note}: "
        f"A(applied={ir_a.applied}, name={ir_a.name!r}, is_built_in={ir_a.is_built_in}) != "
        f"B(applied={ir_b.applied}, name={ir_b.name!r}, is_built_in={ir_b.is_built_in})."
    )
    if not allow_ir_mismatch:
        raise ValueError(f"{mismatch_detail} Pass --allow-ir-mismatch to override.")

    return IrCheckResult(status="mismatch_allowed", detail=mismatch_detail, ir_a=ir_a, ir_b=ir_b)


# =============================================================================
# Pure ABX Trial Engine & Exact Binomial Scoring
# =============================================================================


def exact_binomial_p_value(correct: int, total: int) -> float:
    """Compute the exact one-sided upper-tail binomial p-value for p0 = 0.5 and predetermined n."""
    if isinstance(correct, bool) or not isinstance(correct, int):
        raise ValueError(f"correct must be an integer, got {correct!r}.")
    if isinstance(total, bool) or not isinstance(total, int):
        raise ValueError(f"total must be an integer, got {total!r}.")
    if total < 1:
        raise ValueError(f"total must be >= 1, got {total}.")
    if correct < 0 or correct > total:
        raise ValueError(f"correct must satisfy 0 <= correct <= total ({total}), got {correct}.")

    numerator = sum(math.comb(total, k) for k in range(correct, total + 1))
    return float(Fraction(numerator, 1 << total))


def generate_trial_schedule(
    pairs: Sequence[AbxPairInput],
    trials_per_pair: int,
    rng: random.Random | None = None,
) -> list[AbxTrial]:
    """Generate a predetermined ABX trial schedule assigning X uniformly to A or B."""
    if not pairs:
        raise ValueError("At least one comparison pair is required.")
    if isinstance(trials_per_pair, bool) or not isinstance(trials_per_pair, int) or trials_per_pair < 1:
        raise ValueError(f"trials_per_pair must be an integer >= 1, got {trials_per_pair!r}.")

    generator = rng if rng is not None else random.Random()
    schedule: list[AbxTrial] = []
    for pair_index, pair in enumerate(pairs):
        pair_id = pair.pair_id or _make_pair_id(pair_index, pair.label, pair.performance)
        label = sanitize_group_label(pair.label)
        performance = sanitize_group_label(pair.performance)
        for trial_index in range(1, trials_per_pair + 1):
            schedule.append(
                AbxTrial(
                    trial_index=trial_index,
                    pair_id=pair_id,
                    label=label,
                    performance=performance,
                    x_identity=generator.choice(VALID_SIDES),
                )
            )
    return schedule


def public_trial_prompts(schedule: Sequence[AbxTrial]) -> list[dict[str, Any]]:
    """Return trial prompts stripped of hidden X identities for blind presentation."""
    return [trial.to_public_prompt() for trial in schedule]


def _normalize_response(entry: AbxResponse | dict[str, Any]) -> AbxResponse:
    if isinstance(entry, AbxResponse):
        resp = entry
    elif isinstance(entry, dict):
        resp = AbxResponse(
            pair_id=str(entry["pair_id"]),
            performance=str(entry["performance"]),
            x_identity=str(entry["x_identity"]),
            guess=str(entry["guess"]),
            preference=entry.get("preference"),
        )
    else:
        raise ValueError(f"Unsupported response entry type: {type(entry).__name__}.")

    if resp.x_identity not in VALID_SIDES:
        raise ValueError(f"Invalid x_identity {resp.x_identity!r}: expected 'A' or 'B'.")
    if resp.guess not in VALID_SIDES:
        raise ValueError(f"Invalid guess {resp.guess!r}: expected 'A' or 'B'.")
    if resp.preference is not None and resp.preference not in VALID_PREFERENCES:
        raise ValueError(f"Invalid preference {resp.preference!r}: expected one of {VALID_PREFERENCES} or None.")
    return resp


def _finalize_abx_bucket(correct: int, total: int) -> dict[str, Any]:
    return {
        "correct": correct,
        "total": total,
        "p_value": exact_binomial_p_value(correct, total) if total >= 1 else None,
    }


def _new_pref_bucket() -> dict[str, int]:
    return {"prefer_a": 0, "prefer_b": 0, "tie": 0, "total_votes": 0}


def score_abx_results(responses: Iterable[AbxResponse | dict[str, Any]]) -> dict[str, Any]:
    """Score ABX identification accuracy and exact binomial p-values strictly separated from preference votes."""
    overall_correct = 0
    overall_total = 0
    pair_abx: dict[str, list[int]] = {}
    perf_abx: dict[str, list[int]] = {}

    overall_pref = _new_pref_bucket()
    pair_pref: dict[str, dict[str, int]] = {}
    perf_pref: dict[str, dict[str, int]] = {}

    for entry in responses:
        resp = _normalize_response(entry)
        is_hit = 1 if resp.guess == resp.x_identity else 0
        overall_correct += is_hit
        overall_total += 1

        pair_counts = pair_abx.setdefault(resp.pair_id, [0, 0])
        pair_counts[0] += is_hit
        pair_counts[1] += 1

        perf_counts = perf_abx.setdefault(resp.performance, [0, 0])
        perf_counts[0] += is_hit
        perf_counts[1] += 1

        if resp.preference is not None:
            overall_pref[resp.preference] += 1
            overall_pref["total_votes"] += 1

            p_bucket = pair_pref.setdefault(resp.pair_id, _new_pref_bucket())
            p_bucket[resp.preference] += 1
            p_bucket["total_votes"] += 1

            pf_bucket = perf_pref.setdefault(resp.performance, _new_pref_bucket())
            pf_bucket[resp.preference] += 1
            pf_bucket["total_votes"] += 1

    return {
        "abx_identification": {
            "overall": _finalize_abx_bucket(overall_correct, overall_total),
            "by_pair": {pid: _finalize_abx_bucket(vals[0], vals[1]) for pid, vals in pair_abx.items()},
            "by_performance": {perf: _finalize_abx_bucket(vals[0], vals[1]) for perf, vals in perf_abx.items()},
        },
        "preferences": {
            "overall": overall_pref,
            "by_pair": pair_pref,
            "by_performance": perf_pref,
        },
    }


# =============================================================================
# Standalone Local HTML Generator
# =============================================================================

_HTML_TEMPLATE = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ABX Blind Listening Test</title>
<style>
  :root {
    --bg: #0f1115;
    --panel: #171a21;
    --panel-elev: #1e222b;
    --border: #2a303c;
    --text: #e6e9ef;
    --muted: #929bab;
    --accent: #6ea8fe;
    --accent-dim: rgba(110, 168, 254, 0.16);
    --good: #5ad098;
    --warn: #f0b85c;
    --bad: #f07178;
    --radius: 12px;
    --mono: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
    --sans: system-ui, -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
  }
  * { box-sizing: border-box; }
  body {
    margin: 0;
    background: var(--bg);
    color: var(--text);
    font-family: var(--sans);
    line-height: 1.45;
  }
  .shell {
    max-width: 980px;
    margin: 0 auto;
    padding: 28px 20px 56px;
  }
  header {
    display: flex;
    flex-wrap: wrap;
    justify-content: space-between;
    align-items: flex-start;
    gap: 12px;
    margin-bottom: 22px;
    border-bottom: 1px solid var(--border);
    padding-bottom: 16px;
  }
  h1 {
    margin: 0 0 4px;
    font-size: 1.45rem;
    font-weight: 650;
    letter-spacing: -0.02em;
  }
  .subtitle {
    margin: 0;
    color: var(--muted);
    font-size: 0.9rem;
  }
  .badges {
    display: flex;
    flex-wrap: wrap;
    gap: 8px;
    align-items: center;
  }
  .badge {
    font-family: var(--mono);
    font-size: 0.76rem;
    padding: 4px 9px;
    border-radius: 999px;
    background: var(--panel-elev);
    border: 1px solid var(--border);
    color: var(--muted);
  }
  .badge.ok { color: var(--good); border-color: rgba(90, 208, 152, 0.35); }
  .badge.warn { color: var(--warn); border-color: rgba(240, 184, 92, 0.4); }
  .card {
    background: var(--panel);
    border: 1px solid var(--border);
    border-radius: var(--radius);
    padding: 18px 20px;
    margin-bottom: 16px;
  }
  .controls-row {
    display: grid;
    grid-template-columns: 1fr 1.4fr auto;
    gap: 14px;
    align-items: end;
  }
  @media (max-width: 720px) {
    .controls-row { grid-template-columns: 1fr; }
    .split-grid { grid-template-columns: 1fr !important; }
  }
  label.field {
    display: flex;
    flex-direction: column;
    gap: 6px;
    font-size: 0.78rem;
    color: var(--muted);
    text-transform: uppercase;
    letter-spacing: 0.05em;
  }
  select, button {
    font-family: inherit;
    font-size: 0.92rem;
    color: var(--text);
    background: var(--panel-elev);
    border: 1px solid var(--border);
    border-radius: 8px;
    padding: 9px 12px;
  }
  select:focus, button:focus-visible, input[type="range"]:focus-visible {
    outline: 2px solid var(--accent);
    outline-offset: 1px;
  }
  button {
    cursor: pointer;
    transition: background 120ms ease, border-color 120ms ease, transform 60ms ease;
  }
  button:hover:not(:disabled) {
    border-color: var(--accent);
    background: #252b37;
  }
  button:disabled {
    opacity: 0.45;
    cursor: not-allowed;
  }
  .trial-meta {
    display: flex;
    flex-wrap: wrap;
    justify-content: space-between;
    align-items: center;
    gap: 10px;
    margin-bottom: 14px;
  }
  .trial-counter {
    font-family: var(--mono);
    font-size: 0.96rem;
    font-weight: 600;
  }
  .note {
    font-size: 0.82rem;
    color: var(--muted);
  }
  .abx-buttons {
    display: grid;
    grid-template-columns: repeat(3, 1fr);
    gap: 12px;
    margin: 14px 0 16px;
  }
  .source-btn {
    padding: 18px 12px;
    font-size: 1.25rem;
    font-weight: 650;
    letter-spacing: 0.02em;
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 4px;
  }
  .source-btn span.hint {
    font-family: var(--mono);
    font-size: 0.74rem;
    font-weight: 400;
    color: var(--muted);
  }
  .source-btn.active {
    background: var(--accent-dim);
    border-color: var(--accent);
    color: #ffffff;
  }
  .transport {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 10px;
    padding: 12px 14px;
    background: var(--panel-elev);
    border: 1px solid var(--border);
    border-radius: 10px;
  }
  .transport input[type="range"].seek {
    flex: 1 1 200px;
    min-width: 140px;
  }
  .timecode {
    font-family: var(--mono);
    font-size: 0.8rem;
    color: var(--muted);
    min-width: 96px;
    text-align: center;
  }
  .volume-wrap {
    display: flex;
    align-items: center;
    gap: 6px;
    font-size: 0.78rem;
    color: var(--muted);
  }
  .volume-wrap input[type="range"] {
    width: 82px;
  }
  .toggle-btn.active {
    border-color: var(--accent);
    background: var(--accent-dim);
    color: var(--accent);
  }
  .commit-row {
    display: flex;
    flex-wrap: wrap;
    gap: 12px;
    align-items: center;
    margin-top: 16px;
  }
  .commit-btn {
    min-width: 148px;
    font-weight: 600;
  }
  .feedback {
    margin-top: 12px;
    padding: 10px 14px;
    border-radius: 8px;
    font-size: 0.9rem;
    background: var(--panel-elev);
    border: 1px solid var(--border);
  }
  .feedback.hit {
    color: var(--good);
    border-color: rgba(90, 208, 152, 0.4);
  }
  .feedback.miss {
    color: var(--bad);
    border-color: rgba(240, 113, 120, 0.4);
  }
  .split-grid {
    display: grid;
    grid-template-columns: 1.2fr 1fr;
    gap: 16px;
  }
  h2 {
    margin: 0 0 8px;
    font-size: 1rem;
    font-weight: 620;
  }
  .section-desc {
    margin: 0 0 12px;
    color: var(--muted);
    font-size: 0.82rem;
  }
  table {
    width: 100%;
    border-collapse: collapse;
    font-size: 0.84rem;
    margin-top: 8px;
  }
  th, td {
    text-align: left;
    padding: 7px 6px;
    border-bottom: 1px solid var(--border);
  }
  th {
    color: var(--muted);
    font-weight: 500;
    font-size: 0.76rem;
    text-transform: uppercase;
    letter-spacing: 0.04em;
  }
  td.mono { font-family: var(--mono); }
  .pref-buttons {
    display: flex;
    flex-wrap: wrap;
    gap: 8px;
    margin: 10px 0 8px;
  }
  .footer-bar {
    display: flex;
    flex-wrap: wrap;
    justify-content: space-between;
    align-items: center;
    gap: 10px;
    margin-top: 10px;
    color: var(--muted);
    font-size: 0.8rem;
  }
  .hidden { display: none; }
</style>
</head>
<body>
<div class="shell">
  <header>
    <div>
      <h1>ABX Blind Listening Room</h1>
      <p class="subtitle">Local loudness-matched comparison &mdash; zero external assets, offline Web Audio API switching.</p>
    </div>
    <div class="badges" id="header-badges"></div>
  </header>

  <section class="card">
    <div class="controls-row">
      <label class="field">
        Performance
        <select id="performance-select"></select>
      </label>
      <label class="field">
        Pair
        <select id="pair-select"></select>
      </label>
      <button type="button" id="export-btn">Export Results JSON</button>
    </div>
  </section>

  <section class="card" id="player-card">
    <div class="trial-meta">
      <div>
        <div class="trial-counter" id="trial-counter">Trial 1 of N</div>
        <div class="note" id="pair-meta"></div>
      </div>
      <div class="note">Complete all predetermined trials before interpreting chance p-values.</div>
    </div>

    <div class="abx-buttons">
      <button type="button" class="source-btn active" data-source="A" id="btn-source-a">
        A <span class="hint">Key: A</span>
      </button>
      <button type="button" class="source-btn" data-source="B" id="btn-source-b">
        B <span class="hint">Key: B</span>
      </button>
      <button type="button" class="source-btn" data-source="X" id="btn-source-x">
        X <span class="hint">Key: X &middot; Hidden</span>
      </button>
    </div>

    <div class="transport">
      <button type="button" id="play-pause-btn">Play</button>
      <button type="button" id="restart-btn">Restart</button>
      <button type="button" id="loop-btn" class="toggle-btn active">Loop: On</button>
      <input type="range" class="seek" id="seek-slider" min="0" max="1" step="0.001" value="0" aria-label="Playback position">
      <span class="timecode" id="timecode">0:00 / 0:00</span>
      <div class="volume-wrap">
        <label for="volume-slider">Vol</label>
        <input type="range" id="volume-slider" min="0" max="1" step="0.01" value="0.85" aria-label="Monitor volume">
      </div>
    </div>

    <div class="commit-row">
      <button type="button" class="commit-btn" id="guess-a-btn">X is A</button>
      <button type="button" class="commit-btn" id="guess-b-btn">X is B</button>
      <button type="button" id="next-trial-btn" class="hidden">Next Trial</button>
      <span class="note" id="decode-status"></span>
    </div>

    <div class="feedback hidden" id="trial-feedback"></div>
  </section>

  <div class="split-grid">
    <section class="card">
      <h2>ABX Identification Score</h2>
      <p class="section-desc">
        Exact upper-tail binomial p-value for predetermined trial count (H<sub>0</sub>: guessing at 50%). Strictly separate from preference votes.
      </p>
      <div id="abx-overall-line" class="note"></div>
      <table>
        <thead>
          <tr><th>Scope</th><th>Correct</th><th>Accuracy</th><th>Exact p</th></tr>
        </thead>
        <tbody id="abx-score-body"></tbody>
      </table>
    </section>

    <section class="card">
      <h2>Preference Log (Separate)</h2>
      <p class="section-desc">
        Optional subjective preference per pair. Does not affect ABX identification counts or binomial p-values.
      </p>
      <div class="pref-buttons">
        <button type="button" data-pref="prefer_a">Prefer A</button>
        <button type="button" data-pref="prefer_b">Prefer B</button>
        <button type="button" data-pref="tie">No preference</button>
      </div>
      <div id="pref-feedback" class="note"></div>
      <table>
        <thead>
          <tr><th>Scope</th><th>A</th><th>B</th><th>Tie</th></tr>
        </thead>
        <tbody id="pref-score-body"></tbody>
      </table>
    </section>
  </div>

  <div class="footer-bar">
    <span>Local session only. Do not commit generated HTML files containing private audio.</span>
    <span id="seed-info"></span>
  </div>
</div>

<script id="abx-data" type="application/json">__ABX_PAYLOAD_JSON__</script>
<script>
(() => {
  "use strict";

  const payload = JSON.parse(document.getElementById("abx-data").textContent);
  const pairsById = new Map(payload.pairs.map((p) => [p.pairId, p]));
  const trialsByPair = new Map();
  for (const trial of payload.schedule) {
    if (!trialsByPair.has(trial.pairId)) {
      trialsByPair.set(trial.pairId, []);
    }
    trialsByPair.get(trial.pairId).push(trial);
  }

  // Exact BigInt upper-tail binomial sum matching Python exact_binomial_p_value.
  function combBigInt(n, k) {
    if (k < 0 || k > n) return 0n;
    const m = Math.min(k, n - k);
    let num = 1n;
    let den = 1n;
    for (let i = 1; i <= m; i += 1) {
      num *= BigInt(n - m + i);
      den *= BigInt(i);
    }
    return num / den;
  }

  function exactBinomialPValue(correct, total) {
    if (total < 1) return null;
    let numerator = 0n;
    for (let k = correct; k <= total; k += 1) {
      numerator += combBigInt(total, k);
    }
    const denominator = 1n << BigInt(total);
    // Scale by 1e12 before Number conversion to keep high precision for small tail probabilities.
    const SCALE = 1000000000000n;
    const scaled = (numerator * SCALE) / denominator;
    if (scaled > 0n) {
      return Number(scaled) / 1e12;
    }
    return Number(numerator) / Number(denominator);
  }

  function formatPValue(p) {
    if (p === null) return "-";
    if (p < 0.0001) return p.toExponential(2);
    return p.toFixed(4);
  }

  function formatTime(sec) {
    const safe = Math.max(0, sec || 0);
    const m = Math.floor(safe / 60);
    const s = Math.floor(safe % 60);
    return `${m}:${String(s).padStart(2, "0")}`;
  }

  function base64ToArrayBuffer(b64) {
    const binary = atob(b64);
    const len = binary.length;
    const bytes = new Uint8Array(len);
    for (let i = 0; i < len; i += 1) {
      bytes[i] = binary.charCodeAt(i);
    }
    return bytes.buffer;
  }

  // Client state.
  let selectedPerformance = payload.pairs[0].performance;
  let selectedPairId = payload.pairs[0].pairId;
  let activeSource = "A";
  let isLooping = true;
  let monitorVolume = 0.85;
  let isPlaying = false;
  let pauseOffset = 0;
  let startCtxTime = 0;
  let durationSec = 0;
  let audioCtx = null;
  let masterGain = null;
  let currentNode = null;
  let currentNodeGain = null;
  let rafId = null;
  let pendingReveal = null;

  const decodedBuffers = new Map();
  const responses = new Map(); // key: `${pairId}#${trialIndex}` -> { pairId, performance, trialIndex, xIdentity, guess }
  const preferenceLog = []; // strictly separate: { pairId, performance, preference, timestampIso }

  const dom = {
    badges: document.getElementById("header-badges"),
    perfSelect: document.getElementById("performance-select"),
    pairSelect: document.getElementById("pair-select"),
    exportBtn: document.getElementById("export-btn"),
    trialCounter: document.getElementById("trial-counter"),
    pairMeta: document.getElementById("pair-meta"),
    btnA: document.getElementById("btn-source-a"),
    btnB: document.getElementById("btn-source-b"),
    btnX: document.getElementById("btn-source-x"),
    playBtn: document.getElementById("play-pause-btn"),
    restartBtn: document.getElementById("restart-btn"),
    loopBtn: document.getElementById("loop-btn"),
    seek: document.getElementById("seek-slider"),
    timecode: document.getElementById("timecode"),
    vol: document.getElementById("volume-slider"),
    guessA: document.getElementById("guess-a-btn"),
    guessB: document.getElementById("guess-b-btn"),
    nextBtn: document.getElementById("next-trial-btn"),
    decodeStatus: document.getElementById("decode-status"),
    feedback: document.getElementById("trial-feedback"),
    abxOverall: document.getElementById("abx-overall-line"),
    abxBody: document.getElementById("abx-score-body"),
    prefFeedback: document.getElementById("pref-feedback"),
    prefBody: document.getElementById("pref-score-body"),
    seedInfo: document.getElementById("seed-info"),
  };

  function getAudioContext() {
    if (!audioCtx) {
      const Ctx = window.AudioContext || window.webkitAudioContext;
      audioCtx = new Ctx();
      masterGain = audioCtx.createGain();
      masterGain.gain.value = monitorVolume;
      masterGain.connect(audioCtx.destination);
    }
    if (audioCtx.state === "suspended") {
      audioCtx.resume();
    }
    return audioCtx;
  }

  async function ensurePairDecoded(pairId) {
    if (decodedBuffers.has(pairId)) {
      return decodedBuffers.get(pairId);
    }
    dom.decodeStatus.textContent = "Decoding audio...";
    const pair = pairsById.get(pairId);
    const ctx = getAudioContext();
    const [bufA, bufB] = await Promise.all([
      ctx.decodeAudioData(base64ToArrayBuffer(pair.audioABase64)),
      ctx.decodeAudioData(base64ToArrayBuffer(pair.audioBBase64)),
    ]);
    const entry = { A: bufA, B: bufB, duration: Math.min(bufA.duration, bufB.duration) };
    decodedBuffers.set(pairId, entry);
    dom.decodeStatus.textContent = "";
    return entry;
  }

  function getCurrentTrial() {
    const trials = trialsByPair.get(selectedPairId) || [];
    for (const trial of trials) {
      if (!responses.has(`${trial.pairId}#${trial.trialIndex}`)) {
        return trial;
      }
    }
    return null;
  }

  function resolveSourceKey(sourceChoice, trial) {
    if (sourceChoice === "A" || sourceChoice === "B") return sourceChoice;
    if (pendingReveal) return pendingReveal.xIdentity;
    if (trial) return trial.xIdentity;
    const trials = trialsByPair.get(selectedPairId) || [];
    return trials.length ? trials[trials.length - 1].xIdentity : "A";
  }

  function getPlaybackOffset() {
    if (!isPlaying || !audioCtx) return pauseOffset;
    const elapsed = pauseOffset + (audioCtx.currentTime - startCtxTime);
    if (durationSec <= 0) return 0;
    return isLooping ? (elapsed % durationSec) : Math.min(elapsed, durationSec);
  }

  function stopCurrentNode(immediate) {
    if (!currentNode) return;
    const node = currentNode;
    const gain = currentNodeGain;
    currentNode = null;
    currentNodeGain = null;
    if (immediate || !audioCtx) {
      try { node.stop(); } catch (_) {}
      try { node.disconnect(); } catch (_) {}
      if (gain) try { gain.disconnect(); } catch (_) {}
      return;
    }
    const now = audioCtx.currentTime;
    gain.gain.cancelScheduledValues(now);
    gain.gain.setValueAtTime(gain.gain.value, now);
    gain.gain.linearRampToValueAtTime(0.0, now + 0.01);
    try { node.stop(now + 0.015); } catch (_) {}
    setTimeout(() => {
      try { node.disconnect(); } catch (_) {}
      try { gain.disconnect(); } catch (_) {}
    }, 30);
  }

  async function startPlaybackFrom(offsetSec) {
    const ctx = getAudioContext();
    const pairBufs = await ensurePairDecoded(selectedPairId);
    durationSec = pairBufs.duration;
    const safeOffset = isLooping
      ? ((offsetSec % durationSec) + durationSec) % durationSec
      : Math.max(0, Math.min(offsetSec, Math.max(0, durationSec - 0.001)));

    const trial = getCurrentTrial();
    const bufferKey = resolveSourceKey(activeSource, trial);
    const buffer = pairBufs[bufferKey];

    const outgoingExists = currentNode !== null;
    stopCurrentNode(false);

    const node = ctx.createBufferSource();
    node.buffer = buffer;
    node.loop = isLooping;
    if (isLooping) {
      node.loopStart = 0;
      node.loopEnd = durationSec;
    }
    const nodeGain = ctx.createGain();
    const now = ctx.currentTime;
    if (outgoingExists) {
      nodeGain.gain.setValueAtTime(0.0, now);
      nodeGain.gain.linearRampToValueAtTime(1.0, now + 0.01);
    } else {
      nodeGain.gain.setValueAtTime(1.0, now);
    }
    node.connect(nodeGain);
    nodeGain.connect(masterGain);

    node.onended = () => {
      if (currentNode === node && !isLooping && isPlaying) {
        isPlaying = false;
        pauseOffset = durationSec;
        dom.playBtn.textContent = "Play";
        updateTransportUi();
      }
    };

    currentNode = node;
    currentNodeGain = nodeGain;
    pauseOffset = safeOffset;
    startCtxTime = now;
    isPlaying = true;
    node.start(now, safeOffset);
    dom.playBtn.textContent = "Pause";
    scheduleRaf();
  }

  function pausePlayback() {
    if (!isPlaying) return;
    pauseOffset = getPlaybackOffset();
    stopCurrentNode(false);
    isPlaying = false;
    dom.playBtn.textContent = "Play";
    updateTransportUi();
  }

  async function togglePlayPause() {
    if (isPlaying) {
      pausePlayback();
    } else {
      const startAt = (!isLooping && durationSec > 0 && pauseOffset >= durationSec - 0.01) ? 0 : pauseOffset;
      await startPlaybackFrom(startAt);
    }
  }

  async function setActiveSource(source) {
    activeSource = source;
    for (const [key, btn] of [["A", dom.btnA], ["B", dom.btnB], ["X", dom.btnX]]) {
      btn.classList.toggle("active", key === source);
    }
    if (isPlaying) {
      const offset = getPlaybackOffset();
      await startPlaybackFrom(offset);
    }
  }

  function updateTransportUi() {
    const pos = getPlaybackOffset();
    const frac = durationSec > 0 ? Math.min(1, pos / durationSec) : 0;
    dom.seek.value = String(frac);
    dom.timecode.textContent = `${formatTime(pos)} / ${formatTime(durationSec)}`;
  }

  function scheduleRaf() {
    if (rafId !== null) cancelAnimationFrame(rafId);
    const tick = () => {
      updateTransportUi();
      if (isPlaying) {
        rafId = requestAnimationFrame(tick);
      } else {
        rafId = null;
      }
    };
    rafId = requestAnimationFrame(tick);
  }

  function commitGuess(guess) {
    if (pendingReveal) return;
    const trial = getCurrentTrial();
    if (!trial) return;
    responses.set(`${trial.pairId}#${trial.trialIndex}`, {
      pairId: trial.pairId,
      performance: trial.performance,
      trialIndex: trial.trialIndex,
      xIdentity: trial.xIdentity,
      guess,
    });
    const isHit = guess === trial.xIdentity;
    pendingReveal = { trialIndex: trial.trialIndex, xIdentity: trial.xIdentity, guess, isHit };
    renderTrialState();
    renderScores();
  }

  function recordPreference(preference) {
    const pair = pairsById.get(selectedPairId);
    if (!pair) return;
    preferenceLog.push({
      pairId: pair.pairId,
      label: pair.label,
      performance: pair.performance,
      preference,
      timestampIso: new Date().toISOString(),
    });
    const labelMap = { prefer_a: "Prefer A", prefer_b: "Prefer B", tie: "No preference" };
    dom.prefFeedback.textContent = `Logged "${labelMap[preference]}" for ${pair.label} (separate from ABX score).`;
    renderScores();
  }

  function renderHeaderBadges() {
    dom.badges.innerHTML = "";
    const addBadge = (text, cls = "") => {
      const span = document.createElement("span");
      span.className = `badge ${cls}`.trim();
      span.textContent = text;
      dom.badges.appendChild(span);
    };
    addBadge(`Target ${payload.targetLufs.toFixed(1)} LUFS`);
    addBadge(`Peak Cap ${payload.maxPeakDbfs.toFixed(1)} dBFS`);
    addBadge(`${payload.trialsPerPair} trials / pair`);
    const anyMismatch = payload.pairs.some((p) => p.irStatus === "mismatch_allowed");
    const allMatched = payload.pairs.every((p) => p.irStatus === "matched");
    if (allMatched) addBadge("IR: matched", "ok");
    else if (anyMismatch) addBadge("IR: mismatch allowed", "warn");
    else addBadge("IR: unverified", "warn");
    dom.seedInfo.textContent = payload.seed !== null ? `Schedule seed: ${payload.seed}` : "Schedule seed: random";
  }

  function renderSelectors() {
    const performances = [...new Set(payload.pairs.map((p) => p.performance))];
    dom.perfSelect.innerHTML = "";
    for (const perf of performances) {
      const opt = document.createElement("option");
      opt.value = perf;
      opt.textContent = perf;
      opt.selected = perf === selectedPerformance;
      dom.perfSelect.appendChild(opt);
    }

    const visiblePairs = payload.pairs.filter((p) => p.performance === selectedPerformance);
    if (!visiblePairs.some((p) => p.pairId === selectedPairId)) {
      selectedPairId = visiblePairs[0].pairId;
    }
    dom.pairSelect.innerHTML = "";
    for (const pair of visiblePairs) {
      const opt = document.createElement("option");
      opt.value = pair.pairId;
      opt.textContent = pair.label;
      opt.selected = pair.pairId === selectedPairId;
      dom.pairSelect.appendChild(opt);
    }
  }

  function renderTrialState() {
    const pair = pairsById.get(selectedPairId);
    const trials = trialsByPair.get(selectedPairId) || [];
    const total = trials.length;
    const completed = trials.filter((t) => responses.has(`${t.pairId}#${t.trialIndex}`)).length;
    const activeTrial = getCurrentTrial();

    const gainNote = pair.isHeadroomCapped
      ? `Matched at ${pair.effectiveTargetLufs.toFixed(1)} LUFS (headroom trim ${pair.headroomTrimDb.toFixed(2)} dB)`
      : `Matched at ${pair.effectiveTargetLufs.toFixed(1)} LUFS`;
    dom.pairMeta.textContent = `${pair.performance} \u2014 ${pair.label} \u00b7 ${gainNote} \u00b7 IR: ${pair.irStatus}`;

    if (pendingReveal) {
      dom.trialCounter.textContent = `Trial ${pendingReveal.trialIndex} of ${total} (revealed)`;
      dom.btnX.querySelector(".hint").textContent = `Key: X \u00b7 Was ${pendingReveal.xIdentity}`;
      dom.guessA.disabled = true;
      dom.guessB.disabled = true;
      dom.nextBtn.classList.toggle("hidden", activeTrial === null);
      dom.feedback.classList.remove("hidden", "hit", "miss");
      dom.feedback.classList.add(pendingReveal.isHit ? "hit" : "miss");
      dom.feedback.textContent = pendingReveal.isHit
        ? `Correct \u2014 X was ${pendingReveal.xIdentity}.`
        : `Incorrect \u2014 you guessed ${pendingReveal.guess}, X was ${pendingReveal.xIdentity}.`;
    } else if (activeTrial) {
      dom.trialCounter.textContent = `Trial ${activeTrial.trialIndex} of ${total}`;
      dom.btnX.querySelector(".hint").textContent = "Key: X \u00b7 Hidden";
      dom.guessA.disabled = false;
      dom.guessB.disabled = false;
      dom.nextBtn.classList.add("hidden");
      dom.feedback.classList.add("hidden");
    } else {
      dom.trialCounter.textContent = `Completed ${completed} of ${total} trials`;
      dom.btnX.querySelector(".hint").textContent = "Key: X \u00b7 Session done";
      dom.guessA.disabled = true;
      dom.guessB.disabled = true;
      dom.nextBtn.classList.add("hidden");
      dom.feedback.classList.remove("hidden", "hit", "miss");
      dom.feedback.textContent = "All predetermined trials for this pair are complete.";
    }
  }

  function renderScores() {
    let totalHit = 0;
    let totalN = 0;
    const byPair = new Map();
    const byPerf = new Map();
    for (const r of responses.values()) {
      const hit = r.guess === r.xIdentity ? 1 : 0;
      totalHit += hit;
      totalN += 1;
      const pEntry = byPair.get(r.pairId) || { hit: 0, n: 0 };
      pEntry.hit += hit;
      pEntry.n += 1;
      byPair.set(r.pairId, pEntry);
      const pfEntry = byPerf.get(r.performance) || { hit: 0, n: 0 };
      pfEntry.hit += hit;
      pfEntry.n += 1;
      byPerf.set(r.performance, pfEntry);
    }

    if (totalN === 0) {
      dom.abxOverall.textContent = "No committed ABX trials yet.";
    } else {
      const pAll = exactBinomialPValue(totalHit, totalN);
      dom.abxOverall.textContent = `Overall: ${totalHit}/${totalN} (${((100 * totalHit) / totalN).toFixed(1)}%), exact p = ${formatPValue(pAll)}`;
    }

    dom.abxBody.innerHTML = "";
    const appendAbxRow = (label, hit, n) => {
      const tr = document.createElement("tr");
      const acc = n > 0 ? `${((100 * hit) / n).toFixed(1)}%` : "-";
      const p = formatPValue(exactBinomialPValue(hit, n));
      tr.innerHTML = `<td></td><td class="mono">${hit}/${n}</td><td class="mono">${acc}</td><td class="mono">${p}</td>`;
      tr.children[0].textContent = label;
      dom.abxBody.appendChild(tr);
    };
    for (const [perf, vals] of byPerf.entries()) {
      appendAbxRow(`Perf: ${perf}`, vals.hit, vals.n);
    }
    for (const [pairId, vals] of byPair.entries()) {
      const pair = pairsById.get(pairId);
      appendAbxRow(`Pair: ${pair ? pair.label : pairId}`, vals.hit, vals.n);
    }

    const prefByPerf = new Map();
    const prefByPair = new Map();
    const addVote = (map, key, pref) => {
      const entry = map.get(key) || { prefer_a: 0, prefer_b: 0, tie: 0 };
      entry[pref] += 1;
      map.set(key, entry);
    };
    for (const v of preferenceLog) {
      addVote(prefByPerf, v.performance, v.preference);
      addVote(prefByPair, v.pairId, v.preference);
    }
    dom.prefBody.innerHTML = "";
    const appendPrefRow = (label, counts) => {
      const tr = document.createElement("tr");
      tr.innerHTML = `<td></td><td class="mono">${counts.prefer_a}</td><td class="mono">${counts.prefer_b}</td><td class="mono">${counts.tie}</td>`;
      tr.children[0].textContent = label;
      dom.prefBody.appendChild(tr);
    };
    for (const [perf, counts] of prefByPerf.entries()) {
      appendPrefRow(`Perf: ${perf}`, counts);
    }
    for (const [pairId, counts] of prefByPair.entries()) {
      const pair = pairsById.get(pairId);
      appendPrefRow(`Pair: ${pair ? pair.label : pairId}`, counts);
    }
  }

  function exportResultsJson() {
    const out = {
      schemaVersion: 1,
      seed: payload.seed,
      trialsPerPair: payload.trialsPerPair,
      targetLufs: payload.targetLufs,
      maxPeakDbfs: payload.maxPeakDbfs,
      abxResponses: [...responses.values()],
      preferenceLog,
    };
    const blob = new Blob([JSON.stringify(out, null, 2)], { type: "application/json" });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = "abx_listening_results.json";
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
  }

  // Event wiring.
  dom.perfSelect.addEventListener("change", () => {
    pausePlayback();
    pendingReveal = null;
    pauseOffset = 0;
    durationSec = 0;
    selectedPerformance = dom.perfSelect.value;
    renderSelectors();
    renderTrialState();
    updateTransportUi();
  });

  dom.pairSelect.addEventListener("change", () => {
    pausePlayback();
    pendingReveal = null;
    pauseOffset = 0;
    durationSec = 0;
    selectedPairId = dom.pairSelect.value;
    renderTrialState();
    updateTransportUi();
  });

  dom.btnA.addEventListener("click", () => setActiveSource("A"));
  dom.btnB.addEventListener("click", () => setActiveSource("B"));
  dom.btnX.addEventListener("click", () => setActiveSource("X"));
  dom.playBtn.addEventListener("click", () => togglePlayPause());
  dom.restartBtn.addEventListener("click", async () => {
    pauseOffset = 0;
    if (isPlaying) {
      await startPlaybackFrom(0);
    } else {
      updateTransportUi();
    }
  });
  dom.loopBtn.addEventListener("click", () => {
    isLooping = !isLooping;
    dom.loopBtn.classList.toggle("active", isLooping);
    dom.loopBtn.textContent = isLooping ? "Loop: On" : "Loop: Off";
    if (currentNode) {
      currentNode.loop = isLooping;
      if (isLooping && durationSec > 0) {
        currentNode.loopStart = 0;
        currentNode.loopEnd = durationSec;
      }
    }
  });
  dom.seek.addEventListener("input", async () => {
    const frac = Number(dom.seek.value);
    if (durationSec <= 0) return;
    const target = frac * durationSec;
    pauseOffset = target;
    if (isPlaying) {
      await startPlaybackFrom(target);
    } else {
      updateTransportUi();
    }
  });
  dom.vol.addEventListener("input", () => {
    monitorVolume = Number(dom.vol.value);
    if (masterGain) masterGain.gain.value = monitorVolume;
  });

  dom.guessA.addEventListener("click", () => commitGuess("A"));
  dom.guessB.addEventListener("click", () => commitGuess("B"));
  dom.nextBtn.addEventListener("click", () => {
    pendingReveal = null;
    renderTrialState();
  });
  for (const btn of document.querySelectorAll("[data-pref]")) {
    btn.addEventListener("click", () => recordPreference(btn.getAttribute("data-pref")));
  }
  dom.exportBtn.addEventListener("click", exportResultsJson);

  window.addEventListener("keydown", (event) => {
    const tag = event.target && event.target.tagName;
    if (tag === "INPUT" || tag === "SELECT" || tag === "TEXTAREA" || event.metaKey || event.ctrlKey || event.altKey) {
      return;
    }
    const key = event.key.toLowerCase();
    if (key === "a") {
      event.preventDefault();
      setActiveSource("A");
    } else if (key === "b") {
      event.preventDefault();
      setActiveSource("B");
    } else if (key === "x") {
      event.preventDefault();
      setActiveSource("X");
    } else if (event.code === "Space") {
      event.preventDefault();
      togglePlayPause();
    }
  });

  renderHeaderBadges();
  renderSelectors();
  renderTrialState();
  renderScores();
  updateTransportUi();
})();
</script>
</body>
</html>
"""


def _safe_inline_json(data: dict[str, Any]) -> str:
    return json.dumps(data, ensure_ascii=True, separators=(",", ":")).replace("</", "<\\/")


def prepare_pair_records(
    pairs: Sequence[AbxPairInput],
    target_lufs: float = DEFAULT_TARGET_LUFS,
    max_peak_dbfs: float = DEFAULT_MAX_PEAK_DBFS,
    allow_ir_mismatch: bool = False,
) -> tuple[list[AbxPairInput], list[dict[str, Any]]]:
    """Read WAV pairs, verify optional IR sidecars, loudness-match each pair, and build sanitized JSON records."""
    if not pairs:
        raise ValueError("At least one comparison pair is required.")

    normalized_pairs: list[AbxPairInput] = []
    pair_records: list[dict[str, Any]] = []

    for index, pair in enumerate(pairs):
        label = sanitize_group_label(pair.label)
        performance = sanitize_group_label(pair.performance)
        pair_id = pair.pair_id or _make_pair_id(index, label, performance)
        normalized_pairs.append(
            AbxPairInput(label=label, performance=performance, path_a=pair.path_a, path_b=pair.path_b, pair_id=pair_id)
        )

        ir_result = verify_pair_ir_reports(
            pair.path_a,
            pair.path_b,
            label=label,
            allow_ir_mismatch=allow_ir_mismatch,
        )
        audio_a = read_wav_file(pair.path_a)
        audio_b = read_wav_file(pair.path_b)
        matched = match_pair_loudness(
            audio_a,
            audio_b,
            target_lufs=target_lufs,
            max_peak_dbfs=max_peak_dbfs,
        )

        wav_a_b64 = base64.b64encode(encode_pcm16_wav_bytes(matched.audio_a)).decode("ascii")
        wav_b_b64 = base64.b64encode(encode_pcm16_wav_bytes(matched.audio_b)).decode("ascii")
        pair_records.append(
            {
                "pairId": pair_id,
                "label": label,
                "performance": performance,
                "clipAName": sanitize_display_label(pair.path_a.name),
                "clipBName": sanitize_display_label(pair.path_b.name),
                "sampleRateA": matched.audio_a.sample_rate,
                "sampleRateB": matched.audio_b.sample_rate,
                "lufsBeforeA": round(matched.lufs_before_a, 3),
                "lufsBeforeB": round(matched.lufs_before_b, 3),
                "lufsAfterA": round(matched.lufs_after_a, 3),
                "lufsAfterB": round(matched.lufs_after_b, 3),
                "gainDbA": round(matched.gain_db_a, 3),
                "gainDbB": round(matched.gain_db_b, 3),
                "effectiveTargetLufs": round(matched.effective_target_lufs, 3),
                "peakAfterDbfsA": round(matched.peak_after_dbfs_a, 3),
                "peakAfterDbfsB": round(matched.peak_after_dbfs_b, 3),
                "headroomTrimDb": round(matched.headroom_trim_db, 3),
                "isHeadroomCapped": matched.is_headroom_capped,
                "isShortClipA": matched.is_short_clip_a,
                "isShortClipB": matched.is_short_clip_b,
                "irStatus": ir_result.status,
                "irDetail": ir_result.detail,
                "audioABase64": wav_a_b64,
                "audioBBase64": wav_b_b64,
            }
        )

    return normalized_pairs, pair_records


def render_abx_html(
    pairs: Sequence[AbxPairInput],
    trials_per_pair: int = DEFAULT_TRIALS_PER_PAIR,
    target_lufs: float = DEFAULT_TARGET_LUFS,
    max_peak_dbfs: float = DEFAULT_MAX_PEAK_DBFS,
    seed: int | None = None,
    allow_ir_mismatch: bool = False,
) -> tuple[str, list[dict[str, Any]]]:
    """Generate a standalone local ABX HTML document and return `(html_text, summary_records)`."""
    normalized_pairs, pair_records = prepare_pair_records(
        pairs,
        target_lufs=target_lufs,
        max_peak_dbfs=max_peak_dbfs,
        allow_ir_mismatch=allow_ir_mismatch,
    )
    rng = random.Random(seed)
    schedule = generate_trial_schedule(normalized_pairs, trials_per_pair, rng=rng)
    schedule_records = [
        {
            "trialIndex": trial.trial_index,
            "pairId": trial.pair_id,
            "label": trial.label,
            "performance": trial.performance,
            "xIdentity": trial.x_identity,
        }
        for trial in schedule
    ]
    payload = {
        "schemaVersion": 1,
        "seed": seed,
        "trialsPerPair": trials_per_pair,
        "targetLufs": target_lufs,
        "maxPeakDbfs": max_peak_dbfs,
        "pairs": pair_records,
        "schedule": schedule_records,
    }
    html = _HTML_TEMPLATE.replace("__ABX_PAYLOAD_JSON__", _safe_inline_json(payload))
    summary = [
        {
            key: value
            for key, value in record.items()
            if key not in ("audioABase64", "audioBBase64")
        }
        for record in pair_records
    ]
    return html, summary


# =============================================================================
# CLI
# =============================================================================


def parse_pair_arg(raw: str) -> AbxPairInput:
    """Parse a `--pair "Label|Performance|a.wav|b.wav"` CLI argument."""
    parts = raw.split("|")
    if len(parts) != 4 or any(not part.strip() for part in parts):
        raise ValueError(f"Invalid --pair value {raw!r}: expected 'Label|Performance|a.wav|b.wav'.")
    label, performance, path_a_text, path_b_text = (part.strip() for part in parts)
    return AbxPairInput(label=label, performance=performance, path_a=Path(path_a_text), path_b=Path(path_b_text))


def load_manifest(manifest_path: Path) -> list[AbxPairInput]:
    """Load comparison pair definitions from a JSON manifest file."""
    resolved_manifest = Path(manifest_path)
    try:
        data = json.loads(resolved_manifest.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ValueError(f"Failed to read manifest '{sanitize_display_label(resolved_manifest.name)}': {exc}") from exc

    if not isinstance(data, dict) or not isinstance(data.get("pairs"), list) or not data["pairs"]:
        raise ValueError("Manifest JSON must be an object containing a non-empty 'pairs' array.")

    base_dir = resolved_manifest.parent
    pairs: list[AbxPairInput] = []
    for index, entry in enumerate(data["pairs"]):
        if not isinstance(entry, dict):
            raise ValueError(f"Manifest pair #{index + 1} must be a JSON object.")
        for key in ("label", "performance", "a", "b"):
            if not isinstance(entry.get(key), str) or not entry[key].strip():
                raise ValueError(f"Manifest pair #{index + 1} is missing non-empty string field '{key}'.")
        path_a = Path(entry["a"])
        path_b = Path(entry["b"])
        if not path_a.is_absolute():
            path_a = base_dir / path_a
        if not path_b.is_absolute():
            path_b = base_dir / path_b
        pairs.append(
            AbxPairInput(
                label=entry["label"].strip(),
                performance=entry["performance"].strip(),
                path_a=path_a,
                path_b=path_b,
            )
        )
    return pairs


def _build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, help="JSON manifest file describing A/B WAV pairs.")
    parser.add_argument(
        "--pair",
        action="append",
        default=[],
        help="Repeatable pair specification: 'Label|Performance|a.wav|b.wav'.",
    )
    parser.add_argument("--output", required=True, type=Path, help="Output path for the local HTML listening page.")
    parser.add_argument(
        "--target-lufs",
        type=float,
        default=DEFAULT_TARGET_LUFS,
        help=f"Target integrated loudness in LUFS (default: {DEFAULT_TARGET_LUFS}).",
    )
    parser.add_argument(
        "--trials",
        type=int,
        default=DEFAULT_TRIALS_PER_PAIR,
        help=f"Predetermined number of ABX trials per pair (default: {DEFAULT_TRIALS_PER_PAIR}).",
    )
    parser.add_argument("--seed", type=int, default=None, help="Optional integer seed for reproducible trial schedules.")
    parser.add_argument(
        "--allow-ir-mismatch",
        action="store_true",
        help="Proceed with a warning when sidecar render reports show mismatched cabinet IR settings.",
    )
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    parser = _build_arg_parser()
    args = parser.parse_args(argv)

    try:
        pairs: list[AbxPairInput] = []
        if args.manifest is not None:
            pairs.extend(load_manifest(args.manifest))
        for raw_pair in args.pair:
            pairs.append(parse_pair_arg(raw_pair))

        if not pairs:
            parser.error("Provide at least one comparison pair using --manifest or --pair.")

        html, summary = render_abx_html(
            pairs=pairs,
            trials_per_pair=args.trials,
            target_lufs=args.target_lufs,
            max_peak_dbfs=DEFAULT_MAX_PEAK_DBFS,
            seed=args.seed,
            allow_ir_mismatch=args.allow_ir_mismatch,
        )
    except ValueError as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1

    output_path = Path(args.output)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(html, encoding="utf-8")

    print(f"Wrote local ABX listening test to {output_path} ({len(summary)} pair(s), {args.trials} trials/pair).")
    for record in summary:
        cap_note = (
            f", headroom trim {record['headroomTrimDb']:+.2f} dB -> {record['effectiveTargetLufs']:.2f} LUFS"
            if record["isHeadroomCapped"]
            else ""
        )
        print(
            f"  - [{record['performance']}] {record['label']}: "
            f"A {record['gainDbA']:+.2f} dB ({record['lufsBeforeA']:.2f} -> {record['lufsAfterA']:.2f} LUFS), "
            f"B {record['gainDbB']:+.2f} dB ({record['lufsBeforeB']:.2f} -> {record['lufsAfterB']:.2f} LUFS)"
            f"{cap_note} | IR: {record['irStatus']}"
        )
        if record["irStatus"] == "mismatch_allowed":
            print(f"    Warning: {record['irDetail']}", file=sys.stderr)
    print("Warning: do not commit generated HTML files containing private audio recordings.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
