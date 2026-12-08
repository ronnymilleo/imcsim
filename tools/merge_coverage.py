"""Merge gcov .gcda directory trees produced by parallel test workers and CI shards."""

from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile
from typing import Iterable


def _copy_gcda_tree(source_dir: Path, dest_dir: Path) -> int:
    """Copy all .gcda files from source_dir into dest_dir, preserving relative paths."""
    copied = 0
    for gcda in source_dir.rglob("*.gcda"):
        relative = gcda.relative_to(source_dir)
        target = dest_dir / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(gcda, target)
        copied += 1
    return copied


def _has_gcda(directory: Path) -> bool:
    return directory.is_dir() and any(directory.rglob("*.gcda"))


def merge_gcda_trees(source_dirs: Iterable[Path], dest_dir: Path, gcov_tool: str = "gcov-tool") -> int:
    """Merge .gcda trees from source_dirs into dest_dir using gcov-tool, returning copied file count."""
    active = [Path(directory) for directory in source_dirs if _has_gcda(Path(directory))]
    if not active:
        raise RuntimeError("No .gcda files found in any coverage shard.")

    dest_dir = Path(dest_dir)
    if len(active) == 1:
        return _copy_gcda_tree(active[0], dest_dir)

    with tempfile.TemporaryDirectory(prefix="imcsim_gcda_merge_") as tmp_name:
        tmp_root = Path(tmp_name)
        current = active[0]
        for index, nxt in enumerate(active[1:]):
            out_dir = tmp_root / f"step_{index}"
            subprocess.run(
                [gcov_tool, "merge", str(current), str(nxt), "-o", str(out_dir)],
                check=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            current = out_dir
        return _copy_gcda_tree(current, dest_dir)


def resolve_gcda_roots(roots: Iterable[Path]) -> list[Path]:
    """Expand a single parent directory (such as downloaded artifact roots) into its shard subdirectories."""
    root_list = [Path(root) for root in roots]
    if len(root_list) == 1 and root_list[0].is_dir():
        children = sorted(entry for entry in root_list[0].iterdir() if entry.is_dir())
        if children and any(_has_gcda(child) for child in children):
            # When the single directory holds artifact folders rather than CMake build outputs, use its children.
            if not any(child.name in {"CMakeFiles", "app-core", "app-gui", "nodalys", "tests"} for child in children):
                return children
    return root_list


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", required=True, type=Path, help="Build directory containing .gcno files.")
    parser.add_argument(
        "--gcda-roots",
        required=True,
        nargs="+",
        type=Path,
        help="Shard directories or a parent folder containing downloaded shard directories.",
    )
    parser.add_argument("--gcov-tool", default="gcov-tool", help="Path to gcov-tool executable.")
    args = parser.parse_args(argv)

    shard_dirs = resolve_gcda_roots(args.gcda_roots)
    count = merge_gcda_trees(shard_dirs, args.build_dir, gcov_tool=args.gcov_tool)
    print(f"Merged {count} .gcda files from {len(shard_dirs)} coverage shards into {args.build_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
