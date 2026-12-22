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
MACRO_RE = re.compile(r"\\([A-Za-z]+)")
BLOCKQUOTE_PREFIX_RE = re.compile(r"^(?:\s*>\s*)+")
VALID_BEFORE_OPEN_DOLLAR = set(" \t([{|—–*,;:!?\"'“‘")
VALID_AFTER_CLOSE_DOLLAR = set(" \t.,;:!?)]}|—–*'\"”’")

DISALLOWED_MATHJAX_MACROS = frozenset(
    {
        "DeclareMathOperator",
        "bbox",
        "class",
        "cssId",
        "def",
        "edef",
        "gdef",
        "href",
        "htmlId",
        "let",
        "newcommand",
        "newenvironment",
        "operatorname",
        "providecommand",
        "renewcommand",
        "renewenvironment",
        "require",
        "style",
        "unicode",
        "url",
        "usepackage",
        "xdef",
    }
)

ALLOWED_MATHJAX_MACROS = frozenset(
    {
        "Delta", "Gamma", "Lambda", "Omega", "Phi", "Pi", "Psi", "Sigma", "Theta", "Upsilon", "Xi",
        "alpha", "beta", "chi", "delta", "epsilon", "eta", "gamma", "iota", "kappa", "lambda", "mu",
        "nu", "omega", "phi", "pi", "psi", "rho", "sigma", "tau", "theta", "upsilon", "varepsilon",
        "varphi", "varpi", "varrho", "varsigma", "vartheta", "xi", "zeta",
        "arccos", "arcsin", "arctan", "arg", "cos", "cosh", "cot", "coth", "csc", "deg", "det", "dim",
        "exp", "gcd", "hom", "inf", "ker", "lg", "lim", "liminf", "limsup", "ln", "log", "max", "min",
        "sec", "sin", "sinh", "sup", "tan", "tanh",
        "Im", "Re", "angle", "approx", "begin", "big", "bigl", "bigr", "Big", "Bigl", "Bigr",
        "boldsymbol", "bar", "cdots", "cdot", "circ", "ddots", "dfrac", "dot", "dots", "ell", "end",
        "equiv", "exists", "forall", "frac", "ge", "geq", "gg", "hat", "hbar", "iff", "implies", "in",
        "infty", "int", "lVert", "langle", "ldots", "le", "left", "leftarrow", "leftrightarrow", "leq",
        "ll", "Longleftrightarrow", "longrightarrow", "lvert", "mapsto", "mathbb", "mathbf", "mathcal",
        "mathit", "mathrm", "mathsf", "mathtt", "mid", "mp", "nabla", "ne", "neq", "notin", "overline",
        "parallel", "partial", "perp", "pm", "prod", "propto", "qquad", "quad", "rVert", "rangle",
        "right", "rightarrow", "rvert", "simeq", "sim", "sqrt", "subset", "subseteq", "sum", "supset",
        "supseteq", "text", "textbf", "textit", "tfrac", "tilde", "times", "to", "underline", "vdots",
        "vec", "vert", "Vert", "widehat", "widetilde",
    }
)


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


@dataclass(frozen=True)
class _LineContext:
    rel_path: str
    line_no: int
    raw_line: str
    clean_line: str
    is_table_row: bool
    underscore_count: int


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


def _find_code_span_end(line: str, start: int) -> int | None:
    """Returns the end offset of a backtick code span starting at `start`, or None if unclosed."""
    n = len(line)
    ticks = 0
    while start + ticks < n and line[start + ticks] == "`":
        ticks += 1
    marker = "`" * ticks
    close = line.find(marker, start + ticks)
    while close != -1 and close + ticks < n and line[close + ticks] == "`":
        close = line.find(marker, close + ticks + 1)
    return None if close == -1 else close + ticks


def _blank_inline_code(line: str) -> str:
    """Replaces non-math inline code spans with spaces while preserving character offsets."""
    chars = list(line)
    idx = 0
    n = len(line)
    while idx < n:
        if line[idx] != "`":
            idx += 1
            continue
        # Skip $`...`$ backtick-math spans; they are parsed as inline math later.
        if idx > 0 and line[idx - 1] == "$" and not _is_escaped(line, idx - 1):
            end_bt = line.find("`$", idx + 1)
            if end_bt != -1:
                idx = end_bt + 2
                continue
        end = _find_code_span_end(line, idx)
        if end is None:
            idx += 1
            continue
        for pos in range(idx, end):
            chars[pos] = " "
        idx = end
    return "".join(chars)


def _is_escaped(text: str, pos: int) -> bool:
    backslashes = 0
    idx = pos - 1
    while idx >= 0 and text[idx] == "\\":
        backslashes += 1
        idx -= 1
    return backslashes % 2 == 1


