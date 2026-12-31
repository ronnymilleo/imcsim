"""Run Nodalys and imcsim test suites in parallel Catch2 shards across thematic domains."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import threading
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

TEAMCITY_PREFIX = "##teamcity["
TEAMCITY_UNESCAPE_MAP = {
    "'": "'",
    "n": "\n",
    "r": "\r",
    "[": "[",
    "]": "]",
    "|": "|",
}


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


@dataclass(frozen=True)
class TestEvent:
    """Parsed start or finish event emitted by Catch2's TeamCity reporter."""

    kind: str
    name: str
    duration_s: float | None = None


@dataclass(frozen=True)
class TestTiming:
    """Measured duration of one completed test case inside a shard."""

    duration_s: float
    shard_index: int
    name: str


@dataclass
class ShardProgress:
    """Live execution state of one shard worker, guarded by a shared lock."""

    completed_count: int = 0
    current_test: str | None = None
    current_test_started_at: float = 0.0
    finished: bool = False
    elapsed_s: float = 0.0
    returncode: int | None = None
    timings: list[TestTiming] = field(default_factory=list)
    extra_output: list[str] = field(default_factory=list)


def extract_file_stem(file_path: str) -> str:
    """Extract the filename stem from either a POSIX or Windows path, matching Catch2's -# tag."""
    basename = file_path.replace("\\", "/").rsplit("/", 1)[-1]
    dot = basename.rfind(".")
    return basename if dot <= 0 else basename[:dot]


def unescape_teamcity_value(value: str) -> str:
    """Decode TeamCity pipe-escaped attribute values in a single linear pass."""
    if "|" not in value:
        return value
    out: list[str] = []
    idx = 0
    length = len(value)
    while idx < length:
        ch = value[idx]
        if ch == "|" and idx + 1 < length:
            nxt = value[idx + 1]
            if nxt in TEAMCITY_UNESCAPE_MAP:
                out.append(TEAMCITY_UNESCAPE_MAP[nxt])
                idx += 2
                continue
        out.append(ch)
        idx += 1
    return "".join(out)


def _extract_teamcity_attr(body: str, key: str) -> str | None:
    """Extract a single-quoted TeamCity attribute value using linear scanning (ReDoS-free)."""
    token = f" {key}='"
    pos = body.find(token)
    if pos < 0:
        return None
    start = pos + len(token)
    idx = start
    length = len(body)
    while idx < length:
        ch = body[idx]
        if ch == "|":
            idx += 2
            continue
        if ch == "'":
            return unescape_teamcity_value(body[start:idx])
        idx += 1
    return None


def parse_teamcity_event(line: str) -> TestEvent | None:
    """Parse Catch2 TeamCity testStarted and testFinished messages, ignoring other lines."""
    stripped = line.strip()
    if not stripped.startswith(TEAMCITY_PREFIX) or not stripped.endswith("]"):
        return None
    body = stripped[len(TEAMCITY_PREFIX) : -1]
    space_idx = body.find(" ")
    if space_idx < 0:
        return None
    event_name = body[:space_idx]
    if event_name not in {"testStarted", "testFinished"}:
        return None
    attrs = body[space_idx:]
    name = _extract_teamcity_attr(attrs, "name")
    if name is None:
        return None
    if event_name == "testStarted":
        return TestEvent(kind="started", name=name)
    raw_duration = _extract_teamcity_attr(attrs, "duration")
    try:
        duration_s = float(raw_duration) / 1000.0 if raw_duration is not None else 0.0
    except ValueError:
        duration_s = 0.0
    return TestEvent(kind="finished", name=name, duration_s=duration_s)


def format_heartbeat_lines(
    label: str,
    shard_count: int,
    states: list[ShardProgress],
    now: float,
    suite_started_at: float,
) -> list[str]:
    """Format one heartbeat line for every shard that has not finished yet."""
    total_s = max(0.0, now - suite_started_at)
    lines: list[str] = []
    for idx, state in enumerate(states):
        if state.finished:
            continue
        if state.current_test is not None:
            run_s = max(0.0, now - state.current_test_started_at)
            lines.append(
                f"    [{label} heartbeat {total_s:.0f}s] shard {idx + 1}/{shard_count}: "
                f"{state.completed_count} done, running {run_s:.0f}s: {state.current_test}"
            )
        else:
            lines.append(
                f"    [{label} heartbeat {total_s:.0f}s] shard {idx + 1}/{shard_count}: "
                f"{state.completed_count} done, starting next test"
            )
    return lines


def format_top_slowest(
    label: str,
    shard_count: int,
    timings: list[TestTiming],
    limit: int,
) -> list[str]:
    """Format a descending table of the slowest completed test cases across all shards."""
    if limit <= 0 or not timings:
        return []
    slowest = sorted(timings, key=lambda item: (-item.duration_s, item.shard_index, item.name))[:limit]
    lines = [f"    Top {len(slowest)} slowest test(s) in '{label}':"]
    for item in slowest:
        lines.append(f"      {item.duration_s:7.2f}s  [shard {item.shard_index + 1}/{shard_count}]  {item.name}")
    return lines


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


