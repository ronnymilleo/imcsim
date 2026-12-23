# imcsim API Documentation {#mainpage}

**imcsim** (*Immediate Mode Circuit Simulator*) is a desktop circuit simulator written in C++23 with Dear ImGui and
SDL3. It simulates schematics using either **Nodalys** (the built-in, zero-dependency C++23 simulation engine) or
**ngspice**.

This site publishes the generated C++ API reference for `nodalys`, `app-core`, and `app-gui`.

## Architecture Layers

| Layer | Responsibility | Key Entry Points |
| :--- | :--- | :--- |
| `nodalys` | Autonomous, zero-dependency C++23 MNA solver, device models, sparse LU, FFT, QZ eigensolver, harmonic balance, expressions, and SPICE netlist/subcircuit parsing. | `nodalys/include/nodalys/`, `Nodalys::CircuitBuilder`, `Nodalys::Circuit`, `Nodalys::LiveSession` |
| `app-core` | Circuit model, SPICE utilities, analysis orchestration (stepping, Monte Carlo, audio/WAV/IR convolution), and dual simulation backends. | `Core::Circuit`, `Core::SimulationBackend`, `NodalysBackend`, `NgspiceBackend` |
| `app-gui` | Dear ImGui / ImPlot / SDL3 user interface, schematic drafting canvas, interactive plots, live simulation overlays, themes, and built-in example circuits. | `GUI::Application`, `GUI::AppFrame`, `GUI::EditorWindow` |

## Interactive Diagram & Quick Links

- **[Nodalys Class Diagram & Live Audit](class_diagram.html)** — interactive architecture graph and live health audit
  generated directly from `nodalys/` and `app-core/backends/nodalys/`.
- **API entry points**: start with `Nodalys::CircuitBuilder`, `Nodalys::Circuit`, `Nodalys::LiveSession`,
  `nodalys/include/nodalys/analyses.h`, and `Core::SimulationBackend`.
- **User guides & technical references (on GitHub)**:
  - [Project README](https://github.com/ronnymilleo/imcsim)
  - [Documentation Hub](https://github.com/ronnymilleo/imcsim/blob/main/docs/README.md)
  - [Nodalys Technical Documentation](https://github.com/ronnymilleo/imcsim/blob/main/docs/nodalys/README.md)
  - [Simulation Models Reference](https://github.com/ronnymilleo/imcsim/blob/main/docs/models/overview.md)
  - [Include Layer Architecture](https://github.com/ronnymilleo/imcsim/blob/main/docs/architecture.md)

## Building Locally

```sh
mkdir -p out/doxygen && doxygen docs/doxygen/Doxyfile
```

The generated site is written to `out/doxygen/html/index.html`.