def _find_closing_dollar(line: str, start: int) -> int:
    close = start
    n = len(line)
    while close < n:
        if line[close] == "$" and not _is_escaped(line, close):
            if close + 1 < n and line[close + 1] == "$":
                close += 2
                continue
            return close
        close += 1
    return -1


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
        nxt = line[idx + 1] if idx + 1 < n else ""
        if nxt == "$":
            idx += 2
            continue
        if nxt == "`":
            close = line.find("`$", idx + 2)
            if close == -1:
                errors.append("unclosed backtick inline math delimiter '$`' on line")
                break
            spans.append(MathSpan(idx, close + 2, line[idx + 2 : close], is_backtick=True))
            idx = close + 2
            continue
        found = _find_closing_dollar(line, idx + 1)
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


def check_latex_macros(expr: str) -> list[str]:
    """Checks LaTeX macros against GitHub MathJax's disallowed and supported command sets."""
    errors: list[str] = []
    seen: set[str] = set()
    for name in MACRO_RE.findall(expr):
        if name in seen:
            continue
        seen.add(name)
        if name == "operatorname":
            errors.append("macro '\\operatorname' is not allowed by GitHub's MathJax (use \\mathrm{...} or \\text{...})")
        elif name in DISALLOWED_MATHJAX_MACROS:
            errors.append(f"macro '\\{name}' is not allowed by GitHub's MathJax")
        elif name not in ALLOWED_MATHJAX_MACROS:
            errors.append(
                f"unknown or unsupported LaTeX macro '\\{name}' (check for missing space or unsupported MathJax command)"
            )
    return errors


def _format_math_preview(expr: str) -> str:
    return expr if len(expr) <= 60 else f"{expr[:57]}..."


def _check_plain_dollar_boundaries(ctx: _LineContext, span: MathSpan) -> list[Violation]:
    issues: list[Violation] = []
    if span.start > 0:
        prev_ch = ctx.clean_line[span.start - 1]
        if prev_ch not in VALID_BEFORE_OPEN_DOLLAR:
            snippet = ctx.raw_line[max(0, span.start - 6) : min(len(ctx.raw_line), span.end + 4)]
            issues.append(
                Violation(
                    ctx.rel_path,
                    ctx.line_no,
                    f"character '{prev_ch}' directly before '$' may break GitHub math parsing; use $`...`$ or add space: {snippet}",
                )
            )
    if span.end < len(ctx.clean_line) and ctx.clean_line[span.end].isalnum():
        next_ch = ctx.clean_line[span.end]
        snippet = ctx.raw_line[max(0, span.start - 4) : min(len(ctx.raw_line), span.end + 6)]
        issues.append(
            Violation(
                ctx.rel_path,
                ctx.line_no,
                f"alphanumeric '{next_ch}' directly after '$' breaks GitHub math parsing; use $`...`$ or rewrite: {snippet}",
            )
        )
    return issues


def _check_plain_dollar_hazards(ctx: _LineContext, span: MathSpan) -> list[Violation]:
    # Plain $...$ is preprocessed by GitHub's cmark-gfm parser before MathJax runs.
    issues: list[Violation] = []
    expr = span.expr
    preview = _format_math_preview(expr)

    punct_escapes = sorted(set(BACKSLASH_PUNCT_RE.findall(expr)))
    if punct_escapes:
        joined = ", ".join(punct_escapes)
        issues.append(
            Violation(
                ctx.rel_path,
                ctx.line_no,
                f"GFM strips backslash escapes ({joined}) inside plain $...$; use $`...`$ instead: ${preview}$",
            )
        )

    rules = (
        (
            ctx.underscore_count >= 2 and bool(re.search(r"[}\])|]_", expr)),
            "underscore after closing delimiter inside plain $...$ risks GFM emphasis parsing; use $`...`$ instead",
        ),
        (expr.count("*") >= 2, "multiple '*' inside plain $...$ risk GFM emphasis parsing; use $`...`$"),
        (expr.count("~") >= 2, "multiple '~' inside plain $...$ risk GFM strikethrough parsing; use $`...`$"),
        (bool(HTML_LIKE_RE.search(expr)), "HTML-like tag inside plain $...$; use $`...`$"),
        ("," in expr or "(" in expr, "comma or '(' inside plain $...$ may break GitHub cmark-gfm math parsing; use $`...`$"),
        (ctx.raw_line.lstrip().startswith("#"), "plain $...$ in heading may fail on GitHub; use $`...`$"),
    )
    for triggered, msg in rules:
        if triggered:
            issues.append(Violation(ctx.rel_path, ctx.line_no, f"{msg}: ${preview}$"))

    issues.extend(_check_plain_dollar_boundaries(ctx, span))
    return issues


