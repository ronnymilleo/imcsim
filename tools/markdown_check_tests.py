#!/usr/bin/env python3
"""Unit tests for tools/markdown_check.py."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import markdown_check as mc


class MarkdownCheckTests(unittest.TestCase):
    def test_rejects_single_and_multiline_dollar_display_math(self) -> None:
        text = "Intro.\n\n$$a = b + c$$\n\n$$\nx = 1\n$$\n"
        issues = mc.check_file_text("doc.md", text)
        self.assertEqual(len(issues), 3)
        self.assertTrue(all("```math" in issue.message for issue in issues))

    def test_accepts_fenced_math_blocks_and_checks_balance(self) -> None:
        valid = "```math\n\\mathbf{Y}_{k} = \\begin{bmatrix} a & b \\\\ c & d \\end{bmatrix}\n```\n"
        self.assertEqual(mc.check_file_text("doc.md", valid), [])

        unbalanced = "```math\n\\left( \\frac{a}{b} \n\\begin{bmatrix} 1 \\end{pmatrix}\n```\n"
        issues = mc.check_file_text("doc.md", unbalanced)
        messages = "\n".join(i.message for i in issues)
        self.assertIn("unbalanced \\left", messages)
        self.assertIn("mismatched \\end{pmatrix}", messages)

    def test_rejects_gfm_hazards_in_plain_inline_math(self) -> None:
        cases = [
            ("thin space", r"Value $x\,y$ here.", "backslash escapes"),
            ("negative space", r"Value $a\!b$ here.", "backslash escapes"),
            ("percent", r"Tolerance $0.1\%$ here.", "backslash escapes"),
            ("braces", r"Transform $\mathcal{F}\{x\}$ here.", "backslash escapes"),
            ("brace underscore emphasis", r"$\mathbf{Y}(j\omega)\mathbf{V} = \mathbf{I}_{\text{AC}}$ and $\mathbf{x}_{\text{DC}}$", "emphasis"),
            ("hyphen before dollar", "A high-$Q$ circuit.", "directly before '$'"),
            ("slash before dollar", "white/$1/f$ noise", "directly before '$'"),
            ("unit after dollar", r"Step 50 $\mu$s.", "directly after '$'"),
            ("multi star", "$a*b*c$", "multiple '*'"),
            ("html tag", "$a <b > c$", "HTML-like"),
            ("wrapped across lines", "($G_{\\text{eq}} =\nC/h$)", "unclosed inline math"),
        ]
        for label, line, expected in cases:
            with self.subTest(label=label):
                issues = mc.check_file_text("doc.md", line)
                self.assertTrue(
                    any(expected in issue.message for issue in issues),
                    f"Expected '{expected}' in {issues}",
                )

    def test_accepts_backtick_inline_math_with_gfm_characters(self) -> None:
        text = (
            r"high-$`Q`$, white/$`1/f`$, $`Z`$/$`Y`$, 50 $`\mu\text{s}`$, "
            r"$`x\,y`$, $`0.1\%`$, $`\mathcal{F}\{g_{rc}(t)\}`$, "
            r"$`\mathbf{Y}(j\omega)\mathbf{V} = \mathbf{I}_{\text{AC}}`$"
        )
        self.assertEqual(mc.check_file_text("doc.md", text), [])

    def test_rejects_table_pipe_even_in_backtick_math_and_allows_lvert(self) -> None:
        bad_plain = "| Col |\n| --- |\n| $|V_{DS}|$ |\n"
        bad_backtick = "| Col |\n| --- |\n| $`|V_{DS}|`$ |\n"
        good = "| Col |\n| --- |\n| $`\\lvert V_{DS} \\rvert`$ and $`\\lVert \\mathbf{A} \\rVert`$ |\n"
        self.assertTrue(any("GFM tables" in i.message for i in mc.check_file_text("doc.md", bad_plain)))
        self.assertTrue(any("GFM tables" in i.message for i in mc.check_file_text("doc.md", bad_backtick)))
        self.assertEqual(mc.check_file_text("doc.md", good), [])

    def test_checks_relative_links_and_heading_anchors(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root / "target.md").write_text("# Top Heading\n\n## Sub Section\n\n## Sub Section\n", encoding="utf-8")
            doc = root / "doc.md"
            text = (
                "[ok](target.md#sub-section)\n"
                "[dup](target.md#sub-section-1)\n"
                "[missing file](nope.md)\n"
                "[missing anchor](target.md#does-not-exist)\n"
            )
            issues = mc.check_file_text("doc.md", text, file_path=doc, root=root)
            self.assertEqual(len(issues), 2)
            self.assertIn("broken relative link -> nope.md", issues[0].message)
            self.assertIn("broken heading anchor -> target.md#does-not-exist", issues[1].message)

    def test_checks_docs_index_coverage_for_models(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root / "docs" / "models").mkdir(parents=True)
            (root / "README.md").write_text("[Docs](docs/README.md)\n", encoding="utf-8")
            (root / "docs" / "README.md").write_text("[Overview](models/overview.md)\n", encoding="utf-8")
            (root / "docs" / "models" / "overview.md").write_text("[Tubes](tubes.md)\n", encoding="utf-8")
            (root / "docs" / "models" / "tubes.md").write_text("# Tubes\n", encoding="utf-8")
            (root / "docs" / "orphan.md").write_text("# Orphan\n", encoding="utf-8")

            issues = mc.check_docs_index_coverage(root)
            messages = [i.format() for i in issues]
            self.assertTrue(any("docs/models/tubes.md" in m and "docs/README.md" in m for m in messages))
            self.assertTrue(any("docs/orphan.md" in m and "not linked" in m for m in messages))

    def test_checks_github_mathjax_macros(self) -> None:
        bad_inline = r"Softplus $`\operatorname{softplus}(u)`$ and $`\newcommand{\x}{1}`$"
        bad_fence = "```math\nE_1 = \\operatorname{softplus}(u)\n```\n"
        glued_macro = r"| Col |" + "\n| --- |\n" + r"| $`\left\lvertI_D\right\rvert`$ |" + "\n"
        good = "```math\nE_1 = \\mathrm{softplus}(u)\n```\n\n" + r"| $`\left\lvert I_D\right\rvert`$ |" + "\n"

        inline_msgs = "\n".join(i.message for i in mc.check_file_text("doc.md", bad_inline))
        self.assertIn("\\operatorname", inline_msgs)
        self.assertIn("\\newcommand", inline_msgs)
        fence_msgs = "\n".join(i.message for i in mc.check_file_text("doc.md", bad_fence))
        self.assertIn("\\operatorname", fence_msgs)
        glued_msgs = "\n".join(i.message for i in mc.check_file_text("doc.md", glued_macro))
        self.assertIn("\\lvertI", glued_msgs)
        self.assertEqual(mc.check_file_text("doc.md", good), [])


if __name__ == "__main__":
    unittest.main()
