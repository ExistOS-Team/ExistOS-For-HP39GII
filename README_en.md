# ExistOS for HP 39gII · v5.0

[简体中文](README.md) · **v5.0 (Datum Sheet v8 · R9 RC4)** · [Install & Rollback](docs/INSTALL.en.md) · [Release Notes](RELEASE_NOTES_en.md)

A bilingual scientific and engineering OS for the **HP 39gII**, refactored (GPT+Gemini) on top of [ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII). Do natural CAS math, 2D/3D plotting, curve fitting, control analysis, MicroPython scripting, **118-element Periodic Table** lookup, and reusable **Datum Sheet** notebooks on the physical keypad—then edit or print them on a PC with offline [DatumSheet Studio](tools/DatumSheet-Studio.html).

[![Ten-App Desktop & Natural CAS](Image/v5-overview-en.png)](Image/v5-overview-en.png)

## Highlights

- **Ten-App Desktop & Unified 2×5 Menus**: Press `APPS` to return home and hit `0–9` to jump into any app. Core menus share a 2×5 numbered grid with a live bottom hint line.
- **Natural CAS & 2D/3D Plotting**: Powered by Giac for exact fractions, derivatives, integrals, and solvers. Trace multiple 2D curves with a single-page 10-tool analysis menu, or rotate and slice 3D surfaces.
- **Engineering Workbenches**: Solver (polynomials, linear/nonlinear systems, formula library, ODEs), 20 matrix operations, Bode/Nyquist/margin analysis, and 9 probability distributions with statistical tests.
- **Datum Sheet & 118-Element Periodic Table**: Keep parameters, live formulas, measured tables, scatter plots, and inverse Goal Seek inside one plain-text `.dnb.md` file. The built-in *Periodic & Chem* sheet includes a full 18-column 118-element grid with CIAAW 2024 atomic weights, electron shells, and stoichiometry formulas.
- **MicroPython, Reference & Files**: Preview, edit, and run scripts on device with Data/Matrix bridges; convert across 20 unit families, check constants and base/bit tools, and manage USB drive files.

[![2D & 3D Plotting](Image/v5-math-plot-en.png)](Image/v5-math-plot-en.png)

[![Solver, Matrix, Systems & Chance](Image/v5-workbench-en.png)](Image/v5-workbench-en.png)

[![Python, Reference, Files & Settings](Image/v5-python-tools-en.png)](Image/v5-python-tools-en.png)

[![Datum Sheet & 118-Element Periodic Table](Image/v5-sheet-chem-en.png)](Image/v5-sheet-chem-en.png)

## Quick Start

- **Calculate**: Press `HOME`, enter `1 ÷ 2`, and press `ENTER`. `F1` opens CAS templates, `F4` opens the main menu, and `F5` searches history. Toggle Natural Input under `SHIFT + HOME → VIEWS (Input)`. See [User Guide · Calc](USER_GUIDE_en.md#calc).
- **Sheet & Periodic Table**: Press `0` from the desktop and switch `Pg / Tbl / Cas / Pk` with `VIEWS`. Open template `2` (*Periodic & Chem*) and press `ENTER` to browse all 118 elements, check details, or load atomic weight into stoichiometry formulas. See the [Sheet Tutorial](docs/SHEET_GUIDE.en.md).
- **USB Transfer**: Hold `F2` while powering on for USB MSC Mode. Safely eject on the PC when finished, then press `VIEWS` on the calculator.

## What Changed Since v4.x

| Area | v4.3 / v4.5 Datum | **v5.0 (R9 RC4)** |
| :--- | :--- | :--- |
| Desktop & menus | 9 tools / list menus | **10-app desktop (+ Sheet) with unified 2×5 numbered menus** |
| Notebooks & chemistry | No Sheet / no Periodic Table | **Datum Sheet `.dnb.md` + offline Studio + 118-element Periodic Table** |
| UI polish | Occasional 1 px label offset & marker glitches | **Aligned 12 px top-bar labels (`y = 0`), fixed unit/FFT strings, clipped history search** |
| Power & shutdown | Basic RTC probe | **Hardware-verified RC3 false-5V guard, low-battery cut & modal auto-off** |
| Image size | GCC 10 `3,933,608 B` (v4.3) / `3,429,460 B` (v4.5) | **GCC 10 `3,672,596 B` (`521.7 KB` free), GCC 14 `3,690,404 B` (`503.9 KB` free)** |

## Install & Documentation

`v5.0` packages the sealed `v8-refine-r9-rc4` build (the device Info screen displays `Datum Sheet v8` and `+R9`). Its RC3 power/RTC fault protection is verified on real HP 39gII hardware; RC4 adds UI alignment polish, string and stack-frame fixes, byte-identical dual-toolchain rebuilds, and all 31 QA gates. Back up your user disk first and always flash `OSLoader.sb` and `ExistOS.sys` from the same toolchain directory (USB charging is disabled by default).

- [Installation, Flashing & Rollback](docs/INSTALL.en.md)
- [User Guide (All 10 Apps & Keys)](USER_GUIDE_en.md)
- [Sheet & Offline Studio Tutorial](docs/SHEET_GUIDE.en.md)
- [Release Notes & SHA-256 Checksums](RELEASE_NOTES_en.md)
- [Build & Verification](docs/BUILD.en.md) · [Validation Status](docs/DEVICE_VALIDATION.md) · [UI Design](docs/UI_DESIGN.en.md)

## License & Credits

Derived from [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) under [GPL-3.0](LICENSE). Bundled MicroPython and fonts retain their respective licenses (`System/third_party/micropython`, `tools/ui-font`).