def _check_inline_math_span(ctx: _LineContext, span: MathSpan) -> list[Violation]:
    expr = span.expr
    if not expr:
        return [Violation(ctx.rel_path, ctx.line_no, "empty inline math delimiter")]

    issues: list[Violation] = []
    preview = _format_math_preview(expr)
    if expr[0].isspace() or expr[-1].isspace():
        issues.append(Violation(ctx.rel_path, ctx.line_no, f"whitespace adjacent to math delimiter: ${preview}$"))
    for msg in check_latex_balance(expr):
        issues.append(Violation(ctx.rel_path, ctx.line_no, f"{msg}: ${preview}$"))
    for msg in check_latex_macros(expr):
        issues.append(Violation(ctx.rel_path, ctx.line_no, f"{msg}: ${preview}$"))
    if ctx.is_table_row and "|" in expr:
        issues.append(
            Violation(
                ctx.rel_path,
                ctx.line_no,
                f"literal '|' inside math in table row breaks GFM tables (use \\lvert/\\rvert, \\lVert/\\rVert, \\vert, or \\mid): ${preview}$",
            )
        )
    if not span.is_backtick:
        issues.extend(_check_plain_dollar_hazards(ctx, span))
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


def _is_fence_close(stripped_bq: str, fence_marker: str) -> bool:
    stripped = stripped_bq.strip()
    return stripped.startswith(fence_marker) and stripped.strip(fence_marker[0]) == ""


def _check_line_inline_math(ctx: _LineContext) -> list[Violation]:
    spans, span_errors = _find_inline_math_spans(ctx.clean_line)
    issues = [Violation(ctx.rel_path, ctx.line_no, err) for err in span_errors]
    for span in spans:
        issues.extend(_check_inline_math_span(ctx, span))
    return issues


def _check_line_links(
    rel_path: str,
    line_no: int,
    raw_line: str,
    file_path: pathlib.Path,
    slug_cache: dict[pathlib.Path, set[str]],
) -> list[Violation]:
    issues: list[Violation] = []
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
            if target_file not in slug_cache:
                slug_cache[target_file] = extract_heading_slugs(target_file.read_text(encoding="utf-8"))
            if anchor.lower() not in slug_cache[target_file]:
                issues.append(Violation(rel_path, line_no, f"broken heading anchor -> {target}"))
    return issues


def _check_math_fence(rel_path: str, start_line: int, math_lines: list[str]) -> list[Violation]:
    body = "\n".join(math_lines)
    errors = [*check_latex_balance(body), *check_latex_macros(body)]
    return [Violation(rel_path, start_line, f"{msg} in ```math block") for msg in errors]


@dataclass
class _FenceState:
    in_fence: bool = False
    marker: str = ""
    lang: str = ""
    start_line: int = 0
    math_lines: list[str] | None = None

    def consume_line(self, rel_path: str, line_no: int, raw_line: str) -> tuple[bool, list[Violation]]:
        stripped_bq = _strip_blockquote_prefix(raw_line)
        if not self.in_fence:
            fence_match = FENCE_OPEN_RE.match(raw_line)
            if not fence_match:
                return False, []
            info = fence_match.group(3).strip()
            self.in_fence = True
            self.marker = fence_match.group(2)
            self.lang = info.split()[0].lower() if info else ""
            self.start_line = line_no
            self.math_lines = []
            return True, []
        if _is_fence_close(stripped_bq, self.marker):
            issues = _check_math_fence(rel_path, self.start_line, self.math_lines or []) if self.lang == "math" else []
            self.in_fence = False
            self.marker = ""
            self.lang = ""
            self.math_lines = []
            return True, issues
        if self.lang == "math":
            if self.math_lines is None:
                self.math_lines = []
            self.math_lines.append(stripped_bq)
        return True, []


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
    cache = slug_cache if slug_cache is not None else {}
    fence = _FenceState()
    in_dollar_display = False

    for line_no, raw_line in enumerate(lines, 1):
        consumed, fence_issues = fence.consume_line(rel_path, line_no, raw_line)
        if consumed:
            issues.extend(fence_issues)
            continue

        clean_line = _blank_inline_code(raw_line)
        if "$$" in clean_line:
            issues.append(Violation(rel_path, line_no, "display math uses '$$' delimiter; use a fenced ```math block instead"))
            if clean_line.count("$$") % 2 == 1:
                in_dollar_display = not in_dollar_display
            continue
        if in_dollar_display:
            continue

        # Count underscores in the non-code text of this line to detect CommonMark emphasis hazards.
        ctx = _LineContext(rel_path, line_no, raw_line, clean_line, TABLE_ROW_RE.match(raw_line) is not None, clean_line.count("_"))
        issues.extend(_check_line_inline_math(ctx))
        if file_path is not None and root is not None:
            issues.extend(_check_line_links(rel_path, line_no, raw_line, file_path, cache))

    if fence.in_fence:
        issues.append(Violation(rel_path, fence.start_line, f"unclosed fenced code block ({fence.marker})"))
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
