# Release Notes · ExistOS v5.1 (Architecture R3 · +A3)

[简体中文](RELEASE_NOTES.md) · [Home](README_en.md) · [Install & Rollback](docs/INSTALL.en.md) · [Checksums](docs/V5.1-BUILDS.sha256)

`v5.1` integrates **Workflow R1 / R2**, **Power R2**, and **Architecture R1 / R2 / R3 (`+A3`)**. The verified release delivery is **`ExistOS-v5.0-Architecture-R3/delivery/gcc14`** (`F6 Info` displays `Datum Sheet v8 +A3`, base `v5.0 RC4/P2`; GitHub Actions CI releases display `ExistOS v5.1 +A3`). USB charging stays disabled by default (`EXISTOS_ENABLE_USB_CHARGING=OFF`).

## What's New Since v5.0 (R9 RC4)

### 1. Workflow Features (Workflow R1 / R2)

- **Dual-Axis Bode View & Margins**: In Systems, **F5 Mode → 9 Bode Dual** displays magnitude (dB) and phase (deg) on separate axes at a shared frequency, with unique finite PM/GM crossovers inline. Press `PLOT` from single magnitude/phase plots to toggle at the same frequency, or `SHIFT + F4` to query an arbitrary frequency and send `[dB, deg]` to Calc.
- **Read-Only CSV/TSV Range Inspector**: In `Files`, open a CSV/TSV and press `F5 Data → F4 Range` to inspect column names, valid/missing counts, and min/max values with **source line numbers** (up to 4,096 rows × 4 columns) without replacing an occupied Data sheet or pending cell edit.
- **Files Places & Long-File Readpoints**: Use `F3 → 7 Places` in `Files` to pin up to 5 folders, files, or text readpoints (`F5 → F2` inside a document viewer). `F4` now jumps to the true end of ~1 MiB text files instead of stopping at the first 4 KiB.
- **Python RAM Draft Save-As**: Press `SHIFT + F5` inside the draft editor to atomically save a new `.py` file at the disk root (`/draft.py` by default) without overwriting existing files or auto-running.
- **Persistent Data Fit Exclusions**: Exclude an outlier in Data residuals and save (`F4 → 1`); reopening preserves the exclusion mask while leaving raw observations and plain CSV exports untouched.
- **Polish & Example Projects**: Graph tables copy full underlying values instead of truncated labels; linked-circuit window presets persist across returns and cold starts; added [LAB01](examples/projects/LAB01) and [LAB02](examples/projects/LAB02) example projects.

### 2. Architecture & Efficiency (Architecture R1–R3)

- **Lazy CAS Launch**: Opening Data, Solver, Systems, Probability, or Reference directly skips unused Calc history and CAS worker startup; the first real math request still restores variables via the original mailbox.
- **Sheet & Data Deduplication**: Sheet reuses existing statistics slots within a single update and skips whole-sheet recalculation during uncommitted draft edits. Data combines old-generation format, CRC, and byte comparison into a single read while keeping independent post-write verification.
- **Bode Cache Reuse & Python Pixel Shift**: Switching Bode single/dual views reuses the existing 552 B sample buffer for matching model/range; Python long-line scrolling shifts intact 4bpp pixels on full-row repaints.
- **Loader & System A3 Hardening**: Enables lossless uniform-byte ZRAM page compression (`HP39_ZRAM_CONSTANT_PAGE=ON`), fixed 21-function shared UI placement (`HP39_PROFILE_WORKFLOW_UI=ON`), non-blocking debug UART, zero `DIGCTL` reads in the MMU PTE path, exact `TIMROT` 32,000 Hz scaling (`24 MHz / 750`), removal of 13 dead routines and the idle `main` thread, plus modal shutdown and `vTaskDelay(1)` fixes in `CalcApp` / `SheetApp`.

> **Model Metrics Note** (same-clock GCC 14.2.1 ARM model counts from the Architecture R1 report, not physical wall-clock or battery runtime): Sheet 256-row stats update `19.05M → 2.02M` (9.4×, commit phase 13.1×); Systems Bode dual/single switching `11.04M → 3.53M` (−68.0%); cold Data launch to interactive `5.39M → 76K` (NAND reads 25 → 1); unchanged 256×4 Data save `1.19M → 0.60M` (−49.1%, zero writes); daily / holdout mixed workloads System+Pager −5.90% / −6.43% with RAM faults −10.8% / −23.5%.

