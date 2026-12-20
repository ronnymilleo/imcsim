"""Tests for run_test_suite.py: Catch2 JSON parsing, thematic partitioning, and command building."""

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
                "[#a_tests],[#b_tests]",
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
