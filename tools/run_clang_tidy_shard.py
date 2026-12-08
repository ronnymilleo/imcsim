"""Run clang-tidy across a deterministic shard of project entries in compile_commands.json."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

DEFAULT_FILTER_REGEX = r"/(app-core|app-gui|nodalys|tests)/|/main\.cpp$"


def select_shard_entries(
    entries: list[dict],
    filter_regex: str,
    shard_index: int,
    shard_count: int,
) -> tuple[list[dict], int]:
    """Filter, deduplicate, sort, and slice compile_commands.json entries for one shard."""
    if shard_count < 1:
        raise ValueError(f"shard_count must be >= 1, got {shard_count}")
    if not 0 <= shard_index < shard_count:
        raise ValueError(f"shard_index {shard_index} out of range [0, {shard_count})")

    pattern = re.compile(filter_regex)
    by_file: dict[str, dict] = {}
    for entry in entries:
        file_path = entry.get("file", "")
        normalized = file_path.replace("\\", "/")
        if pattern.search(normalized) and normalized not in by_file:
            by_file[normalized] = entry

    ordered = [by_file[key] for key in sorted(by_file)]
    return ordered[shard_index::shard_count], len(ordered)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", required=True, type=Path, help="Build directory containing compile_commands.json.")
    parser.add_argument("--shard-index", required=True, type=int, help="0-based index of this shard.")
    parser.add_argument("--shard-count", required=True, type=int, help="Total number of shards.")
    parser.add_argument("--jobs", default=os.cpu_count() or 1, type=int, help="Parallel clang-tidy jobs per shard.")
    parser.add_argument("--filter-regex", default=DEFAULT_FILTER_REGEX, help="Regex selecting project translation units.")
    parser.add_argument("--dry-run", action="store_true", help="Print shard counts without invoking run-clang-tidy.")
    args = parser.parse_args(argv)

    db_path = args.build_dir / "compile_commands.json"
    entries = json.loads(db_path.read_text(encoding="utf-8"))
    shard_entries, total_count = select_shard_entries(entries, args.filter_regex, args.shard_index, args.shard_count)
    print(f"Shard {args.shard_index}/{args.shard_count}: {len(shard_entries)} of {total_count} translation units")

    if args.dry_run or not shard_entries:
        return 0

    with tempfile.TemporaryDirectory(prefix=f"clang_tidy_shard_{args.shard_index}_") as tmp_dir:
        tmp_db = Path(tmp_dir) / "compile_commands.json"
        tmp_db.write_text(json.dumps(shard_entries), encoding="utf-8")
        proc = subprocess.run(
            ["run-clang-tidy", "-p", tmp_dir, "-quiet", "-j", str(args.jobs), "-warnings-as-errors=*"]
        )
        return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
