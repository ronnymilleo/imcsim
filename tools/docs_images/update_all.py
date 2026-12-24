#!/usr/bin/env python3
"""Regenerates documentation screenshots offscreen via imcsim --capture-screenshots.

Works identically on macOS, Linux and Windows without opening an OS window or
requiring an external window manager, OCR tool or image editor.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys


def find_imcsim_binary(repo_root: Path) -> Path:
    env_bin = os.environ.get("IMCSIM_BIN")
    if env_bin:
        candidate = Path(env_bin)
        if candidate.is_file():
            return candidate
        raise FileNotFoundError(f"IMCSIM_BIN does not exist: {candidate}")

    candidates: list[Path] = []
    for config in ("release", "debug", "Release", "Debug"):
        bin_dir = repo_root / "out" / config / "bin"
        candidates.extend(
            [
                bin_dir / "imcsim",
                bin_dir / "imcsim.exe",
                bin_dir / "imcsim.app" / "Contents" / "MacOS" / "imcsim",
            ]
        )

    existing = [path for path in candidates if path.is_file()]
    if not existing:
        raise FileNotFoundError(
            "Could not find a built imcsim binary under out/{release,debug}/bin; build imcsim or set IMCSIM_BIN."
        )
    return max(existing, key=lambda path: path.stat().st_mtime)


def main() -> int:
    tools_dir = Path(__file__).resolve().parent
    repo_root = tools_dir.parent.parent
    default_manifest = tools_dir / "shots.json"

    parser = argparse.ArgumentParser(description="Capture imcsim documentation screenshots offscreen.")
    parser.add_argument(
        "--manifest",
        type=Path,
        default=default_manifest,
        help="Path to the screenshot manifest JSON (default: tools/docs_images/shots.json).",
    )
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=None,
        help="Optional directory overriding the manifest output_dir.",
    )
    parser.add_argument(
        "--only",
        type=str,
        default="",
        help="Substring filter matching shot names or output filenames.",
    )
    args = parser.parse_args()

    try:
        binary = find_imcsim_binary(repo_root)
    except FileNotFoundError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    cmd = [str(binary), "--capture-screenshots", str(args.manifest)]
    if args.output_dir is not None:
        cmd.extend(["--output-dir", str(args.output_dir)])
    if args.only:
        cmd.extend(["--only", args.only])

    env = os.environ.copy()
    env.setdefault("SDL_AUDIO_DRIVER", "dummy")
    print(f"Using binary: {binary}")
    result = subprocess.run(cmd, env=env, check=False)
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
