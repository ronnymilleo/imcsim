# Contributing to imcsim

Thank you for contributing to **imcsim**! By participating in this repository, you agree to follow our
[Code of Conduct](CODE_OF_CONDUCT.md). All contributions are licensed under the project's `GPL-3.0-or-later`
[LICENSE](LICENSE).

## Reporting Bugs & Requesting Features

- Use the [issue templates](.github/ISSUE_TEMPLATE/config.yml) when opening a new issue:
  - **Bug report**: include your `imcsim` version, operating system/graphics backend, simulation engine (`Nodalys` or
    `ngspice`), and clear steps to reproduce. For simulation bugs, please attach a minimal `.imcsim` schematic or
    SPICE netlist.
  - **Feature or component request**: describe the use case, proposed behavior, and any relevant datasheets or
    references (for example, SPICE models or published device papers).

## Development Workflow

- Branch from and target **`develop`** for pull requests (`main` receives release PRs from `develop`).
- Use descriptive branch names such as `dev/<feature>` (for example, `dev/charge_pump`).
- Keep commits small and focused on one topic. Write imperative, sentence-case commit subjects without a trailing
  period or type prefixes (`Add ...`, `Fix ...`, `Document ...`). Do not add `Co-Authored-By:` or generated-with
  trailers.
- Follow the [pull request template](.github/PULL_REQUEST_TEMPLATE.md) when opening a PR, summarizing what changed
  and listing the exact checks you ran.

## Building & Testing

See [Building from Source & Packaging](docs/building.md) for platform prerequisites (Linux, macOS, Windows),
submodule initialization, and build instructions. To understand module boundaries before changing code, see
[Architecture](docs/architecture.md).

Run the relevant test suites before opening a pull request:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

For faster parallel runs by suite (`nodalys`, `core-backends`, `examples`, `gui`, `imcsim`, or `all`):

```sh
python tools/run_test_suite.py --suite all --bin-dir out/debug/bin
```

Every change in behavior should include new or updated Catch2 tests in the matching `<module>_tests.cpp` file.

## Code & Documentation Standards

- **C++23** compiled with strict warnings; CI builds with warnings as errors.
- **Formatting**: run `clang-format` via the `format` build target (or `clang-format -i` on modified files). CI fails
  if formatting changes any `.cpp` or `.h` file.
- **Static analysis**: CI runs `clang-tidy -p build -warnings-as-errors='*'` using the repository's `.clang-tidy`
  rules.
- **Doxygen**: public APIs and exported headers follow the repository's Doxygen style, placing function/method
  documentation in `.cpp` files next to their definitions (pure virtual methods and standalone public headers stay
  documented in headers).
- **Architecture & documentation checks**: CI runs the following Python checks (use the project virtual environment):

```sh
python -m unittest discover -s tools -p '*_tests.py'
python tools/include_layers.py --check
python tools/class_diagram.py nodalys --check
python tools/file_order_check.py nodalys
python tools/doxygen_check.py
python tools/markdown_check.py
```

## Dependencies

Third-party libraries are vendored as git submodules under `vendor/` pinned to a tag or commit. Please open an issue
to discuss the purpose and alternatives before proposing a new dependency.
