"""Tests for run_clang_tidy_shard.py: project filtering, deduplication, and disjoint sharding."""

import unittest

import run_clang_tidy_shard as tidy_shard


class RunClangTidyShardTests(unittest.TestCase):
    def test_select_shard_entries_filters_vendor_dedups_and_covers_all_files(self):
        entries = [
            {"file": "/repo/vendor/SDL/src/SDL.c", "command": "cc"},
            {"file": "/repo/app-core/circuit/circuit.cpp", "command": "cxx"},
            {"file": "/repo/app-core/circuit/circuit.cpp", "command": "cxx-dup"},
            {"file": "/repo/app-gui/app_frame.cpp", "command": "cxx"},
            {"file": "/repo/nodalys/src/solver.cpp", "command": "cxx"},
            {"file": "/repo/tests/circuit_tests.cpp", "command": "cxx"},
            {"file": "/repo/main.cpp", "command": "cxx"},
        ]

        seen: list[str] = []
        for idx in range(3):
            shard, total = tidy_shard.select_shard_entries(entries, tidy_shard.DEFAULT_FILTER_REGEX, idx, 3)
            self.assertEqual(total, 5)
            seen.extend(item["file"] for item in shard)

        self.assertEqual(
            sorted(seen),
            [
                "/repo/app-core/circuit/circuit.cpp",
                "/repo/app-gui/app_frame.cpp",
                "/repo/main.cpp",
                "/repo/nodalys/src/solver.cpp",
                "/repo/tests/circuit_tests.cpp",
            ],
        )

    def test_invalid_shard_bounds_raise_value_error(self):
        with self.assertRaises(ValueError):
            tidy_shard.select_shard_entries([], tidy_shard.DEFAULT_FILTER_REGEX, 3, 3)
        with self.assertRaises(ValueError):
            tidy_shard.select_shard_entries([], tidy_shard.DEFAULT_FILTER_REGEX, 0, 0)