### 3. Power, Storage & Display Hardening (Power R2 + Loader A2/A3)

- **False-5V & Dead-Battery Escape**: Weak/dead batteries on USB 5V no longer trigger false power cuts; adds aged-ADC single-channel offset tolerance, high-ESR transient recovery, and 30 s brownout-lock recovery restoring the target clock profile.
- **Critical Power & Forced Shutdown Protection**: Critical low-battery, forced shutdown, and unplugged MSC skip FTL sync while protecting in-flight reads/writes; normal shutdown and MSC eject still flush cleanly.
- **ECC & Peripheral Resilience**: 1–4 bit correctable ECC reads preserve cached FTL metadata (invalidating only uncorrectable/erased reads); fixes stuck `LCDIF` brownout delays, yields during GPMI erase with frozen `DIGCTL`, caches healthy RTC reads for 250 ms, and handles noisy GPIO `ON` reliably.

## Verified Firmware Sizes & SHA-256

**Always flash `OSLoader.sb` and `ExistOS.sys` as a matched pair from the same toolchain folder**:

| Version / Toolchain | File | Size | SHA-256 |
| --- | --- | ---: | --- |
| **v5.1 · GCC 14.2.1 (verified)** | `ExistOS.sys` | `3,722,116 B` | `358b2690979c84aa4ef58f498db1ca488cb979df9d139338473dd994320f10a1` |
| **v5.1 · GCC 14.2.1 (verified)** | `OSLoader.sb` | `93,616 B` | `783e6db15dfb56e8fe654d92b12dd6f3350ae01e6b27d87c368d6c2b9a79dbd8` |
| v5.1 · GCC 14.2.1 (verified) | `rom.bin` | `93,392 B` | `e7e1ecea074ba6b640b2e770f7bd3db43d09abf3a93e88b94e7af0fb75ed2cc0` |
| v5.1 · GCC 10.3.1 (reference) | `ExistOS.sys` | `3,702,732 B` | `c784f0207410b8b3a012bb5e5462937b6f5dc899b162a07f9fe606af2c71f511` |
| v5.1 · GCC 10.3.1 (reference) | `OSLoader.sb` | `94,448 B` | `266cfaf2db45833e5be5dcf162c4458a8b3dc346e77a3c376180523bcd76c1fe` |
| v5.1 · GCC 10.3.1 (reference) | `rom.bin` | `94,216 B` | `ab0ab7fb2f578339596c5259c4b8f43eb42d8771907fb03c48e18d8c77d46ecb` |

Compared to `v5.0` (`OSLoader.sb` `96,672 B` / `97,600 B`), `v5.1` shrinks `OSLoader.sb` by `3,056 B` / `3,152 B` while keeping `461.1 KiB` (GCC 14) / `480.1 KiB` (GCC 10) free inside the 4 MiB `ExistOS.sys` limit.

> GitHub Actions releases build with the `ExistOS v5.1` stamp, so their `ExistOS.sys` SHA-256 differs slightly from the table above. See [Build & Verification](docs/BUILD.en.md) to reproduce byte-identical local outputs.

## Upgrade & Rollback

Hold `F2` while powering on to enter USB MSC Mode and back up the entire user drive (including `DBMARK*.DAT`, `labdata*.dat`, `labfit*.dat`, `.dnb.md`, and `.py`), then hold `F3` while powering on for `USB EDB Maintenance` and flash the matched `OSLoader.sb` and `ExistOS.sys` pair. See [Install & Rollback](docs/INSTALL.en.md).

---

## v5.0 Baseline Summary (R9 RC4)

- **Ten-App Desktop & 2×5 Menus**: Instant `0–9` launch for Calc, Python, 3D Surface, Data, Solver, Matrix, Systems, Probability, Reference, and Datum Sheet.
- **Datum Sheet & Offline Studio**: Plain-text `.dnb.md` live notebooks with CSV / Markdown / LaTeX export and [DatumSheet Studio](tools/DatumSheet-Studio.html).
- **118-Element Periodic Table**: Full 18-column grid + Ln/An rows with CIAAW 2024 atomic weights, electron shells, and stoichiometry binding.
- **Foundation Retained**: Top-bar baseline alignment, R9 RC3 false-5V / low-battery protection, and Giac sectioned-LTO slimming remain intact.
