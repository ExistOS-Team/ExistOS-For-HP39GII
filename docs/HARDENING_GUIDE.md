# ExistOS-For-HP39GII 深度重构、安全加固与 Loader 管线指南

> **当前版本：`v3.7.1 EN Datum`（2026-12-18）** —— 在真机核验的 `v3.7`（`rtc-field-11/followup-gcc10`）基线上继续合入 `OSLoader` 面板后 `panel_retry` RTC 补救、`rtc_cut_ready()` `SUPPRESS_COPY2ANALOG` 断电前复核、桌面 `SHIFT + ON` 无时钟 `QuickOff`（`LL_SWI_PWR_CLOCKLESS` `0xee36`）及启动进度条合并，以及 `System` `Alpha Once`、词法/积分/Beta 修复、7 列 `∞` 字形与 `Files` 提速（USB 充电默认 `OFF`）。完整参数与 SHA-256 见 [README.md](../README.md) 与 [DEVICE_VALIDATION.md](DEVICE_VALIDATION.md#v371-device)。

本文档整合原项目《深度重构与安全加固说明》《OSLoader 加速架构与阶段记录》及《CAS 升级与裁剪边界》，记录 `refactor/hardening`（由 **Gemini + GPT** 协同基于上游 `af62335` / `build-125` 审计重构）对 HP 39gII（STMP3770 / ARM926EJ-S，512 KB 片上 SRAM，128 MB SLC NAND）固件与宿主机工具链的架构加固、内存布局、Loader 加速开关、Giac 裁剪原则以及 RAM 冒烟测试 / NAND Flash 安全刷写流程。

---

## 1. 范围与安全策略

### 1.1 聚焦范围
- **宿主机工具**：[tools/edb-unix](../tools/edb-unix)、[tools/sys_signer](../tools/sys_signer)、[tools/sbtools](../tools/sbtools)（`sbloader`、`elftosb`、`sbtoelf`）
- **引导与微内核**：[OSLoader](../OSLoader)（链接脚本、纯汇编启动与异常向量、HAL 驱动、NAND/GPMI/ECC/Dhara FTL、自适应 DVFS/欠压、无复位 `LATE_COPY` RTC、USB DCD/MSC/CDC、MMU/VIVT Cache/ZRAM/VROM 借页、FreeRTOS、LLAPI 隔离、启动服务同步）
- **主系统与核心应用**：[System](../System)（纯汇编中断入口、8 字节栈对齐 FreeRTOS、VROMLoader、TLSF/Newlib 递归锁与 `_sbrk_r`、CrashLog、双槽容错 JSON 配置、FatFs + POSIX 包装、4bpp Datum UI、原生 2D `Calc`、独立 `3D Plot`、`MicroPython 1.28.0 embed (MIT)` 与 [Script/sys_ld.script](../Script/sys_ld.script)）

> 未启用历史模块（`System/emu48`、`System/gb`、`System/applications/system/clockman.c`、`System/filesystem/littlefs`）保持关闭未纳入重构。

### 1.2 USB 充电安全策略（默认编译禁用）
- `OSLoader/drivers/stmp_power.c` 实现了 5 V VBUS 检测、`HW_POWER_CHARGE.STOP_ILIMIT` 截止电流、热/故障检测（`ENABLE_FAULT_DETECT`）并在关机、重启、进入 EDB 维护或拔出 VBUS 时关闭充电器。
- **默认编译期禁用**：根 [CMakeLists.txt](../CMakeLists.txt) 默认 `EXISTOS_ENABLE_USB_CHARGING=OFF`（`CONFIG_ENABLE_USB_CHARGING=0`）：
  - `OSLoader` 的 `portChargeEnable()`、`LL_SWI_CHARGE_ENABLE`、`vBatteryMon()` 在 `CONFIG_ENABLE_USB_CHARGING == 0` 时拒绝开启并保持充电器掉电；
  - `System` 与 `F5 Set` 显示 `USB Charge` 锁定关闭（`Locked OFF`），防止装有不可充碱性电池时误操作引发漏液或过热。
  - 若确认仅使用 1.2 V NiMH 充电电池且需自行测试，配置 CMake 时显式传入 `-DEXISTOS_ENABLE_USB_CHARGING=ON`。

---

## 2. Phase 0–5 基础重构摘要

| 阶段 | 核心修复项 |
| :--- | :--- |
| **Phase 0（构建与链接脚本）** | 全仓恢复 LF 行尾与 `.gitattributes`；重写 [Script/ldr_ld.script](../Script/ldr_ld.script)（512 KB `MEMORY`、静态 SRAM `ASSERT`、孤儿段 202 → 13）与 [Script/sys_ld.script](../Script/sys_ld.script)（`LOADADDR(.data)`、8 B 对齐栈、孤儿段 21,356 → 19）；启用 `-fno-delete-null-pointer-checks` 与 `-z noexecstack`，修复 `--start-group` 顺序与重复符号 |
| **Phase 1（宿主机工具链）** | **`edb-unix`**：修复多擦 32 KB、`last_block = UINT32_MAX`、`MKNCB` 向上取整、中途 `SIGFPE`、`O_DIRECT` 回退、`ping()` 死等、`pipe/fork/execvp` 替换 `popen`、校验 `flash()` 后才重启；**`sys_signer`**：缓冲 NUL 终止、跳过未定义 `U`/`w`、魔数与全 I/O 校验；**`sbtools`**：现代 C++17/`libcryptopp` 兼容、`sbloader` 多设备防误刷与 HID 多字节解析 |
| **Phase 2（OSLoader HAL/驱动）** | 修复 NAND/GPMI/ECC/Dhara 三层错误屏蔽、`dhara_set_error()` 空指针写穿、`FTL_Sync` 串行化、DMA `PHORE` 完成等待与 32 B 对齐、`IRQ → LRADC → Power → CLKCtrl` 顺序、无电池纯 USB 恢复启动、全核掉电前安全 `FTL_Sync()`、键盘高阻防串扰与 `PULL1` 列上拉（真机 `DIN1=1edf0000`）、MSC 写失败恢复与同步刷盘、USB `QHD_MAX=8` |
| **Phase 3（OSLoader 汇编/MMU/VM/RTOS）** | 新增纯汇编 [boot_asm.S](../OSLoader/boot/core/boot_asm.S) 彻底消除 `naked` C 函数；重构 `mmu.c` / `vmMgr.c` / `mapList.c`（ARM926EJ-S VIVT D/I-Cache 与 TLB 一致性、首次缺页清零、`lzo1x_decompress_safe` + TLSF 互斥、用户地址范围校验）；FreeRTOS `portBYTE_ALIGNMENT=8` + 栈溢出检测；ARM+Thumb SWI 解码与 `EventGroup` 服务启动同步 |
| **Phase 4（System 核心/FS/配置）** | 新增纯汇编 [sys_startup.S](../System/core/sys_startup.S)；修复 SWI/IRQ 间 `ulCriticalNesting` 丢失、18 字上下文帧、Thumb SWI、工作栈隔离、`__malloc_lock/unlock` 递归锁、受 OSLoader VM RAM 上限约束的 `_sbrk_r`；修复 `CrashLog` 与双槽配置（`/existos_config.json/.bak`）；统一静态 `FATFS` 与 POSIX FD 表（满表返回 `EMFILE`、追加写重定位文件尾） |
| **Phase 5（UI 与内存隔离）** | 修复 Legacy 内存区间 `0x02000000..0x02007FFF` 碰撞后将 `vmRAM` 数据区上移并通过源码重编裁剪 Giac；统一 `UI_SoftBar` / `UI_Display` / 4bpp 裁剪与防 UAF；后继 `v3.5`–`v3.7` 全面替换为异步原生 `Calc`、4 曲线 2D 绘图、`3D Plot`、MicroPython 1.28、`Datum` UI 与 `LATE_COPY` RTC / `pager-next` |

---

## 3. 内存布局与核心 ABI

### 3.1 OSLoader SRAM 布局（512 KB：`0x00000000 .. 0x00080000`）
| 地址范围 | 用途 | 说明 |
| :--- | :--- | :--- |
| `0x00000000 .. 0x00000043` | `.init.text` ARM 异常向量表与跳转池 | 位于 [boot_asm.S](../OSLoader/boot/core/boot_asm.S) |
| `0x00000044 .. __HEAP_START` | `.text` + `.rodata` + `.data` + `.bss` | 包含 `mmu_tables`、`vm_dma_buf`（32 B 对齐于 `__cached_bss_start__` 之前）与 10 KB 独占 `.cached_bss` L2 Victim 缓存 |
| `__HEAP_START .. 0x0007F13F` | OSLoader 运行时堆（`_sbrk`） | 由链接断言严格限制 `__HEAP_START` 与 `.cached_bss` 不越界 |
| `0x0007F140 .. 0x0007FFFF` | 各特权模式 8 字节对齐异常栈 | `SYS`/`SVC`/`IRQ`/`FIQ`/`UND`/`ABT` 独立栈，`ABT` 栈顶 `0x00080000` |

核对命令：`arm-none-eabi-nm -nS build/OSLoader/rom.elf | grep -E 'mmu_tables|vm_dma_buf|__cached_bss|__HEAP_START'`

### 3.2 ExistOS.sys 虚拟 RAM 布局（`VM_RAM_BASE = 0x02000000`）
| 虚拟地址范围 | 大小 | 用途 |
| :--- | ---: | :--- |
| `0x02000000 .. 0x02000FFF` | `4 KiB` | Giac `tab16` 分配区 |
| `0x02001000 .. 0x02003FFF` | `12 KiB` | Giac `tab24` 分配区 |
| `0x02004000 .. 0x02006FFF` | `12 KiB` | Giac `tab32` 分配区（384 × 32 B 向量槽） |
| `0x02007000 .. __data_end` | `~1.8 KiB` | `ExistOS.sys` `.data` 段（GCC 10.3.1 `v3.7` `1,840 B`） |
| `_sbss .. _ebss` | `~64 KiB` | `.bss`（含 28 KiB 互斥 `CalcEval`/Python 工作栈与 16,256 B UI 帧缓冲） |
| `_ebss .. SYSTEM_STACK` | `4 KiB` | 启动、IRQ 与 SVC 系统栈 |
| `__HEAP_START ..` | 动态增长 | FreeRTOS + Newlib 堆，受 `OnChipMemorySize` 与 `1 MiB` VM RAM 上限约束（GCC 10.3.1 `v3.7` 起点 `0x02016fc0`） |

### 3.3 OSLoader ↔ System 中断/软中断 ABI
- `OSLoader/boot/core/boot_asm.S` 返回用户向量采用 `SUBS PC, LR, #4`：
  - `LL_SWI_SET_IRQ_VECTOR` 原样保存 `para0`，故 [System/core/main.c](../System/core/main.c) 注册 `ll_set_irq_vector(((uint32_t)IRQ_ISR) + 4U)`；
  - `LL_SWI_SET_SVC_VECTOR` 在 [llapi.c](../OSLoader/LowLevelAPI/llapi.c) 内已加 `+4`，故 `System` 直接注册 `ll_set_svc_vector((uint32_t)SWI_ISR)`；
  - 两者最终均精确落点于 [sys_startup.S](../System/core/sys_startup.S) 中 `IRQ_ISR` / `SWI_ISR` 偏移 `+0`。

---

<a id="loader-pipeline"></a>
## 4. OSLoader 分页与加速管线（`d-wide-1a` + `v3.7 pager-next`）

### 4.1 VROM / ZRAM / LCD / MTD 组合开关
在保持 PIX 时钟与默认安全策略（`EXISTOS_ENABLE_USB_CHARGING=OFF`）不变的前提下，主线 Release 启用如下实机验证管线：

- **基础与 `d-wide` 管线（2026-12-16 起实机通过）**：
  - `HP39_VROM_ARM_COPY=ON`、`HP39_VROM_BORROW_KIB=64`（可回收 64 KiB 借页）、`HP39_ZRAM_CLEAN_RETRY=ON`、`HP39_PAGER_DIAGNOSTICS=ON`、`HP39_VROM_INDEXED=OFF`
  - `HP39_VROM_PTE=SHADOW`：交换 PTE 物理帧所有权而非搬运普通命中正文，仍保持 128 槽与首 16 KiB 固定区，触发时主动退还借帧。
  - `HP39_ZRAM_BURST=ALL`：仅用于 RAM 帧传输与 MiniLZO 工作表清零，压缩格式与生命周期不变。
  - `HP39_LCD_STRIPS=WIDE`：利用额外 520 B 非缓存条带合并传输矩形（全屏传输 DMA 启动 `127 → 64` 次）。
  - `HP39_MMU_LINES=ON`：对恰好 32 行的 `1 KiB` 缓存维护区间按 4 路展开 MCR（1 KiB 维护指令 `168 → 95`，322 次 VROM L2 交换 `338,482 → 244,458`）。
  - `HP39_FTL_META=ON`：MTD 任务私有 7 项 `132 B` Dhara 只读 map 元数据 FIFO，非读/复位/非零 ECC 自动失效（FatFs 直读+扫描 `275 → 190` 读命令，205 连续扇区 `835 → 478`）。
- **`v3.7 pager-next`（2026-12-18 真机核验合并）**：
  - `HP39_IDLE_PTE_KIB=32`：复用至多 32 个空闲物理 VRAM 帧作为零拷贝只读 VROM L2 影子池，并支持 `vrom_shrink()` 按需动态归还。
  - `HP39_ABT_SOFT=ON`：来自正常 System 用户态指令的 L2 常驻页缺页在 ABT 异常模式内有界重映射命中，避免频繁跨任务上下文切换。
  - `HP39_MTD_READCOPY132=ON`：非重叠、字对齐的 132 字节 FTL 元数据读取路径采用紧致字拷贝；`start.c` 命令行十进制解析辅助以 Thumb 编译，确保堆界安全。
  - **无复位 `LATE_COPY` RTC 恢复与 `SUPPRESS_COPY2ANALOG` 诊断**：详见 [RTC_RECOVERY.md](RTC_RECOVERY.md)。

### 4.2 静态与管线校验工具
切换开关或训练 VROM 布局时请使用独立构建目录并运行：
```bash
PYTHONPATH=build/arm-sim python3 -B tools/check_loader_pipeline.py \
    build/OSLoader/rom.elf --arm-copy --borrow 64 --diagnostics \
    --pte SHADOW --burst ALL --lcd WIDE --mmu-lines --ftl-meta
```
> 离线模拟命令数 / 模型缺页计数仅用于相对对照与回归门禁，不直接折算为真机壁钟耗时。

---

<a id="cas-boundaries"></a>
## 5. CAS 引擎架构与 Giac 裁剪边界

- **本地定制版 Giac 1.4.9-57（[Libs/src/khicas/config.h](../Libs/src/khicas/config.h)）**：已针对 HP 39gII 的 512 KiB 物理 SRAM（1 KiB VROM 分页，4 MiB 虚拟地址窗，System 接近 3.7–3.8 MiB 上限）进行长期裁剪与整数适配器定制。
- **编译器策略与解析栈压榨（[System/CMakeLists.txt](../System/CMakeLists.txt)）**：
  - 裁剪掉 `plot3d` / `tex` / `help` / `mathml` / `cocoa` / `pari` / `isom` / `quater` / `k_cppsdk` 9 个模块；大体积 Giac 模块保持 **Thumb `-Os`**（节省 > 500 KB `.text` 避免 VROM 抖动），热点整数 `tommath_hp39`、FreeRTOS、`SysIRQ`、`evalRpnAt`、`CalcPretty` 与 2D Marching Squares 使用 **ARM `-O2`**；
  - 开启 `YYINITDEPTH=200` / `YYMAXDEPTH=201`，使 `giac_yyparse` 单帧栈由 `40.5 KB` 压降至 `~2.4 KB`，并配合专用 28 KiB 静态 `g_cas_stack` 与 `UICore` 4 KiB 栈解耦。
- **热路径优化与上游评估原则**：优先在保留 Giac AST、精确 `Ans`、模式、取消与历史回填契约的前提下，对已测热点（如整数±分数、2–4 阶行列式、`bn_mp_toradix`、`rref` 小整数/简单根式消元、有理/实数求值快路）添加小核路径；任何大版本引擎改动必须首先验证双 GCC 下仍可链入 4 MiB VROM 窗口、零静态 RAM 膨胀且不破坏 `tests/arm/*.py` 与 `tests/run.sh`。

---

## 6. 复核与可靠性机制总览

| 模块 | 已落地的加固行为 | 核心实现 |
| :--- | :--- | :--- |
| **固件写入与引导元数据** | 固件编程后逐页回读校验；引导元数据先写备份再写主副本（不覆盖有效副本），校验失败返回错误并中止重启 | [OSLoader/start.c](../OSLoader/start.c) · [mtd_up.c](../OSLoader/HAL/mtd_up.c) · [stmp37xxNandConf.c](../OSLoader/stmp37xxNandConf.c) |
| **刷盘与 MSC 错误恢复** | LLAPI 向 FatFs 传播 FTL 刷盘错误；`fsync` / MSC stop 报告失败；退出 USB MSC 时先拒绝新 I/O、等在途读写完成后再 `FTL_Sync()`（失败可按 `Views` 重试）；多块 `WRITE10` 中途失败安全清除 OUT 端点 Halt 后报错 | [llapi.c](../OSLoader/LowLevelAPI/llapi.c) · [diskio.c](../System/filesystem/fatfs/diskio.c) · [msc_disk.c](../OSLoader/msc_disk.c) · [msc_device.c](../OSLoader/Component3rd/tinyusb/class/msc/msc_device.c) |
| **EDB 写保护与栈安全** | 正常开机 EDB 卷 `RO=1`；开机按住 `F3` 启用 `USB EDB Maintenance`（`RO=0`），`No System Installed` 界面也可直读矩阵键现场按住 `F3` 重枚举解锁；移除 CDC 命令 `sscanf` 消除 1,024 B 栈溢出并扩充 `TinyUSB`/`FTL` 栈 | [stmp_gpio.c](../OSLoader/drivers/input/stmp_gpio.c) · [OSLoader/start.c](../OSLoader/start.c) |
| **双槽容错 JSON 与存储保护** | `/existos_config.json` 与 `.bak` 按代次/校验保存；单槽暂读错误时不覆盖较新有效槽，恢复后自动合入新改动写另一槽；FatFs 仅无文件系统时提示格式化（`Enter` 重试/`F6` 跳过）；FD 表满返回 `EMFILE`；Calc `/calc_vars.txt` 与 `/history5.txt` 双代 CRC 互保（恢复说明见 [HISTORY_AND_STORAGE_RECOVERY.md](HISTORY_AND_STORAGE_RECOVERY.md)） | [SystemConfig.c](../System/core/SystemConfig.c) · [UICore.cpp](../System/graphics/UICore.cpp) · [warpper.c](../System/filesystem/warpper.c) |

---

## 7. 双工具链构建、RAM 冒烟测试与 Flash 安全刷写

### 7.1 编译与验证基线
完整宿主机工具编译与推荐 GCC 10.3.1 Release 参数见 [README.md §6](../README.md#6-从源码编译linux--windows)。最新 `v3.7`（及 GCC 14.2.1 兼容对照、历史 `v3.6` R2–R8 哈希与实机验收清单）见 [DEVICE_VALIDATION.md](DEVICE_VALIDATION.md)。

- **`v3.7.1` 主线洁净重建尺寸（USB 充电 `OFF`）**：
  - **GCC 10.3.1（`HP39_TEXT6=ON`）**：`OSLoader.sb` **`101,456 B`**（ELF `100,875 / 344 / 382,104`，`__HEAP_START = 0x00076000`）；`ExistOS.sys` **`3,795,396 B`**（ELF `3,793,549 / 1,840 / 63,968`，`__HEAP_START = 0x02016fc0`）。
  - **GCC 14.2.1（`HP39_TEXT6=OFF`）**：`OSLoader.sb` **`99,456 B`**（ELF `98,894 / 328 / 384,104`，`__HEAP_START = 0x00076000`）；`ExistOS.sys` **`3,849,952 B`**（ELF `3,848,397 / 1,552 / 64,152`，`__HEAP_START = 0x02017050`）。

### 7.2 真机验证与刷写标准步骤
1. **udev 与备份**：Linux 复制 [99-hp39gii.rules](../99-hp39gii.rules) 至 `/etc/udev/rules.d/` 并重载；已有系统先按住 **`F2`** 进入 `USB MSC Mode` 备份用户数据并安全弹出。
2. **HID 恢复模式（`066f:3770`）与 RAM 冒烟测试**：拔电池 → 按住 **`ON/C`** 插 USB 1~2 秒后松开 → 运行 `./tools/sbtools/sbloader build/OSLoader/OSLoader.sb -d`（如需直接写入 Flash，请在运行前后持续按住 **`F3`** 至出现 `USB EDB Maintenance` 且 `lsblk -dn -o NAME,VENDOR,MODEL,SIZE,RO` 显示 `128K` 卷 `RO=0`）。
3. **成对刷入 NAND Flash**：
   ```bash
   # 先按住 F3，待刷完 OSLoader 重启并再次显示 USB EDB Maintenance（RO=0）后继续
   ./tools/edb -r -s -f build/OSLoader/OSLoader.sb 1408 b
   ./tools/edb -r -s -f build/System/ExistOS.sys 1984
   # 或已处同一 EDB 维护会话时松开 F3 顺序写入：
   ./tools/edb -r -s -f build/OSLoader/OSLoader.sb 1408 b -f build/System/ExistOS.sys 1984
   ```
   > 也支持先进入维护模式后使用 `cmake --build build --target edb_flash_loader` 与 `edb_flash_sys`。
4. **刷后抽检**：首次空白盘按 `F2` 格式化；进入 `F5 Set` 确认 `USB Charge: Locked OFF`；核对 `Calc`、`SYMB/PLOT/NUM`、Python（通过 `F2` 数据盘拷入 [hello.py](../examples/python/hello.py) / [scale.py](../examples/python/scale.py)）与 `F5 Clock` / `F6 Info` RTC 走时。如需刷回原厂系统，在任意页面按 **`ON + F5`** 选择全盘格式化后使用官方工具恢复。
