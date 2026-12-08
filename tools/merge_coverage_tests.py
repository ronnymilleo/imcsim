"""Tests for merge_coverage.py: shard discovery, .gcno preservation, and gcov-tool chaining."""

from pathlib import Path
import tempfile
import unittest
from unittest import mock

import merge_coverage as mc


class MergeCoverageTests(unittest.TestCase):
    def test_raises_when_no_gcda_files_exist(self):
        with tempfile.TemporaryDirectory() as tmp:
            empty = Path(tmp) / "empty"
            empty.mkdir()
            with self.assertRaises(RuntimeError):
                mc.merge_gcda_trees([empty], Path(tmp) / "dest")

    def test_single_shard_copies_gcda_and_preserves_existing_gcno(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            shard = root / "shard0"
            dest = root / "build"
            (shard / "app-core" / "CMakeFiles").mkdir(parents=True)
            (shard / "app-core" / "CMakeFiles" / "a.cpp.gcda").write_bytes(b"gcda-data")
            (dest / "app-core" / "CMakeFiles").mkdir(parents=True)
            gcno = dest / "app-core" / "CMakeFiles" / "a.cpp.gcno"
            gcno.write_bytes(b"gcno-data")

            count = mc.merge_gcda_trees([shard], dest)
            self.assertEqual(count, 1)
            self.assertEqual((dest / "app-core" / "CMakeFiles" / "a.cpp.gcda").read_bytes(), b"gcda-data")
            self.assertEqual(gcno.read_bytes(), b"gcno-data")

    def test_multiple_shards_chain_gcov_tool_merge_and_skip_empty_shards(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            shard0 = root / "shard0"
            shard1 = root / "shard1"
            shard_empty = root / "shard_empty"
            dest = root / "build"
            for shard, name in [(shard0, "a.cpp.gcda"), (shard1, "b.cpp.gcda")]:
                (shard / "sub").mkdir(parents=True)
                (shard / "sub" / name).write_bytes(b"raw")
            shard_empty.mkdir()

            recorded_cmds = []

            def fake_run(cmd, **_kwargs):
                recorded_cmds.append(cmd)
                out_dir = Path(cmd[cmd.index("-o") + 1])
                (out_dir / "sub").mkdir(parents=True, exist_ok=True)
                (out_dir / "sub" / "merged.gcda").write_bytes(b"merged")
                return mock.Mock(returncode=0)

            with mock.patch("merge_coverage.subprocess.run", side_effect=fake_run):
                count = mc.merge_gcda_trees([shard0, shard_empty, shard1], dest, gcov_tool="custom-gcov-tool")

            self.assertEqual(len(recorded_cmds), 1)
            self.assertEqual(recorded_cmds[0][:4], ["custom-gcov-tool", "merge", str(shard0), str(shard1)])
            self.assertEqual(count, 1)
            self.assertEqual((dest / "sub" / "merged.gcda").read_bytes(), b"merged")

    def test_resolve_gcda_roots_expands_downloaded_artifact_parent(self):
        with tempfile.TemporaryDirectory() as tmp:
            parent = Path(tmp) / "gcda-shards"
            for name in ["linux-coverage-gcda-nodalys", "linux-coverage-gcda-gui"]:
                sub = parent / name / "nodalys"
                sub.mkdir(parents=True)
                (sub / "x.gcda").write_bytes(b"1")

            resolved = mc.resolve_gcda_roots([parent])
            self.assertEqual([path.name for path in resolved], ["linux-coverage-gcda-gui", "linux-coverage-gcda-nodalys"])
