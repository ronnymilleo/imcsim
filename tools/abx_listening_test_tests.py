"""Unit tests for abx_listening_test.py using purely synthetic audio fixtures."""

from __future__ import annotations

import json
import math
from pathlib import Path
import random
import re
import struct
import tempfile
import unittest

import abx_listening_test as abx


def _make_sine_audio(
    sample_rate: int,
    duration_seconds: float,
    freq_hz: float = 1000.0,
    amplitude: float = 0.5,
    channels: int = 1,
) -> abx.WavAudio:
    num_frames = round(sample_rate * duration_seconds)
    samples = [amplitude * math.sin(2.0 * math.pi * freq_hz * i / sample_rate) for i in range(num_frames)]
    if channels == 1:
        return abx.WavAudio(sample_rate=sample_rate, channels=(samples,))
    return abx.WavAudio(sample_rate=sample_rate, channels=(list(samples), list(samples)))


def _encode_float32_wav_bytes(audio: abx.WavAudio) -> bytes:
    num_channels = audio.num_channels
    num_frames = audio.num_frames
    block_align = num_channels * 4
    byte_rate = audio.sample_rate * block_align
    data_size = num_frames * block_align
    interleaved: list[float] = []
    for frame in range(num_frames):
        for ch in range(num_channels):
            interleaved.append(audio.channels[ch][frame])
    payload = struct.pack(f"<{len(interleaved)}f", *interleaved)
    header = struct.pack(
        "<4sI4s4sIHHIIHH4sI",
        b"RIFF",
        36 + data_size,
        b"WAVE",
        b"fmt ",
        16,
        3,
        num_channels,
        audio.sample_rate,
        byte_rate,
        block_align,
        32,
        b"data",
        data_size,
    )
    return header + payload


def _write_render_report(
    wav_path: Path,
    applied: bool,
    name: str | None,
    is_built_in: bool | None,
) -> Path:
    report_path = abx.find_render_report_path(wav_path)
    report_path.write_text(
        json.dumps(
            {
                "schema_version": 1,
                "export_settings": {
                    "ir": {
                        "applied": applied,
                        "name": name,
                        "is_built_in": is_built_in,
                        "native_sample_rate_hz": 48000 if applied else None,
                        "tap_count": 256 if applied else None,
                    }
                },
            }
        ),
        encoding="utf-8",
    )
    return report_path


class WavIoTests(unittest.TestCase):
    def test_pcm16_mono_and_stereo_round_trip(self) -> None:
        for num_channels in (1, 2):
            original = _make_sine_audio(48000, 0.05, freq_hz=440.0, amplitude=0.6, channels=num_channels)
            raw = abx.encode_pcm16_wav_bytes(original)
            decoded = abx.parse_wav_bytes(raw)
            self.assertEqual(decoded.sample_rate, 48000)
            self.assertEqual(decoded.num_channels, num_channels)
            self.assertEqual(decoded.num_frames, original.num_frames)
            for ch in range(num_channels):
                for expected, actual in zip(original.channels[ch], decoded.channels[ch]):
                    self.assertAlmostEqual(actual, expected, delta=1e-4)

    def test_float32_mono_and_stereo_read(self) -> None:
        for num_channels in (1, 2):
            original = _make_sine_audio(44100, 0.05, freq_hz=997.0, amplitude=0.35, channels=num_channels)
            raw = _encode_float32_wav_bytes(original)
            decoded = abx.parse_wav_bytes(raw)
            self.assertEqual(decoded.sample_rate, 44100)
            self.assertEqual(decoded.num_channels, num_channels)
            self.assertEqual(decoded.num_frames, original.num_frames)
            for ch in range(num_channels):
                for expected, actual in zip(original.channels[ch], decoded.channels[ch]):
                    self.assertAlmostEqual(actual, expected, places=6)

    def test_encode_pcm16_clamps_out_of_range_samples(self) -> None:
        audio = abx.WavAudio(sample_rate=48000, channels=([-2.5, -1.0, 0.0, 1.0, 3.2],))
        decoded = abx.parse_wav_bytes(abx.encode_pcm16_wav_bytes(audio))
        self.assertLessEqual(max(abs(s) for s in decoded.channels[0]), 1.0)
        self.assertAlmostEqual(decoded.channels[0][0], -32767 / 32768.0, places=5)
        self.assertAlmostEqual(decoded.channels[0][-1], 32767 / 32768.0, places=5)

    def test_rejects_invalid_and_unsupported_wav_bytes(self) -> None:
        with self.assertRaises(ValueError):
            abx.parse_wav_bytes(b"not a wav")

        valid = abx.encode_pcm16_wav_bytes(_make_sine_audio(48000, 0.02))
        # Truncate inside the audio data chunk.
        with self.assertRaises(ValueError):
            abx.parse_wav_bytes(valid[:-10])

        # Unsupported format tag (mu-law = 7).
        bad_tag = bytearray(valid)
        struct.pack_into("<H", bad_tag, 20, 7)
        with self.assertRaises(ValueError):
            abx.parse_wav_bytes(bytes(bad_tag))

        # Unsupported bit depth (24-bit PCM).
        bad_bits = bytearray(valid)
        struct.pack_into("<H", bad_bits, 34, 24)
        with self.assertRaises(ValueError):
            abx.parse_wav_bytes(bytes(bad_bits))

        # Unsupported channel count (3 channels).
        bad_ch = bytearray(valid)
        struct.pack_into("<H", bad_ch, 22, 3)
        with self.assertRaises(ValueError):
            abx.parse_wav_bytes(bytes(bad_ch))