def build_filename_tag_expr(filename_stems: frozenset[str]) -> str:
    """Build a Catch2 filename-tag filter that preserves exclusion of hidden `[.]` / `[.long]` tests."""
    if not filename_stems:
        raise ValueError("Cannot build a filename-tag suite command with zero stems.")
    return ",".join(f"[#{stem}]~[.]" for stem in sorted(filename_stems))


def build_catch2_command(
    binary: Path,
    shard_index: int,
    shard_count: int,
    filename_stems: frozenset[str] | None = None,
    console_log: Path | None = None,
    stream_events: bool = False,
) -> list[str]:
    """Build a deterministic Catch2 invocation for one shard of a binary or filename-tag suite."""
    cmd = [str(binary)]
    if filename_stems is not None:
        cmd.extend(["-#", build_filename_tag_expr(filename_stems)])
    if stream_events:
        if console_log is not None:
            cmd.extend(["--reporter", f"console::out={console_log}"])
        cmd.extend(["--reporter", "TeamCity::out=-"])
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
        cmd.extend(["-#", build_filename_tag_expr(stems)])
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


def _dump_shard_failure(console_log: Path, extra_output: list[str], lock: threading.Lock) -> None:
    chunks: list[str] = []
    if console_log.is_file():
        text = console_log.read_text(encoding="utf-8", errors="replace").strip()
        if text:
            chunks.append(text)
    if extra_output:
        chunks.append("".join(extra_output).strip())
    if chunks:
        with lock:
            print("\n".join(chunks), file=sys.stderr, flush=True)


@dataclass(frozen=True)
class _ShardRunContext:
    """Shared state and settings passed to parallel shard workers."""

    label: str
    binary: Path
    shard_count: int
    suppressions_file: Path | None
    filename_stems: frozenset[str] | None
    gcov_tmp: Path
    collect_gcov: bool
    slow_threshold_s: float
    states: list[ShardProgress]
    lock: threading.Lock


def _start_heartbeat(
    label: str,
    shard_count: int,
    states: list[ShardProgress],
    lock: threading.Lock,
    start_all: float,
    heartbeat_s: float,
) -> tuple[threading.Event, threading.Thread | None]:
    stop_heartbeat = threading.Event()
    if heartbeat_s <= 0.0:
        return stop_heartbeat, None

    def heartbeat_loop() -> None:
        while not stop_heartbeat.wait(heartbeat_s):
            with lock:
                for line in format_heartbeat_lines(label, shard_count, states, time.monotonic(), start_all):
                    print(line, flush=True)

    thread = threading.Thread(target=heartbeat_loop, daemon=True)
    thread.start()
    return stop_heartbeat, thread


def _record_teamcity_line(ctx: _ShardRunContext, shard_index: int, line: str) -> None:
    state = ctx.states[shard_index]
    event = parse_teamcity_event(line)
    if event is None:
        if not line.lstrip().startswith(TEAMCITY_PREFIX):
            with ctx.lock:
                state.extra_output.append(line)
        return
    if event.kind == "started":
        now = time.monotonic()
        with ctx.lock:
            state.current_test = event.name
            state.current_test_started_at = now
        return
    duration_s = event.duration_s or 0.0
    with ctx.lock:
        state.completed_count += 1
        state.current_test = None
        state.timings.append(TestTiming(duration_s=duration_s, shard_index=shard_index, name=event.name))
        if ctx.slow_threshold_s > 0.0 and duration_s >= ctx.slow_threshold_s:
            print(
                f"    [{ctx.label} shard {shard_index + 1}/{ctx.shard_count}] SLOW {duration_s:.2f}s: {event.name}",
                flush=True,
            )


def _run_shard_worker(ctx: _ShardRunContext, shard_index: int) -> tuple[int, int, Path, float]:
    worker_dir = ctx.gcov_tmp / f"worker_{shard_index}"
    worker_dir.mkdir(parents=True, exist_ok=True)
    worker_gcov_dir = worker_dir if ctx.collect_gcov else None
    console_log = ctx.gcov_tmp / f"shard_{shard_index}_console.log"
    cmd = build_catch2_command(
        ctx.binary,
        shard_index,
        ctx.shard_count,
        filename_stems=ctx.filename_stems,
        console_log=console_log,
        stream_events=True,
    )
    env = build_worker_env(os.environ, suppressions_file=ctx.suppressions_file, gcov_prefix=worker_gcov_dir)
    t0 = time.monotonic()
    proc = subprocess.Popen(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,
        env=env,
    )
    assert proc.stdout is not None
    for line in proc.stdout:
        _record_teamcity_line(ctx, shard_index, line)
    returncode = proc.wait()
    elapsed = time.monotonic() - t0
    state = ctx.states[shard_index]
    with ctx.lock:
        state.finished = True
        state.elapsed_s = elapsed
        state.returncode = returncode
        status = "PASS" if returncode == 0 else f"FAIL (rc={returncode})"
        print(
            f"    [{ctx.label} shard {shard_index + 1}/{ctx.shard_count}] "
            f"{status} in {elapsed:.2f}s ({state.completed_count} tests)",
            flush=True,
        )
    if returncode != 0:
        _dump_shard_failure(console_log, state.extra_output, ctx.lock)
    return shard_index, returncode, console_log, elapsed


