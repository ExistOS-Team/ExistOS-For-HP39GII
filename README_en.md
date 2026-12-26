# ExistOS for HP 39gII `v4.5 Datum` (GPT + Gemini Refactored Edition)

> **Current release: `v4.5 Datum` (2026-12-26, `existos-datum-r11` major architecture upgrade, published to personal fork first)** — delivers **Giac partition LTO + dead-root pruning + catalog packing + full `.inc` decomposition** (GCC 10.3.1 `ExistOS.sys` down to **`3,429,460 B`**, **`764.8 KB`** free in 4 MiB, `−530.8 KB` vs R10 / `3.27×` headroom), **8.56×–8.78× faster 256-row first `F2` 7-model comparison** (`43.5M → 5.08M` ARM instructions), **61%–87% lower everyday arithmetic/history VROM model reads**, **2D Solo/Overlay layer revolution** (zero `sin(x)` pollution, 16 mixed objects + frozen data snapshots), **FFT amplitude spectrum, Bode/Nyquist/Step CSV export, dynamic parameter extremum tracking, Python native scientific bridge**, unified **`MATH` `abc/123` contract**, **true 12 px Greek glyphs**, and Chinese UTF-8 rendering fixes — plus `53399be` async RTC boot & LRADC USB-power verification (USB charging OFF by default). [v4.5 Notes & Comparison](./RELEASE_NOTES.md) · [User Guide](./USER_GUIDE_en.md) · [Natural Input Guide](./docs/NATURAL_INPUT.en.md) · [Validation Ledger](./docs/DEVICE_VALIDATION.md)

[中文文档 (`README.md`)](./README.md) | [v4.5 Release Notes](./RELEASE_NOTES.md) | [User Guide](USER_GUIDE_en.md) | [Natural Input](docs/NATURAL_INPUT.en.md) | [UI Design Spec (`docs/UI_DESIGN.md`)](./docs/UI_DESIGN.md) | [Hardening & Loader Guide](./docs/HARDENING_GUIDE.md) | [Validation Ledger](./docs/DEVICE_VALIDATION.md) | [License (GPL-3.0)](./LICENSE)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](./LICENSE)
[![Build & Release](../../actions/workflows/build.yml/badge.svg)](../../actions/workflows/build.yml)

![ExistOS v4.5 Datum Desktop, 2D Layers, Parameter Slider & 3D Plot](Image/showcase_v45_1.png)

![ExistOS v4.5 Datum Study Lab, 256-Row 7-Model Fit, FFT Spectrum & Python Science Bridge](Image/showcase_v45_2.png)

> **Verification status**: `v4.5 Datum` (`existos-datum-r11`) passed full **offline dual-toolchain verification** (2×2 clean cold rebuilds on GCC 10.3.1 / 14.2.1, 35 host suites, 23 ARM contracts per chain, 106 CAS / 71 GiacPlot / 899 high-precision stats / 576 direct DFTs, 2,000+ pixel pairs). **Physical HP 39gII hardware verification is pending** (published to the personal fork first before upstream sync).

Forked from [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) (`main` @ `af62335`), refactored and hardened collaboratively with **GPT + Gemini** under **GNU GPL v3.0**. The bundled MicroPython 1.28.0 uses the MIT license.

### `v4.5 Datum` (R11) vs. `v4.3` / `v4.0` / `v3.7.1`

| Area | `v3.7.1` | `v4.0 Datum` | `v4.3 Datum` (R9) | **`v4.5 Datum` (Current, R11)** |
| :--- | :--- | :--- | :--- | :--- |
| **GCC 10.3.1 `ExistOS.sys`** | `3,795,396 B` | `3,909,008 B` | `3,933,608 B` | **`3,429,460 B`** (`764.8 KB` free; `−530.8 KB` vs R10) |
| **GCC 14.2.1 `ExistOS.sys`** | `3,849,952 B` | `3,961,364 B` | `3,984,892 B` | **`3,447,800 B`** (`746.5 KB` free; `−536.9 KB` vs R10) |
| **256-row first `F2` 7-model fit** | — | — | `43.50M` (R10) | **`5.08M` ARM instructions (8.56×–8.78×)** |
| **Everyday VROM reads (128×1 KiB)** | — | — | arith `64` / hist `103` | **arith `17–25` / hist `26–30` (−61% to −87%)** |
| **Peak runtime heap** | — | — | `31,188 B` (basic) | **`22,236 B`** (on-demand 8,960 B history ring, 448 B inline) |
| **2D plotting & layers** | 4 fixed slots | 4 slots + starter sine | 4 slots + starter sine | **Empty `SYMB` + Solo `PLOT` / Overlay `SH+PLOT` + 16 mixed objects + snapshots** |
| **Engineering & science loops** | Basic plot/stats | 339 pinyin catalog | Matrices/CSV/eqns | **+ FFT spectrum, Bode/Nyquist/Step CSV, param tracking, Python bridge** |
| **Branding, `MATH` & glyphs** | English only | EN/ZH + fake badges | EN/ZH + fake badges | **`ExistOS` header, gray badges, `MATH abc/123`, 12 px Greek glyphs** |
| **Verification** | Hardware-verified | Hardware-verified | Hardware-verified | **Offline dual-GCC gates passed; hardware test pending** |

---

## Contents

