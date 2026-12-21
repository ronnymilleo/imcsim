"""Run Nodalys and imcsim test suites in parallel Catch2 shards across thematic domains."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

try:
    from merge_coverage import merge_gcda_trees
except ImportError:
    from tools.merge_coverage import merge_gcda_trees

EXAMPLES_STEMS = frozenset(
    {
        "examples_tests",
        "guitar_pedal_example_tests",
        "led_cube_example_tests",
        "ready_blocks_tests",
        "transient_chunks_tests",
        "backend_comparison_tests",
        "engine_cross_validation_tests",
    }
)

GUI_INCLUDE_RE = re.compile(
    r'^\s*#\s*include\s+"(?:analysis|base|canvas|overlays|plots|results|schematic|ui_elements|windows)/'
    r'|^\s*#\s*include\s+"(?:app_frame|application|theme|headless_imgui)\.h"',
    re.MULTILINE,
)


@dataclass(frozen=True)
class DiscoveredTests:
    """Runnable (non-hidden) Catch2 test cases and their source file stems."""

    count: int
    stems: frozenset[str]


@dataclass(frozen=True)
class ThematicPartition:
    """Three disjoint stem sets covering 100% of runnable imcsim-tests files."""

    examples: frozenset[str]
    gui: frozenset[str]
    core_backends: frozenset[str]


def extract_file_stem(file_path: str) -> str:
    """Extract the filename stem from either a POSIX or Windows path, matching Catch2's -# tag."""
    basename = file_path.replace("\\", "/").rsplit("/", 1)[-1]
    dot = basename.rfind(".")
    return basename if dot <= 0 else basename[:dot]


def parse_catch2_list_json(json_text: str) -> DiscoveredTests:
    """Parse Catch2 `--list-tests --reporter JSON --verbosity high` output, skipping hidden test cases."""
    payload = json.loads(json_text)
    tests = payload.get("listings", {}).get("tests", [])
    count = 0
    stems: set[str] = set()
    for test_case in tests:
        tags = test_case.get("tags", [])
        if any(isinstance(tag, str) and tag.startswith(".") for tag in tags):
            continue
        count += 1
        source_location = test_case.get("source-location") or {}
        filename = source_location.get("filename", "")
        if isinstance(filename, str) and filename.strip():
            stems.add(extract_file_stem(filename.strip()))
    return DiscoveredTests(count=count, stems=frozenset(stems))


def partition_imcsim_stems(stems: frozenset[str], tests_dir: Path) -> ThematicPartition:
    """Partition imcsim-tests stems into examples, gui, and core-backends without gaps or overlap."""
    examples: set[str] = set()
    gui: set[str] = set()
    core_backends: set[str] = set()

    for stem in sorted(stems):
        if stem in EXAMPLES_STEMS:
            examples.add(stem)
            continue
        cpp_path = tests_dir / f"{stem}.cpp"
        if cpp_path.is_file() and GUI_INCLUDE_RE.search(cpp_path.read_text(encoding="utf-8", errors="replace")):
            gui.add(stem)
            continue
        core_backends.add(stem)

    partition = ThematicPartition(
        examples=frozenset(examples),
        gui=frozenset(gui),
        core_backends=frozenset(core_backends),
    )
    total = len(partition.examples) + len(partition.gui) + len(partition.core_backends)
    if total != len(stems):
        raise RuntimeError(f"Partition mismatch: {total} != {len(stems)}")
    return partition


def resolve_executable(bin_dir: Path, base_name: str) -> Path:
    """Locate a test binary across POSIX and Windows executable suffixes."""
    candidates = [bin_dir / f"{base_name}.exe", bin_dir / base_name] if os.name == "nt" else [
        bin_dir / base_name,
        bin_dir / f"{base_name}.exe",
    ]
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError(f"Test executable '{base_name}' not found under {bin_dir}")


def build_worker_env(
    base_env: dict[str, str],
    suppressions_file: Path | None = None,
    gcov_prefix: Path | None = None,
) -> dict[str, str]:
    """Create an isolated worker environment with headless audio, LeakSanitizer suppressions and GCOV_PREFIX."""
    env = dict(base_env)
    env.setdefault("SDL_AUDIO_DRIVER", "dummy")
    if suppressions_file is not None and suppressions_file.is_file():
        supp_flag = f"suppressions={suppressions_file}"
        existing = env.get("LSAN_OPTIONS", "").strip()
        if "suppressions=" not in existing:
            env["LSAN_OPTIONS"] = f"{existing}:{supp_flag}" if existing else supp_flag
    if gcov_prefix is not None:
        env["GCOV_PREFIX"] = str(gcov_prefix)
        env["GCOV_PREFIX_STRIP"] = "0"
    return env


def build_catch2_command(
    binary: Path,
    shard_index: int,
    shard_count: int,
    filename_stems: frozenset[str] | None = None,
) -> list[str]:
    """Build a deterministic Catch2 invocation for one shard of a binary or filename-tag suite."""
    cmd = [str(binary)]
    if filename_stems is not None:
        if not filename_stems:
            raise ValueError("Cannot build a filename-tag suite command with zero stems.")
        tags_expr = ",".join(f"[#{stem}]" for stem in sorted(filename_stems))
        cmd.extend(["-#", tags_expr])
    cmd.extend(
        [
            "--order",
            "rand",
            "--rng-seed",
            "1",
            "--shard-count",
            str(shard_count),
            "--shard-index",
            str(shard_index),
        ]
    )
    return cmd


