# Build & Verification · v5.0

[简体中文](BUILD.zh.md) · [Home](../README_en.md) · [Release Notes](../RELEASE_NOTES_en.md)

This guide shows how to build **ExistOS v5.0** (`v8-refine-r9-rc4` baseline) from source on Linux and run the host regression suite.

## 1. Requirements

Install Bash, CMake, Make, a host GCC/G++ toolchain with ASan/UBSan, and at least one of the two measured ARM cross-toolchains:

- `gcc-arm-none-eabi-10.3-2021.10` (primary release chain used by CI)
- `arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi`

## 2. Build the Firmware

After building `tools/sysigner` and `tools/sbtools/elftosb`, configure and build from the repo root:

```sh
export SOURCE_DATE_EPOCH=1797849488
export PATH="/path/to/gcc-arm-none-eabi-10.3-2021.10/bin:$PATH"

cmake -S . -B build-gcc10 -G "Unix Makefiles" \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchain.cmake" \
  -DEXISTOS_ENABLE_USB_CHARGING=OFF \
  -DEXISTOS_FAST_SYSTEM_MEMSET=ON \
  -DHP39_ABT_ENABLE_BYTE=1 -DHP39_ABT_SOFT=ON \
  -DHP39_DIRECT_BLX=ON -DHP39_ENABLE_AUDITED_SQRT_STREAM=ON \
  -DHP39_FAST_PARSE=ON -DHP39_FAST_VM=ON -DHP39_FTL_META=ON \
  -DHP39_IDLE_PTE_KIB=16 -DHP39_LCD_STRIPS=WIDE \
  -DHP39_LOCAL_TOKENS=ON -DHP39_MMU_LINES=ON \
  -DHP39_MTD_COPY_BYTE=1 -DHP39_MTD_READCOPY132=ON \
  -DHP39_PAGER_DIAGNOSTICS=ON -DHP39_PROFILE_VM=ON \
  -DHP39_PROFILE_VROM=ON -DHP39_PROFILE_UI_COACCESS=ON \
  -DHP39_PROFILE_VROM_OPT55=OFF -DHP39_SCRIPT_CORE=ON \
  -DHP39_TEXT6=ON -DHP39_TIMING_CARD=OFF \
  -DHP39_VROM_ARM_COPY=ON -DHP39_VROM_ARM_SWAP=OFF \
  -DHP39_VROM_BORROW_KIB=96 -DHP39_VROM_INDEXED=OFF \
  -DHP39_VROM_PTE=SHADOW -DHP39_ZRAM_BURST=ALL \
  -DHP39_ZRAM_CLEAN_RETRY=ON -DHP39_NANO_THUMB_RUNTIME=ON \
  -DHP39_NATIVE_SERVICE_LTO=ON -DHP39_GIAC_COLD_PROFILE=SECTIONS \
  -DHP39_PROFILE_LOCALITY=ON \
  -DHP39_LEGACY_RASTER_DISPATCH=ON -DHP39_SPARSE_TRACE_WORKSPACE=ON

cmake --build build-gcc10 --target rom.bin giac_cas calc_engine micropython_hp39 --parallel "$(nproc)"
cmake --build build-gcc10 --target OSLoader.sb ExistOS.sys --parallel 1
```

Outputs are written to `build-gcc10/OSLoader/OSLoader.sb` and `build-gcc10/System/ExistOS.sys`. Reference checksums are listed in [V5-BUILDS.sha256](V5-BUILDS.sha256). Keep `--parallel 1` for the final `ExistOS.sys` LTO link to avoid occasional parallel jobserver issues on GCC 14.2.

## 3. Host Regression Tests

```sh
sh tests/run.sh
```

This runs ASan/UBSan checks covering slab allocation, numeric fitting, plotting, equation solving, storage recovery, UI frame parity, and natural input. ARM926 power/RTC scripts live under `tests/arm/` (`power_availability.py`, `power_modes.py`, `rtc.py`, `shutdown_hardening.py`).

## 4. Layout Overview

- `System/`: UI core, 10 apps (including `sheet/` Datum Sheet and Periodic Table), Giac CAS, and MicroPython.
- `OSLoader/`: Bootloader, VM paging, power/RTC fault guards, and USB maintenance mode.
- `tests/`: Host regression tests and ARM926 emulator scripts.
- `tools/`: Flashing/signing tools, font scripts, and offline [DatumSheet Studio](../tools/DatumSheet-Studio.html).
- `examples/sheet/`: Sample `.dnb.md` worksheet and paired CSV.