class LoudnessTests(unittest.TestCase):
    def test_k_weighting_coefficients_match_bs1770_at_48k_and_differ_at_44k1(self) -> None:
        hs48, rlb48 = abx.compute_k_weighting_filters(48000)
        self.assertAlmostEqual(hs48.b0, 1.53512485958697, places=10)
        self.assertAlmostEqual(hs48.b1, -2.69169618940638, places=10)
        self.assertAlmostEqual(hs48.b2, 1.19839281085285, places=10)
        self.assertAlmostEqual(hs48.a1, -1.69065929318241, places=10)
        self.assertAlmostEqual(hs48.a2, 0.73248077421585, places=10)
        self.assertAlmostEqual(rlb48.b0, 1.0, places=10)
        self.assertAlmostEqual(rlb48.b1, -2.0, places=10)
        self.assertAlmostEqual(rlb48.b2, 1.0, places=10)
        self.assertAlmostEqual(rlb48.a1, -1.99004745483398, places=10)
        self.assertAlmostEqual(rlb48.a2, 0.99007225036621, places=10)

        hs44, rlb44 = abx.compute_k_weighting_filters(44100)
        self.assertNotAlmostEqual(hs44.b0, hs48.b0, places=3)
        self.assertNotAlmostEqual(rlb44.a1, rlb48.a1, places=4)

    def test_measure_loudness_consistent_across_44k1_and_48k(self) -> None:
        # 1 kHz sine at -20 dBFS RMS (amplitude = 0.1 * sqrt(2)) gives ~-20.0 LUFS for mono.
        amp = 0.1 * math.sqrt(2.0)
        tone_48 = _make_sine_audio(48000, 1.0, freq_hz=1000.0, amplitude=amp, channels=1)
        tone_44 = _make_sine_audio(44100, 1.0, freq_hz=1000.0, amplitude=amp, channels=1)
        meas_48 = abx.measure_loudness(tone_48)
        meas_44 = abx.measure_loudness(tone_44)
        self.assertFalse(meas_48.is_short_clip_fallback)
        self.assertFalse(meas_44.is_short_clip_fallback)
        self.assertAlmostEqual(meas_48.integrated_lufs, meas_44.integrated_lufs, delta=0.05)
        self.assertAlmostEqual(meas_48.integrated_lufs, -20.0, delta=0.25)

    def test_short_clip_uses_ungated_fallback(self) -> None:
        short_clip = _make_sine_audio(48000, 0.15, freq_hz=1000.0, amplitude=0.25, channels=1)
        meas = abx.measure_loudness(short_clip)
        self.assertTrue(meas.is_short_clip_fallback)
        self.assertTrue(math.isfinite(meas.integrated_lufs))

    def test_pair_loudness_matching_within_tenth_db(self) -> None:
        clip_a = _make_sine_audio(48000, 0.8, freq_hz=500.0, amplitude=0.08, channels=1)
        clip_b = _make_sine_audio(44100, 0.8, freq_hz=1200.0, amplitude=0.32, channels=2)
        matched = abx.match_pair_loudness(clip_a, clip_b, target_lufs=-18.0, max_peak_dbfs=-1.0)
        self.assertFalse(matched.is_headroom_capped)
        self.assertAlmostEqual(matched.lufs_after_a, -18.0, delta=0.1)
        self.assertAlmostEqual(matched.lufs_after_b, -18.0, delta=0.1)
        self.assertAlmostEqual(matched.lufs_after_a, matched.lufs_after_b, delta=0.1)
        self.assertLessEqual(matched.peak_after_dbfs_a, -0.99)
        self.assertLessEqual(matched.peak_after_dbfs_b, -0.99)

    def test_pair_headroom_guard_caps_without_clipping_and_keeps_match(self) -> None:
        # Build a very spiky clip (high crest factor) so targeting -10 LUFS would exceed -1 dBFS peak.
        sample_rate = 48000
        num_frames = sample_rate
        spiky = [0.02 * math.sin(2.0 * math.pi * 440.0 * i / sample_rate) for i in range(num_frames)]
        spiky[12000] = 0.95
        clip_a = abx.WavAudio(sample_rate=sample_rate, channels=(spiky,))
        clip_b = _make_sine_audio(sample_rate, 1.0, freq_hz=1000.0, amplitude=0.1, channels=1)

        matched = abx.match_pair_loudness(clip_a, clip_b, target_lufs=-10.0, max_peak_dbfs=-1.0)
        self.assertTrue(matched.is_headroom_capped)
        self.assertLess(matched.headroom_trim_db, 0.0)
        self.assertLess(matched.effective_target_lufs, -10.0)
        self.assertAlmostEqual(matched.peak_after_dbfs_a, -1.0, delta=0.01)
        self.assertLessEqual(matched.peak_after_dbfs_b, -0.99)
        self.assertAlmostEqual(matched.lufs_after_a, matched.lufs_after_b, delta=0.1)


