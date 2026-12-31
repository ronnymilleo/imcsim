"""Tests for run_test_suite.py: Catch2 JSON parsing, thematic partitioning, command building, and live logging."""

import json
from pathlib import Path
import tempfile
import unittest

import run_test_suite as rts


class RunTestSuiteTests(unittest.TestCase):
    def test_parses_catch2_json_and_skips_hidden_benchmarks(self):
        payload = json.dumps(
            {
                "listings": {
                    "tests": [
                        {
                            "name": "Resistor Ohm law",
                            "tags": ["circuit", "nodalys"],
                            "source-location": {
                                "filename": "/__w/imcsim/imcsim/tests/circuit_tests.cpp",
                                "line": 12,
                            },
                        },
                        {
                            "name": "Windows style path",
                            "tags": ["schematic"],
                            "source-location": {
                                "filename": "D:\\a\\imcsim\\tests\\editor_window_tests.cpp",
                                "line": 20,
                            },
                        },
                        {
                            "name": "Dense benchmark",
                            "tags": [".benchmark", "nodalys"],
                            "source-location": {
                                "filename": "/__w/imcsim/imcsim/tests/nodalys_benchmark_tests.cpp",
                                "line": 40,
                            },
                        },
                    ]
                }
            }
        )
        discovered = rts.parse_catch2_list_json(payload)
        self.assertEqual(discovered.count, 2)
        self.assertEqual(discovered.stems, frozenset({"circuit_tests", "editor_window_tests"}))

    def test_thematic_partition_is_disjoint_complete_and_catches_new_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            tests_dir = Path(tmp)
            (tests_dir / "examples_tests.cpp").write_text('#include "schematic/examples.h"\n')
            (tests_dir / "plot_figures_tests.cpp").write_text('#include "plots/plot_figures.h"\n')
            (tests_dir / "app_frame_tests.cpp").write_text('#include "app_frame.h"\n')
            (tests_dir / "circuit_tests.cpp").write_text('#include "circuit/circuit.h"\n')
            (tests_dir / "brand_new_backend_tests.cpp").write_text('#include "backends/nodalys/compiler.h"\n')

            stems = frozenset(
                {
                    "examples_tests",
                    "plot_figures_tests",
                    "app_frame_tests",
                    "circuit_tests",
                    "brand_new_backend_tests",
                }
            )
            partition = rts.partition_imcsim_stems(stems, tests_dir)
            self.assertEqual(partition.examples, frozenset({"examples_tests"}))
            self.assertEqual(partition.gui, frozenset({"plot_figures_tests", "app_frame_tests"}))
            self.assertEqual(partition.core_backends, frozenset({"circuit_tests", "brand_new_backend_tests"}))

            union = partition.examples | partition.gui | partition.core_backends
            self.assertEqual(union, stems)
            self.assertFalse(partition.examples & partition.gui)
            self.assertFalse(partition.examples & partition.core_backends)
            self.assertFalse(partition.gui & partition.core_backends)

    def test_build_catch2_command_uses_filename_tags_and_fixed_seed_sharding(self):
        cmd = rts.build_catch2_command(
            Path("/bin/imcsim-tests"),
            shard_index=1,
            shard_count=4,
            filename_stems=frozenset({"b_tests", "a_tests"}),
        )
        self.assertEqual(
            cmd,
            [
                "/bin/imcsim-tests",
                "-#",
                "[#a_tests]~[.],[#b_tests]~[.]",
                "--order",
                "rand",
                "--rng-seed",
                "1",
                "--shard-count",
                "4",
                "--shard-index",
                "1",
            ],
        )

    def test_build_catch2_command_supports_dual_console_and_teamcity_reporters(self):
        cmd = rts.build_catch2_command(
            Path("/bin/imcsim-tests"),
            shard_index=0,
            shard_count=2,
            console_log=Path("/tmp/shard_0.log"),
            stream_events=True,
        )
        self.assertEqual(
            cmd,
            [
                "/bin/imcsim-tests",
                "--reporter",
                "console::out=/tmp/shard_0.log",
                "--reporter",
                "TeamCity::out=-",
                "--order",
                "rand",
                "--rng-seed",
                "1",
                "--shard-count",
                "2",
                "--shard-index",
                "0",
            ],
        )

    def test_unescapes_and_parses_teamcity_start_and_finish_events(self):
        self.assertEqual(rts.unescape_teamcity_value("a|'b|[c|]||d|n"), "a'b[c]|d\n")

        started = rts.parse_teamcity_event(
            "##teamcity[testStarted name='OpAmp|'s |[gain|] check']"
        )
        self.assertEqual(started, rts.TestEvent(kind="started", name="OpAmp's [gain] check"))

        finished = rts.parse_teamcity_event(
            "##teamcity[testFinished name='Slow run' duration='12345']"
        )
        self.assertEqual(finished, rts.TestEvent(kind="finished", name="Slow run", duration_s=12.345))

        finished_no_dur = rts.parse_teamcity_event("##teamcity[testFinished name='Quick']")
        self.assertEqual(finished_no_dur, rts.TestEvent(kind="finished", name="Quick", duration_s=0.0))

        self.assertIsNone(rts.parse_teamcity_event("##teamcity[testSuiteStarted name='imcsim-tests']"))
        self.assertIsNone(rts.parse_teamcity_event("##teamcity[testStdOut name='x' out='hello']"))
        self.assertIsNone(rts.parse_teamcity_event("ERROR: AddressSanitizer: heap-use-after-free"))

    def test_formats_heartbeat_and_top_slowest_summaries(self):
        states = [
            rts.ShardProgress(completed_count=12, current_test="Heavy transient", current_test_started_at=10.0),
            rts.ShardProgress(completed_count=30, finished=True),
            rts.ShardProgress(completed_count=5, current_test=None),
        ]
        hb = rts.format_heartbeat_lines("core-backends", 3, states, now=40.0, suite_started_at=0.0)
        self.assertEqual(
            hb,
            [
                "    [core-backends heartbeat 40s] shard 1/3: 12 done, running 30s: Heavy transient",
                "    [core-backends heartbeat 40s] shard 3/3: 5 done, starting next test",
            ],
        )

        timings = [
            rts.TestTiming(duration_s=1.5, shard_index=2, name="Small"),
            rts.TestTiming(duration_s=42.25, shard_index=0, name="Huge"),
            rts.TestTiming(duration_s=9.0, shard_index=1, name="Medium"),
        ]
        summary = rts.format_top_slowest("core-backends", 4, timings, limit=2)
        self.assertEqual(
            summary,
            [
                "    Top 2 slowest test(s) in 'core-backends':",
                "        42.25s  [shard 1/4]  Huge",
                "         9.00s  [shard 2/4]  Medium",
            ],
        )
        self.assertEqual(rts.format_top_slowest("core-backends", 4, timings, limit=0), [])

    def test_worker_env_preserves_lsan_options_and_sets_gcov_prefix(self):
        with tempfile.TemporaryDirectory() as tmp:
            supp = Path(tmp) / "lsan_suppressions.txt"
            supp.write_text("leak:ngspice\n")
            env = rts.build_worker_env(
                {"LSAN_OPTIONS": "detect_leaks=1"},
                suppressions_file=supp,
                gcov_prefix=Path(tmp) / "worker_0",
            )
            self.assertEqual(env["LSAN_OPTIONS"], f"detect_leaks=1:suppressions={supp}")
            self.assertEqual(env["SDL_AUDIO_DRIVER"], "dummy")
            self.assertEqual(env["GCOV_PREFIX"], str(Path(tmp) / "worker_0"))
            self.assertEqual(env["GCOV_PREFIX_STRIP"], "0")

            custom_audio_env = rts.build_worker_env({"SDL_AUDIO_DRIVER": "pipewire"})
            self.assertEqual(custom_audio_env["SDL_AUDIO_DRIVER"], "pipewire")
