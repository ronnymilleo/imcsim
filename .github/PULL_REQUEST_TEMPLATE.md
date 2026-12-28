## Summary

<!--
Describe what changed and why for a reviewer who has not seen the conversation.
- Group bullets by layer when spanning modules (e.g. Nodalys, `app-core`, `app-gui`, tests/examples/docs).
- For release PRs (`develop` -> `main`), summarize the release highlights and merged PR numbers.
- Keep it concise; omit conversational history and co-authorship trailers.
-->

- ...

## Validation

<!--
List the exact checks run and their observed results; note any check skipped or deferred to CI.
Remove lines that do not apply to this PR.
-->

- Build and formatting: `cmake --build build` and `git diff --exit-code -- '*.cpp' '*.h'`
- Unit / integration tests:
  - `nodalys-tests` / `imcsim-tests` (list tags, pass/skip counts, and key measured physical values when relevant)
- Static analysis: `clang-tidy -p build -warnings-as-errors='*'` on modified/added `.cpp` files
- Architecture and docs checks (as applicable): `tools/include_layers.py --check`, `tools/class_diagram.py nodalys --check`, `tools/file_order_check.py nodalys`, `tools/doxygen_check.py`, `tools/markdown_check.py`, and `python -m unittest discover -s tools -p '*_tests.py'`

## Notes

<!-- Optional: mention relevant risks, limitations, or deferred platform checks; remove this section if not needed. -->
