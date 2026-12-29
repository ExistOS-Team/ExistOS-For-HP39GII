# Release Notes · ExistOS v5.0 (Datum Sheet v8 · R9 RC4)

[简体中文](RELEASE_NOTES.md) · [Home](README_en.md) · [Install & Rollback](docs/INSTALL.en.md)

`v5.0` is a major milestone built on the sealed **`v8-refine-r9-rc4`** baseline (the local RC4 image shows `Datum Sheet v8` and `+R9` on the Info screen; CI-built releases display `ExistOS v5.0` and `+R9`).

## What's New Since v4.x

- **Datum Sheet Workspace**: Adds the 10th app—keep parameters, live formulas, measurement tables, scatter plots, scenarios, and inverse Goal Seek inside one plain-text `.dnb.md` document. Export to CSV, Markdown, or LaTeX, and edit/print on PC with offline [DatumSheet Studio](tools/DatumSheet-Studio.html).
- **118-Element Periodic Table**: Included in the *Periodic & Chem* sheet template. Fits all 18 groups plus Ln/An rows on the 256×127 LCD, with jump-by-number/symbol, electron shells, electronegativity, family, CIAAW 2024 atomic weights, and direct stoichiometry binding.
- **Unified 2×5 Numbered Menus**: Clean 2×5 grids with a live bottom hint strip across CAS templates, Calc menu, Plot analysis, Solver, Matrix tools, Probability distributions, and Files actions.
- **Retained v4.5 Gains**: Keeps the fast 7-model fitting path, FFT magnitude spectrum, Bode/Nyquist/Step CSV export, 2D Solo/Overlay layers, Python science bridge, and Giac partitioned LTO slimming (503–521 KB headroom inside 4 MiB).

## R9 RC4 Fixes (Current)

- **Top-Bar Alignment**: Fixed a 1 px vertical drop on 12 px Chinese status/angle labels in Calc, 2D Plot, Plot Menus, and 3D Surface so all top-bar text aligns to `y = 0`.
- **String Marker Fixes**: Fixed misplaced `\x1f` markers in Reference unit conversions (dB/dBm and chained conversions) and Spectrum window names.
- **History Search & Plot Axis Polish**: Clipped long queries and cursor rendering in History Search so they never overlap `ALPHA 123`; right-aligned `xmax` in Tool Plot.
- **Stack & Warning Cleanup**: Moved `FILINFO` in `SheetStorage::readPackEntry` to the heap (removing the 824-byte stack frame warning) and cleared compiler warnings in `loader_print.c` and `UICore.cpp`.

## R9 RC3 Power & Shutdown Hardening (Hardware Verified)

Hardens aging HP 39gII units affected by RTC faults or stuck 5V battery flags (`VDD5V_GT_VDDIO=1, LINREG_OK=0`):

- **False-5V Guard & Critical Cut**: Preserves brownout lock and blocks unsafe DVFS/rail switching on false-5V readings; cleanly cuts power on low battery (`< 900 mV`) and cold-boot critical battery (`< 860 mV`).
- **Modal Auto-Off**: Added low-battery and idle auto-off escape paths inside `waitModalKey()`.
- **Unchanged Loader Map**: Preserves `__vm_pool_start = 0x1c000` and `__HEAP_START = 0x76000`.

## R9 Baseline Improvements

- Fixed the R8 Chinese Natural Input page-read regression and trimmed redundant reads during long history recovery and archive fallback.
- Saved active 3D surfaces and pending range/example tasks across shutdown and auto-off; explicit `F6`/`ON` cancellation stays canceled.
- Inset scrollbar rail in History Search and unified `F5`/`ENTER` entry for the Settings clock row.

## Sealed Candidate Checksums (`v8-refine-r9-rc4`)

Both GCC 10.3.1 and GCC 14.2.1 passed cache-free byte-identical rebuilds, power/RTC regressions, and all 31 QA gates. Always pair `OSLoader.sb` and `ExistOS.sys` from the same toolchain folder (USB charging is off by default):

| Toolchain | File | Size | SHA-256 |
| --- | --- | ---: | --- |
| GCC 10.3.1 | `ExistOS.sys` | `3,672,596 B` | `402308b182e13cf1e0c6954fdb161bbc337ad4750cef24ca3ee55d947a6c4a20` |
| GCC 10.3.1 | `OSLoader.sb` | `97,600 B` | `3fc577593e32dc355a8f712d96214cfbdd4f0b4c26356628af31611d9ecc5e08` |
| GCC 10.3.1 | `rom.bin` | `97,376 B` | `bf62f96c715b0fc1e665e54ec1e552cfdff5ef3965eddb76c903748524d97805` |
| GCC 14.2.1 | `ExistOS.sys` | `3,690,404 B` | `10373b95f827158c81936b88786290488bf09583056d975013d73edbe71b74dd` |
| GCC 14.2.1 | `OSLoader.sb` | `96,672 B` | `00e35e4d5dab098d6af2d80d61889024358f61f7aec5c0042b2624825ce76fe0` |
| GCC 14.2.1 | `rom.bin` | `96,440 B` | `1ae9ca0e78a5ad8f41146f35b3849f1b256fc1c339bcd3eb7142feccef489131` |

> GitHub Actions Release artifacts stamp `ExistOS v5.0` on the Info screen, so their `ExistOS.sys` hash differs slightly from the sealed table above. Follow [Build & Verification](docs/BUILD.en.md) to reproduce the table byte-for-byte.

## Upgrade & Rollback

Hold `F2` while powering on to back up the user disk in USB MSC Mode, then hold `F3` to flash the matching Loader + System pair in `USB EDB Maintenance`. See the [Installation Guide](docs/INSTALL.en.md) for full steps and rollback.
