# ExistOS for HP 39gII (Gemini + GPT Refactored Edition)

[中文文档 (`README.md`)](./README.md) | [Hardening & Audit Guide (`HARDENING_GUIDE.md`)](./HARDENING_GUIDE.md) | [Architecture Handoff (`HANDOFF.md`)](./HANDOFF.md) | [License (GPL-3.0)](./LICENSE)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](./LICENSE)
[![Build & Release](../../actions/workflows/build.yml/badge.svg)](../../actions/workflows/build.yml)

> **Release & Disclosure Notice**: This repository is a deeply refactored, hardened community release forked from [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) (`main` @ `af62335`), refactored, audited, cross-reviewed, and documented with **Gemini + GPT**, and verified on real HP 39gII hardware. It is independently open-sourced under **GNU GPL v3.0**. **When upgrading from stock HP firmware or an older ExistOS build, always flash this release's `OSLoader.sb` first before flashing `ExistOS.sys`.**

---

## Contents

- [1. Overview & Hardware Target](#1-overview--hardware-target)
- [2. Key Improvements & Features](#2-key-improvements--features)
  - [2.1 Native Modern 16-Grayscale CAS Calculator (`Calc`)](#21-native-modern-16-grayscale-cas-calculator-calc)
  - [2.2 Dual-Function 2D Plotter (`Plot f1/f2`) & Value Table (`NUM`)](#22-dual-function-2d-plotter-plot-f1f2--value-table-num)
  - [2.3 Modern Grayscale Desktop & Low-Latency Pipeline](#23-modern-grayscale-desktop--low-latency-pipeline)
  - [2.4 OSLoader Kernel Optimization & Security Hardening](#24-osloader-kernel-optimization--security-hardening)
- [3. Repository Layout](#3-repository-layout)
- [4. Download, Installation & Flashing](#4-download-installation--flashing)
  - [4.1 Safety Prerequisites](#41-safety-prerequisites)
  - [4.2 First-Time Install from Stock HP Firmware (Linux / Windows)](#42-first-time-install-from-stock-hp-firmware-linux--windows)
  - [4.3 Upgrading an Existing ExistOS Install](#43-upgrading-an-existing-existos-install)
  - [4.4 Accessing Internal Storage (USB MSC Data Mode)](#44-accessing-internal-storage-usb-msc-data-mode)
  - [4.5 Unbricking & Flashing Back to Stock HP Firmware](#45-unbricking--flashing-back-to-stock-hp-firmware)
- [5. User Guide & Shortcuts](#5-user-guide--shortcuts)
  - [5.1 Global & Boot Shortcuts](#51-global--boot-shortcuts)
  - [5.2 Desktop Pages (`F1`–`F6`)](#52-desktop-pages-f1f6)
  - [5.3 Native `Calc`, 2D Pretty-Print, Plotter & Table Controls](#53-native-calc-2d-pretty-print-plotter--table-controls)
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
| **SoC / CPU** | STMP3770 (ARM926EJ-S @ 432 MHz mild OC) | `VDDD 1475 mV` / `HCLK 216 MHz`; Seg-0 L2 I/D-Cache in OSLoader; ARM `-O2` hot micro-kernels (`tommath`/RTOS/`CalcPretty`/`evalRpnAt`) + compact Thumb `-Os` `giac_cas` |
| **On-Chip SRAM** | 512 KB | 308 KB VM pool + 10 KB L2 VROM cache (`128 KB L1 + 10 KB L2 1 KB Fine VROM + 68 KB VRAM + 112 KB ZRAM`) → **`336 KB` on-chip logical RAM** |
| **NAND Flash** | 128 MB SLC NAND | Dhara FTL + per-page write readback verify + dual-copy boot metadata + single 2 KB direct GPMI DMA with sibling read-ahead |
| **Display** | 256 × 127 grayscale LCD | Packed 4bpp 16-level grayscale framebuffer (`16,256 B`) + ST7586S single-window ping-pong async DMA |
| **Keypad** | 49-key hardware matrix | 100 Hz (10 ms) scan + column pre-charge anti-ghosting + 32-slot FIFO + key repeat (`260/55 ms` UI, `260/45 ms` Calc) |
| **USB** | High-Speed OTG | TinyUSB CDC telemetry + MSC volume (read-only `RO=1` by default; hold `F3` at boot for writable `RO=0` EDB mode) |

---

## 2. Key Improvements & Features

### 2.1 Native Modern 16-Grayscale CAS Calculator (`Calc`)

Replaces legacy `System/applications/user/khicas/` and `Libs/libkcasgui.libcpp` with native [CalcEngine](./System/applications/user/calc/CalcEngine.cpp), [CalcApp](./System/applications/user/calc/CalcApp.cpp), [CalcPretty](./System/applications/user/calc/CalcPretty.cpp), [CalcCatalog](./System/applications/user/calc/CalcCatalog.cpp), and [CasStubs](./System/applications/user/calc/CasStubs.cpp) directly driving Giac:

- **Async Instant-On & Anti-Fragmentation**: Pressing `ENTER` on `Calc` (or auto-booting into `Calc`) renders the UI in `<30 ms` while `CalcEval` initializes Giac on a dedicated `28 KB` static stack (`g_cas_stack`). `System/CMakeLists.txt` compiles pruned `giac_cas` and ARM `-O2` `tommath_hp39` directly from source (`HP39` builds `input_parser.cc` with `YYINITDEPTH=200`, cutting `giac_yyparse()`'s stack frame from `40.5 KB` down to `~2.4 KB`).
- **Root-Cause Source Fixes, Radical `rref` Hardening & Semantics**: Fixed directly in `Libs/src/khicas`: `identificateur.cc` emits `"pi"` instead of UTF-8 `"π"`, `global.cc` defaults `python_compat` to `0` (`false`) for caret `^` power output and calculus `int()`, `gen.cc`/`rpn.cc` serialize polar complex values natively as `polar_complex(r,theta)` while eliminating `delete_ref_vecteur()` buffer leaks, and `vecteur.cc`/`sym2poly.cc`/`alg_ext.cc`/`gausspol.cc`/`modfactor.cc`/`subst.cc`/`poly.h` harden radical `rref` against ≥4-root extension overflow crashes, composite-radicand blowups, and async `ON/C` interrupt hazards. Together with `autosimplify("regroup")`, `wrapAutoSimplify()`, post-eval integral simplification, `formatGiacSafe()`, and `calcNormalizeMathUtf8()`, stored expressions preserve lossless `list[...]`/`set[...]`/`poly1[...]`/`oo` round-trip semantics on `CopyR` and `/calc_vars.txt` reload.
- **Inline & Full-Screen 2D Natural Math Display**: History cards default to adaptive inline 2D rendering with per-card layout caching (`layout_inner_w`) and scratch `PrettyCtx` reuse (toggleable via `F5:Menu` and persisted in config; tall matrices use tightened `2 px` row gaps and expand card height up to `77 px`), supporting integrals `∫` (bounds + `dx`), sums `∑`, products `∏`, limits `lim`, derivatives `d/dx`, n-th roots, fractions, matrices (unwrapped `matrix[...]`), lists/solve tuples (unwrapped `list[...]`), sets (`set[...]`/`set[ ]` → `{}`), polar `∠`, `oo`/`-oo` (`∞`), subscripts/indexing (`poly1[...]`/`a[0]`), absolute values, `e^u`, binomials, Greek symbols, top-level comma sequences, implicit multiplication, and adaptive parentheses. Any long formula opens in a pan-capable full-screen 2D viewer (`Both` / `Res` / `In`, `<Prev` / `Next>`).
- **125-Command Searchable CAS Catalog (`MATH`)**: Organized into 8 categories (`All`, `Calc`, `Alg`, `Solve`, `Mat`, `Trig`, `Num`, `Stat`) with instant prefix-first letter filtering (no `ALPHA` toggle needed) and cursor-positioned template insertion.
- **Persistent Variables & History (`VARS`)**: When you exit Calc, it alternates history saves between `/calc_history.txt` and `/calc_history.bak` and variable saves between `/calc_vars.txt` and `/calc_vars.bak`. Calc loads the latest valid snapshot. Press `ON/C` during evaluation to interrupt Giac. The editor supports bracket completion and automatic `ans` chaining within the current CAS session.

Default exact `rref` uses a bounded elimination routine for matrices up to 5×6 with integers and simple square roots. Unsupported inputs and arithmetic overflow fall back to Giac. Implicit plots redraw in the background and can be cancelled with `ON/C`. This build passed ARM emulation and awaits device testing. See the [test results and limitations](HANDOFF.md#27-2026-12-12-性能复核与回归).

History retains up to 255 bytes per result. Copying a result that exceeds the editor’s remaining capacity leaves the input unchanged. The editor holds 191 bytes. Use `ans` for the last valid result. VARS shows names longer than 23 bytes with an ellipsis and blocks insertion or deletion by the shortened name.

### 2.2 Dual-Function 2D Plotter (`Plot f1/f2`) & Value Table (`NUM`)

- **Explicit Curves & General Equations**: Plot explicit `y=f(x)` (`f1` solid, `f2` dashed) alongside general/implicit equations `F(x,y)=G(x,y)` (e.g., `x^2+y^2=1`, `sin(x)+cos(y)=0.5`, `y=x+sin(y)`, `x=2`).
- **`<2 ms` Explicit Sampling + ARM `-O2` Equation Rasterizer**: Pure-C dual-variable RPN bytecode renders explicit curves across 256 columns in `<2 ms`, while general equations use an **ARM `-O2` 2-level Adaptive Marching Squares** rasterizer (`64×24 → 2×2 px`) with midpoint pole-jump rejection and a compact `3,136 B` 1-bit bitmap (falling back cleanly to interruptible Giac 1D/2D sampling when needed).
- **Plot Analysis & `NUM` Value Table**: Default `1:1` square aspect; switch between `Trace` (`UP/DOWN` switches `f1`/`f2` or implicit curve branches with bisection refinement) and `Pan`, zoom (`+`/`-`), toggle `1:1` / `Auto Y` (`F4`), inspect **Root (`f1 = 0` or `F(x,0) = 0`), Minimum, Maximum, Intersect (`f1 = f2`)**, or press `NUM` for the value table (equations shown as `eq`).

### 2.3 Modern Grayscale Desktop & Low-Latency Pipeline

- **Packed 4bpp UI Engine**: 16 shades of gray in `16,256 B` framebuffer with 2D dirty-rectangle flushing, compact `4.5 KB .rodata` 12×12 UI Hanzi table ([ui_hanzi12.c](./System/graphics/ui_hanzi12.c)) baseline-aligned with ASCII, unified top/softkey/card/popup vertical alignment, and crisp geometric vector emblems replacing legacy raster `Exist` bitmaps across boot, Info, and shutdown screens.
- **Unified `F1`–`F6` Workbench**: `Apps` launcher, `Files` explorer with `4 KB` ASCII/GBK16 text previewer, `Term` interactive shell (13 commands + 4-entry history), `Sys` resource dashboard, `Set` scrollable settings with inline clock editor, and `Info` quick-reference screen.
- **Power & VRAM Efficiency**: TopBar updates only on minute or `0.1V` battery changes; `Calc` cursor blinking updates only the 16-line editor box (~0 idle VRAM page faults); fixed double-WFI idle sleep bug in `OSLoader`.

### 2.4 OSLoader Kernel Optimization & Security Hardening

- **Massive Memory Reclamation**:
  - Adopted **4 MB 1 KB Fine L2 VROM + 10 KB `.cached_bss` exclusive LRU L2 victim & sibling read-ahead cache** (128 × 1 KB L1 slots with first 16 KB pinned + 10 × 1 KB L2 slots = **138 independent 1 KB code pages in RAM**, single 2 KB direct GPMI DMA pre-populating the sibling half `page_va ^ 1024`), paired with **`68 KB` physical VRAM (Clock second-chance eviction) + `112 KB` ZRAM = `336 KB` on-chip logical RAM**; added O(1) direct page lookup tables, `.cached_bss` 1 KB staging buffer for `-marm -O3` MiniLZO, in-place SVC fast paths for `LL_SWI_ENABLE_IRQ`/`GET_CONTEXT`/`SET_CONTEXT`/`RESTORE_CONTEXT`/`SWI 0`, removed the 10× slowdown trap in `MTD_Task`/`waitIRQ`, fixed the boot `setCPUDivider` clock race, and upgraded 4bpp LCD flushing to single-window ping-pong async DMA.
  - Added lock-free zero-SWI heap unlock `vTaskResumeAllFast()` (skipping SVC critical sections in ~99.9%+ of `malloc`/`free` calls); compiled pruned `giac_cas` (40 `.cc` modules, excluding 9 unused desktop modules and dead `libgmp.libcpp`) in compact Thumb `-Os` alongside ARM `-O2` `tommath_hp39` (119 `.c` files promoted to Tier 2) and ARM `-O2` hot micro-kernels (`SysIRQ`, FreeRTOS, `newlib_stub`, `CalcPretty`, `CalcEngine::evalRpnAt`, and general-equation Adaptive Marching Squares), with `--stub-group-size=65536` local veneers and first-16 KB pinned VROM clustering (`ExistOS.sys` `~3.52 MiB` / `3,691,988 B`, `-463 KB` smaller than Phase 6), preserving **`~241.7 KB`** contiguous on-chip dynamic heap.
- **Storage, Flashing & Config Reliability**:
  - Fixed NAND/GPMI/ECC/Dhara error propagation; added per-page readback verification after flash writes, backup-first dual-copy boot metadata writes, and FTL/FatFs/USB MSC flush error propagation;
  - EDB MSC volume stays `RO=1` on normal boot unless **`F3`** is held at startup (`USB EDB Maintenance`);
  - Dual-slot atomic JSON config (`/existos_config.json` & `.bak`) with non-fatal OOM fallbacks and zero-heap `UI_CrashScreen()`.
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
├── HANDOFF.md / HARDENING_GUIDE.md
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
│   ├── graphics/                 # 4bpp dirty-rect display, UICore desktop, 12x12 UI Hanzi font
│   ├── filesystem/               # FatFs R0.14b + POSIX wrappers (littlefs retained unbuilt)
│   ├── crush/                    # Crash capture & zero-heap panic screen
│   └── emu48/, gb/, applications/system/clockman.c  # Legacy unbuilt experimental modules
├── Script/                       # Linker scripts (ldr_ld.script, sys_ld.script) & build_fw.bd
├── Libs/                         # Pruned Giac/LibTomMath sources (Libs/src/) & legacy archives
├── fonts/                        # 16x16 GBK Songti font linker library (fonts_hzk16s.ld)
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

1. Download `OSLoader.sb` and `ExistOS.sys` from [Releases](../../releases) (Windows users can use `tools/sbtools_win/sb_loader.exe`, `tools/edb.exe`, or [ExistOS Updater v2](https://github.com/ExistOS-Team/ExistOS_Updater_v2/releases)).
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

### 4.5 Unbricking & Flashing Back to Stock HP Firmware

- **Unbrick anytime**: Remove batteries → hold `ON/C` + plug USB → run `sbloader OSLoader.sb -d` from immutable ROM recovery.
- **Restore HP Stock Firmware**: Press **`ON + F5`** anywhere to open the Recovery Menu → press **`F2`** (`Erase All Flash`) and confirm (irreversible). After completion, reboot and use the official HP updater on Windows.

---

## 5. User Guide & Shortcuts

### 5.1 Global & Boot Shortcuts

| Key / Combo | Action |
| :--- | :--- |
| **`F1`–`F6`** (Desktop) | Jump to `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| **`HOME`** | Return to `Apps` desktop (hold at boot to skip Auto-Start `Calc`) |
| **`VIEWS`** | Back / close popup / exit file viewer or `Plot` (also skips Auto-Start if held at boot) |
| **`SHIFT + ON`** | Persist config, history & variables, sync flash, and power off |
| **`ON + [+]` / `ON + [-]`** | Adjust LCD contrast in real time |
| **`ON + F5`** | OSLoader Maintenance Menu (Erase All Flash / Reboot) |
| **`ON + F6`** | Hardware forced reboot |
| **Boot + `F2`** | Enter `USB MSC Mode` data drive |
| **Boot + `F3`** | Enter writable `USB EDB Maintenance` (`RO=0`) |

### 5.2 Desktop Pages (`F1`–`F6`)

1. **`F1: Apps`**: Hero **`Calc`** card (`ENTER` to launch) + 2×2 quick tiles (`Files`, `Term`, `Sys`, `Set`).
2. **`F2: Files`**: FatFs browser with `BACKSPACE` parent directory, `F4` delete, and built-in **`4 KB` text previewer** (ASCII & GBK16 Chinese with a truncation indicator). Recursive directory deletion accepts paths up to 255 bytes. The browser reports preview and allocation failures.
3. **`F3: Term`**: Interactive shell with 4-command `UP/DOWN` history and 13 commands: `help`, `clear`, `ver`, `free`, `sys`, `ps`, `df`, `ls [dir]`, `cat <file>`, `rm <path>`, `sync`, `reboot`, `off`.
4. **`F4: Sys`**: Live gauges for dynamic `RAM`, physical `ZRAM` (+ compression ratio), `Disk`, CPU MHz, SoC temperature, and battery voltage.
5. **`F5: Set`**: Scrollable settings (`Language`, `Power Save`, `LCD Contrast 20..110`, `Auto Off`, `Memory Swap`, `Auto Start`, inline `Clock HH:MM:SS` editor, and compile-locked `USB Charge`).
6. **`F6: Info`**: Version stamp, UTC build timestamp, and quick shortcut reference.

### 5.3 Native `Calc`, 2D Pretty-Print, Plotter & Table Controls

- **Editing & Evaluation**:
  - Stack-based bracket auto-completion (`([{}])`), `SHIFT` scientific functions (`sqrt`, `asin`/`acos`/`atan`, `exp`, `10^()`, `pi`, `e`, `i`, `!`, `ans`), `ALPHA` letter entry, and auto `ans` continuation.
  - Press **`ON/C`** during calculation to interrupt Giac immediately.
- **Editor Softkeys (`F1`–`F6`)**:
  - `F1: CAS` (10 calculus/algebra templates), `F2: Func` (10 common functions/constants; press `F2` inside popup for Catalog), `F3: S<>D` (also physical `APPS` / `NUM`), `F4: Rad/Deg`, `F5: Menu` (`CAS Catalog`, `Variables (VARS)`, `2D Math View`, `2D Display: ON/OFF`, `Plot f1/f2...`, `Insert ans`, `Clear History`, `Restart CAS`, `Exit to Apps`), `F6: Plot` (also physical `PLOT` key).
  - **`SHIFT + F4`**: Open full-screen 2D natural math viewer on the latest entry.
- **Direct Physical Keys**:
  - **`MATH`**: Searchable **125-command CAS Catalog** (8 categories via `LEFT`/`RIGHT`, direct letter typing filters immediately, `ENTER`/`F5` inserts).
  - **`VARS`**: **Variable Manager** (`ENTER`/`F1` inserts variable, `BACKSPACE`/`F4` purges variable; saved to the variable snapshots on exit).
- **History (`UP` from editor)**:
  - `LEFT`/`RIGHT` pan long expressions/results; `F1` CopyE; `F2` CopyR; `F3` switches saved exact and decimal forms without changing `ans`; **`F4` 2D Full-Screen Viewer** (`arrows` pan, `F2` `Both`/`Res`/`In`, `F3` `S<>D`, `F4`/`F5` `<Prev`/`Next>`); `F5`/`BACKSPACE` Del; `F6`/`ON` Edit.
- **2D Plotter & `NUM` Table**:
  - Default `1:1` square aspect (`x:[-6.5,6.5]`, `y:[-2.473,2.473]`) with ARM `-O2` RPN sampling, domain-boundary/asymptote refinement, exact clipping, and Adaptive Marching Squares general-equation plotting: `F1` Trace/Pan (`UP/DOWN` switches `f1`/`f2` or implicit branches in Trace); `F2`/`+` Zoom In; `F3`/`-` Zoom Out; `F4` toggles `Auto` Y <-> `1:1` (`BACKSPACE` resets default `1:1` view); `F5`/`SYMB` edit `f1`/`f2` (`y=f(x)` or general `LHS=RHS`; `F1`/`UP`/`DOWN` switches drafts, `F3` inserts `y`, `F4` inserts `=`, `ENTER` or `F5` applies both); `SHIFT+F4`/`MATH` **Plot Analysis** (`Root`, `Min`, `Max`, `Intersect`, `Value Table`); `NUM` opens **`NUM` Value Table** (`UP/DOWN` scroll, `F1/F2` page, `F3` `x=0`, `LEFT/RIGHT/F4` step; shows `eq` for implicit equations, `~` for interpolated Giac values, and `--` outside the sampled range).

---

## 6. Building from Source (Linux / Windows)

### 6.1 Toolchain & Host Dependencies

- **Recommended Release Toolchain**: `gcc-arm-none-eabi` **10.3-2021.10** ([Linux](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-x86_64-linux.tar.bz2) · [Windows](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-win32.exe?rev=29bb46cfa0434fbda93abb33c1d480e6&hash=B2C5AAE07841929A0D0BF460896D6E52)), matching prebuilt `Libs/*.libcpp`. **GCC 14.2.1** also passes all 4 matrix builds ([HARDENING_GUIDE.md](./HARDENING_GUIDE.md)).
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

Expected outputs: `build/OSLoader/OSLoader.sb` (`97,952 B`) and `build/System/ExistOS.sys` (`~3.52 MiB` / `3,691,988 B`):
```bash
./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
arm-none-eabi-nm -S build/System/sys.elf | grep -E " (__HEAP_START|g_ui_framebuffer|g_cas_stack|ui_find_hanzi12|RunNativeCalc|IRQ_ISR|SWI_ISR|vTaskResumeAllFast)$"
arm-none-eabi-objdump -d build/System/sys.elf | grep -A 12 "<_ZN4giac12giac_yyparseEPv>:"
```
Expected: `sbtoelf` passes all CRC/SHA-1/CBC-MAC checks, `__HEAP_START = 0x02017920`, even ARM addresses for `IRQ_ISR`/`SWI_ISR`/`vTaskResumeAllFast`, and `movs r3, #200` in `giac_yyparse`. CDC telemetry outputs at `14400 bps` on `/dev/ttyACM0` (Linux requires `TCSETS2`/`BOTHER` with `DTR=1, RTS=0`).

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
- **Libraries & Tools**: [Giac / Xcas](http://www-fourier.ujf-grenoble.fr/~parisse/giac.html) ([parisseb](https://github.com/parisseb)), [FreeRTOS](https://github.com/FreeRTOS/FreeRTOS), [TinyUSB](https://github.com/hathach/tinyusb), [FatFs](http://elm-chan.org/fsw/ff/00index_e.html), [dhara](https://github.com/dlbeer/dhara), [MiniLZO](https://www.oberhumer.com/opensource/lzo/), [TLSF](http://www.gii.upv.es/tlsf/), [GMP](https://gmplib.org/), [LibTomMath](https://github.com/libtom/libtommath), and [edb-unix](https://github.com/ExistOS-Team/edb-unix) ([yuuki410](https://github.com/yuuki410))
- **AI-Assisted Engineering Disclosure**: Architecture overhaul, security hardening, cross-review, unit tests, and hardware verification documentation were developed collaboratively with **Gemini + GPT**.