def _collect_suite_gcov(
    gcov_tmp: Path,
    shard_count: int,
    gcov_build_dir: Path | None,
    gcov_out: Path,
) -> None:
    if gcov_build_dir is None:
        raise ValueError("--gcov-build-dir is required when --gcov-out is specified.")
    worker_roots = []
    for shard_index in range(shard_count):
        gcda_root = _find_worker_gcda_root(gcov_tmp / f"worker_{shard_index}", gcov_build_dir)
        if gcda_root is not None:
            worker_roots.append(gcda_root)
    copied = merge_gcda_trees(worker_roots, gcov_out)
    print(f"    Collected {copied} merged .gcda files into {gcov_out}", flush=True)


def _run_sharded_binary(
    label: str,
    binary: Path,
    workers: int,
    suppressions_file: Path | None,
    filename_stems: frozenset[str] | None = None,
    gcov_build_dir: Path | None = None,
    gcov_out: Path | None = None,
    slow_threshold_s: float = 5.0,
    heartbeat_s: float = 30.0,
    top_slowest: int = 15,
) -> float:
    discovered = _discover_binary_tests(binary, stems=filename_stems)
    if discovered.count == 0:
        raise RuntimeError(f"Suite '{label}' matched 0 runnable test cases.")

    shard_count = max(1, min(workers, discovered.count))
    print(f"==> Suite '{label}': {discovered.count} test cases across {shard_count} workers", flush=True)
    start_all = time.monotonic()

    lock = threading.Lock()
    states = [ShardProgress() for _ in range(shard_count)]
    stop_heartbeat, heartbeat_thread = _start_heartbeat(label, shard_count, states, lock, start_all, heartbeat_s)

    try:
        with tempfile.TemporaryDirectory(prefix=f"imcsim_gcov_{label}_") as gcov_tmp_name:
            ctx = _ShardRunContext(
                label=label,
                binary=binary,
                shard_count=shard_count,
                suppressions_file=suppressions_file,
                filename_stems=filename_stems,
                gcov_tmp=Path(gcov_tmp_name),
                collect_gcov=gcov_out is not None,
                slow_threshold_s=slow_threshold_s,
                states=states,
                lock=lock,
            )
            with ThreadPoolExecutor(max_workers=shard_count) as pool:
                results = list(pool.map(lambda idx: _run_shard_worker(ctx, idx), range(shard_count)))

            stop_heartbeat.set()
            if heartbeat_thread is not None:
                heartbeat_thread.join()

            all_timings = [item for state in states for item in state.timings]
            with lock:
                for line in format_top_slowest(label, shard_count, all_timings, top_slowest):
                    print(line, flush=True)

            failed = [res for res in results if res[1] != 0]
            if failed:
                raise RuntimeError(f"Suite '{label}' failed in {len(failed)}/{shard_count} shards.")

            if gcov_out is not None:
                _collect_suite_gcov(ctx.gcov_tmp, shard_count, gcov_build_dir, gcov_out)
    finally:
        stop_heartbeat.set()
        if heartbeat_thread is not None:
            heartbeat_thread.join()

    total_elapsed = time.monotonic() - start_all
    print(f"<== Suite '{label}' passed in {total_elapsed:.2f}s", flush=True)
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
    parser.add_argument(
        "--slow-threshold-seconds",
        default=5.0,
        type=float,
        help="Immediately log completed tests at or above this duration in seconds (<= 0 disables).",
    )
    parser.add_argument(
        "--heartbeat-seconds",
        default=30.0,
        type=float,
        help="Periodically log active shards and currently running tests (<= 0 disables).",
    )
    parser.add_argument(
        "--top-slowest",
        default=15,
        type=int,
        help="Number of slowest test cases to summarize at the end of each suite (<= 0 disables).",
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
            slow_threshold_s=args.slow_threshold_seconds,
            heartbeat_s=args.heartbeat_seconds,
            top_slowest=args.top_slowest,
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
            slow_threshold_s=args.slow_threshold_seconds,
            heartbeat_s=args.heartbeat_seconds,
            top_slowest=args.top_slowest,
        )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
