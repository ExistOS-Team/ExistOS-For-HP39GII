# ExistOS for HP 39gII · v5.1

[简体中文](README.md) · **v5.1 · Architecture R3 (`+A3`, GCC 14.2.1 verified)** · [Install & Rollback](docs/INSTALL.en.md) · [Release Notes](RELEASE_NOTES_en.md)

A bilingual scientific and engineering OS for the **HP 39gII**, refactored (GPT+Gemini) on top of [ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII). Do natural CAS math, 2D/3D plotting, curve fitting, dual-axis control analysis, MicroPython scripting, **118-element Periodic Table** lookup, and reusable **Datum Sheet** notebooks on the physical keypad—then edit or print them on a PC with offline [DatumSheet Studio](tools/DatumSheet-Studio.html).

[![ExistOS v5.1 Workflow Highlights](Image/v5.1-workflow-zh.png)](Image/v5.1-workflow-zh.png)

[![ExistOS v5.1 Architecture, Power & Size Overview](Image/v5.1-architecture-zh.png)](Image/v5.1-architecture-zh.png)

## What Changed Since v5.0

| Area | v5.0 (R9 RC4) | **v5.1 (Architecture R3 · `+A3`)** |
| :--- | :--- | :--- |
| Systems Bode | Separate magnitude / phase views | **Dual-axis Bode (`F5 → 9`) with inline PM/GM & 552 B cache reuse** |
| Files & CSV | Plain preview; import needed empty Data | **Places & long-file readpoints (`F3 → 7`, `F4` real EOF) + read-only CSV/TSV Range with source lines** |
| Python & Data Fit | Session-only draft; exclusions lost on save | **Atomic draft Save-As (`SH+F5`, no overwrite/autorun) + persistent fit exclusions** |
| Efficiency | Eager CAS startup, redundant scans | **Lazy CAS launch, Sheet stats reuse (9.4×), single-read Data dedup (−49%), uniform-page ZRAM** |
| Power & Loader | R9 RC3 false-5V baseline | **Power R2 + Loader A3 (dead-batt 5V escape, BO recovery, 1–4 bit ECC metadata, 32 kHz TIMROT, dead-code strip)** |
| Size (GCC 14) | `OSLoader.sb` `96,672 B` · `ExistOS.sys` `3,690,404 B` | **`OSLoader.sb` `93,616 B` (−3.0 KB) · `ExistOS.sys` `3,722,116 B` (`461.1 KiB` free)** |

> Efficiency figures are same-clock GCC 14.2.1 ARM model counts, not physical wall-clock or battery runtime. The verified release delivery is `delivery/gcc14`; always flash `OSLoader.sb` and `ExistOS.sys` as a matched same-toolchain pair. USB charging stays off by default.

## Core Feature Gallery (from v5.0)

- **Ten-App Desktop & Unified 2×5 Menus**: Press `APPS` and hit `0–9` to jump into any app with consistent 2×5 numbered menus and live hint strips.
- **Natural CAS & 2D/3D Plotting**: Powered by Giac for exact fractions, derivatives, integrals, and solvers, plus multi-curve 2D analysis and interactive 3D surfaces.
- **Engineering Workbenches**: Solver, 20 matrix operations, Bode dual/Nyquist/margin analysis, and 9 probability distributions with tests.
- **Datum Sheet & 118-Element Periodic Table**: Plain-text `.dnb.md` live notebooks paired with the 18-column Periodic Table (CIAAW 2024 weights, shells, stoichiometry).
- **MicroPython, Reference & Files**: Script editing/running/Save-As with Data/Matrix bridges, 20 unit families, constants, base/bit tools, and USB file management ([LAB01](examples/projects/LAB01) / [LAB02](examples/projects/LAB02) examples included).

[![Ten-App Desktop & Natural CAS](Image/v5-overview-en.png)](Image/v5-overview-en.png)

[![2D & 3D Plotting](Image/v5-math-plot-en.png)](Image/v5-math-plot-en.png)

[![Solver, Matrix, Systems & Chance](Image/v5-workbench-en.png)](Image/v5-workbench-en.png)

[![Python, Reference, Files & Settings](Image/v5-python-tools-en.png)](Image/v5-python-tools-en.png)

[![Datum Sheet & 118-Element Periodic Table](Image/v5-sheet-chem-en.png)](Image/v5-sheet-chem-en.png)

## Quick Start

- **Dual-Axis Bode**: Press `7` from the desktop, enter a transfer function, then press `F5 → 9` (or `PLOT` from single magnitude/phase views).
- **Read-Only CSV Inspection**: Open [LAB02/field.csv](examples/projects/LAB02/field.csv) in `Files` and press `F5 → F4` to inspect counts and extrema line numbers without touching Data.
- **Sheet & Periodic Table**: Press `0` from the desktop, switch `Pg / Tbl / Cas / Pk` with `VIEWS`, and open template `2` (*Periodic & Chem*). See the [Sheet Tutorial](docs/SHEET_GUIDE.en.md).
- **USB Transfer**: Hold `F2` while powering on for USB MSC Mode; safely eject on PC, then press `VIEWS` to exit.

## Install & Documentation

- [Installation, Flashing & Rollback](docs/INSTALL.en.md) · [v5.1 Checksums](docs/V5.1-BUILDS.sha256)
- [User Guide (All 10 Apps & Keys)](USER_GUIDE_en.md)
- [Sheet & Offline Studio Tutorial](docs/SHEET_GUIDE.en.md)
- [Release Notes (EN)](RELEASE_NOTES_en.md) · [Build & Verification](docs/BUILD.en.md) · [Validation Status](docs/DEVICE_VALIDATION.md) · [UI Design](docs/UI_DESIGN.en.md)

## License & Credits

Derived from [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) under [GPL-3.0](LICENSE). Bundled MicroPython and fonts retain their respective licenses (`System/third_party/micropython`, `tools/ui-font`).
