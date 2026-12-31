# 构建复现与测试 · v5.1

[English](BUILD.en.md) · [首页](../README.md) · [发布说明](../RELEASE_NOTES.md)

本页介绍如何在 Linux 上从源码编译 **ExistOS v5.1**（Architecture R3 · `+A3`，主验证链为 **GCC 14.2.1**）并运行宿主机回归测试。

## 1. 环境与工具链

需要 Bash、CMake、Make、宿主机 GCC/G++（支持 ASan/UBSan），以及以下两套 ARM 交叉工具链之一（或两套都装做对照）：

- `arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi`（v5.1 已验证主发布链，CI 默认使用）
- `gcc-arm-none-eabi-10.3-2021.10`（兼容对照链）

## 2. 编译固件

先构建宿主工具 `tools/sysigner` 与 `tools/sbtools/elftosb`，再在仓库根目录执行 CMake：

```sh
export SOURCE_DATE_EPOCH=1797849488
export PATH="/path/to/arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi/bin:$PATH"

cmake -S . -B build-gcc14 -G "Unix Makefiles" \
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
  -DHP39_PROFILE_WORKFLOW_UI=ON -DHP39_ZRAM_CONSTANT_PAGE=ON \
  -DHP39_LEGACY_RASTER_DISPATCH=ON -DHP39_SPARSE_TRACE_WORKSPACE=ON

cmake --build build-gcc14 --target rom.bin giac_cas calc_engine micropython_hp39 --parallel "$(nproc)"
cmake --build build-gcc14 --target OSLoader.sb ExistOS.sys --parallel 1
```

产物位于 `build-gcc14/OSLoader/OSLoader.sb` 与 `build-gcc14/System/ExistOS.sys`。封存参考校验和见 [V5.1-BUILDS.sha256](V5.1-BUILDS.sha256)（最终链接阶段请保持 `--parallel 1`，可避免 GCC 14.2 并行 LTO 偶发异常）。若要逐字节复现封存的 `Datum Sheet v8 +A3` 构建，需将 `System/graphics/UI_build_stamp.h` 中的 `BUILD_STAMP` 设回 `"Datum Sheet v8"`。

## 3. 宿主机回归测试

```sh
sh tests/run.sh
```

`tests/run.sh` 会跑完内存分配、数值拟合、绘图采样、方程求解、存储恢复（含 `file_places`、`fit_selection`、`file_read_window`）、UI 帧一致性和自然输入等 ASan/UBSan 测试。ARM926 仿真器下的工作流与电源/RTC 回归脚本位于 `tests/arm/`。

## 4. 目录概览

- `System/`：界面框架、10 个应用（含 `sheet/` 活页与周期表）、Giac 与 MicroPython 引擎。
- `OSLoader/`：引导加载器、分页与常量页 ZRAM、供电/RTC/ECC 防护与 USB 维护模式。
- `tests/`：宿主机回归测试与 ARM926 仿真脚本。
- `tools/`：烧录/签名工具、字库脚本与离线 [DatumSheet Studio](../tools/DatumSheet-Studio.html)。
- `examples/`：`sheet/` 活页示例、`python/` 脚本示例以及 `projects/LAB01`、`LAB02` 项目示例。