def _discover_binary_tests(binary: Path, stems: frozenset[str] | None = None) -> DiscoveredTests:
    cmd = [str(binary), "--list-tests", "--reporter", "JSON", "--verbosity", "high"]
    if stems is not None:
        cmd.extend(["-#", ",".join(f"[#{stem}]" for stem in sorted(stems))])
    proc = subprocess.run(cmd, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    return parse_catch2_list_json(proc.stdout)


def _find_worker_gcda_root(worker_root: Path, gcov_build_dir: Path) -> Path | None:
    candidates = [
        worker_root / os.path.abspath(str(gcov_build_dir)).lstrip("/\\"),
        worker_root / str(gcov_build_dir.resolve()).lstrip("/\\"),
    ]
    for candidate in candidates:
        if candidate.is_dir():
            return candidate
    return None


def _run_sharded_binary(
    label: str,
    binary: Path,
    workers: int,
    suppressions_file: Path | None,
    filename_stems: frozenset[str] | None = None,
    gcov_build_dir: Path | None = None,
    gcov_out: Path | None = None,
) -> float:
    discovered = _discover_binary_tests(binary, stems=filename_stems)
    if discovered.count == 0:
        raise RuntimeError(f"Suite '{label}' matched 0 runnable test cases.")

    shard_count = max(1, min(workers, discovered.count))
    print(f"==> Suite '{label}': {discovered.count} test cases across {shard_count} workers")
    start_all = time.monotonic()

    with tempfile.TemporaryDirectory(prefix=f"imcsim_gcov_{label}_") as gcov_tmp_name:
        gcov_tmp = Path(gcov_tmp_name)

        def run_one(shard_index: int) -> tuple[int, int, str, float]:
            worker_gcov_dir = (gcov_tmp / f"worker_{shard_index}") if gcov_out is not None else None
            if worker_gcov_dir is not None:
                worker_gcov_dir.mkdir(parents=True, exist_ok=True)
            cmd = build_catch2_command(binary, shard_index, shard_count, filename_stems=filename_stems)
            env = build_worker_env(os.environ, suppressions_file=suppressions_file, gcov_prefix=worker_gcov_dir)
            t0 = time.monotonic()
            proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env)
            return shard_index, proc.returncode, proc.stdout, time.monotonic() - t0

        with ThreadPoolExecutor(max_workers=shard_count) as pool:
            results = list(pool.map(run_one, range(shard_count)))

        failed = [res for res in results if res[1] != 0]
        for shard_index, returncode, output, elapsed in results:
            status = "PASS" if returncode == 0 else f"FAIL (rc={returncode})"
            print(f"    [{label} shard {shard_index + 1}/{shard_count}] {status} in {elapsed:.2f}s")
            if returncode != 0:
                print(output, file=sys.stderr, flush=True)

        if failed:
            raise RuntimeError(f"Suite '{label}' failed in {len(failed)}/{shard_count} shards.")

        if gcov_out is not None:
            if gcov_build_dir is None:
                raise ValueError("--gcov-build-dir is required when --gcov-out is specified.")
            worker_roots = []
            for shard_index in range(shard_count):
                gcda_root = _find_worker_gcda_root(gcov_tmp / f"worker_{shard_index}", gcov_build_dir)
                if gcda_root is not None:
                    worker_roots.append(gcda_root)
            copied = merge_gcda_trees(worker_roots, gcov_out)
            print(f"    Collected {copied} merged .gcda files into {gcov_out}")

    total_elapsed = time.monotonic() - start_all
    print(f"<== Suite '{label}' passed in {total_elapsed:.2f}s")
    return total_elapsed


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--suite",
        required=True,
        choices=["nodalys", "core-backends", "examples", "gui", "imcsim", "all"],
        help="Thematic suite to run.",
    )
    parser.add_argument("--bin-dir", required=True, type=Path, help="Directory containing test binaries.")
    parser.add_argument(
        "--repo-root",
        default=Path(__file__).resolve().parent.parent,
        type=Path,
        help="Repository root directory.",
    )
    parser.add_argument(
        "--workers",
        default=min(4, os.cpu_count() or 1),
        type=int,
        help="Maximum parallel Catch2 shard workers.",
    )
    parser.add_argument("--gcov-build-dir", type=Path, help="Build directory path embedded in .gcda paths.")
    parser.add_argument("--gcov-out", type=Path, help="Output directory for merged .gcda coverage files.")
    args = parser.parse_args(argv)

    suppressions = args.repo_root / "tests" / "lsan_suppressions.txt"

    if args.suite in {"nodalys", "all"}:
        nodalys_bin = resolve_executable(args.bin_dir, "nodalys-tests")
        _run_sharded_binary(
            label="nodalys",
            binary=nodalys_bin,
            workers=args.workers,
            suppressions_file=suppressions,
            gcov_build_dir=args.gcov_build_dir,
            gcov_out=args.gcov_out,
        )

    if args.suite in {"core-backends", "examples", "gui", "imcsim", "all"}:
        imcsim_bin = resolve_executable(args.bin_dir, "imcsim-tests")
        stems: frozenset[str] | None = None
        if args.suite in {"core-backends", "examples", "gui"}:
            all_imcsim = _discover_binary_tests(imcsim_bin)
            partition = partition_imcsim_stems(all_imcsim.stems, args.repo_root / "tests")
            suite_map = {
                "examples": partition.examples,
                "gui": partition.gui,
                "core-backends": partition.core_backends,
            }
            stems = suite_map[args.suite]

        _run_sharded_binary(
            label=args.suite if args.suite != "all" else "imcsim",
            binary=imcsim_bin,
            workers=args.workers,
            suppressions_file=suppressions,
            filename_stems=stems,
            gcov_build_dir=args.gcov_build_dir,
            gcov_out=args.gcov_out,
        )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