- [1. Overview & Hardware Target](#1-overview--hardware-target)
- [2. Key Improvements & Features](#2-key-improvements--features)
  - [2.1 Native Modern 16-Grayscale CAS Calculator (`Calc`)](#21-native-modern-16-grayscale-cas-calculator-calc)
  - [2.2 Four Curves, Tables, Matrix/List & Statistics](#calc-views)
  - [2.3 Standalone 3D Surface Plotter (`3D Plot`) & MicroPython 1.28.0](#23-standalone-3d-surface-plotter-3d-plot--micropython-1280)
  - [2.4 Modern Grayscale Desktop & Low-Latency Pipeline](#24-modern-grayscale-desktop--low-latency-pipeline)
  - [2.5 OSLoader Kernel Optimization & Security Hardening](#25-osloader-kernel-optimization--security-hardening)
- [3. Repository Layout](#3-repository-layout)
- [4. Download, Installation & Flashing](#4-download-installation--flashing)
  - [4.1 Safety Prerequisites](#41-safety-prerequisites)
  - [4.2 First-Time Install from Stock HP Firmware (Linux / Windows)](#42-first-time-install-from-stock-hp-firmware-linux--windows)
  - [4.3 Upgrading an Existing ExistOS Install](#43-upgrading-an-existing-existos-install)
  - [4.4 Accessing Internal Storage (USB MSC Data Mode)](#44-accessing-internal-storage-usb-msc-data-mode)
  - [4.5 Unbricking & Flashing Back to Stock HP Firmware](#45-unbricking--flashing-back-to-stock-hp-firmware)
- [5. Quick start](#5-quick-start) · [Full User Guide](USER_GUIDE_en.md)
- [6. Building from Source (Linux / Windows)](#6-building-from-source-linux--windows)
  - [6.1 Toolchain & Host Dependencies](#61-toolchain--host-dependencies)
  - [6.2 Linux udev Rules](#62-linux-udev-rules)
  - [6.3 Building Host Tools & Firmware](#63-building-host-tools--firmware)
  - [6.4 Binary Verification & Telemetry](#64-binary-verification--telemetry)
- [7. Experimental Features & Scope Notes](#7-experimental-features--scope-notes)
- [8. License & Acknowledgments](#8-license--acknowledgments)

---

## 1. Overview & Hardware Target

ExistOS is an open-source custom firmware (microkernel OSLoader + FreeRTOS-based System) for the **HP 39gII** graphing calculator. Because the STMP3770 has only 512 KB of on-chip SRAM, this release overhauls the MMU/ZRAM/cache/keypad/LCD pipeline, removes the sluggish legacy KhiCAS GUI port and unused UI frameworks, and delivers a responsive, daily-driver native grayscale CAS environment.

| Subsystem | Hardware Spec | Configuration in This Release |
| :--- | :--- | :--- |
| **SoC / CPU** | STMP3770 (ARM926EJ-S @ adaptive 144/288/432 MHz) | Battery-adaptive 3-tier DVFS (`1300/1375/1475 mV`, safe boot clock floor, ISR brownout throttle & safe shutdown); Seg-0 L2 I/D-Cache in OSLoader; ARM `-O2` hot micro-kernels + compact Thumb `-Os` `giac_cas` |
| **On-Chip SRAM** | 512 KB | 308 KB VM pool + 10 KB L2 VROM cache (`128 KB L1 + 10 KB L2 1 KB Fine VROM + 68 KB VRAM + 112 KB ZRAM`) → **`336 KB` on-chip logical RAM** |
| **NAND Flash** | 128 MB SLC NAND | Dhara FTL + per-page write readback verify + dual-copy boot metadata + single 2 KB direct GPMI DMA with sibling read-ahead |
| **Display** | 256 × 127 grayscale LCD | Packed 4bpp 16-level grayscale framebuffer (`16,256 B`) + ST7586S single-window ping-pong async DMA |
| **Keypad** | 49-key hardware matrix | 100 Hz (10 ms) scan + column pre-charge anti-ghosting + 32-slot FIFO + key repeat (`260/55 ms` UI, `260/45 ms` Calc) |
| **USB** | High-Speed OTG | TinyUSB CDC; hold `F2` at boot for the writable user drive. EDB is normally read-only; hold `F3` at boot for writable maintenance (`RO=0`). |

---

## 2. Key Improvements & Features

### 2.1 Native Modern 16-Grayscale CAS Calculator (`Calc`)

Replaces legacy `System/applications/user/khicas/` and `Libs/libkcasgui.libcpp` with native [CalcEngine](./System/applications/user/calc/CalcEngine.cpp), [CalcApp](./System/applications/user/calc/CalcApp.cpp), [CalcPretty](./System/applications/user/calc/CalcPretty.cpp), [CalcCatalog](./System/applications/user/calc/CalcCatalog.cpp), and [CasStubs](./System/applications/user/calc/CasStubs.cpp) directly driving Giac:

- **Async Instant-On & Anti-Fragmentation**: Pressing `ENTER` on `Calc` (or auto-booting into `Calc`) renders the UI while `CalcEval` initializes Giac on a dedicated `28 KB` static stack (`g_cas_stack`). `System/CMakeLists.txt` compiles pruned `giac_cas` and ARM `-O2` `tommath_hp39` directly from source (`HP39` builds `input_parser.cc` with `YYINITDEPTH=200`, cutting `giac_yyparse()`'s stack frame from `40.5 KB` down to `~2.4 KB`).
- **Root-Cause Source Fixes, Radical `rref` Hardening & Semantics**: Fixed directly in `Libs/src/khicas`: `identificateur.cc` emits `"pi"` instead of UTF-8 `"π"`, `global.cc` defaults `python_compat` to `0` (`false`) for caret `^` power output and calculus `int()`, `gen.cc`/`rpn.cc` serialize polar complex values natively as `polar_complex(r,theta)` while eliminating `delete_ref_vecteur()` buffer leaks, and `vecteur.cc`/`sym2poly.cc`/`alg_ext.cc`/`gausspol.cc`/`modfactor.cc`/`subst.cc`/`poly.h` harden radical `rref` against ≥4-root extension overflow crashes, composite-radicand blowups, and async `ON/C` interrupt hazards. Together with `autosimplify("regroup")`, `wrapAutoSimplify()`, post-eval integral simplification, `formatGiacSafe()`, and `calcNormalizeMathUtf8()`, stored expressions preserve lossless `list[...]`/`set[...]`/`poly1[...]`/`oo` round-trip semantics on `CopyR` and `/calc_vars.txt` reload.
- **Inline & Full-Screen 2D Natural Math Display**: History cards default to adaptive inline 2D rendering with per-card layout caching (`layout_inner_w`) and scratch `PrettyCtx` reuse (toggleable via `SHIFT+HOME` and persisted in config; tall matrices use tightened `2 px` row gaps and expand card height up to `77 px`), supporting integrals `∫` (bounds + `dx`), sums `∑`, products `∏`, limits `lim`, derivatives `d/dx`, n-th roots, fractions, matrices (unwrapped `matrix[...]`), lists/solve tuples (unwrapped `list[...]`), sets (`set[...]`/`set[ ]` → `{}`), polar `∠`, `oo`/`-oo` (`∞`/`−∞`, with both loops closed at either font size), subscripts/indexing (`poly1[...]`/`a[0]`), absolute values, `e^u`, binomials, Greek symbols, top-level comma sequences, implicit multiplication, and adaptive parentheses. Any long formula opens in a pan-capable full-screen 2D viewer (`Both` / `Res` / `In`, `<Prev` / `Next>`).
- **Natural Input & Auto Solve (`SHIFT + HOME → F2 Input`)**: Switch **Layout** to **Natural** in `Calc` to build stacked fractions (`a b/c`), roots (`SHIFT + x²`), and slot-navigated integrals/sums/derivatives using `↑/↓`; top-level equations (e.g. `2x+3=7`) display `Solve x` and solve directly on `ENTER`. Add a second equation via **`F5 Menu → F4 Eq opts → Add second equation`** (with domain-risk guards). **`VIEWS`** jumps to the next field in `Calc`/`SYMB`; **`SHIFT + VIEWS`** switches RAM-only **A/B dual drafts** in `Calc`. [Natural Input guide & practice](docs/NATURAL_INPUT.en.md)
- **339-entry searchable `MATH` catalog with contiguous pinyin-initial search**: Opens with `fsolve`, `linsolve`, `inv`, `gcd`, `mean`; adds **27 entries over `v3.7`** (`nInt`, `piecewise`, `complex`, `sortd`, `choice`, `shuffle`, `left`, `right`, `find`, `select`, `zip`, `mRowAdd`, `rectangular_coordinates`, `realroot`, `linspace`, `range`, `prepend`, `rotate`, `shift`, `mRow`, `rowspace`, `pivot`, `classes`, `randNorm`, `randbinomial`, `evalb`, `romberg`, plus `convert` set-dedup help). Supports contiguous Chinese pinyin initials (≥2 letters) directly without `ALPHA`; `fourier_an/bn/cn` now use `(,x,,)` empty slots.
- **Unified-Template Completion (`SHIFT + F6`), Study Lab (`SHIFT + F5`) & CAS Acceleration**: Typing a prefix (e.g. `nin`, `normal_c`, `tr`) and pressing **`SHIFT + F6`** searches all **339 `MATH` command names** case-insensitively and inserts the **exact same template, default arguments, bracket layers, initial caret, and undo mark as `MATH`** (e.g. `normal_cdf(0,1,)` lands in argument 3; `zip([],[])` lets `VIEWS` jump out of a filled list into the second empty `[]`; empty prefix retains 43 curated examples; `F3` switches to variables). Includes `Study Lab` (Units & CODATA 2022 Constants, 91 verified Giac unit tags, Base-N, Equation Solver, Probability distributions, Complex ops) and dual-GCC CAS acceleration and accuracy fixes.
- **64-Entry Expanded History, Persistent Variables & Number Formatting (`VARS`)**: Calc history uses an 8,960 B compact circular pool holding up to **64 short entries** (or 20 max-length entries), automatically migrating to dual-slot CRC `/history5.txt`/`.bak` beyond 20 entries without altering `/calc_history.txt`. `M1..M9` and `L1..L9` commit immediately on save/clear. Includes live-only **`F3 F<>D`** previews (scalars, real matrices up to 8×8, flat lists up to 24 entries), configurable significant digits & `Auto`/`SCI`, `0b`/`0o`/`0x` base output, live bracket pairing + `SHIFT + F2` jumps, and `ON/C` interrupt.

Default exact `rref` uses a bounded elimination routine for matrices up to 5×6 with integers, fractions and simple square roots with rational coefficients. Unsupported inputs and arithmetic overflow fall back to Giac. Implicit plots redraw in the background and can be cancelled with `ON/C`. See [Hardening & Architecture Guide](docs/HARDENING_GUIDE.md) and [Release & Validation Ledger](docs/DEVICE_VALIDATION.md) for bounds and benchmark baselines.

<a id="calc-views"></a>

### 2.2 4-Curve Grayscale 2D Plotter (`SYMB` / `PLOT` / `NUM`) & Matrix/List Editors

- **4 Solid 16-Level Grayscale Curves**: Plots up to 4 explicit functions `y=f(x)` or general implicit equations `F(x,y)=G(x,y)` (`f1..f4`) using distinct solid 2 px grayscale shades (`0 / 68 / 119 / 153`, replacing dashed strokes) over a muted grid/axes with a bottom-left swatch legend.
- **Explicit sampling and ARM equation rasterization**: Pure-C dual-variable RPN bytecode with a compact constant pool renders explicit curves across 256 columns. General equations use an **ARM `-O2` 2-level Adaptive Marching Squares** rasterizer (`64×24 → 2×2 px`) with coarse-edge midpoint caching, midpoint pole-jump rejection, and on-demand `3,136 B` 1-bit bitmaps, falling back cleanly to interruptible Giac 1D/2D sampling (`PlotVarGuard` prevents stored `x`/`y` variables from shadowing plot evaluation).
- **Full redraws**: Explicit plots reuse the same samples and accelerate only unambiguous pixel decisions, with double fallback. Switching Trace/Pan on four curves used 46–48% of the previous ARM emulation blocks; zooming with resampling used 77–78%. Neither ratio measures physical calculator speed.
- **HP 39gII `SYMB`/`PLOT`/`NUM` Trinity & 9-Action Plot Analysis**: Full-screen `SYMB` manages `f1..f4` checkboxes, grayscale swatches, and inline editing; `PLOT` defaults to `1:1` square aspect with `Trace` (`UP/DOWN` cycles implicit branches & active curves, `1`–`4` jump to `f1..f4`), `Pan`, zoom (`+`/`-`), merged `Auto Y` / `1:1` (`F4`), **Pin `x` (`0` / `6`)**, **Live binary64 chain-rule slope (`5`)**, and **Signed integral (`9`)**; `MATH`/`SHIFT+F4` opens 9-action **Plot Analysis** (`Root`, `Min`, `Max`, `Intersect` incl. explicit+implicit, `Slope dy/dx`, `Jump to x=...`, `Window Setup`, `Value Table`, `Signed integral`); `NUM` adds large-x `Base` offset and a second `NUM` press for single-row 17-digit readout; `SHIFT+PLOT` / `SHIFT+NUM` setup forms accept `pi`/`e`.
- **Auto Y**: Press `F4` in `PLOT` to fit all usable explicit curves. One curve with no real samples no longer blocks the others. Implicit-only plots keep their window. While waiting, press `F4` again to cancel just the fit; after fitting, it restores `1:1`. Manual window changes and reset take priority.
- **Implicit curves**: In `SYMB → ENTER` use `F3` for y and `F4` for =, for example `x^2+y^2=1`. Press `ENTER → PLOT`. Trace with Left/Right, change branches with Up/Down, zoom with `F2/F3` and interrupt a redraw with `ON/C`. A finite mesh can miss small features; `NUM` shows `eq` for implicit slots.
- **Roots and numerical limits**: `PLOT → MATH → 1` searches near Trace (left wins ties). Directly invertible expressions such as `(x-0.123)^2` and `(x-0.123)*(x-0.124)` can locate contacts or closely spaced roots between samples. Press `NUM` to inspect the result at that x. `MATH → 4` also handles contacts with a horizontal literal. Other expressions still rely on sampled zeros or a sign change; “not found” does not rule out a root. An overflowing pan or an indistinguishable table step keeps the previous settings.
- **2D 3-Mode Ring (`Func ↔ Param ↔ Polar`) & Interactive Box/Shade**: Press `SYMB` in SYMB or `PLOT` in Plot to cycle `Func → Param → Polar → Func` (returning to `Func` reuses cached samples with zero recompilation). Parametric/Polar views match native `SYMB`/`PLOT` pixel-for-pixel with a full-bleed `256×98` canvas rendered via ARM `-O2` `RasterBatch`, plus tangent, arc length, and signed closed-loop area. 2D `PLOT` also adds **`7` Box Zoom**, **`8` Shade/Region/Integral Bounds**, and hold-to-pan/zoom previews.
- **Full Physical Keypad Utilization, List Stats & Unified Matrix/Vector Tools**: `SHIFT+4` 5×5 **Matrix Editor** (`M1..M9`, press **`MATH`** in catalog for Matrix tools: `det/inv/rref/tran/rank/trace/eigen/lu/qr/ops`), `SHIFT+7` 24-item **List & Stats Editor** (`L1..L9`, press **`MATH`** in catalog for Vector tools: `dot/cross/l2norm/sum/abs/ops`, `NUM` for 1-var/2-var stats, 5-number boxplot, least-squares linear fit + Pearson `r`, scatter & residual trace), `SHIFT+Vars` 2-page quick grid (`F1 Sym` 24 special chars & Greek letters / `F2 Unit` 24 high-frequency Giac units + `F3 SI` `mksa()` + `F4 Conv` `convert(,_)`), `SHIFT+(`/`)` Copy/Paste clipboard, `SHIFT+HOME` Modes (with live LCD contrast `20..110`), and `SHIFT+VIEWS`/`SHIFT+0` 2-page keymap help.

### 2.3 Standalone 3D Surface Plotter (`3D Plot`) & MicroPython 1.28.0

- **Standalone 3D Surface Plotter (`3D Plot`, `HOME → 3`)**: Dedicated `25×25` numerical RPN surface builder (`z=f(x,y)`, zero CAS dependency, `< 6 KiB` on-demand heap) with a Q16 reciprocal-multiply painter. Supports hold-to-orbit `13×13` live preview (full `25×25` mesh on release), arrows, `4/6` 90° yaw, `2/8` 15°/75° tilt, zoom, shaded/wireframe toggle, 6 built-in examples, partial-redraw point `Trace`, and **`X-Z` / `Y-Z` cross-sections** (`PLOT` / `SHIFT+F5`).
- **MicroPython 1.28.0 embed (`Python`, `HOME → 2`, MIT)**: Built-in double precision, `math`, big integers, and GC with audited `HP39_SCRIPT_CORE` enabled by default (FIRST-set parser fast path, ARM `-O2` VM shortcuts, dedicated `python-core` layout), sharing the 28 KiB `g_cas_stack` mutually exclusively with `CalcEval` (24 KiB on-demand GC arena). Includes a **1,024 B RAM-only scratchpad** (`SYMB`, with `NUM` line numbers, `SHIFT+NUM` go-to-line, `PLOT` Code Lens bracket jump, `SHIFT+F4` starters), USB MSC `.py` scripts up to **8 KiB**, interactive `input()`, **`show_data()`** scatter/fit/boxplot/residual viewer, and cooperative 30 s / 1M checkpoint cancellation (`ON/C`).

### 2.4 Modern Grayscale Desktop & Low-Latency Pipeline

- **Bilingual English / Simplified Chinese UI**: Retains 16 gray levels, the 16,256-byte 4bpp framebuffer, dirty rectangles, and built-in core Chinese glyphs (**English by default**). Toggle live with **`F5 Set → Language / 语言`** or inside `Calc` via **`SHIFT + HOME → F3 System → Language`** (press `HOME → F5 → SHIFT → 0` to jump back to English from anywhere). `Files` previews UTF-8 Chinese TXT and optionally reads **`/DATUM12.FNT`** from the drive root for extended glyphs (missing/corrupt packs fall back safely without altering filenames or program output).
- **`Datum` Launcher & `Files` Manager**: The left column opens Calc (`1`) and 3D Plot (`3`), the right grid holds Files, Term, Python (`2`), and Set, the bottom rail launches Study Lab (`4`–`9`), `0` opens Keys, and **`SHIFT + 7 / 4 / 1 / 0`** jump directly to **List / Matrix / Python / Files**. `Files` adds in-app `VARS → 1–6` (Rename, Copy, Cut, Paste, New folder, New file), `SHIFT + (` / `SHIFT + )` path clipboard, 128 B bookmark text previews (`→` pages forward), and Python subfolder return. [Launcher & Files controls](USER_GUIDE_en.md#launcher)
- **Power, Clock UI Fix & VRAM Efficiency**: TopBar updates only on minute or `0.1V` battery changes; `v3.7` renders `--:--` consistently across Apps, Calc, and Study Lab whenever RTC seconds are unavailable (`UINT32_MAX`, eliminating bogus `06:28`) and repaints `F5 Clock` from a single sampled `cur_sec`; `Calc` and `SYMB` update changed cells and scroll marks; fixed double-WFI idle sleep bug in `OSLoader`.

### 2.5 OSLoader Kernel Optimization & Security Hardening

- **Memory Reclamation & `pager-next` Acceleration**:
  - `OSLoader` uses **4 MB 1 KB Fine L2 VROM + 10 KB `.cached_bss` exclusive LRU L2 victim/read-ahead cache** paired with **`68 KB` physical VRAM + `112 KB` ZRAM = `336 KB` on-chip logical RAM**, enabling the hardware-verified **`d-wide`** pipeline (`HP39_VROM_ARM_COPY=ON`, `HP39_VROM_BORROW_KIB=64`, `HP39_VROM_PTE=SHADOW`, `HP39_ZRAM_BURST=ALL`, `HP39_LCD_STRIPS=WIDE`, `HP39_MMU_LINES=ON`, `HP39_FTL_META=ON`) plus `v3.7` **`pager-next`** (`HP39_IDLE_PTE_KIB=32` idle VRAM zero-copy PTE shadow reuse, `HP39_ABT_SOFT=ON` bounded user-mode L2 ABT hit, `HP39_MTD_READCOPY132=ON` word-aligned 132 B MTD read copy, PIX clock unchanged; see [docs/HARDENING_GUIDE.md](./docs/HARDENING_GUIDE.md#loader-pipeline)).
  - `System` enables the retrained `tail` VROM profile (`Script/vrom-gcc{10,14}.ld`), `HP39_SCRIPT_CORE=ON`, `-z noexecstack`, `vTaskResumeAllFast()`, ARM `-O2` `tommath_hp39` and hot micro-kernels, `v3.6.1` CAS/determinant/big-int/2D/3D/Files speedups, and `v3.7` RTC clock UI fixes with minimal static footprint (GCC 10.3.1 `.data = 1,840 B / .bss = 63,968 B / __HEAP_START = 0x02016fc0`).
- **Storage, Flashing & Config Reliability**:
  - Fixed NAND/GPMI/ECC/Dhara error propagation; added per-page readback verification after flash writes, backup-first dual-copy boot metadata writes, and FTL/FatFs/USB MSC flush error propagation;
  - EDB MSC volume stays `RO=1` on normal boot unless **`F3`** is held at startup (`USB EDB Maintenance`);
  - Dual-slot atomic JSON config (`/existos_config.json` & `.bak`) refuses to overwrite a newer unreadable slot after transient boot read faults, merging only edited fields into the alternate slot upon recovery; includes non-fatal OOM fallbacks and zero-heap `UI_CrashScreen()`.
- **Low-Battery Adaptive DVFS, Brownout & Non-Resetting `LATE_COPY` RTC Recovery**: Keeps `DIV_CPU >= 2` (`216/144 MHz`) across FTL, LCD charge-pump startup, and System init; applies 3-tier battery-voltage DVFS (`432/288/144 MHz`, `1475/1375/1300 mV`) with `<2 µs` brownout ISR throttling & `FTL_Sync()` safe power-off; `v3.7` `OSLoader` replaces boot `SFTRST` resets with non-resetting `LATE_COPY` recovery (preserving hardware milliseconds and analog seconds), adds bit-7 `rtc_seconds_available()` reads when unrelated `P0` writes settle, reports `SUPPRESS_COPY2ANALOG` as `RTC:BUSY` in `F6`, and allows up to `300 ms` on manual power-off readback sync (see [docs/RTC_RECOVERY.md](./docs/RTC_RECOVERY.md)).
- **USB Charging Disabled by Default**: `EXISTOS_ENABLE_USB_CHARGING=OFF` (`CONFIG_ENABLE_USB_CHARGING=0`) prevents accidental charging if alkaline cells are installed, while keeping hardware fault detection and VBUS checks intact when explicitly built `ON`.

---

## 3. Repository Layout

Dead experiments, redundant archives, broken external submodules, and legacy KhiCAS UI code have been removed so the tree is clean and self-contained:

```text
ExistOS-For-HP39GII/
├── .github/workflows/build.yml   # GitHub Actions CI & automated release workflow
├── CMakeLists.txt                # Root build config (EXISTOS_ENABLE_USB_CHARGING option)
├── toolchain.cmake               # arm-none-eabi cross-toolchain file
├── 99-hp39gii.rules              # Linux udev permissions (066f:3770, 03f0:d507, cafe:*)
├── llapi_code.h                  # OSLoader <-> System SWI / Fast-SWI ABI definitions
├── RELEASE_NOTES.md                   # v4.1 (+ cumulative v4.0/v3.7) bilingual release notes & upgrade guide
├── USER_GUIDE.md / USER_GUIDE_en.md   # Chinese & English user operation manuals (attached to GitHub Releases)
├── docs/                              # Consolidated technical & reference docs
│   ├── NATURAL_INPUT.zh.md / .en.md   # v4.0 Natural Input & Auto Solve key-by-key guide
│   ├── UI_DESIGN.md                   # Consolidated Datum 16-grayscale UI design specification
│   ├── HARDENING_GUIDE.md             # Deep refactoring, hardening, memory ABI & Loader pipeline guide
│   ├── DEVICE_VALIDATION.md           # Release SHA-256 ledger, historical baselines & hardware checklist
│   ├── RTC_RECOVERY.md                # Non-resetting LATE_COPY RTC recovery, QuickOff & CDC diagnostics
│   ├── MATH_RELEASE.md / .tsv         # v3.6 R3 312-entry catalog audit (extended to 339 in v4.0)
│   └── HISTORY_AND_STORAGE_RECOVERY.md # /history5 split & VARS! ambiguous-integer recovery guide
├── examples/python/                   # MicroPython examples (hello.py / scale.py / fit.py)
├── tests/                             # Host ASan/UBSan & ARM926 simulation test suites
├── OSLoader/                     # SRAM microkernel & bootloader (512 KB physical SRAM, optional d-wide pipeline)
│   ├── boot/core/                # Pure ARM startup/vectors (boot_asm.S) & boot manager
│   ├── boot/services/            # Async LLAPI/MTD/FTL/Display/Key/USB/VM FreeRTOS services
│   ├── drivers/                  # STMP3770 LCDIF, GPIO matrix keypad, GPMI NAND, Power/Clk/RTC/USB
│   ├── HAL/                      # Hardware abstraction, Dhara FTL, MTD readback verification
│   ├── VmMgr/                    # ARM926EJ-S MMU, VIVT cache coherency, MiniLZO ZRAM, TLSF
│   └── LowLevelAPI/              # SWI dispatch & user-range pointer validation
├── System/                       # Main OS & apps (0x02000000 virtual address space)
│   ├── core/                     # Pure ARM ISR entry (sys_startup.S), main, VROMLoader, SystemConfig
│   ├── applications/user/calc/   # Native Calc / Plotter / Pretty-Print / Catalog / CasStubs
│   ├── applications/user/workbench/ # Study Lab (Units/Constants/Base-N/Solver/Prob/Complex/Param&Polar/Guide/Region)
│   ├── applications/user/surface/ # 3D Plot (incl. 13×13 hold-to-orbit preview & 2D slices)
│   ├── applications/user/python/  # MicroPython UI & Code Lens (PythonLens.h)
│   ├── third_party/micropython/   # v1.28.0 embed + HP39_SCRIPT_CORE (MIT)
│   ├── graphics/                  # 4bpp Datum UI, UILang, core CJK UIFont, HomeDeck, FileSpot
│   ├── filesystem/               # FatFs R0.14b + POSIX wrappers (littlefs retained unbuilt)
│   ├── crush/                    # Crash capture & zero-heap panic screen
│   └── emu48/, gb/, applications/system/clockman.c  # Legacy unbuilt experimental modules
├── Script/                       # Linker scripts, tail VROM/Python profiles (vrom-gcc{10,14}.ld, python-core-gcc{10,14}.ld) & build_fw.bd
├── Libs/                         # Pruned Giac/LibTomMath sources (incl. hp39_*.h) & GMP headers
├── tools/                        # Host flashers, VROM trainer (study_order.py) & static verifiers (check_vrom_profile.py / check_loader_pipeline.py)
│   ├── edb-unix/                 # Hardened Linux EDB flasher (GPL-3.0)
│   ├── sbtools/                  # Hardened elftosb / sbloader / sbtoelf
│   ├── sys_signer/               # ExistOS.sys symbol hash signer
│   └── edb.exe, sysigner.exe, sbtools_win/  # Upstream Windows binaries
└── Image/                        # Hardware recovery, USB MSC, charging & emulator screenshots
```

---

## 4. Download, Installation & Flashing

### 4.1 Safety Prerequisites

1. **Choose the installation route first**: `v4.1 Datum` is a **paired `System + OSLoader R3` milestone** (both hardware-verified). For a first-time install or to get the horizontal USB-A maintenance plug UI, flash the matched `OSLoader.sb` (`1408 b`) first, then `ExistOS.sys` (`1984`). Devices already on a matching GCC 10.3.1 `v3.5`–`v4.0` Loader can follow [Section 4.3](#43-upgrading-an-existing-existos-install) for a System-only update.
2. **Use the hardened Linux host tools**: Build `tools/edb`, `tools/sbtools/sbloader`, and `tools/sysigner` from this repo (or download them from the [Releases](../../releases) page).
3. **Read-Only Boot Protection**: Normal boot mounts the EDB volume read-only (`RO=1`). Hold **`F3`** at boot until `USB EDB Maintenance` (`RO=0`) appears before flashing.

### 4.2 First-Time Install from Stock HP Firmware (Linux / Windows)

1. Download the matched `OSLoader.sb`, `ExistOS.sys`, and accompanying `RELEASE_NOTES.md` / `USER_GUIDE_en.md` from [Releases](../../releases) (Windows users can use `tools/sbtools_win/sb_loader.exe` and `tools/edb.exe`).
2. **Enter STMP3770 HID Recovery Mode**:
   - Remove all batteries from the calculator.
   - **Hold `ON/C`** and plug in the USB cable, then release `ON/C`.
   - Verify USB device **`066f:3770`** appears (`lsusb` on Linux, "USB Input Device" in Windows Device Manager).

   ![HID Recovery Mode](Image/0.png)

3. **Load `OSLoader.sb` into RAM**:
   - **Hold `F3`** on the calculator while running:
     ```bash
     ./tools/sbtools/sbloader OSLoader.sb -d
     ```
     (Windows: `sb_loader.exe -f OSLoader.sb`)
   - Keep holding `F3` until **`USB EDB Maintenance`** appears (`RO=0`).
4. **Flash `OSLoader.sb` and `ExistOS.sys` to NAND**:
   ```bash
   # Step 1: Hold F3, flash OSLoader.sb (page 1408, mark boot) & reboot
   ./tools/edb -r -s -f OSLoader.sb 1408 b
   ```
   > Keep holding **`F3`** through the reboot until **`USB EDB Maintenance`** returns (`RO=0`), then run:
   ```bash
   # Step 2: Flash ExistOS.sys (page 1984) & reboot
   ./tools/edb -r -s -f ExistOS.sys 1984
   ```
5. **First Boot Format**: On a blank/stock flash partition, press **`F2`** when prompted to format FatFs and enter the desktop (`Enter` retries mount; `F6` skips).

### 4.3 Upgrading an Existing ExistOS Install

- **System-only update (when already on GCC 10.3.1 `v3.5`–`v4.0` Loader)**:
  1. Back up user files (`/calc_vars.txt`, `/calc_history.txt`, `/history5.txt`, `/existos_config.json`, and `.bak` copies) in `F2` USB MSC mode, safely eject, and keep the previous `ExistOS.sys` for rollback.
  2. Verify the `ExistOS.sys` SHA-256 against the [Release & Rollback Ledger](docs/DEVICE_VALIDATION.md).
  3. Hold `F3` while pressing `ON + F6`. Wait for `USB EDB Maintenance` (`RO=0`) and run:
     ```bash
     ./tools/edb -r -s -f ExistOS.sys 1984
     ```
     The calculator verifies each written page and reboots automatically.
- **Need `v3.7.1` `OSLoader` (`QuickOff` / `panel_retry`) or uncertain Loader version**: Follow Step 4 in [Section 4.2](#42-first-time-install-from-stock-hp-firmware-linux--windows) to flash `OSLoader.sb` first, then `ExistOS.sys`.

### 4.4 Accessing Internal Storage (USB MSC Data Mode)

1. Hold **`F2`** at power-on / reboot until **`USB MSC Mode`** appears.

   ![USB MSC Mode](Image/38.png)

2. An ~80 MB FAT32 drive mounts on your computer.
3. **Always safely eject/unmount on your PC first**, then press **`VIEWS`** on the calculator so in-flight writes drain and Dhara FTL syncs cleanly to NAND.

![MSC Drive](Image/39.png)
![MSC Size](Image/40.png)

[MicroPython file transfer and examples](USER_GUIDE_en.md#python)

### 4.5 Unbricking & Flashing Back to Stock HP Firmware

- **Hardware ROM recovery**: Remove batteries → hold `ON/C` + plug USB → run `sbloader OSLoader.sb -d` from immutable ROM recovery.
- **Restore HP Stock Firmware**: Press **`ON + F5`** anywhere to open the Recovery Menu → press **`F2`** (`Erase All Flash`) and confirm (irreversible). After completion, reboot and use the official HP updater on Windows.

---

## 5. Quick start

**`F1: Apps`** 6 primary tiles (**Calc / Files / Term**, **3D Plot / Python / Set**) + single-row 6-pill bottom bar (**`4 Lab` / `5 Unit` / `6 Base` / `7 Solv` / `8 Prob` / `9 Cpx`**).

| Shortcut / Sequence | Action |
| :--- | :--- |
| `HOME` / `APPS` | Return to launcher / open Calc (`VIEWS` switches 6 Calc views without importing draft) |
| `HOME → 2` / `3` / `4`–`9` / `0` | Launch **MicroPython** / **3D Plot** / **Study Lab** (Units, Base-N, Solver, Probability, Complex) / **2-Page Keymap Sheet** |
| `SHIFT + 7 / 4 / 1 / 0` (Apps) | Direct launcher shortcuts for **List / Matrix / Python / Files** |
| `F1`–`F6` (Desktop) | Jump to `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` (`Files`: `VARS → 1–6` file actions, `SHIFT+(`/`)` path clipboard) |
| `SHIFT` (any screen) | Bottom `F1–F6` softkey bar flips dynamically to shifted actions (Calc editor: `Wrap / Pair / Find / 2D / Lab / Guide`) |
| `SHIFT + (` / `SHIFT + )` | Universal keycap Copy / Paste across Calc draft/Wrap/history, Study Lab, `NUM` table, List stats, and Files |
| `F5 Set → Language` / `HOME → F5 → SHIFT → 0` | Switch **English / Simplified Chinese** live (default English; second combo always restores English) |
| `SHIFT + HOME → F2` (inside Calc) | Switch **Natural / Linear** layout, **Auto solve**, and **Alpha mode (Once/Lock)** |
| `VIEWS` / `SHIFT + VIEWS` (inside Calc) | Jump to next field (empty slots first in Natural) / switch RAM-only **A/B dual drafts** |
| `MATH` / `SHIFT + F6` | 339-entry catalog (incl. contiguous pinyin initials) / **unified-template** prefix completion (43 examples when blank) |
| `NUM → VARS` (Insert X) | Insert the highlighted table row's `x` at the Calc caret |
| `F3` (Calc `F<>D`) / `SHIFT + F2` | Toggle latest result (incl. real matrices & lists, leaving `ans` unchanged) / jump to matching bracket in Calc & SYMB |
| `SHIFT + 4` / `SHIFT + 7` | 5×5 Matrix catalog (`M1..M9`, `MATH` opens Matrix tools) / 24-item List catalog (`L1..L9`, `MATH` Vector tools, `NUM` stats/boxplot) |
| `SYMB` / `PLOT` / `NUM` | 2D plotter trinity (`SYMB`/`PLOT` cycles **`Func ↔ Param ↔ Polar`**; `PLOT`: `0`/`6` pin x, `5` slope, `7` Box, `8` Shade, `9` integral, `MATH`/`SH+F4` 9 actions) |
| `SHIFT + ON` / `ON + [+]/[-]` | Persist config/history/vars & safe power-off (incl. `QuickOff`) / live LCD contrast |
| Boot + `F2` / `F3` | `USB MSC` data drive (copy `.py`, `/DATUM12.FNT`, or backups) / `USB EDB` writable flash mode (`RO=0`) |

For complete keybinding tables, examples, and limits, see the **[`v4.1` User Guide (`USER_GUIDE_en.md`)](USER_GUIDE_en.md)**:
[Quick start](USER_GUIDE_en.md#quick-start) · [Natural Input & Auto Solve](docs/NATURAL_INPUT.en.md) · [Global & Boot Keys](USER_GUIDE_en.md#keys) · [Launcher, 3D Plot & Files](USER_GUIDE_en.md#launcher) · [Study Lab](USER_GUIDE_en.md#study-lab) · [Calc, Completion, Matrix/List & 2D Plot](USER_GUIDE_en.md#calc) · [MicroPython](USER_GUIDE_en.md#python) · [Precision, Limits & Recovery](USER_GUIDE_en.md#limits)

[File manager](USER_GUIDE_en.md#files-workflows) · [Copy and paste](USER_GUIDE_en.md#clipboard) · [USB backup and recovery](USER_GUIDE_en.md#usb-archive)

---

## 6. Building from Source (Linux / Windows)

### 6.1 Toolchain & Host Dependencies

- **Recommended Release Toolchain**: `gcc-arm-none-eabi` **10.3-2021.10** ([Linux](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-x86_64-linux.tar.bz2) · [Windows](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-win32.exe?rev=29bb46cfa0434fbda93abb33c1d480e6&hash=B2C5AAE07841929A0D0BF460896D6E52)); Giac and LibTomMath are compiled from source since Phase 6. **GCC 14.2.1** is also verified ([docs/HARDENING_GUIDE.md](./docs/HARDENING_GUIDE.md)).
- **Linux Host Packages (Debian / Ubuntu)**:
  ```bash
  sudo apt-get update
  sudo apt-get install -y build-essential cmake make pkg-config libcrypto++-dev libusb-1.0-0-dev
  ```

### 6.2 Linux udev Rules

```bash
sudo cp 99-hp39gii.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
```

### 6.3 Building Host Tools & Firmware

Run from the repository root. The example below uses GCC 10.3.1 (recommended release baseline); for GCC 14.2.1 use a separate build directory and set `HP39_TEXT6=OFF`.

```bash
make -C tools/sbtools -j"$(nproc)"
cmake -S tools/sys_signer -B build/host-signer
cmake --build build/host-signer -j"$(nproc)"
cp build/host-signer/sysigner tools/sysigner
cmake -S tools/edb-unix -B build/host-edb
cmake --build build/host-edb -j"$(nproc)"
cp build/host-edb/edb tools/edb

export PATH="/path/to/gcc-arm-none-eabi-10.3-2021.10/bin:$PATH"
cmake -S . -B build -DEXISTOS_ENABLE_USB_CHARGING=OFF \
  -DHP39_ENABLE_AUDITED_SQRT_STREAM=ON -DHP39_TEXT6=ON \
  -DHP39_VROM_ARM_COPY=ON -DHP39_VROM_BORROW_KIB=64 -DHP39_ZRAM_CLEAN_RETRY=ON \
  -DHP39_PAGER_DIAGNOSTICS=ON -DHP39_VROM_INDEXED=OFF \
  -DHP39_VROM_PTE=SHADOW -DHP39_ZRAM_BURST=ALL -DHP39_LCD_STRIPS=WIDE \
  -DHP39_MMU_LINES=ON -DHP39_FTL_META=ON \
  -DHP39_IDLE_PTE_KIB=32 -DHP39_ABT_SOFT=ON -DHP39_ABT_ENABLE_BYTE=1 \
  -DHP39_MTD_READCOPY132=ON -DHP39_MTD_COPY_BYTE=1
cmake --build build -j"$(nproc)"
```

### 6.4 Binary Verification & Telemetry

Hardware-verified `v4.3 Datum` reference sizes: GCC 10.3.1 `ExistOS.sys` **`3,933,608 B`**, `OSLoader.sb` **`101,552 B`**; GCC 14.2.1 `ExistOS.sys` **`3,984,892 B`**, `OSLoader.sb` **`99,776 B`**. Build stamps (`GPT+Gemini v4.3 Datum` in this repo), flags, paths, and timestamps affect local hashes—verify full SHA-256 before flashing. [v4.3 Notes](RELEASE_NOTES.md) · [RTC Recovery Details](docs/RTC_RECOVERY.md) · [Release & Validation Ledger](docs/DEVICE_VALIDATION.md)

```bash
ASAN_OPTIONS=detect_leaks=0 bash tests/run.sh
PYTHONPATH=build/arm-sim python3 tests/arm/rtc.py build/OSLoader/rom.elf --system build/System/sys.elf
./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
arm-none-eabi-size build/OSLoader/rom.elf build/System/sys.elf
arm-none-eabi-nm -n build/System/sys.elf | grep -E ' (_sys_entry|__HEAP_START|mp_div)$'
sha256sum build/OSLoader/OSLoader.sb build/System/ExistOS.sys
```

CDC telemetry uses 14400 bps on `/dev/ttyACM0`.

---

## 7. Experimental Features & Scope Notes

- **USB NiMH Battery Charging (Compile-Time Disabled by Default)**: Stepped down internally to ~1.4V. **Never enable with non-rechargeable alkaline batteries.** Protected with VBUS, fault detection, and `STOP_ILIMIT`, and locked off via `-DEXISTOS_ENABLE_USB_CHARGING=OFF`. Enable only if you exclusively use 1.2V NiMH rechargeable cells and pass `-DEXISTOS_ENABLE_USB_CHARGING=ON` (`Image/41.png`).

  ![Charging Test](Image/41.png)

- **Windows Emulator**: Compatible with upstream [ExistOS Emulator](https://github.com/ExistOS-Team/ExistOS-Emulator/releases/tag/Latest) (`Image/46.png`).
- **Disabled Upstream Modules**: `System/emu48`, `System/gb`, `System/applications/system/clockman.c`, and `System/filesystem/littlefs` remain disabled and excluded from active builds.

---

## 8. License & Acknowledgments

Distributed under the **[GNU General Public License v3.0](./LICENSE)**.

### Acknowledgments
- **Upstream**: [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) contributors
- **Libraries & Tools**: [Giac / Xcas](http://www-fourier.ujf-grenoble.fr/~parisse/giac.html) ([parisseb](https://github.com/parisseb)), [MicroPython 1.28.0](https://micropython.org/) ([MIT License](System/third_party/micropython/vendor/LICENSE)), [FreeRTOS](https://github.com/FreeRTOS/FreeRTOS), [TinyUSB](https://github.com/hathach/tinyusb), [FatFs](http://elm-chan.org/fsw/ff/00index_e.html), [dhara](https://github.com/dlbeer/dhara), [MiniLZO](https://www.oberhumer.com/opensource/lzo/), [TLSF](http://www.gii.upv.es/tlsf/), [GMP](https://gmplib.org/), [LibTomMath](https://github.com/libtom/libtommath), and [edb-unix](https://github.com/ExistOS-Team/edb-unix) ([yuuki410](https://github.com/yuuki410))
- **AI-Assisted Engineering Disclosure**: Architecture overhaul, security hardening, cross-review, unit tests, and hardware verification documentation were developed collaboratively with **GPT + Gemini**.
