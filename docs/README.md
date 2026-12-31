# imcsim Documentation

[Back to project README](../README.md)

This hub indexes all guides, device model references, build instructions and engine documentation for **imcsim**.

## Getting Started

| Document | Description |
| :--- | :--- |
| [Tutorial](tutorial.md) | Step-by-step walkthrough that builds, simulates and exports a half-wave rectifier in ~10 minutes |
| [Audio WAV Tutorial](audio_tutorial.md) | Step-by-step guide to importing WAV clips, auditioning with cabinet IRs and exporting processed audio |
| [Audio Render Report](audio_render_report.md) | Optional sidecar JSON report for reproducible WAV export settings, provenance and pre-IR electrical levels |
| [Local ABX Listening Test](abx_listening_test.md) | Standalone local HTML ABX blind listening test generator with ITU-R BS.1770-4 loudness matching and exact binomial scoring |
| [Building from Source & Packaging](building.md) | Dependencies, CMake/Ninja builds on Linux, macOS and Windows, AUR, tests and settings paths |
| [Themes](themes.md) | Side-by-side comparison of all 9 built-in themes (7 dark and 2 light) |

## User Guide

| Document | Description |
| :--- | :--- |
| [Editor & Schematics](guide/editor.md) | Interface layout, drafting, shortcuts, hierarchical blocks, imported SPICE subcircuits and file format |
| [Parts & Properties](guide/parts.md) | Part placement, standard values, terminal order, current signs, Ideal vs Real fidelity and probes |
| [Running & Live Mode](guide/running_and_live.md) | Choosing between Nodalys and ngspice, solver options, Convergence View, Explain Mode and Live transients |
| [Analyses & Sweeps](guide/analyses.md) | OP, Transient, AC/DC sweeps, 1-D/2-D/3-D stepping, Monte Carlo, Noise, TF, Sensitivity, PZ, `.stb` and Truth Table |
| [RF, Plots & Exports](guide/rf_and_plots.md) | Harmonic Balance, S-parameters, Link Budget, cursors, math channels, spectrum, overlays and SVG/CSV exports |

## Simulation Models

| Document | Description |
| :--- | :--- |
| [Models Overview](models/overview.md) | How imcsim models components, Ideal vs Real fidelity levels and engine differences |
| [Passives & Sources](models/passive_and_sources.md) | Resistors, capacitors, inductors, potentiometers, transformers, fuses and independent/controlled/behavioral sources |
| [Semiconductors & Op-Amps](models/semiconductors_and_opamps.md) | Diodes, BJTs, MOSFETs, VDMOS, IGBTs, SCR/TRIAC/GTO/DIAC thyristors and ideal/Boyle op-amps |
| [Vacuum Tubes](models/vacuum_tubes.md) | Norman Koren triode (`12AX7`, `12AU7`, `12AT7`, `6SN7`) and pentode (`EL34`, `6L6GC`, `EL84`, `6V6GT`) models, capacitances, noise and ratings |
| [Operational Transconductance Amplifiers](models/ota.md) | Native `OTA` model (`LM13700`, `CA3080`, `CA3094`), `I_ABC` bias mirror, linearizing diodes and Ross/Dyna Comp workflow |
| [OTA Nonidealities Study](models/ota_nonidealities_study.md) | Feasibility study for `OTA` offset voltage, noise, temperature drift and part-to-part spread |
| [LM13700 Linearizing Diodes Study](models/ota_linearizing_diodes.md) | Bias-current feasibility study comparing the compact `/3` slope with the TI `LM13700` translinear bridge |
| [Bucket-Brigade Delay Lines](models/bbd.md) | Analog BBDs (`MN3007`–`SAD1024`), clock drivers (`MN3101`/`MN3102`), companders (`NE570`/`SA571`/`V571`), delay workflow and pedal examples |
| [Power ICs](models/power_ics.md) | Linear voltage regulators (`78Lxx`/`78xx`/`79xx`/`LM317`) and DC-DC charge pumps (`LT1054`/`TC1044SCPA`/`MAX1044`) |
| [RF & Digital](models/rf_and_digital.md) | Transmission lines, Touchstone blocks, RF IC blocks, digital gates, flip-flops and analog/digital bridges |

## Nodalys Engine & Architecture

| Document | Description |
| :--- | :--- |
| [Nodalys Technical Documentation](nodalys/README.md) | Clean-room C++23 solver architecture, MNA equations, device stamps and benchmark comparisons against ngspice |
| [Architecture](architecture.md) | Include layer rules and Mermaid dependency diagrams for `nodalys`, `app-core` and `app-gui` |
| [Nodalys Class Diagram](nodalys/class_diagram.html) | Interactive HTML class diagram generated from the `nodalys/` codebase |
| [C++ API Reference (Doxygen)](https://ronnymilleo.github.io/imcsim/) | Generated API documentation for `nodalys`, `app-core` and `app-gui`, published to GitHub Pages |
