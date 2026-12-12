# ExistOS-For-HP39GII 深度重构与安全加固说明（`refactor/hardening`）

本文档记录 `refactor/hardening` 分支（基于上游 `main` @ `af62335` / `build-125`，由 **Gemini + GPT** 协同完成代码审计、重构与复核）对 HP 39gII（STMP3770 / ARM926EJ-S，512 KB 片上 SRAM，128 MB SLC NAND）核心固件与宿主机刷机工具链的系统性代码审计、架构重构、安全加固、工具链验证以及真机 RAM 冒烟测试 / Flash 刷写操作指南。

**`18337e8` 版 `OSLoader.sb` 与 `ExistOS.sys` 已完成真机 RAM 冒烟测试、`F3` 维护授权验证（`RO=1 → RO=0`）、逐页回读 NAND 全量刷写及冷启动验收。** 基于 `d4d8c36` 的 Calc、绘图与 Files 复核修复已通过交叉构建、镜像校验、宿主机测试和 ARM926 模拟测试。2026-12-11 刷入的 Phase 7 镜像通过复位和 USB/CDC 冒烟检查。2026-12-12 的新构建已完成模拟测试，尚未刷机。[历史真机记录](#61-2026-12-11-真机刷写与复位冒烟phase-7) · [CAS 复核修复与验证](HANDOFF.md#24-calc-复核修复与验证)

---

## 1. 范围与安全策略

### 1.1 修复与加固范围
本分支聚焦**默认启用的核心固件与宿主机工具链**：
- 宿主机工具：`tools/edb-unix`（`tools/edb`）、`tools/sys_signer`（`tools/sysigner`）、`tools/sbtools`（`sbloader`、`elftosb`、`sbtoelf`）
- 引导与微内核：`OSLoader/`（链接脚本、纯汇编启动/异常向量、HAL 驱动、NAND/GPMI/ECC/Dhara FTL、电源/时钟/LRADC、USB DCD/MSC/CDC、MMU/VIVT Cache/VM/ZRAM、FreeRTOS 移植、LLAPI 隔离、启动服务同步）
- 主系统与核心应用：`System/`（启动与中断纯汇编、FreeRTOS 8 字节栈对齐移植、VROMLoader、动态内存分配器锁与 `_sbrk_r` 边界、CrashLog、SystemConfig、FatFs 挂载与 POSIX 包装、图形 UI、原生 `Calc` 与链接脚本内存布局）

> 未启用/已注释的可选模块（`System/emu48`、`System/gb`、`OSLoader/drivers/clockman.c`）保持原样关闭，不纳入本次重构范围。

### 1.2 USB 充电安全策略（默认编译关闭）
- `OSLoader/drivers/stmp_power.c` 配置了 5 V VBUS 检测、`HW_POWER_CHARGE.STOP_ILIMIT` 截止电流和 `ENABLE_FAULT_DETECT` 故障检测，并在关机、重启、进入 EDB 刷写或拔出 VBUS 时关闭充电器。充电行为仍需真机测量。
- **默认编译期禁用**：根 `CMakeLists.txt` 提供开关 `EXISTOS_ENABLE_USB_CHARGING`（默认 `OFF`，编译宏 `CONFIG_ENABLE_USB_CHARGING=0`）：
  - `OSLoader` 的 `portChargeEnable()`、`LL_SWI_CHARGE_ENABLE`、`vBatteryMon()` 均在 `CONFIG_ENABLE_USB_CHARGING == 0` 时拒绝开启并保持硬件充电模块掉电；
  - `System` 入口初始化及 `SystemConfig` 加载时强制关闭充电，`F5 Set` 的 `USB Charge` 显示为锁定关闭，防止装有不可充碱性电池时误操作引发漏液或过热风险。
  - 若确认仅使用 1.2 V NiMH 充电电池且需启用，请在配置 CMake 时显式传入 `-DEXISTOS_ENABLE_USB_CHARGING=ON`。

---

## 2. 分阶段重构与修复摘要

| 阶段 | 提交摘要 | 核心修复项 |
| :--- | :--- | :--- |
| **Phase 0** | 环境、行尾与链接脚本 | 全仓恢复 LF 行尾并新增 `.gitattributes`；根 `CMakeLists.txt` 启用 `ASM` 与 `EXISTOS_ENABLE_USB_CHARGING`；重写 `Script/ldr_ld.script`（声明 512 KB `MEMORY`、补齐 `*(.text.*)`/`*(.rodata.*)`/`*(.data.*)`、静态 SRAM 预算 `ASSERT`，孤儿段 202 → 13）与 `Script/sys_ld.script`（`LOADADDR(.data)`、8 字节对齐 `SYSTEM_STACK`、`*(.text.*)`/`*(.rodata.*)`，孤儿段 21,356 → 19）；移除 `-fdelete-null-pointer-checks`（改为 `-fno-delete-null-pointer-checks`）、关闭 `kernel` LTO、修复静态库 `--start-group` 链接顺序、移除重复 `getentropy.c` 与 `-lrdimon`。 |
| **Phase 1** | 宿主机刷机与签名工具 | **`edb-unix`**：修复 `do..while` 末尾多擦写 32 KB、`last_block = UINT32_MAX`、`MKNCB` 向上取整 `(fsize+2047)/2048`、刷写中途 `SIGFPE`、POSIX `-1` 转 `bool` 误判、`O_DIRECT` 回退、`ping()` 死等、`pipe/fork/execvp` 替换 `popen`、校验 `edb.flash()` 返回值后再 `reboot()`、异步信号安全 `SIGINT`（通过 10 项 ASan/UBSan 模拟刷写测试）。<br>**`sys_signer`**：修复文件缓冲无 NUL 终止、任意行长解析并跳过未定义符号 `U`/`w`、头魔数校验、全路径 I/O 错误检查，移除 `-static -lstdc++` 和无用 `libelf`。<br>**`sbtools`**：修复 C++17 `std::byte` 冲突、现代 `libcryptopp` 与 `g++` 链接探测、`sbloader` 退出码/参数解析/探测顺序/多设备防误刷/HID 多字节项解析、`elftosb` 与 `sb.c` 边界与错误处理。 |
| **Phase 2** | OSLoader HAL 与驱动 | **NAND/FTL**：修复三层错误屏蔽（`MASK_AND_REFERENCE_VALUE=0x00010000`、写/擦 DMA 错链地址、Dhara 负错误码）；所有 `*err` 改用 `dhara_set_error()`（消除写穿 `0x00000000` 复位向量）；`FTL_Sync`/`FTL_ClearAllSector` 串行化入队；DMA 完成等待由只写 `INCREMENT_SEMA` 改为 `PHORE`；移除 `probe[16]=0x23` 死锁；同步读 ECC 与 DMA 完成并检查 `STATUS_AUX`；32B 对齐 DMA 缓冲；坏块检测与 Dhara 边界检查（宿主机 Dhara 测试 4/4 通过）。<br>**电源/时钟/LRADC**：修正 `IRQ → LRADC → Power → CLKCtrl` 初始化顺序；修复 `portPowerIRQ` 原子清中断与极性翻转（允许无电池纯 USB 恢复启动）；修复 10 位 `DCFUNCV.VDDD`；原子 `HW_POWER_RESET=0x3E770001`（移除 `PWD_OFF=1`）并在关机/重启前安全 `FTL_Sync()`；时钟切换加临界区并等待 `PLL LOCK`/`BUSY`；回绕安全延时与 LRADC 互斥。<br>**中断/RTC/Timer/UART/音频/stub**：修复 `portEnableIRQ` 越界与按优先级 `portAckIRQ`；移除 ISR 中 `printf`；修正 32,768 Hz TIMROT 重载；修复 `regsapbx.h` 8 通道位掩码与音频双缓冲竞态；修复 `stub.c` `log_buf[512]` 越界、`_sbrk` 溢出及 `__malloc_lock`。<br>**显示/键盘/USB**：消除 `DisplayFlushArea` 栈 UAF；LCDIF 正确等待 `PHORE && AHB && APB` 并修复右边界截断；键盘未选行切高阻并使用 `_SET/_CLR`（消除按键串扰与 3.3V-GND 短路）；修复 MSC `buffer[-1]` 下溢、`binBuf` 1536B 越界、`SYNCHRONIZE_CACHE` 刷盘；移除 `OTGSC_VBUS_DISCHARGE`、补齐 `SETUP_TRIPWIRE` 与 `QHD_MAX=8`。 |
| **Phase 3** | OSLoader 汇编、VM/MMU、RTOS 与 LLAPI | 新增纯 ARM 汇编 `OSLoader/boot/core/boot_asm.S`（`0x0` 异常向量、D/I-Cache 与 TLB 清理、8B 对齐各模式栈、BSS 清零、含强制 `nop` 的 `arm_restore_context`），彻底消除 OSLoader 中所有 `naked` C 函数；重构 `mmu.c`/`vmMgr.c`/`mapList.c`（修正 CP15 `mrc` 输出约束与 `"memory"` clobber、完整 ARM926EJ-S VIVT D/I-Cache 一致性、首次缺页清零、ZRAM 压缩长度表与 `lzo1x_decompress_safe` + TLSF 互斥锁、`vmMgr_checkUserRangeValid` 拒绝 `< MEMORY_SIZE`）；FreeRTOS `portBYTE_ALIGNMENT=8`、`configCHECK_FOR_STACK_OVERFLOW=2`；支持 ARM+Thumb SWI 解码；为多项 LLAPI 调用增加用户内存范围校验，并引入 `EventGroup` 启动服务同步。 |
| **Phase 4** | System 核心、RTOS、分配器与文件系统 | 新增纯 ARM 汇编 `System/core/sys_startup.S`（精确 16B 头 + `_sys_entry` + `IRQ_ISR` + `SWI_ISR`），消除 `naked` C 函数；修复 `SysIRQ.c`/`port.c`/`portISR.c` 中 `ulCriticalNesting` 在 SWI/IRQ 间丢失、18 字上下文帧一致、Thumb SWI 解码、`vAppExitTrampoline` 任务态退出、移除 ISR `printf`；`KhiCAS_STACK_SIZE` 调为 `8*1024`（32 KB）；移除 `-Wl,--wrap=malloc/free`；实现递归 `__malloc_lock`/`__malloc_unlock` 与受 OSLoader 3 MB `VM_RAM` 上限保护的 `_sbrk_r`；修复 `CrashLog.c` 与 `SystemConfig.c` OOM 递归与静态缓冲、`enable_mem_swap` JSON 解析 `\n` 分隔符，并改用临时文件保存配置（断电恢复待完善）；统一 `SystemFSInit()` 静态 `FATFS` 挂载时序；补齐 `warpper.c` FatFs POSIX FD 表。 |
| **Phase 5** | UI、KhiCAS 移植层与 `vmRAM` 重叠修复 | **重大内存重叠修复**：反汇编预编译 `Libs/libkcasgui.libcpp` / `Libs/libcas.libcpp` 发现 `kcas_main()` 将 `screen_1bpp`/`tab16`/`tab24`/`tab48` 固定映射于 `0x02000000..0x02007FFF`（共 32 KB），此前 `Script/sys_ld.script` `vmRAM ORIGIN = 0x02004000` 导致 KhiCAS 运行时直接踩坏 `ExistOS.sys` `.data`/`.bss`；现已将 `vmRAM ORIGIN` 上移至 **`0x02008000`** 彻底隔离。<br>**UI**：修复 `UI_Language.h` ODR、`UI_Task` 优先级与协作式挂起/恢复、`UI_Display` 8 象限直线/行裁剪/GBK 边界与 `emergencyBuffer()` 防误释放、`UICore.cpp` 纯 ASCII/UTF-8 编码与文件浏览器内存泄漏/越界、`CONFIG_ENABLE_USB_CHARGING=0` 隐藏充电开关。<br>**KhiCAS 移植层**：`kcasporing_gl.c` 不再 `vPortFree(screen_1bpp)` 且 1bpp 模式下跳过 32.5 KB `virtual_screen` 分配、修复 `orp_Ascii_6x12` 越界与区域裁剪、新增确定性 `vGL_DeInitialize()`、`vGL_getkey()` 休眠降功耗；`khicas_stub.cpp` 修复 `memory_load` 条件反转与泄漏、`Bfile_StrToName_ncpy` 越界、`file_exists` VLA 栈溢出与 `f_close` 泄漏、`Bfile_ReadFile_OS` 未初始化 `fr`、`Bfile_Find*` 目录句柄泄漏、分离 `IsKeyDown`/`GetKey` 修饰键消耗、修复 `SHIFT+ON` 退出后无法二次启动 KhiCAS（新增 `NotifyKhiCASExit()` + `kcas_timer_deinit()` + `vGL_DeInitialize()`）、`Sleep()` 改用 `vTaskDelay`、补齐 `Bdisp_DrawLineVRAM` 直线绘制与定时器并发保护；清理遗留 `.bak` 文件。 |

---

## 3. 内存布局与关键 ABI

### 3.1 OSLoader SRAM 布局（512 KB：`0x00000000 .. 0x00080000`）
| 地址范围 | 用途 | 备注 |
| :--- | :--- | :--- |
| `0x00000000 .. 0x00000043` | `.init.text` ARM 异常向量表与跳转池 | 位于 `OSLoader/boot/core/boot_asm.S` |
| `0x00000044 .. __HEAP_START` | `.text` + `.rodata` + `.data` + `.bss` | GCC 10.3.1 `__HEAP_START = 0x00076000`（两套工具链一致） |
| `__HEAP_START .. 0x0007F13F` | OSLoader 运行时堆（`_sbrk`） | 总容量约 36.31 KiB（GCC 14.2.1 同为 36.31 KiB，`HEAP_END = 0x0007F140`） |
| `0x0007F140 .. 0x0007FFFF` | 各特权模式异常栈（8 字节对齐） | `SYS`/`SVC`/`IRQ`/`FIQ`/`UND`/`ABT` 独立栈，`ABT` 栈顶 `0x00080000` |

### 3.2 ExistOS.sys 虚拟 RAM 布局（`VM_RAM_BASE = 0x02000000`）
| 虚拟地址范围 | 大小 | 用途 |
| :--- | :--- | :--- |
| `0x02000000 .. 0x02000FFF` | 4 KiB | Giac `tab16` 分配区 |
| `0x02001000 .. 0x02003FFF` | 12 KiB | Giac `tab24` 分配区 |
| `0x02004000 .. 0x02006FFF` | 12 KiB | Giac `tab48` 分配区 |
| `0x02007000 .. __data_end` | 1,684 B（GCC 10.3.1，`size` 计 2,024 B） | `ExistOS.sys` 的 `.data` 段 |
| `_sbss .. _ebss` | 62,080 B（GCC 10.3.1） | `.bss`，含 28 KiB 的 `CalcEval` 栈与 16,256 B 的 UI 帧缓冲 |
| `_ebss .. SYSTEM_STACK` | 4 KiB | 启动、IRQ 与 SVC 系统栈 |
| `__HEAP_START ..` | 片上余量及可选 Flash 交换 | FreeRTOS 与 Newlib 堆，由 `OnChipMemorySize` 与 1 MiB VM RAM 上限约束（GCC 10.3.1 起始 `0x02017920`） |

### 3.3 OSLoader ↔ System 中断/软中断向量 ABI
- `OSLoader/boot/core/boot_asm.S` 返回用户向量采用 `SUBS PC, LR, #4`：
  - `LL_SWI_SET_IRQ_VECTOR` 原样保存 `para0`，故 `System/core/main.c` 注册 `ll_set_irq_vector(((uint32_t)IRQ_ISR) + 4U)`；
  - `LL_SWI_SET_SVC_VECTOR` 在 `OSLoader/LowLevelAPI/llapi.c` 内已加 `+4`，故 `System/core/main.c` 直接注册 `ll_set_svc_vector((uint32_t)SWI_ISR)`；
  - 两者最终均精确落点于 `System/core/sys_startup.S` 中 `IRQ_ISR` / `SWI_ISR` 偏移 `+0`。

---

## 4. 编译方法与工具链兼容性验证

### 4.1 宿主机工具编译（仅需首次执行）
宿主机需要 `cmake`、`make`、`g++`、`libusb-1.0` 开发包与 `libcrypto++` 开发包（若不污染系统目录，可使用 `PKG_CONFIG_PATH` 指向独立目录）：
```bash
# 1. sbtools (elftosb / sbloader / sbtoelf，CMake 直接调用 tools/sbtools/ 下产物)
make -C tools/sbtools

# 2. sys_signer (符号哈希签名器)
cmake -S tools/sys_signer -B tools/sys_signer/build
cmake --build tools/sys_signer/build
cp tools/sys_signer/build/sysigner tools/sysigner

# 3. edb-unix (Exist Debug Bridge，源码已内置在 tools/edb-unix/)
cmake -S tools/edb-unix -B /tmp/edb_build
cmake --build /tmp/edb_build
cp /tmp/edb_build/edb tools/edb
rm -rf /tmp/edb_build
```

### 4.2 固件编译（推荐 GCC 10.3.1 基线）
```bash
export PATH="/path/to/gcc-arm-none-eabi-10.3-2021.10/bin:$PATH"

# 默认配置：禁用 USB 充电（安全默认，保护碱性电池）
cmake -B build -DCMAKE_TOOLCHAIN_FILE=toolchain.cmake -DEXISTOS_ENABLE_USB_CHARGING=OFF
cmake --build build -j4
```
> 若仅使用 NiMH 充电电池并明确需要 USB 充电功能，可将 `-DEXISTOS_ENABLE_USB_CHARGING=OFF` 改为 `ON`。

切换 GCC 版本时使用独立构建目录。支持仓库外构建，修改链接脚本或字库后，CMake 会重新链接受影响的固件。

### 4.3 工具链实测对照（GCC 10.3.1 vs GCC 14.2.1）
`d4d8c36` 基线曾全量验证 `EXISTOS_ENABLE_USB_CHARGING=OFF/ON` 四组构建；在 Phase 5/6 与 **Phase 7（1 KB Fine L2 VROM + 10 KB 独占 L2 Victim/预取缓存 + `vTaskResumeAllFast()` 零 SWI 堆解锁 + 紧凑 Thumb `-Os` `giac_cas` / ARM `-O2` 热微核 + `setCPUDivider` 时钟竞态修复）** 完成后，以 GCC 10.3.1 与 Arm GNU Toolchain 14.2.Rel1（14.2.1）洁净重编默认安全的 `EXISTOS_ENABLE_USB_CHARGING=OFF` 两组镜像并校验 `OSLoader.sb`、`sys.elf`（`__HEAP_START`、`vTaskResumeAllFast`/`__malloc_unlock`/`mp_mul`/`evalRpnAt` ARM 指令、`gen::print` Thumb `-Os`、`giac_yyparse` `movs r3, #200`、64 KB 本地跳板与 `vrom_dma_buf` 位于非缓存 `.bss`）：

| 工具链与充电选项 | `rom.elf`（text / data / bss，字节） | `OSLoader.sb`（字节） | `sys.elf`（text / data / bss，字节） | `System __HEAP_START` | `ExistOS.sys`（字节） | 系统签名头第 4 字 |
| :--- | :--- | ---: | :--- | :--- | ---: | :--- |
| GCC 10.3.1，OFF（本轮分页、精确消元、绘图与快照复核） | `95719 / 2000 / 385608` | 97,952 | `3689957 / 2024 / 66184` | `0x02017920` | 3,691,988 | `cc879c28` |
| GCC 14.2.1，OFF（同上） | `94068 / 1984 / 387272` | 96,288 | `3735009 / 1744 / 66376` | `0x020179C0` | 3,736,760 | `e89d3d57` |
| GCC 10.3.1，OFF（上一工作区含通用方程绘图、`Auto↔1:1`/矩阵排版及根号 `rref` 泄漏与中断修复） | `96075 / 2000 / 385248` | 98,304 | `3685021 / 2016 / 66176` | `0x02017910` | 3,687,044 | `311f46c8` |
| GCC 10.3.1，OFF（前次工作区含通用方程 2D 绘图与 ARM `-O2` 光栅化） | `96075 / 2000 / 385248` | 98,304 | `3678005 / 2016 / 66176` | `0x02017910` | 3,680,028 | `5d31d4b6` |
| GCC 10.3.1，OFF（早期工作区 `tasks.c` 修补与 1:1 绘图） | `96075 / 2000 / 385248` | 98,304 | `3656309 / 2016 / 66176` | `0x02017910` | 3,658,332 | `3365fa4a` |
| GCC 14.2.1，OFF（`tasks.c` 修补与 1:1 绘图同步验证） | `94424 / 1984 / 391016` | 96,640 | `3696093 / 1728 / 66376` | `0x020179B0` | 3,697,824 | `90100318` |
| GCC 10.3.1，OFF（历史 Phase 7 实机基线） | `96075 / 2000 / 385248` | 98,304 | `3638085 / 2016 / 66176` | `0x02017910` | 3,640,108 | `3d5dc870` |
| GCC 14.2.1，OFF（历史 Phase 7） | `94424 / 1984 / 391016` | 96,640 | `3678165 / 1728 / 66376` | `0x020179B0` | 3,679,896 | `50d57cdc` |
| GCC 10.3.1，OFF（历史 Phase 6） | `95107 / 2000 / 390312` | 97,344 | `4153093 / 2016 / 66176` | `0x02017910` | 4,155,116 | `f1204654` |
| GCC 14.2.1，OFF（历史 Phase 6） | `93464 / 1984 / 387880` | 95,648 | `4194701 / 1728 / 66376` | `0x020179B0` | 4,196,429 | `6981b3f4` |
| GCC 10.3.1，OFF（历史 `d4d8c36` 复核） | `88955 / 2000 / 392368` | 91,184 | `3715077 / 2112 / 65040` | `0x020174C0` | 3,717,196 | `a59bdb6e` |
| GCC 14.2.1，OFF（历史 `d4d8c36` 复核） | `87276 / 1984 / 394064` | 89,488 | `3731333 / 2088 / 65312` | `0x020175C0` | 3,733,424 | `28f5f4f4` |

ELF 的 text / data / bss 按 `arm-none-eabi-size` 统计。本轮将 ELF 的代码和可写数据分段，`readelf -l` 验证两套工具链的 LOAD 段均为 RX 或 RW。实际设备访问权限仍由 MMU 配置决定。System 链接时可用 RAM 为 336 KiB 减去 28 KiB 固定池，Flash 交换开启后的总上限为 1 MiB。详见 [性能计数、回归测试与适用范围](HANDOFF.md#27-2026-12-12-性能复核与回归)。真机验收使用 GCC 10.3.1 基线并配套使用同一次构建的 OSLoader 和 System。

---

## 5. 真机安全验证与刷写流程（HP 39gII）

首次写入 NAND Flash 前，先通过 `sbloader` 从 SRAM 启动 OSLoader，确认显示、按键与 USB 枚举。此构建仍会初始化 NAND，且默认尝试启动已安装的主系统。需要严格只读测试时，应使用禁用 NAND 写入的测试构建。

### 5.1 准备 udev 权限（Linux）
Linux 下，仓库的 `99-hp39gii.rules` 覆盖 `066f:3770`（STMP3770 HID 恢复模式）。本分支 OSLoader 启动后使用 `cafe:4003`（CDC + MSC）。Unix EDB 通过 MSC 块设备通信，运行账户需要相应的块设备访问权限。

### 5.2 步骤 1：进入 STMP3770 HID 恢复模式（`066f:3770`）
1. 拔出 USB 线，**取出计算器全部电池**使主板彻底断电；
2. **持续按住 `ON/C` 键不放**，插入 USB 数据线到电脑，等待约 1~2 秒后松开 `ON/C`；
3. 运行 `lsusb` 确认出现 `ID 066f:3770 SigmaTel, Inc.`。若显示的是原厂系统或 ExistOS 的 USB 设备，请重新断电并按住 `ON/C` 进入恢复模式。

### 5.3 步骤 2：从 RAM 启动进行冒烟测试

进入 HID 恢复模式并松开 `ON/C` 后，可直接执行下列命令从 RAM 启动；若启动前未按住 `F3` 且尚未安装主系统，屏幕会显示 `No System Installed` 与 `Hold [F3] for EDB`，此时按住 `F3` 确认即可切换至 `USB EDB Maintenance` 并自动重新枚举为可写 EDB 卷（维护授权持续到下一次重启）：

```bash
./tools/sbtools/sbloader build/OSLoader/OSLoader.sb -d
```

观察屏幕提示和 `ON + [+]` / `ON + [-]` 对比度调节，用 `lsusb` 检查 `cafe:4003`，用 `lsblk -o NAME,VENDOR,MODEL` 查看 MSC 接口。EDB 的 `-r` 会重启设备，应留在需要重启的刷写流程中。

### 5.4 步骤 3：刷入 NAND Flash（确认步骤 2 正常后执行）
先备份设备数据，确认可进入 `066f:3770` HID 恢复模式。烧录前确认屏幕显示 `USB EDB Maintenance`，并用 `lsblk -dn -o NAME,VENDOR,MODEL,SIZE,RO,TRAN` 确认本次枚举的 128 KiB ExistOS MSC 卷为 `RO=0`。应从当前构建的 OSLoader 启动维护模式，由它逐页回读比对固件正文和引导元数据。两个引导元数据副本指向同一份 OSLoader 正文，刷写中断后可能需要从 HID 恢复模式重试。

执行第一条命令前按住 `F3`，并保持到设备重启后再次显示维护界面。重新确认 EDB 卷可写后继续。
```bash
# 1. 刷入 OSLoader.sb 到引导分区（页地址 1408，标记 boot）并自动重启
./tools/edb -r -s -f build/OSLoader/OSLoader.sb 1408 b

# 等待设备重启并重新进入维护模式后执行
# 2. 刷入 ExistOS.sys 主系统（页地址 1984）并自动重启
./tools/edb -r -s -f build/System/ExistOS.sys 1984
```
设备已进入支持逐页回读的 EDB 维护模式时，可在同一次会话按顺序写入两件镜像。松开 `F3` 后运行以下命令，EDB 确认两件镜像均已写入后才重启。

```bash
./tools/edb -r -s -f build/OSLoader/OSLoader.sb 1408 b -f build/System/ExistOS.sys 1984
```

也可从仓库根目录分别执行 `cmake --build build --target edb_flash_loader` 与 `cmake --build build --target edb_flash_sys`。如 EDB 报告编程或引导元数据确认超时，先查看设备日志并检查 NAND。OSLoader 在回读失败时返回错误，现有 EDB 在未收到成功确认时会中止刷写并跳过自动重启。

### 5.5 步骤 4：首次开机与核心功能验收清单
1. **首次格式化**。仅在确认数据区为空或已备份、确实需要初始化时，按提示使用 `F2` 格式化。出现挂载 I/O 错误时，可按 `Enter` 重试或按 `F6` 继续启动。
2. **USB 充电保护确认**。打开 `F5 Set`，确认默认配置下 `USB Charge` 显示为锁定关闭。
3. **Calc 启动、求值与多次重入**。在应用页选中 `Calc`，按 `ENTER` 启动。核对 `x+x → 2*x`、`int(sqrt(1-x^2),x,0,1) → 1/4*pi` 和全屏分式显示。输入 `1/3` 再输入 `ans+1/6`，应得到 `1/2`。在历史中对 `1/3` 连按两次 `S<>D`，核对小数和分数之间的切换。按 `HOME` 返回桌面，再打开 `Calc` 核对历史与变量。
4. **USB MSC 模式测试**。按住 `F2` 开机进入 USB MSC 模式，挂载后拷贝测试文件，在主机上安全弹出后再按设备的 `Views` 键。重新进入数据模式后核对测试文件，验证写入和刷盘结果。
5. **刷回原生系统**：在任何界面按 `ON + F5` 进入恢复菜单选择全盘格式化，完成后重启即可在 Windows 环境下用官方工具刷回原厂 HP 39gII 固件。

## 6. 复核修复与验收

| 路径 | 行为与验证 |
| :--- | :--- |
| 固件正文与引导元数据 | 编程后逐页回读并比对。引导元数据先更新备份副本，再更新主副本。回读复用 MTD 服务已有页缓冲，元数据写入临时分配 2,067 B，正文校验无需额外分配页缓冲。宿主机已覆盖正文差异、元数据差异、不可纠正 ECC 和空白填充页。[正文写入](OSLoader/start.c) · [MTD 回读](OSLoader/HAL/mtd_up.c) · [元数据写入](OSLoader/stmp37xxNandConf.c) |
| 刷盘与 TRIM | LLAPI 将 FTL 返回值传至 FatFs。刷盘失败后，文件状态仍可用于重试。`fsync`、MSC 停止介质和同步缓存均报告失败。退出数据模式时拒绝新的数据访问，等待在途读写结束后再刷盘。宿主机并发测试已覆盖退出期间的读改写。[LLAPI](OSLoader/LowLevelAPI/llapi.c) · [FatFs](System/filesystem/fatfs/diskio.c) · [MSC](OSLoader/msc_disk.c) |
| TinyUSB 错误恢复 | 多块 `WRITE10` 中途失败时停止剩余 OUT 数据，主机清除端点 Halt 后发送失败状态。最后一块失败可直接返回状态。宿主机状态机测试已覆盖中途失败、末块失败、写保护和下一条命令恢复。[MSC 状态机](OSLoader/Component3rd/tinyusb/class/msc/msc_device.c) |
| USB 维护 | 启动时采样 `F3`，普通模式下 EDB 的 MSC 卷为只读，CDC 的电源关闭、清理数据操作也要求维护授权；未安装系统界面支持按住 `F3` 现场授权并触发 USB 重枚举，避免只读死胡同。按 `F2` 启动的数据盘仍可写入。[启动授权](OSLoader/start.c) |
| 配置恢复 | `/existos_config.json` 与 `/existos_config.bak` 交替保存。启动时选取最新有效副本，保留读取旧配置和旧 `.tmp` 文件的路径。宿主机已验证旧配置、部分写入和失败后重试。[配置保存](System/core/SystemConfig.c) |
| 文件系统与 POSIX | 仅在 FatFs 判断文件系统不存在时提供格式化。FD 表已满时，在打开文件前返回 `EMFILE`。每次追加写入前定位文件尾。宿主机已验证截断保护和追加写入，格式化提示待真机验收。[格式化入口](System/graphics/UICore.cpp) · [POSIX 包装](System/filesystem/warpper.c) |
| 键盘扫描与栈安全 | `stmp_gpio.c` 开启 `HW_PINCTRL_PULL1` 列线上拉并在全行 Hi-Z 时执行 2 µs 列预充与 25 µs 稳定延时，消除同列鬼键；`No System Installed` 界面改为直读实时按键矩阵解锁 `F3`；移除 `parseCDCCommand()` 中全部 `sscanf`（消除 `TinyUSB` 1,024 B 栈溢出并回收 4 KB SRAM）且将 `TinyUSB` 栈扩至 1,536 B、`FTL` 栈扩至 1,280 B。**真机实测 `DIN1=1edf0000`、按 `F3` 正常切换 `RO=0` 且无栈溢出。**[键盘驱动](OSLoader/drivers/input/stmp_gpio.c) · [命令解析](OSLoader/start.c) |
| 真机刷写与冷启动 | **旧版真机记录**：`OSLoader.sb`（104,752 B，页 1408 + 备份/主副本 NCB/LDLB/DBBT，1,489 KB/s）与含原生 `Calc` 的 `ExistOS.sys`（5,211,992 B / 5,212,152 B，页 1984..4528，1,424 KB/s）均通过逐页回读校验无报错。原生 Calc 早期版本另有持续运行 16 分钟 CDC 遥测：`Allocate MEM: 19 KB`（桌面）/ `33 KB`（运行 `Calc`，长期稳态不增长）、`SRAM Heap Pre-allocated: 38 KB`、`ZRAM: 27/104 KB`、`UICore` 栈余量 `747/1024 words`、`CalcEval` 栈余量 `10,150/10,240 words`、`Flash ECC FATAL: 0`、`PWD_BATTCHRG: 1`、`RO=1`。 |
| Giac 解析栈与源码重编 | `giac_cas` 直接从源码裁剪重编（移除 `plot3d`/`tex`/`help`/`mathml`/`cocoa`/`pari`/`isom`/`quater`/`k_cppsdk` 9 个模块），`HP39` 模式生效 `YYINITDEPTH=200` / `YYMAXDEPTH=201`。当前 `CalcEval` 静态栈为 28 KiB，UI 自然排版在 4 KiB 的 `UICore` 任务栈上执行。[解析器](Libs/src/khicas/input_parser.cc) · [构建脚本](System/CMakeLists.txt) · [任务栈](System/core/main.c) · [UI 任务](System/graphics/SystemUI.c) |
| 原生 `Calc` 与 2D 绘图器 | `CalcEngine` 负责异步求值，绘图支持双精度显式 RPN（`<2 ms`）、ARM `-O2` 二级自适应 Marching Squares 通用方程光栅化（`3,136 B` 1-bit 位图、边中点极点过滤与 `CalcEval` 后台按行扫描）、`Auto↔1:1` 双向重采样及 Giac 1D/2D 回退；`CalcPretty`/`CalcApp` 对 `>=3` 行及高 2D 矩阵收紧行距并扩展历史卡片至 `77 px`；修复 Giac `delete_ref_vecteur()` 动态缓冲区永久泄漏、`>=4` 根号超限空指针崩溃与异步中断全链路安全退出（宿主机 LSan `0 B` 泄漏、`15×47` 异步中断、ASan 绘图与排版单测全部通过）。历史与变量分别交替写入各自的 `.txt` 和 `.bak`，读取时按代次和 CRC32 选择有效记录。[CalcPlotRpn.h](System/applications/user/calc/CalcPlotRpn.h) · [CalcEngine.cpp](System/applications/user/calc/CalcEngine.cpp) · [CalcApp.cpp](System/applications/user/calc/CalcApp.cpp) · [CAS 复核修复与验证](HANDOFF.md#24-calc-复核修复与验证) |
| Calc 与 Files 交互复核 | 历史数字切换复用已保存的表示。双曲线分槽排队，`NUM` 标记 Giac 插值。Files 路径、预览和 FatFs 低内存场景返回错误提示。[宿主机与 ARM926 验证](HANDOFF.md#25-calc-交互绘图与文件浏览复核) |
| 输入响应、脏区刷屏与现代灰阶桌面 | OSLoader 按 10 ms 周期轮询按键，提供 FIFO 与 Fast SWI。System 采用 4bpp 帧缓冲与脏矩形提交。[键盘](OSLoader/drivers/input/keyboard_up.c) · [显示](OSLoader/drivers/display/display_up.c) · [UI](System/graphics/UICore.cpp) |
| 2026-12-12 复核 | 修复重复缺页时丢弃脏缓存、过时 ZRAM 副本、Giac 解析诊断引用失效及长结果截断。VARS 禁止按截断名删除。双槽按代次校验、完整读取后使用。新增 [宿主回归](tests/run.sh)、[ARM 求值测试](tests/arm/calc.py) 与 [VROM 回放](tests/arm/vrom.py)。[详细计数及已知限制](HANDOFF.md#27-2026-12-12-性能复核与回归) |
| 历史版本复核 | Phase 7（消除 VROM 抖动与零 SWI 堆解锁）在 Phase 5/6 基础上完成四项根治优化：① VROM 切回 4 MB **1 KB Fine L2**（128 × 1 KB L1 槽位，首 16 KB 钉住 + 112 可驱逐槽）并新增 `.cached_bss` **`10 KB` 独占 LRU L2 Victim + 2 KB 同页另一半预取缓存**（片上驻留 138 个独立 1 KB 代码页，单次 2 KB 直接 GPMI DMA 读入非缓存 `vrom_dma_buf[2048]`），搭配 `68 KB` 物理 VRAM + `112 KB` ZRAM（`336 KB` 逻辑 RAM）；② 修复 `OSLoader/start.c` `vMainThread_thumb_entry()` 中 `setCPUDivider(2)` 覆盖 432 MHz 时钟竞态；③ 新增 `vTaskResumeAllFast()`（Tier 1 ARM `-O2`）接入 `__malloc_unlock()`，消除 ~99.9%+ `malloc`/`free` 的 SVC 临界区；④ 40 个裁剪后 `giac_cas` 模块与 `calc_engine`（保留 `evalRpnAt` ARM `-O2`）切回紧凑 Thumb `-Os`（`.text` 立减 **-515 KB**），保留 `tommath_hp39`/RTOS/`SysIRQ`/`newlib_stub`/`CalcPretty` 为 ARM `-O2` 并将 `libtommath_hp39` 提升至 Tier 2。已通过宿主机 ASan/UBSan 全部单测（`test_phase7` `5/5`+`4/4`、`test_phase5` `14/14`+`22/22`、`test_pretty` `31/31`）、反汇编/符号审计及 GCC 10.3.1/14.2.1 双工具链洁净构建（GCC 10.3.1 `OSLoader.sb = 98,304 B`、`ExistOS.sys = 3,640,108 B`、`rom.elf` `__HEAP_START = 0x00076000`、`sys.elf` `__HEAP_START = 0x02017910`），并于 2026-12-11 完成 HP 39gII 真机单会话双刷与复位 CDC 遥测验收（`432 MHz / 216 MHz`、`Core Temp 28 C`、`Free PhyMem 18,696 B`、`Flash ECC: 0`、`PWD_BATTCHRG: 1`、`RO=1`，详见 §6.1 与 [交接文档](HANDOFF.md)）。 |

### 6.1 2026-12-11 真机刷写与复位冒烟（Phase 7）

设备通过 USB 连接，刷写前 `lsblk` 确认 128 KiB `ExistOS Mass Storage`（`/dev/sdb`）为 `RO=0`（可写 EDB 维护模式）。使用 GCC 10.3.1、`EXISTOS_ENABLE_USB_CHARGING=OFF` 的 Phase 7 产物执行单会话双刷（`./tools/edb -r -s -f build/OSLoader/OSLoader.sb 1408 b -f build/System/ExistOS.sys 1984`）：

| 镜像 | 写入位置 | 字节数 | 速率与校验 | SHA-256 |
| :--- | :--- | ---: | :--- | :--- |
| `OSLoader.sb`（Phase 7） | 页 1408..1440，引导镜像 + NCB | 98,304 | `2,184 KB/s`，`chksum: 43==43` | `bd96e3324bacbf47ce92a3b97e9ea152764098111c0e7c19ac8af780bb60c5fc` |
| `ExistOS.sys`（Phase 7） | 页 1984..3760，签名头第 4 字 `3d5dc870` | 3,640,108 | `2,184 KB/s`，`chksum: 2a==2a` | `029caf41c86023253d819a090897a1e986376621cd1e7963d56ad4f1fde3bb9a` |

- 复位后设备重枚举为 `Bus 001 Device 025: ID cafe:4003`，128 KiB `ExistOS Mass Storage` 卷恢复 `RO=1`；`/dev/ttyACM0`（14400 bps `BOTHER`，`DTR=1, RTS=0`）`getstatus` 稳定回报：`CPU Freq: 432 MHz`、`HCLK Freq: 216 MHz`、`Core Temp: 28 C`、`VDDIO: 3357 mV`、`VDD5V: 4966 mV`、`Free PhyMem: 18696 Bytes`（较 Phase 6 增加 `+2,040 B`）、`Flash ECC Count: 0`、`Flash ECC FATAL: 0`、`Batt Charge: 0`、`PWD_BATTCHRG: 1`、`USB Maint:0 MSC:0`、`Keys: F2=0 F3=0 ON=0 DIN1=1edf0000`；两次采样期间 `VROM PageFault: 14219 -> 21412`、`Flash IO_Reads: 10502 -> 15843`（约 **26%** VROM 缺页直接命中 10 KB L2 缓存零 NAND 读取）、`VRAM PageFault: 406 -> 554`、`Memory Compression Rate: 0.11 -> 0.21`。
- LCD 显示观感、实体按键与 `Calc` 符号运算速度请直接在实体计算器上点验。

> **历史记录（Phase 5 + Phase 6，2026-12-11）**：`OSLoader.sb`（97,360 B，含 LCDIF `RUN==0`/`TXFIFO_EMPTY`/`LCDIF_RecoverStall()` 死锁修复，`SHA-256: 38ce4f41dccdc1ce55168c048b29227748f316e13033e6e128f408f0b090ad81`）与 `ExistOS.sys`（4,155,116 B，签名头 `f1204654`，`SHA-256: 5b918cd19371385ddc3cad361cc535ffcb30932d164437cceca4cf2af9298f83`）真机刷写并复位后回报 `432 MHz / 216 MHz`、`Core Temp 27 C`、`Free PhyMem 16656 Bytes`、`VRAM/VROM PageFault = 77 / 169`、`Flash ECC 0`、`PWD_BATTCHRG 1`、`RO=1`；更早的 `d4d8c36` 复核版（`OSLoader.sb = 91,184 B`、`ExistOS.sys = 3,715,108 B`）开机 `VRAM/VROM PageFault` 为 `82 / 223`。