class IrVerificationTests(unittest.TestCase):
    def test_ir_reports_matched_mismatch_allowed_and_unverified(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wav_a = root / "a.wav"
            wav_b = root / "b.wav"
            wav_a.write_bytes(b"")
            wav_b.write_bytes(b"")

            # Absent sidecars -> unverified.
            res_absent = abx.verify_pair_ir_reports(wav_a, wav_b, label="Pair 1")
            self.assertEqual(res_absent.status, "unverified")

            # Matching IR sidecars -> matched.
            _write_render_report(wav_a, applied=True, name="cab_a.wav", is_built_in=True)
            _write_render_report(wav_b, applied=True, name="/some/dir/cab_a.wav", is_built_in=True)
            res_match = abx.verify_pair_ir_reports(wav_a, wav_b, label="Pair 1")
            self.assertEqual(res_match.status, "matched")

            # Mismatch -> raises by default, warns/allows when flagged.
            _write_render_report(wav_b, applied=True, name="cab_b.wav", is_built_in=False)
            with self.assertRaises(ValueError):
                abx.verify_pair_ir_reports(wav_a, wav_b, label="Pair 1", allow_ir_mismatch=False)
            res_allowed = abx.verify_pair_ir_reports(wav_a, wav_b, label="Pair 1", allow_ir_mismatch=True)
            self.assertEqual(res_allowed.status, "mismatch_allowed")

            # Only one sidecar present -> unverified.
            abx.find_render_report_path(wav_b).unlink()
            res_partial = abx.verify_pair_ir_reports(wav_a, wav_b, label="Pair 1")
            self.assertEqual(res_partial.status, "unverified")


class AbxEngineTests(unittest.TestCase):
    def test_exact_binomial_p_value_known_points_and_validation(self) -> None:
        self.assertEqual(abx.exact_binomial_p_value(0, 10), 1.0)
        self.assertEqual(abx.exact_binomial_p_value(5, 10), 0.623046875)
        self.assertEqual(abx.exact_binomial_p_value(8, 10), 0.0546875)
        self.assertEqual(abx.exact_binomial_p_value(10, 10), 0.0009765625)
        self.assertAlmostEqual(abx.exact_binomial_p_value(16, 16), 1.0 / 65536.0, places=15)

        for bad_correct, bad_total in ((-1, 10), (11, 10), (0, 0), (1, -5)):
            with self.assertRaises(ValueError):
                abx.exact_binomial_p_value(bad_correct, bad_total)

    def test_generate_trial_schedule_is_deterministic_and_masks_public_prompts(self) -> None:
        pairs = [
            abx.AbxPairInput(label="Pair One", performance="Riff", path_a=Path("a1.wav"), path_b=Path("b1.wav")),
            abx.AbxPairInput(label="Pair Two", performance="Chord", path_a=Path("a2.wav"), path_b=Path("b2.wav")),
        ]
        sched_1 = abx.generate_trial_schedule(pairs, trials_per_pair=10, rng=random.Random(1234))
        sched_2 = abx.generate_trial_schedule(pairs, trials_per_pair=10, rng=random.Random(1234))
        self.assertEqual(sched_1, sched_2)
        self.assertEqual(len(sched_1), 20)
        for trial in sched_1:
            self.assertIn(trial.x_identity, ("A", "B"))
            prompt = trial.to_public_prompt()
            self.assertNotIn("x_identity", prompt)
            self.assertEqual(set(prompt.keys()), {"trial_index", "pair_id", "label", "performance"})

        prompts = abx.public_trial_prompts(sched_1)
        self.assertEqual(len(prompts), 20)
        self.assertTrue(all("x_identity" not in p for p in prompts))

    def test_score_abx_results_separates_identification_and_preferences(self) -> None:
        responses = [
            abx.AbxResponse(pair_id="p1", performance="Riff", x_identity="A", guess="A", preference="prefer_b"),
            abx.AbxResponse(pair_id="p1", performance="Riff", x_identity="B", guess="B", preference="prefer_b"),
            abx.AbxResponse(pair_id="p1", performance="Riff", x_identity="A", guess="B", preference="prefer_a"),
            abx.AbxResponse(pair_id="p2", performance="Chord", x_identity="A", guess="A", preference="tie"),
            abx.AbxResponse(pair_id="p2", performance="Chord", x_identity="B", guess="B", preference=None),
        ]
        scored = abx.score_abx_results(responses)
        id_section = scored["abx_identification"]
        pref_section = scored["preferences"]

        self.assertEqual(id_section["overall"]["correct"], 4)
        self.assertEqual(id_section["overall"]["total"], 5)
        self.assertEqual(id_section["overall"]["p_value"], abx.exact_binomial_p_value(4, 5))

        self.assertEqual(id_section["by_pair"]["p1"]["correct"], 2)
        self.assertEqual(id_section["by_pair"]["p1"]["total"], 3)
        self.assertEqual(id_section["by_pair"]["p2"]["correct"], 2)
        self.assertEqual(id_section["by_pair"]["p2"]["total"], 2)

        self.assertEqual(id_section["by_performance"]["Riff"]["correct"], 2)
        self.assertEqual(id_section["by_performance"]["Chord"]["correct"], 2)

        self.assertEqual(
            pref_section["overall"],
            {"prefer_a": 1, "prefer_b": 2, "tie": 1, "total_votes": 4},
        )
        self.assertEqual(
            pref_section["by_pair"]["p1"],
            {"prefer_a": 1, "prefer_b": 2, "tie": 0, "total_votes": 3},
        )
        self.assertEqual(
            pref_section["by_performance"]["Chord"],
            {"prefer_a": 0, "prefer_b": 0, "tie": 1, "total_votes": 1},
        )


class HtmlGenerationTests(unittest.TestCase):
    def test_render_abx_html_end_to_end_and_cli_manifest(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wav_a = root / "render_a.wav"
            wav_b = root / "render_b.wav"
            wav_a.write_bytes(abx.encode_pcm16_wav_bytes(_make_sine_audio(48000, 0.6, freq_hz=440.0, amplitude=0.12)))
            wav_b.write_bytes(_encode_float32_wav_bytes(_make_sine_audio(44100, 0.6, freq_hz=445.0, amplitude=0.28)))
            _write_render_report(wav_a, applied=True, name="test_cab.wav", is_built_in=True)
            _write_render_report(wav_b, applied=True, name="test_cab.wav", is_built_in=True)

            manifest_path = root / "manifest.json"
            manifest_path.write_text(
                json.dumps(
                    {
                        "pairs": [
                            {
                                "label": "Model A vs B",
                                "performance": "Test Tone",
                                "a": "render_a.wav",
                                "b": "render_b.wav",
                            }
                        ]
                    }
                ),
                encoding="utf-8",
            )
            out_html = root / "abx_test.html"

            exit_code = abx.main(
                [
                    "--manifest",
                    str(manifest_path),
                    "--output",
                    str(out_html),
                    "--trials",
                    "10",
                    "--seed",
                    "42",
                    "--target-lufs",
                    "-18.0",
                ]
            )
            self.assertEqual(exit_code, 0)
            html = out_html.read_text(encoding="utf-8")

            # Core UI and blind-test controls.
            for token in (
                'data-source="A"',
                'data-source="B"',
                'data-source="X"',
                "X is A",
                "X is B",
                "exactBinomialPValue",
                "ABX Identification Score",
                "Preference Log (Separate)",
                "AudioContext",
                "createBufferSource",
                "decodeAudioData",
            ):
                self.assertIn(token, html)

            # No external network URLs, no private folder names, and no leaked temp paths.
            self.assertIsNone(re.search(r"https?://", html))
            self.assertNotIn("ped" + "als/", html)
            self.assertNotIn(str(root), html)


if __name__ == "__main__":
    unittest.main()
