#!/usr/bin/env python3
"""Checks Markdown files for GitHub math rendering issues, broken links, and doc index coverage.

Enforces rules that keep documentation rendering cleanly on GitHub Flavored Markdown (cmark-gfm +
MathJax) and free of dead links:
  - Display math uses fenced ```math blocks, never $$ delimiters (single-line or multi-line).
  - Inline math ($...$ and $`...`$) stays on one line, has no leading/trailing spaces, and keeps
    balanced braces, \\left/\\right pairs, and \\begin/\\end environments.
  - Math inside Markdown table rows never uses literal | or \\| (use \\lvert/\\rvert, \\lVert/\\rVert,
    \\vert, or \\mid).
  - Plain $...$ inline math avoids constructs that GitHub's cmark-gfm mangles before MathJax runs
    (backslash-escaped Markdown punctuation, }_ emphasis hazards, repeated * or ~, HTML-like tags,
    and adjacent characters that break delimiter matching); use $`...`$ instead.
  - Relative links, images, and #heading anchors resolve to existing files and headings.
  - Every Markdown document under docs/ is linked from the documentation index or hub pages, and
    every docs/models/*.md file is linked from both docs/README.md and docs/models/overview.md.

With --github-api, also renders every file containing math via `gh api markdown` (mode=gfm) and
reports any leftover unrendered `$` or HTML tags leaked inside `<math-renderer>`.

Usage:
    python tools/markdown_check.py [--github-api] [path ...]
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import subprocess
import sys
from collections import Counter
from dataclasses import dataclass

PROJECT_ROOT = pathlib.Path(__file__).resolve().parent.parent

EXCLUDED_DIRS = {
    ".cache",
    ".claude",
    ".git",
    ".idea",
    ".nest",
    ".venv",
    ".vs",
    "node_modules",
    "out",
    "vendor",
}

BACKSLASH_PUNCT_RE = re.compile(r"\\[,!;:%{}\\|*_#&$]")
HTML_LIKE_RE = re.compile(r"<[A-Za-z/][^>]*>")
LINK_RE = re.compile(r"!?\[([^\]]*)\]\(([^)]+)\)")
HEADING_RE = re.compile(r"^#{1,6}\s+(.*?)\s*#*\s*$")
FENCE_OPEN_RE = re.compile(r"^(\s*(?:>\s*)*)(`{3,}|~{3,})(.*)$")
TABLE_ROW_RE = re.compile(r"^\s*(?:>\s*)*\|")
INLINE_CODE_RE = re.compile(r"(?<!\$)(`+)(?!`)(.*?)(?<!`)\1(?!`)(?!\$)")
ENV_TOKEN_RE = re.compile(r"\\(begin|end)\{([^{}]+)\}")
LEFT_RE = re.compile(r"\\left(?![A-Za-z])")
RIGHT_RE = re.compile(r"\\right(?![A-Za-z])")
BLOCKQUOTE_PREFIX_RE = re.compile(r"^(?:\s*>\s*)+")
VALID_BEFORE_OPEN_DOLLAR = set(" \t([{|—–*,;:!?\"'“‘")
VALID_AFTER_CLOSE_DOLLAR = set(" \t.,;:!?)]}|—–*'\"”’")


@dataclass(frozen=True)
class Violation:
    file: str
    line: int
    message: str

    def format(self) -> str:
        return f"{self.file}:{self.line}: {self.message}"


@dataclass(frozen=True)
class MathSpan:
    start: int
    end: int
    expr: str
    is_backtick: bool


def _is_excluded_path(rel_parts: tuple[str, ...]) -> bool:
    for part in rel_parts:
        if part in EXCLUDED_DIRS:
            return True
        if part.startswith("build") and part != "building.md":
            return True
        if part.startswith("cmake-build"):
            return True
    return False


def discover_markdown_files(root: pathlib.Path = PROJECT_ROOT) -> list[pathlib.Path]:
    """Returns sorted Markdown files under `root`, excluding vendored and build directories."""
    files: list[pathlib.Path] = []
    for path in sorted(root.rglob("*.md")):
        if not path.is_file():
            continue
        rel = path.relative_to(root)
        if _is_excluded_path(rel.parts):
            continue
        files.append(path)
    return files


def _strip_blockquote_prefix(line: str) -> str:
    return BLOCKQUOTE_PREFIX_RE.sub("", line)


def _blank_inline_code(line: str) -> str:
    """Replaces non-math inline code spans with spaces while preserving character offsets."""
    chars = list(line)
    idx = 0
    n = len(line)
    while idx < n:
        ch = line[idx]
        if ch == "`":
            # Skip $`...`$ backtick-math spans; they are parsed as inline math later.
            if idx > 0 and line[idx - 1] == "$" and (idx < 2 or line[idx - 2] != "\\"):
                end_bt = line.find("`$", idx + 1)
                if end_bt != -1:
                    idx = end_bt + 2
                    continue
            ticks = 0
            while idx + ticks < n and line[idx + ticks] == "`":
                ticks += 1
            marker = "`" * ticks
            close = line.find(marker, idx + ticks)
            while close != -1 and close + ticks < n and line[close + ticks] == "`":
                close = line.find(marker, close + ticks + 1)
            if close != -1:
                end = close + ticks
                for pos in range(idx, end):
                    chars[pos] = " "
                idx = end
                continue
            idx += ticks
            continue
        idx += 1
    return "".join(chars)


def _is_escaped(text: str, pos: int) -> bool:
    backslashes = 0
    idx = pos - 1
    while idx >= 0 and text[idx] == "\\":
        backslashes += 1
        idx -= 1
    return backslashes % 2 == 1


def _find_inline_math_spans(line: str) -> tuple[list[MathSpan], list[str]]:
    """Extracts inline math spans ($...$ and $`...`$) and unclosed-delimiter errors from one line."""
    spans: list[MathSpan] = []
    errors: list[str] = []
    idx = 0
    n = len(line)
    while idx < n:
        if line[idx] != "$" or _is_escaped(line, idx):
            idx += 1
            continue
        if idx + 1 < n and line[idx + 1] == "$":
            # Display $$ is reported separately.
            idx += 2
            continue
        if idx + 1 < n and line[idx + 1] == "`":
            close = line.find("`$", idx + 2)
            if close == -1:
                errors.append("unclosed backtick inline math delimiter '$`' on line")
                break
            spans.append(MathSpan(idx, close + 2, line[idx + 2 : close], is_backtick=True))
            idx = close + 2
            continue
        close = idx + 1
        found = -1
        while close < n:
            if line[close] == "$" and not _is_escaped(line, close):
                if close + 1 < n and line[close + 1] == "$":
                    close += 2
                    continue
                found = close
                break
            close += 1
        if found == -1:
            errors.append("unclosed inline math delimiter '$' on line (wrap on one line or escape \\$)")
            break
        spans.append(MathSpan(idx, found + 1, line[idx + 1 : found], is_backtick=False))
        idx = found + 1
    return spans, errors


def check_latex_balance(expr: str) -> list[str]:
    """Checks balanced `{}` braces, `\\left`/`\\right`, and `\\begin{}`/`\\end{}` in a LaTeX snippet."""
    errors: list[str] = []
    brace_depth = 0
    idx = 0
    n = len(expr)
    while idx < n:
        ch = expr[idx]
        if ch == "\\":
            idx += 2
            continue
        if ch == "{":
            brace_depth += 1
        elif ch == "}":
            brace_depth -= 1
            if brace_depth < 0:
                errors.append("unmatched '}' in LaTeX expression")
                brace_depth = 0
        idx += 1
    if brace_depth > 0:
        errors.append(f"unclosed '{{' in LaTeX expression ({brace_depth} missing '}}')")

    left_count = len(LEFT_RE.findall(expr))
    right_count = len(RIGHT_RE.findall(expr))
    if left_count != right_count:
        errors.append(f"unbalanced \\left ({left_count}) and \\right ({right_count})")

    stack: list[str] = []
    for match in ENV_TOKEN_RE.finditer(expr):
        kind, env = match.group(1), match.group(2).strip()
        if kind == "begin":
            stack.append(env)
        elif not stack:
            errors.append(f"unmatched \\end{{{env}}}")
        elif stack[-1] != env:
            errors.append(f"mismatched \\end{{{env}}} (expected \\end{{{stack[-1]}}})")
            stack.pop()
        else:
            stack.pop()
    for env in stack:
        errors.append(f"unclosed \\begin{{{env}}}")
    return errors


def _check_inline_math_span(
    rel_path: str,
    line_no: int,
    raw_line: str,
    clean_line: str,
    span: MathSpan,
    is_table_row: bool,
    line_underscore_count: int,
) -> list[Violation]:
    issues: list[Violation] = []
    expr = span.expr
    preview = expr if len(expr) <= 60 else f"{expr[:57]}..."

    if not expr:
        issues.append(Violation(rel_path, line_no, "empty inline math delimiter"))
        return issues

    if expr[0].isspace() or expr[-1].isspace():
        issues.append(Violation(rel_path, line_no, f"whitespace adjacent to math delimiter: ${preview}$"))

    for msg in check_latex_balance(expr):
        issues.append(Violation(rel_path, line_no, f"{msg}: ${preview}$"))

    if is_table_row and "|" in expr:
        issues.append(
            Violation(
                rel_path,
                line_no,
                f"literal '|' inside math in table row breaks GFM tables (use \\lvert/\\rvert, \\lVert/\\rVert, \\vert, or \\mid): ${preview}$",
            )
        )

    if span.is_backtick:
        return issues

    # Plain $...$ is preprocessed by GitHub's cmark-gfm parser before MathJax runs.
    punct_escapes = sorted(set(BACKSLASH_PUNCT_RE.findall(expr)))
    if punct_escapes:
        joined = ", ".join(punct_escapes)
        issues.append(
            Violation(
                rel_path,
                line_no,
                f"GFM strips backslash escapes ({joined}) inside plain $...$; use $`...`$ instead: ${preview}$",
            )
        )

    if line_underscore_count >= 2 and re.search(r"[}\])|]_", expr):
        issues.append(
            Violation(
                rel_path,
                line_no,
                f"underscore after closing delimiter inside plain $...$ risks GFM emphasis parsing; use $`...`$ instead: ${preview}$",
            )
        )

    if expr.count("*") >= 2:
        issues.append(
            Violation(rel_path, line_no, f"multiple '*' inside plain $...$ risk GFM emphasis parsing; use $`...`$: ${preview}$")
        )

    if expr.count("~") >= 2:
        issues.append(
            Violation(
                rel_path,
                line_no,
                f"multiple '~' inside plain $...$ risk GFM strikethrough parsing; use $`...`$: ${preview}$",
            )
        )

    if HTML_LIKE_RE.search(expr):
        issues.append(Violation(rel_path, line_no, f"HTML-like tag inside plain $...$; use $`...`$: ${preview}$"))

    if "," in expr or "(" in expr:
        issues.append(
            Violation(
                rel_path,
                line_no,
                f"comma or '(' inside plain $...$ may break GitHub cmark-gfm math parsing; use $`...`$: ${preview}$",
            )
        )

    if raw_line.lstrip().startswith("#"):
        issues.append(
            Violation(rel_path, line_no, f"plain $...$ in heading may fail on GitHub; use $`...`$: ${preview}$")
        )

    if span.start > 0:
        prev_ch = clean_line[span.start - 1]
        if prev_ch not in VALID_BEFORE_OPEN_DOLLAR:
            issues.append(
                Violation(
                    rel_path,
                    line_no,
                    f"character '{prev_ch}' directly before '$' may break GitHub math parsing; use $`...`$ or add space: {raw_line[max(0, span.start - 6) : min(len(raw_line), span.end + 4)]}",
                )
            )

    if span.end < len(clean_line):
        next_ch = clean_line[span.end]
        if next_ch.isalnum():
            issues.append(
                Violation(
                    rel_path,
                    line_no,
                    f"alphanumeric '{next_ch}' directly after '$' breaks GitHub math parsing; use $`...`$ or rewrite: {raw_line[max(0, span.start - 4) : min(len(raw_line), span.end + 6)]}",
                )
            )

    return issues


def github_slug(heading: str) -> str:
    """Computes the GitHub-style anchor slug for a Markdown heading."""
    s = re.sub(r"`([^`]*)`", r"\1", heading)
    s = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", s)
    s = re.sub(r"\$`([^`]*)`\$", r"\1", s)
    s = re.sub(r"\$([^$]*)\$", r"\1", s)
    s = re.sub(r"<[^>]+>", "", s)
    s = s.lower().strip()
    out: list[str] = []
    for ch in s:
        if ch.isalnum() or ch in (" ", "-", "_"):
            out.append(ch)
    slug = "".join(out).replace(" ", "-")
    return slug


def extract_heading_slugs(text: str) -> set[str]:
    """Returns all GitHub-style anchor slugs for headings in a Markdown document."""
    slugs: set[str] = set()
    counts: Counter[str] = Counter()
    in_fence = False
    fence_marker = ""
    for raw_line in text.splitlines():
        line = _strip_blockquote_prefix(raw_line)
        fence_match = FENCE_OPEN_RE.match(line)
        if not in_fence and fence_match:
            in_fence = True
            fence_marker = fence_match.group(2)
            continue
        if in_fence:
            if line.strip().startswith(fence_marker):
                in_fence = False
                fence_marker = ""
            continue
        match = HEADING_RE.match(line)
        if not match:
            continue
        base = github_slug(match.group(1))
        if not base:
            continue
        idx = counts[base]
        counts[base] += 1
        slugs.add(base if idx == 0 else f"{base}-{idx}")
    return slugs


def _iter_links(line: str) -> list[str]:
    clean = _blank_inline_code(line)
    # Remove $`...`$ spans so brackets inside math are not mistaken for links.
    clean = re.sub(r"\$`[^`]*`\$", lambda m: " " * len(m.group(0)), clean)
    targets: list[str] = []
    for match in LINK_RE.finditer(clean):
        raw_target = match.group(2).strip()
        if not raw_target:
            continue
        if raw_target.startswith("<") and ">" in raw_target:
            target = raw_target[1 : raw_target.index(">")].strip()
        else:
            target = raw_target.split()[0]
        targets.append(target)
    return targets


def check_file_text(
    rel_path: str,
    text: str,
    file_path: pathlib.Path | None = None,
    root: pathlib.Path | None = None,
    slug_cache: dict[pathlib.Path, set[str]] | None = None,
) -> list[Violation]:
    """Checks math syntax, GFM hazards, and relative links/anchors in a single Markdown document."""
    issues: list[Violation] = []
    lines = text.splitlines()
    in_fence = False
    fence_marker = ""
    fence_lang = ""
    fence_start_line = 0
    math_fence_lines: list[str] = []
    in_dollar_display = False

    for line_no, raw_line in enumerate(lines, 1):
        stripped_bq = _strip_blockquote_prefix(raw_line)
        fence_match = FENCE_OPEN_RE.match(raw_line)

        if not in_fence and fence_match:
            in_fence = True
            fence_marker = fence_match.group(2)
            fence_lang = fence_match.group(3).strip().split()[0].lower() if fence_match.group(3).strip() else ""
            fence_start_line = line_no
            math_fence_lines = []
            continue

        if in_fence:
            if stripped_bq.strip().startswith(fence_marker) and stripped_bq.strip().strip(fence_marker[0]) == "":
                if fence_lang == "math":
                    math_body = "\n".join(math_fence_lines)
                    for msg in check_latex_balance(math_body):
                        issues.append(Violation(rel_path, fence_start_line, f"{msg} in ```math block"))
                in_fence = False
                fence_marker = ""
                fence_lang = ""
                math_fence_lines = []
            elif fence_lang == "math":
                math_fence_lines.append(stripped_bq)
            continue

        clean_line = _blank_inline_code(raw_line)

        if "$$" in clean_line:
            issues.append(
                Violation(
                    rel_path,
                    line_no,
                    "display math uses '$$' delimiter; use a fenced ```math block instead",
                )
            )
            if clean_line.count("$$") % 2 == 1:
                in_dollar_display = not in_dollar_display
            continue

        if in_dollar_display:
            continue

        is_table_row = TABLE_ROW_RE.match(raw_line) is not None
        spans, span_errors = _find_inline_math_spans(clean_line)
        for err in span_errors:
            issues.append(Violation(rel_path, line_no, err))

        # Count underscores in the non-code text of this line to detect CommonMark emphasis hazards.
        line_underscore_count = clean_line.count("_")
        for span in spans:
            issues.extend(
                _check_inline_math_span(
                    rel_path,
                    line_no,
                    raw_line,
                    clean_line,
                    span,
                    is_table_row,
                    line_underscore_count,
                )
            )

        if file_path is not None and root is not None:
            for target in _iter_links(raw_line):
                if target.startswith(("http://", "https://", "mailto:")):
                    continue
                # HTML_EXTRA_FILES copies class_diagram.html next to index.html inside out/doxygen/html/.
                if rel_path.startswith("docs/doxygen/") and target == "class_diagram.html":
                    continue
                path_part, sep, anchor = target.partition("#")
                target_file = file_path if not path_part else (file_path.parent / path_part).resolve()
                if not target_file.exists():
                    issues.append(Violation(rel_path, line_no, f"broken relative link -> {target}"))
                    continue
                if sep and anchor and target_file.suffix.lower() == ".md":
                    cache = slug_cache if slug_cache is not None else {}
                    if target_file not in cache:
                        cache[target_file] = extract_heading_slugs(target_file.read_text(encoding="utf-8"))
                    if anchor.lower() not in cache[target_file]:
                        issues.append(Violation(rel_path, line_no, f"broken heading anchor -> {target}"))

    if in_fence:
        issues.append(Violation(rel_path, fence_start_line, f"unclosed fenced code block ({fence_marker})"))
    if in_dollar_display:
        issues.append(Violation(rel_path, len(lines), "unclosed '$$' display math block"))
    return issues


def _collect_linked_docs(source_path: pathlib.Path, root: pathlib.Path) -> set[pathlib.Path]:
    linked: set[pathlib.Path] = set()
    if not source_path.is_file():
        return linked
    in_fence = False
    fence_marker = ""
    for raw_line in source_path.read_text(encoding="utf-8").splitlines():
        fence_match = FENCE_OPEN_RE.match(raw_line)
        if not in_fence and fence_match:
            in_fence = True
            fence_marker = fence_match.group(2)
            continue
        if in_fence:
            stripped_bq = _strip_blockquote_prefix(raw_line)
            if stripped_bq.strip().startswith(fence_marker) and stripped_bq.strip().strip(fence_marker[0]) == "":
                in_fence = False
                fence_marker = ""
            continue
        for target in _iter_links(raw_line):
            if target.startswith(("http://", "https://", "mailto:", "#")):
                continue
            path_part, _, _ = target.partition("#")
            if not path_part:
                continue
            resolved = (source_path.parent / path_part).resolve()
            try:
                resolved.relative_to(root.resolve())
            except ValueError:
                continue
            linked.add(resolved)
    return linked


def check_docs_index_coverage(root: pathlib.Path = PROJECT_ROOT) -> list[Violation]:
    """Ensures every doc under docs/ is linked from index/hub pages and docs/models/*.md is indexed."""
    issues: list[Violation] = []
    docs_dir = root / "docs"
    if not docs_dir.is_dir():
        return issues

    hub_candidates: list[pathlib.Path] = [
        root / "README.md",
        docs_dir / "README.md",
        docs_dir / "models" / "overview.md",
        docs_dir / "nodalys" / "README.md",
    ]
    guide_dir = docs_dir / "guide"
    if guide_dir.is_dir():
        hub_candidates.extend(sorted(guide_dir.glob("*.md")))

    all_linked: set[pathlib.Path] = set()
    for hub in hub_candidates:
        all_linked.update(_collect_linked_docs(hub, root))

    docs_readme_links = _collect_linked_docs(docs_dir / "README.md", root)
    models_overview_links = _collect_linked_docs(docs_dir / "models" / "overview.md", root)

    for doc_path in sorted(docs_dir.rglob("*.md")):
        rel = doc_path.relative_to(root).as_posix()
        if rel == "docs/README.md" or rel.startswith("docs/doxygen/"):
            continue
        resolved = doc_path.resolve()
        if resolved not in all_linked:
            issues.append(Violation(rel, 1, "documentation page is not linked from README.md, docs/README.md, or any hub page"))
        if doc_path.parent == docs_dir / "models" and doc_path.name != "overview.md":
            if (docs_dir / "README.md").is_file() and resolved not in docs_readme_links:
                issues.append(Violation(rel, 1, "model documentation page is not linked from docs/README.md"))
            if (docs_dir / "models" / "overview.md").is_file() and resolved not in models_overview_links:
                issues.append(Violation(rel, 1, "model documentation page is not linked from docs/models/overview.md"))
    return issues


def check_with_github_api(files: list[pathlib.Path], root: pathlib.Path = PROJECT_ROOT) -> list[Violation]:
    """Renders files containing math via `gh api markdown` and reports unrendered `$` or broken math tags."""
    issues: list[Violation] = []
    for path in files:
        text = path.read_text(encoding="utf-8")
        if "$" not in text and "```math" not in text:
            continue
        rel = path.relative_to(root).as_posix()
        payload = json.dumps({"text": text, "mode": "gfm", "context": "ronnymilleo/imcsim"})
        proc = subprocess.run(
            ["gh", "api", "markdown", "-X", "POST", "--input", "-"],
            input=payload,
            text=True,
            capture_output=True,
            check=False,
        )
        if proc.returncode != 0:
            issues.append(Violation(rel, 1, f"gh api markdown failed: {proc.stderr.strip()}"))
            continue
        html = proc.stdout
        for match in re.finditer(r"<math-renderer[^>]*>(.*?)</math-renderer>", html, flags=re.DOTALL):
            inner = match.group(1)
            if re.search(r"<[a-zA-Z/][^>]*>", inner):
                issues.append(Violation(rel, 1, f"HTML tag leaked inside <math-renderer>: {inner[:100]}"))
        stripped = re.sub(r"<math-renderer[^>]*>.*?</math-renderer>", "", html, flags=re.DOTALL)
        stripped = re.sub(r"<pre[^>]*>.*?</pre>", "", stripped, flags=re.DOTALL)
        stripped = re.sub(r"<code[^>]*>.*?</code>", "", stripped, flags=re.DOTALL)
        for line in stripped.splitlines():
            clean = re.sub(r"<[^>]+>", "", line).strip()
            if "$" in clean:
                issues.append(Violation(rel, 1, f"unrendered '$' on GitHub: {clean[:120]}"))
    return issues


def _resolve_targets(targets: list[str], root: pathlib.Path) -> list[pathlib.Path]:
    if not targets:
        return discover_markdown_files(root)
    files: list[pathlib.Path] = []
    for raw in targets:
        candidate = pathlib.Path(raw)
        path = candidate if candidate.is_absolute() else (root / candidate)
        if path.is_file() and path.suffix.lower() == ".md":
            files.append(path.resolve())
        elif path.is_dir():
            files.extend(p.resolve() for p in discover_markdown_files(path))
    return sorted(set(files))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Check Markdown documentation for GitHub math rendering issues, broken links, and index coverage."
    )
    parser.add_argument("--github-api", action="store_true", help="Also verify math rendering via `gh api markdown`.")
    parser.add_argument("paths", nargs="*", help="Markdown files or directories to check (default: all repo docs).")
    args = parser.parse_args(argv)

    files = _resolve_targets(args.paths, PROJECT_ROOT)
    slug_cache: dict[pathlib.Path, set[str]] = {}
    violations: list[Violation] = []
    for file_path in files:
        try:
            rel = file_path.relative_to(PROJECT_ROOT).as_posix()
        except ValueError:
            rel = str(file_path)
        text = file_path.read_text(encoding="utf-8")
        violations.extend(check_file_text(rel, text, file_path=file_path, root=PROJECT_ROOT, slug_cache=slug_cache))

    if not args.paths:
        violations.extend(check_docs_index_coverage(PROJECT_ROOT))

    if args.github_api:
        violations.extend(check_with_github_api(files, PROJECT_ROOT))

    if not violations:
        print(f"OK: 0 Markdown or math rendering issues across {len(files)} file(s).")
        return 0

    print(f"FAIL: {len(violations)} Markdown issue(s) across {len(files)} file(s):")
    for violation in violations:
        print(f"  {violation.format()}")
    return 1


if __name__ == "__main__":
    sys.exit(main())
