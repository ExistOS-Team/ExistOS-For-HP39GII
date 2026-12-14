# ExistOS for HP 39gII (Gemini + GPT Refactored Edition)

[中文文档 (`README.md`)](./README.md) | [v3.0 Release Notes](./RELEASE_NOTES.md) | [User Guide](USER_GUIDE_en.md) | [Hardening & Audit Guide (`HARDENING_GUIDE.md`)](./HARDENING_GUIDE.md) | [Architecture Handoff (`HANDOFF.md`)](./HANDOFF.md) | [License (GPL-3.0)](./LICENSE)

> [Current release and checksums](RELEASE_CANDIDATE.md) · Current **`v3.0`** build (`opt38`: MicroPython 1.28.0, standalone 3D surface plotter, 4-curve 2D plotter & 9-action analysis, list statistics/boxplots, radical/matrix/list `F<>D` previews with stable input typesetting & multi-tree formula cache, live bracket pairing & `SHIFT + F2` jumps, corrected infinity/limit glyphs, and low-battery adaptive DVFS) passed dual-toolchain builds, 9 host ASan/UBSan/LSan suites, 48 ARM926 simulation tests per toolchain, and physical HP 39gII hardware verification with good results.

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](./LICENSE)
[![Build & Release](../../actions/workflows/build.yml/badge.svg)](../../actions/workflows/build.yml)

> **Release & Disclosure Notice**: This repository is a deeply refactored, hardened community release forked from [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) (`main` @ `af62335`), refactored, audited, cross-reviewed, and documented with **Gemini + GPT**; the current `v3.0` (`opt37`) build has passed dual-toolchain, host/ARM926 regression, and physical HP 39gII hardware verification with good results. It is independently open-sourced under **GNU GPL v3.0**. **When upgrading from stock HP firmware or an older ExistOS build (including `v2.0`), always flash this release's `OSLoader.sb` first before flashing `ExistOS.sys`.**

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
| **USB** | High-Speed OTG | TinyUSB CDC telemetry + MSC volume (read-only `RO=1` by default; hold `F3` at boot for writable `RO=0` EDB mode) |

---

## 2. Key Improvements & Features

### 2.1 Native Modern 16-Grayscale CAS Calculator (`Calc`)

Replaces legacy `System/applications/user/khicas/` and `Libs/libkcasgui.libcpp` with native [CalcEngine](./System/applications/user/calc/CalcEngine.cpp), [CalcApp](./System/applications/user/calc/CalcApp.cpp), [CalcPretty](./System/applications/user/calc/CalcPretty.cpp), [CalcCatalog](./System/applications/user/calc/CalcCatalog.cpp), and [CasStubs](./System/applications/user/calc/CasStubs.cpp) directly driving Giac:

- **Async Instant-On & Anti-Fragmentation**: Pressing `ENTER` on `Calc` (or auto-booting into `Calc`) renders the UI while `CalcEval` initializes Giac on a dedicated `28 KB` static stack (`g_cas_stack`). `System/CMakeLists.txt` compiles pruned `giac_cas` and ARM `-O2` `tommath_hp39` directly from source (`HP39` builds `input_parser.cc` with `YYINITDEPTH=200`, cutting `giac_yyparse()`'s stack frame from `40.5 KB` down to `~2.4 KB`).
- **Root-Cause Source Fixes, Radical `rref` Hardening & Semantics**: Fixed directly in `Libs/src/khicas`: `identificateur.cc` emits `"pi"` instead of UTF-8 `"π"`, `global.cc` defaults `python_compat` to `0` (`false`) for caret `^` power output and calculus `int()`, `gen.cc`/`rpn.cc` serialize polar complex values natively as `polar_complex(r,theta)` while eliminating `delete_ref_vecteur()` buffer leaks, and `vecteur.cc`/`sym2poly.cc`/`alg_ext.cc`/`gausspol.cc`/`modfactor.cc`/`subst.cc`/`poly.h` harden radical `rref` against ≥4-root extension overflow crashes, composite-radicand blowups, and async `ON/C` interrupt hazards. Together with `autosimplify("regroup")`, `wrapAutoSimplify()`, post-eval integral simplification, `formatGiacSafe()`, and `calcNormalizeMathUtf8()`, stored expressions preserve lossless `list[...]`/`set[...]`/`poly1[...]`/`oo` round-trip semantics on `CopyR` and `/calc_vars.txt` reload.
- **Inline & Full-Screen 2D Natural Math Display**: History cards default to adaptive inline 2D rendering with per-card layout caching (`layout_inner_w`) and scratch `PrettyCtx` reuse (toggleable via `SHIFT+HOME` and persisted in config; tall matrices use tightened `2 px` row gaps and expand card height up to `77 px`), supporting integrals `∫` (bounds + `dx`), sums `∑`, products `∏`, limits `lim`, derivatives `d/dx`, n-th roots, fractions, matrices (unwrapped `matrix[...]`), lists/solve tuples (unwrapped `list[...]`), sets (`set[...]`/`set[ ]` → `{}`), polar `∠`, `oo`/`-oo` (`∞`/`−∞`, with both loops closed at either font size), subscripts/indexing (`poly1[...]`/`a[0]`), absolute values, `e^u`, binomials, Greek symbols, top-level comma sequences, implicit multiplication, and adaptive parentheses. Any long formula opens in a pan-capable full-screen 2D viewer (`Both` / `Res` / `In`, `<Prev` / `Next>`).
- **125-Command Searchable CAS Catalog (`MATH`)**: Organized into 8 categories (`All`, `Calc`, `Alg`, `Solve`, `Mat`, `Trig`, `Num`, `Stat`) with instant prefix-first letter filtering (no `ALPHA` toggle needed) and cursor-positioned template insertion.
  - In `MATH`, `F4 Page` advances five entries and `SHIFT+F4` goes back. `SHIFT+↑/↓` jumps to the first/last result. Left/right changes category and `F3` clears the filter. Try `MATH → F4 → ↓ → F5`, fill `x²` in `sum(,x,1,10)` and press `ENTER` for 385.
- **Persistent Variables, History & Number Formatting (`VARS`)**: `M1..M9` and `L1..L9` are Giac bindings committed immediately on catalog save/clear, with remaining variables and history saved on Calc exit (`/calc_vars.txt`/`.bak`, `/calc_history.txt`/`.bak`). Includes live-only **`F3 F<>D`** fraction/decimal preview (for scalars, supported freshly evaluated real matrices up to 8×8 and flat lists up to 24 entries, without altering `ans` or default mode), configurable significant digits and `Auto`/`SCI` formatting, exact big integers with `0b`/`0o`/`0x` base formatting (`integer_format(2/8/10/16)`), bracket pairing, highlighting, `SHIFT + F2` jumps and completion, `ON/C` interrupt, and session `ans` chaining.

Default exact `rref` uses a bounded elimination routine for matrices up to 5×6 with integers, fractions and simple square roots with rational coefficients. Unsupported inputs and arithmetic overflow fall back to Giac. Implicit plots redraw in the background and can be cancelled with `ON/C`. The current `v3.0` (`opt37`) build has passed host regression, ARM926 emulation, and physical HP 39gII hardware verification. See the [test results and limitations](HANDOFF.md#27-2026-12-12-性能复核与回归).

<a id="calc-views"></a>

### 2.2 4-Curve Grayscale 2D Plotter (`SYMB` / `PLOT` / `NUM`) & Matrix/List Editors

- **4 Solid 16-Level Grayscale Curves**: Plots up to 4 explicit functions `y=f(x)` or general implicit equations `F(x,y)=G(x,y)` (`f1..f4`) using distinct solid 2 px grayscale shades (`0 / 68 / 119 / 153`, replacing dashed strokes) over a muted grid/axes with a bottom-left swatch legend.
- **Explicit sampling and ARM equation rasterization**: Pure-C dual-variable RPN bytecode with a compact constant pool renders explicit curves across 256 columns. General equations use an **ARM `-O2` 2-level Adaptive Marching Squares** rasterizer (`64×24 → 2×2 px`) with coarse-edge midpoint caching, midpoint pole-jump rejection, and on-demand `3,136 B` 1-bit bitmaps, falling back cleanly to interruptible Giac 1D/2D sampling (`PlotVarGuard` prevents stored `x`/`y` variables from shadowing plot evaluation).
- **Full redraws**: Explicit plots reuse the same samples and accelerate only unambiguous pixel decisions, with double fallback. Switching Trace/Pan on four curves used 46–48% of the previous ARM emulation blocks; zooming with resampling used 77–78%. Neither ratio measures physical calculator speed.
- **HP 39gII `SYMB`/`PLOT`/`NUM` Trinity & 9-Action Plot Analysis**: Full-screen `SYMB` manages `f1..f4` checkboxes, grayscale swatches, and inline editing; `PLOT` defaults to `1:1` square aspect with `Trace` (`UP/DOWN` cycles implicit branches & active curves, `1`–`4` jump to `f1..f4`), `Pan`, zoom (`+`/`-`), merged `Auto Y` / `1:1` (`F4`), **Pin `x` (`0` / `6`)**, **Live binary64 chain-rule slope (`5`)**, and **Signed integral (`9`)**; `MATH`/`SHIFT+F4` opens 9-action **Plot Analysis** (`Root`, `Min`, `Max`, `Intersect` incl. explicit+implicit, `Slope dy/dx`, `Jump to x=...`, `Window Setup`, `Value Table`, `Signed integral`); `NUM` adds large-x `Base` offset and a second `NUM` press for single-row 17-digit readout; `SHIFT+PLOT` / `SHIFT+NUM` setup forms accept `pi`/`e`.
- **Auto Y**: Press `F4` in `PLOT` to fit all usable explicit curves. One curve with no real samples no longer blocks the others. Implicit-only plots keep their window. While waiting, press `F4` again to cancel just the fit; after fitting, it restores `1:1`. Manual window changes and reset take priority.
- **Implicit curves**: In `SYMB → ENTER` use `F3` for y and `F4` for =, for example `x^2+y^2=1`. Press `ENTER → PLOT`. Trace with Left/Right, change branches with Up/Down, zoom with `F2/F3` and interrupt a redraw with `ON/C`. A finite mesh can miss small features; `NUM` shows `eq` for implicit slots.
- **Roots and numerical limits**: `PLOT → MATH → 1` searches near Trace (left wins ties). Directly invertible expressions such as `(x-0.123)^2` and `(x-0.123)*(x-0.124)` can locate contacts or closely spaced roots between samples. Press `NUM` to inspect the result at that x. `MATH → 4` also handles contacts with a horizontal literal. Other expressions still rely on sampled zeros or a sign change; “not found” does not rule out a root. An overflowing pan or an indistinguishable table step keeps the previous settings.
- **Full Physical Keypad Utilization & List Statistics**: `SHIFT+4` 5×5 **Matrix Editor** (`M1..M9`, `rref`/`det`/`inv`/`tran`/`eig`), `SHIFT+7` 24-item **List & Stats Editor** (`L1..L9`, 1-var/2-var summary, 5-number boxplot, least-squares linear fit + Pearson `r`, scatter trace), `SHIFT+Vars` 24-item Special Chars grid, `SHIFT+(`/`)` Copy/Paste clipboard, `SHIFT+HOME` Modes (with live LCD contrast `20..110`), and `SHIFT+VIEWS`/`SHIFT+0` 2-page keymap help.

### 2.3 Standalone 3D Surface Plotter (`3D Plot`) & MicroPython 1.28.0

- **Standalone 3D Surface Plotter (`3D Plot`, `HOME → 3`)**: Dedicated `25×25` numerical RPN surface builder (`z=f(x,y)`, zero CAS dependency, `< 6 KiB` on-demand heap) with a Q16 reciprocal-multiply painter. Supports Orbit (arrows, `4/6` 90° yaw, `2/8` 15°/75° tilt), zoom, shaded/wireframe toggle, 6 built-in examples, partial-redraw point `Trace`, and **`X-Z` / `Y-Z` cross-sections** (`PLOT` / `SHIFT+F5`) sharing the surface Z scale and hole-aware connectivity.
- **MicroPython 1.28.0 embed (`Python`, `HOME → 2`, MIT)**: Built-in double precision, `math`, big integers, and GC sharing the 28 KiB `g_cas_stack` mutually exclusively with `CalcEval` (24 KiB on-demand GC arena, no second static worker stack). Includes a **1,024 B RAM-only scratchpad** (`SYMB`), USB MSC `.py` scripts up to **8 KiB**, interactive `input()` (notification-parked without consuming execution budget), **`show_data()`** scatter/fit/boxplot viewer, and cooperative 30 s / 1M checkpoint cancellation (`ON/C`).

### 2.4 Modern Grayscale Desktop & Low-Latency Pipeline

- **English-only UI**: 16 gray levels, a 16,256-byte 4bpp framebuffer and dirty rectangles. No language selector or Chinese glyph tables. Legacy settings open in English without losing other preferences. Files displays non-ASCII name bytes as `\xHH`; FatFs receives the original paths without renaming.
- **Unified `F1`–`F6` Workbench**: `Apps` launcher, `Files` explorer with `4 KB` ASCII text previewer, `Term` interactive shell (13 commands + 4-entry history), `Sys` resource dashboard, `Set` scrollable settings with inline clock editor, and `Info` quick-reference screen.
- **Power & VRAM Efficiency**: TopBar updates only on minute or `0.1V` battery changes; `Calc` and `SYMB` update changed cells and scroll marks, repainting just one cell when the cursor blinks; fixed double-WFI idle sleep bug in `OSLoader`.

### 2.5 OSLoader Kernel Optimization & Security Hardening

- **Massive Memory Reclamation**:
  - Adopted **4 MB 1 KB Fine L2 VROM + 10 KB `.cached_bss` exclusive LRU L2 victim & sibling read-ahead cache** (128 × 1 KB L1 slots with first 16 KB pinned + 10 × 1 KB L2 slots = **138 independent 1 KB code pages in RAM**, single 2 KB direct GPMI DMA pre-populating the sibling half `page_va ^ 1024`), paired with **`68 KB` physical VRAM (Clock second-chance eviction) + `112 KB` ZRAM = `336 KB` on-chip logical RAM**; added O(1) direct page lookup tables, `.cached_bss` 1 KB staging buffer for `-marm -O3` MiniLZO, in-place SVC fast paths for `LL_SWI_ENABLE_IRQ`/`GET_CONTEXT`/`SET_CONTEXT`/`RESTORE_CONTEXT`/`SWI 0`, removed the 10× slowdown trap in `MTD_Task`/`waitIRQ`, fixed the boot `setCPUDivider` clock race, and upgraded 4bpp LCD flushing to single-window ping-pong async DMA.
  - Added lock-free zero-SWI heap unlock `vTaskResumeAllFast()` (skipping SVC critical sections in ~99.9%+ of `malloc`/`free` calls); compiled pruned `giac_cas` (40 `.cc` modules, excluding 9 unused desktop modules and dead `libgmp.libcpp`) in compact Thumb `-Os` alongside ARM `-O2` `tommath_hp39` (119 `.c` files promoted to Tier 2) and ARM `-O2` hot micro-kernels (`SysIRQ`, FreeRTOS, `newlib_stub`, `CalcPretty`, `CalcEngine::evalRpnAt`, and general-equation Adaptive Marching Squares), with `--stub-group-size=65536` local veneers and first-16 KB pinned VROM clustering (opt37 `ExistOS.sys`: `~3.45 MiB` / `3,619,644 B`), preserving **`~244.1 KiB`** contiguous on-chip dynamic heap.
- **Storage, Flashing & Config Reliability**:
  - Fixed NAND/GPMI/ECC/Dhara error propagation; added per-page readback verification after flash writes, backup-first dual-copy boot metadata writes, and FTL/FatFs/USB MSC flush error propagation;
  - EDB MSC volume stays `RO=1` on normal boot unless **`F3`** is held at startup (`USB EDB Maintenance`);
  - Dual-slot atomic JSON config (`/existos_config.json` & `.bak`) with non-fatal OOM fallbacks and zero-heap `UI_CrashScreen()`.
- **Low-Battery Adaptive DVFS, Brownout & RTC Persistence**: Keeps `DIV_CPU >= 2` (`216/144 MHz`) across FTL, ST7586S 8× LCD charge pump startup, and System init; applies 3-tier battery-voltage DVFS (`432 MHz / 1475 mV`, `288 MHz / 1375 mV`, `144 MHz / 1300 mV` with hysteresis and `+25 mV / 100 µs` stepped `VDDD` ramping); links `VDDD`/`VDDIO`/`VDDA`/`BATT` brownout IRQs to `<2 µs` emergency divider throttling (`2→3→4`), race-free sequence tracking, 5 s cooldown recovery, and `FTL_Sync()` safe power-off; fixes battery-only LRADC ch 7 refresh plus USB 5V hot-unplug DC-DC handover; releases RTC reset without writing seconds. Boot and shutdown use bounded 50 ms synchronization waits, avoid overwriting pending updates and keep the oscillator settings if no 32.768 kHz crystal is reported. Register-model tests do not prove battery-backed retention on real hardware. Total power loss can still erase time.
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
├── RELEASE_NOTES.md                   # v3.0 bilingual release notes & quick start (attached to GitHub Releases)
├── USER_GUIDE.md / USER_GUIDE_en.md   # Chinese & English user operation manuals (attached to GitHub Releases)
├── RELEASE_CANDIDATE.md               # Current release sizes, SHA-256 & hardware verification status
├── HANDOFF.md / HARDENING_GUIDE.md / WORKFLOW_BENCHMARK.md
├── examples/python/                   # MicroPython examples (hello.py / scale.py / fit.py)
├── tests/                             # Host ASan/UBSan/LSan & ARM926 simulation test suites
├── OSLoader/                     # SRAM microkernel & bootloader (512 KB physical SRAM)
│   ├── boot/core/                # Pure ARM startup/vectors (boot_asm.S) & boot manager
│   ├── boot/services/            # Async LLAPI/MTD/FTL/Display/Key/USB/VM FreeRTOS services
│   ├── drivers/                  # STMP3770 LCDIF, GPIO matrix keypad, GPMI NAND, Power/Clk/RTC/USB
│   ├── HAL/                      # Hardware abstraction, Dhara FTL, MTD readback verification
│   ├── VmMgr/                    # ARM926EJ-S MMU, VIVT cache coherency, MiniLZO ZRAM, TLSF
│   └── LowLevelAPI/              # SWI dispatch & user-range pointer validation
├── System/                       # Main OS & apps (0x02000000 virtual address space)
│   ├── core/                     # Pure ARM ISR entry (sys_startup.S), main, VROMLoader, SystemConfig
│   ├── applications/user/calc/   # Native Calc / Plotter / Pretty-Print / Catalog / CasStubs
│   ├── applications/user/surface/ # 3D Plot
│   ├── applications/user/python/  # MicroPython UI
│   ├── third_party/micropython/   # v1.28.0 embed, MIT
│   ├── graphics/                  # 4bpp UI, ASCII
│   ├── filesystem/               # FatFs R0.14b + POSIX wrappers (littlefs retained unbuilt)
│   ├── crush/                    # Crash capture & zero-heap panic screen
│   └── emu48/, gb/, applications/system/clockman.c  # Legacy unbuilt experimental modules
├── Script/                       # Linker scripts (ldr_ld.script, sys_ld.script) & build_fw.bd
├── Libs/                         # Pruned Giac/LibTomMath sources (Libs/src/khicas, libtommath-0.39) & GMP headers (Libs/src/gmp/include)
├── tools/                        # Host flashing/signing tools (all sources vendored in-tree)
│   ├── edb-unix/                 # Hardened Linux EDB flasher (GPL-3.0)
│   ├── sbtools/                  # Hardened elftosb / sbloader / sbtoelf
│   ├── sys_signer/               # ExistOS.sys symbol hash signer
│   └── edb.exe, sysigner.exe, sbtools_win/  # Upstream Windows binaries
└── Image/                        # Hardware recovery, USB MSC, charging & emulator screenshots
```

---

## 4. Download, Installation & Flashing

### 4.1 Safety Prerequisites

1. **Always match `OSLoader.sb` and `ExistOS.sys`**: This release adds new OSLoader VM partitioning and `LL_SWI_DISPLAY_FLUSH_4BPP` / `LL_SWI_DISPLAY_SET_CONTRAST` / `LL_SWI_PWR_RESET` calls. **Flash `OSLoader.sb` first before flashing `ExistOS.sys`.**
2. **Use the hardened Linux host tools**: Build `tools/edb`, `tools/sbtools/sbloader`, and `tools/sysigner` from this repo (or download them from the [Releases](../../releases) page).
3. **Read-Only Boot Protection**: Normal boot mounts the EDB volume read-only (`RO=1`). Hold **`F3`** at boot until `USB EDB Maintenance` (`RO=0`) appears before flashing.

### 4.2 First-Time Install from Stock HP Firmware (Linux / Windows)

1. Download `OSLoader.sb`, `ExistOS.sys`, and the accompanying `RELEASE_NOTES.md` / `USER_GUIDE_en.md` from the latest `v3.0` [Releases](../../releases) (Windows users can use `tools/sbtools_win/sb_loader.exe`, `tools/edb.exe`, or [ExistOS Updater v2](https://github.com/ExistOS-Team/ExistOS_Updater_v2/releases)).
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

- **System-only update (same OSLoader generation)**:
  1. Hold **`F3`** while pressing **`ON + F6`** to reboot into `USB EDB Maintenance` (`RO=0`).
  2. Run `./tools/edb -r -s -f ExistOS.sys 1984` (~4 seconds with per-page readback verification).
- **OSLoader + System update**: Follow Step 4 in Section 4.2.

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

**`F1: Apps`** 6-tile launcher: top row **Calc / Files / Term**, bottom row **3D Plot / Python / Set**.

| Shortcut / Sequence | Action |
| :--- | :--- |
| `HOME` / `APPS` | Return to launcher / open Calc (`VIEWS` switches 6 Calc views without importing draft) |
| `HOME → 2` / `HOME → 3` | Launch **MicroPython** / **3D Plot** directly |
| `F1`–`F6` (Desktop) | Jump to `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| `F3` (Calc `F<>D`) / `SHIFT + F2` | Toggle latest result (incl. real matrices & lists, leaving `ans` unchanged) / jump to matching bracket in Calc & SYMB |
| `SHIFT + 4` / `SHIFT + 7` | 5×5 Matrix catalog (`M1..M9`) / 24-item List & Stats catalog (`L1..L9`, `NUM` for stats/boxplot) |
| `SYMB` / `PLOT` / `NUM` | 4-curve plotter trinity (`PLOT`: `0`/`6` pin x, `5` live slope, `9` signed integral, `MATH` 9 actions) |
| `SHIFT + ON` / `ON + [+]/[-]` | Persist config/history/vars & safe power-off / live LCD contrast |
| Boot + `F2` / `F3` | `USB MSC` data drive (copy `.py` or backups) / `USB EDB` writable flash mode (`RO=0`) |

For complete keybinding tables, examples, and limits, see the **[User Guide (`USER_GUIDE_en.md`)](USER_GUIDE_en.md)**:
[Quick start](USER_GUIDE_en.md#quick-start) · [Global & Boot Keys](USER_GUIDE_en.md#keys) · [Launcher & 3D Plot](USER_GUIDE_en.md#launcher) · [Calc, Matrix/List, Stats & 2D Plot](USER_GUIDE_en.md#calc) · [MicroPython](USER_GUIDE_en.md#python) · [Precision, Limits & Recovery](USER_GUIDE_en.md#limits)

---

## 6. Building from Source (Linux / Windows)

### 6.1 Toolchain & Host Dependencies

- **Recommended Release Toolchain**: `gcc-arm-none-eabi` **10.3-2021.10** ([Linux](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-x86_64-linux.tar.bz2) · [Windows](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-win32.exe?rev=29bb46cfa0434fbda93abb33c1d480e6&hash=B2C5AAE07841929A0D0BF460896D6E52)); Giac and LibTomMath are compiled from source since Phase 6. **GCC 14.2.1** is also verified ([HARDENING_GUIDE.md](./HARDENING_GUIDE.md)).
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

```bash
git clone https://github.com/1538zhangziye/ExistOS-For-HP39GII.git
cd ExistOS-For-HP39GII

# 1. Build vendored Linux host tools (no external git submodules required)
make -C tools/sbtools -j"$(nproc)" && make -C tools/sbtools clean
cmake -S tools/sys_signer -B /tmp/sys_signer_build && cmake --build /tmp/sys_signer_build -j"$(nproc)"
cp /tmp/sys_signer_build/sysigner tools/sysigner && rm -rf /tmp/sys_signer_build
cmake -S tools/edb-unix -B /tmp/edb_build && cmake --build /tmp/edb_build -j"$(nproc)"
cp /tmp/edb_build/edb tools/edb && rm -rf /tmp/edb_build

# 2. Configure & build firmware (USB charging OFF by default)
export PATH="/path/to/gcc-arm-none-eabi-10.3-2021.10/bin:$PATH"
cmake -S . -B build -DEXISTOS_ENABLE_USB_CHARGING=OFF
cmake --build build -j"$(nproc)"
```

### 6.4 Binary Verification & Telemetry

GCC 10.3.1 reference sizes for the opt38 candidate: `build/OSLoader/OSLoader.sb` (`101,008 B`) and `build/System/ExistOS.sys` (`3,621,724 B`; the archived opt37 system is `3,619,644 B`):
```bash
./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
arm-none-eabi-nm -S build/System/sys.elf | grep -E " (__HEAP_START|g_ui_framebuffer|g_cas_stack|hp39_mpy_run|RunNativeCalc|IRQ_ISR|SWI_ISR|vTaskResumeAllFast)$"
arm-none-eabi-objdump -d build/System/sys.elf | grep -A 12 "<_ZN4giac12giac_yyparseEPv>:"
```
Expected: `sbtoelf` passes all CRC/SHA-1/CBC-MAC checks, `__HEAP_START = 0x02016FA0`, even ARM addresses for `IRQ_ISR`/`SWI_ISR`/`vTaskResumeAllFast`, and `movs r3, #200` in `giac_yyparse`. CDC telemetry outputs at `14400 bps` on `/dev/ttyACM0` (Linux requires `TCSETS2`/`BOTHER` with `DTR=1, RTS=0`).

---

## 7. Experimental Features & Scope Notes

- **USB NiMH Battery Charging (Compile-Time Disabled by Default)**: Stepped down internally to ~1.4V. **Never enable with non-rechargeable alkaline batteries.** Protected with VBUS, fault detection, and `STOP_ILIMIT`, and locked off via `-DEXISTOS_ENABLE_USB_CHARGING=OFF`. Enable only if you exclusively use 1.2V NiMH rechargeable cells and pass `-DEXISTOS_ENABLE_USB_CHARGING=ON` (`Image/41.png`–`43.png`).

  ![Charging Test](Image/41.png)

- **Windows Emulator**: Compatible with upstream [ExistOS Emulator](https://github.com/ExistOS-Team/ExistOS-Emulator/releases/tag/Latest) (`Image/46.png`).
- **Disabled Upstream Modules**: `System/emu48`, `System/gb`, `System/applications/system/clockman.c`, and `System/filesystem/littlefs` remain disabled and excluded from active builds.

---

## 8. License & Acknowledgments

Distributed under the **[GNU General Public License v3.0](./LICENSE)**.

### Acknowledgments
- **Upstream**: [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) contributors
- **Libraries & Tools**: [Giac / Xcas](http://www-fourier.ujf-grenoble.fr/~parisse/giac.html) ([parisseb](https://github.com/parisseb)), [MicroPython 1.28.0](https://micropython.org/) ([MIT License](System/third_party/micropython/vendor/LICENSE)), [FreeRTOS](https://github.com/FreeRTOS/FreeRTOS), [TinyUSB](https://github.com/hathach/tinyusb), [FatFs](http://elm-chan.org/fsw/ff/00index_e.html), [dhara](https://github.com/dlbeer/dhara), [MiniLZO](https://www.oberhumer.com/opensource/lzo/), [TLSF](http://www.gii.upv.es/tlsf/), [GMP](https://gmplib.org/), [LibTomMath](https://github.com/libtom/libtommath), and [edb-unix](https://github.com/ExistOS-Team/edb-unix) ([yuuki410](https://github.com/yuuki410))
- **AI-Assisted Engineering Disclosure**: Architecture overhaul, security hardening, cross-review, unit tests, and hardware verification documentation were developed collaboratively with **Gemini + GPT**.
