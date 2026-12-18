# ExistOS-For-HP39GII 深度重构与安全加固说明（`refactor/hardening`）

> **当前版本：`v3.7 EN Datum`（2026-12-18）** —— 已合并真机核验通过的 `rtc-field-11/followup-gcc10` 更新（System `--:--` 时钟显示 & `F5 Clock` 同样本刷新、OSLoader 无复位 `LATE_COPY` RTC 恢复、`SUPPRESS_COPY2ANALOG` 忙诊断及 `pager-next` `IDLE_PTE_KIB=32` / `ABT_SOFT` / `MTD_READCOPY132`），完整发布参数与 SHA-256 见 [README.md](./README.md) 与 [RELEASE_CANDIDATE.md](./RELEASE_CANDIDATE.md)。

本文档记录 `refactor/hardening` 分支（基于上游 `main` @ `af62335` / `build-125`，由 **Gemini + GPT** 协同完成代码审计、重构与复核）对 HP 39gII（STMP3770 / ARM926EJ-S，512 KB 片上 SRAM，128 MB SLC NAND）核心固件与宿主机刷机工具链的系统性代码审计、架构重构、安全加固、工具链验证以及真机 RAM 冒烟测试 / Flash 刷写操作指南。

> **历史基线档案提示**：下文的早期 R1–R8、`opt4..opt38` 及 `52`–`56` 组里程碑记录按当时的构建与实验条件原样保留用于历史溯源；当前最新配置请以 [README.md](./README.md#63-编译宿主机工具与固件) 与 [RELEASE_CANDIDATE.md](./RELEASE_CANDIDATE.md) 为准。

---

## 1. 范围与安全策略

### 1.1 修复与加固范围
本分支聚焦**默认启用的核心固件与宿主机工具链**：
- 宿主机工具：`tools/edb-unix`（`tools/edb`）、`tools/sys_signer`（`tools/sysigner`）、`tools/sbtools`（`sbloader`、`elftosb`、`sbtoelf`）
- 引导与微内核：`OSLoader/`（链接脚本、纯汇编启动/异常向量、HAL 驱动、NAND/GPMI/ECC/Dhara FTL、电源/时钟/LRADC、USB DCD/MSC/CDC、MMU/VIVT Cache/VM/ZRAM、FreeRTOS 移植、LLAPI 隔离、启动服务同步）
- 主系统与核心应用：`System/`（启动与中断纯汇编、FreeRTOS 8 字节栈对齐移植、VROMLoader、动态内存分配器锁与 `_sbrk_r` 边界、CrashLog、SystemConfig、FatFs 挂载与 POSIX 包装、4bpp 英文图形 UI、原生 `Calc`、独立 `3D Plot`、`MicroPython 1.28.0 embed (MIT)` 与链接脚本内存布局）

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
| `0x00000044 .. __HEAP_START` | `.text` + `.rodata` + `.data` + `.bss` | GCC 10.3.1 与 GCC 14.2.1 均为 `__HEAP_START = 0x00077000`（含自适应 DVFS/欠压保护与 RTC 关机保时修复） |
| `__HEAP_START .. 0x0007F13F` | OSLoader 运行时堆（`_sbrk`） | 两套工具链均约 32.31 KiB（`HEAP_END = 0x0007F140`） |
| `0x0007F140 .. 0x0007FFFF` | 各特权模式异常栈（8 字节对齐） | `SYS`/`SVC`/`IRQ`/`FIQ`/`UND`/`ABT` 独立栈，`ABT` 栈顶 `0x00080000` |

当前 [引导器链接脚本](Script/ldr_ld.script) 将 `vm_dma_buf` 放在 `mmu_tables` 之后。GCC 10 和 14 的缓冲区范围均为 `[0x54440, 0x54C40)`，按 32 B 对齐，位于 `__cached_bss_start__ = 0x55000` 之前。可用 `arm-none-eabi-nm -nS build/OSLoader/rom.elf | grep -E 'mmu_tables|vm_dma_buf|__cached_bss|__HEAP_START'` 核对。

### 3.2 ExistOS.sys 虚拟 RAM 布局（`VM_RAM_BASE = 0x02000000`）
| 虚拟地址范围 | 大小 | 用途 |
| :--- | :--- | :--- |
| `0x02000000 .. 0x02000FFF` | 4 KiB | Giac `tab16` 分配区 |
| `0x02001000 .. 0x02003FFF` | 12 KiB | Giac `tab24` 分配区 |
| `0x02004000 .. 0x02006FFF` | 12 KiB | Giac `tab32` 分配区（384 个向量槽） |
| `0x02007000 .. __data_end` | 1,492 B（GCC 10.3.1，`size` 计 1,832 B） | `ExistOS.sys` 的 `.data` 段 |
| `_sbss .. _ebss` | 59,840 B（GCC 10.3.1） | `.bss`，含 28 KiB 的 CalcEval/Python 互斥工作栈与 16,256 B 的 UI 帧缓冲 |
| `_ebss .. SYSTEM_STACK` | 4 KiB | 启动、IRQ 与 SVC 系统栈 |
| `__HEAP_START ..` | 片上余量及可选 Flash 交换 | FreeRTOS 与 Newlib 堆，由 `OnChipMemorySize` 与 1 MiB VM RAM 上限约束（GCC 10.3.1 起始 `0x02016FA0`） |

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
| GCC 10.3.1，OFF（**`opt38` 模拟候选**：稳定 F<>D） | `98759 / 2024 / 386640` | 101,008 | `3619885 / 1832 / 63944` | `0x02016FA0` | 3,621,724 | `18e21107` |
| GCC 14.2.1，OFF（同上） | `96974 / 2008 / 388440` | 99,216 | `3669085 / 1552 / 64152` | `0x02017050` | 3,670,640 | `78ae22c5` |
| GCC 10.3.1，OFF（**`opt37` 实机验收版**：无穷号与上下标） | `98759 / 2024 / 386640` | 101,008 | `3617801 / 1832 / 63944` | `0x02016FA0` | 3,619,644 | `6c81a0b7` |
| GCC 14.2.1，OFF（同上） | `96974 / 2008 / 388440` | 99,216 | `3666997 / 1552 / 64152` | `0x02017050` | 3,668,552 | `7e39e86d` |
| GCC 10.3.1，OFF（`opt33`：显函数 Q20 重绘） | `98759 / 2024 / 386640` | 101,008 | `3609289 / 1832 / 63944` | `0x02016FA0` | 3,611,132 | `e388cd37` |
| GCC 14.2.1，OFF（同上） | `96974 / 2008 / 388440` | 99,216 | `3657453 / 1552 / 64152` | `0x02017050` | 3,659,008 | `234c4815` |
| GCC 10.3.1，OFF（`opt6`：MicroPython、英文 UI、3D 与 RTC） | `98759 / 2024 / 386640` | 101,008 | `3556229 / 1832 / 66616` | `0x02017A10` | 3,558,068 | `23f1f900` |
| GCC 14.2.1，OFF（同上） | `96974 / 2008 / 388440` | 99,216 | `3606461 / 1552 / 66808` | `0x02017AB0` | 3,608,016 | `3817fadd` |
| GCC 10.3.1，OFF（`bb78f4c`：低电自适应 DVFS/欠压保护） | `98499 / 2024 / 386896` | 100,752 | `3720285 / 2048 / 66176` | `0x02017930` | 3,722,340 | `27795c4d` |
| GCC 14.2.1，OFF（同上） | `96706 / 2008 / 384608` | 98,944 | `3764277 / 1760 / 66376` | `0x020179D0` | 3,766,040 | `ef06fce6` |
| GCC 10.3.1，OFF（历史 Phase 7 实机基线） | `96075 / 2000 / 385248` | 98,304 | `3638085 / 2016 / 66176` | `0x02017910` | 3,640,108 | `3d5dc870` |
| GCC 14.2.1，OFF（历史 Phase 7） | `94424 / 1984 / 391016` | 96,640 | `3678165 / 1728 / 66376` | `0x020179B0` | 3,679,896 | `50d57cdc` |
| GCC 10.3.1，OFF（历史 Phase 6） | `95107 / 2000 / 390312` | 97,344 | `4153093 / 2016 / 66176` | `0x02017910` | 4,155,116 | `f1204654` |
| GCC 10.3.1，OFF（历史 `d4d8c36` 复核） | `88955 / 2000 / 392368` | 91,184 | `3715077 / 2112 / 65040` | `0x020174C0` | 3,717,196 | `a59bdb6e` |

> 上表仅保留关键里程碑对照；`opt4..opt38` 逐轮增量记录详见 [HANDOFF §2.7](HANDOFF.md#27-2026-12-12-性能复核与回归)。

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
3. **Calc 启动、求值与多次重入**。在应用页选中 `Calc`，按 `ENTER` 启动。核对 `x+x → 2*x`、`int(sqrt(1-x^2),x,0,1) → 1/4*pi` 和全屏分式显示。EXACT 输入 `1/3`，连按两次 `F<>D` 核对小数和分数。再次切到小数再算 `ans+1/6`，应得 `1/2`，旧卡不再转换。按 `APPS` 应留在当前 Calc 会话；按 `HOME` 回应用列表，切到 Info 后按 `APPS` 重开 Calc，核对历史与变量。
   - 长 DEC 求和仍忙时按 `HOME`，检查可移动主菜单焦点、不能启动其他应用。分别测试 `APPS` 恢复原会话、`ON` 中止和等待自然完成，结果仅入历史一次。
   - 按 `SHIFT++ → X,T,Φ,n → ENTER` 验证 55。`SHIFT+HOME` 设为 6 位、SCI，DEC 下 `1/7` 应显示 `1.42857e-1`，`ans*7` 为 `1e0`。重进检查偏好，恢复 Auto/CAS。用 EXACT 验证 `10^(-400)*10^400` 为 1。检查长 DEC 求和时 `ON/C` 可中断并能继续求值。
4. **变量与操作回归**。备份变量和历史的 `.txt`、`.bak` 及可能存在的 `.tmp`。在空白测试会话输入 `a=3`、`b=1/2`，退出重进检查 `a+b` 得 `7/2`。再输入 `a=4`，退出重进检查结果为 `9/2`。测试清空历史和重启 CAS 的取消键。
   - 在 Calc 用 `VIEWS → 5 → 9` 保存 `M9=[[1,2],[3,4]]`；`HOME → APPS → SHIFT+4 → 9` 回读，改第一格为 7，`F5` 保存。用 `SHIFT+7 → 8` 保存含 3、7、8 和空行的列表，目录选 `mean` 并求值得 6。确认列表空行未计零。
   - 在空槽保存 `1.000000000001`、`0.1234567890123` 与 `1/3`，退出重开，在单元格编辑栏核对完整值。每格可输入 25 字节，整槽打印超过 431 字节应拒绝提交并保留草稿。检查 `HIST!` 时本次会话不会覆盖历史，`VARS!` 时不会覆盖变量。
   - 测试编辑超限、取消放弃、取消清槽及只删 M9；确认 L8 保留且重开后仍可读。用 `VIEWS` 在四个主视图间切换，检查快速按键、矩阵坐标、列表滚动条、软键边缘和计算页草稿。设备读写异常用模拟器注入，不在有数据的真机上主动断电或损坏文件。
5. **四曲线和内存**。填满四槽后从编辑栏尝试新增曲线，核对原槽均保留。切换 `SYMB → PLOT → NUM`、角度和视窗。左右追踪穿过边界，检查无残影。连续平移隐式方程，按 `ON/C` 取消，再重新绘图。记录最小空闲物理堆、UI 与 CAS 栈余量、缺页及按键延迟，另验证换页 DMA 与缓存一致性。
   - **隐式曲线**：试 `x^2+y^2=1` 追踪上下支、放大与平移；`1/x=0` 不应把极点连成直线；`sin(x*y)=0.5` 重绘时按 ON 后再绘制，不能保留半张图。
   - **箱线与散点**：从列表 `[4,1,2,3]` 进 `NUM → F2`，看 Q1=1、Median=2.5、Q3=3。双列重复按 F1/F2，检查 X/Y 箱线与常数列；散点快速切首尾或切页后无残影。
   - **列表统计**：保存 L1=[1,2,3]，L2=[5,7,9]。在目录选 L1，`NUM → 2` 检查 a=2、b=3、r=1。F4 左右循环读点，检查错误长度的第三列不能替换原结果；返回核对 Ans 和原槽未变。
   - **图表往返**：切到 f4，Jump X 输入 `-0.1`，按 NUM。核对首行和曲线；长按上下后用 ENTER 返回，检查精确定位。再试越界平移、F6 取消、调整步长与开关曲线，观察有无残影和误跳。
   - **大整数**：`integer_format(8)` 后 `q:=2^70+39`，核对 `0o` 前缀与重开后十进制值。M1 录入 `2^91` 后重开、再存不改值，`2^92` 超出单元格上限要拦截。歧义旧档原地只读，[恢复](HANDOFF.md#integer-recovery)不得直接修改校验文件。
   - **曲线测量**：`max((x-0.123)^2,x-0.25)` 用 PLOT → MATH → 2 定位 x≈0.123，再查 x=0.25 的斜率 0.254。`abs(x)`、`1/x` 在 0 不报有限斜率。试 ON 取消、切换曲线、NUM 回读、改式重画。
   - **2D 查看器**：长整数、根式和多行矩阵平移并用 SHIFT+方向跳到边缘。核对输入页复制原式、相同错误草稿不叠加、结果过长保留草稿、F3 不改 Ans 或偷走输入焦点。
   - **编辑器**：Calc 输入超过 40 字符，SYMB 超过 36 字符，连续左右、跳首尾、插入、清除，检查左右提示及边缘不留黑线。检查跨分钟闪烁、SHIFT、编辑器覆盖层和长按退格。11 个左括号接 2 按 ENTER 得 2；输入框满时不应部分闭合或提交。
   - **独立 3D**：`HOME → 3`，旋转、加减缩放、退格复位。试 F2 示例、F3 填色/线框、F4 改范围、F5 读点。F1 编辑后绘制 `1/x`、`sqrt(9-x^2-y^2)`，检查无效顶点不连面。测试全无效输入及采样取消保留旧图，重复进入退出记录堆和 UI 栈，`APPS` 转 Calc。
   - **视角和追踪**：4/6 应和六次左右键一致，2/8 仰角到顶到底；连续 F5 → 方向 → F6 不留标记，快速交替转动/缩放/追踪不应把旧底图贴回。检查退格复位、编辑数字和帮助页。
   - 长按方向键快速旋转，确认 A/E 与缩放读数。试 `1/(x-0.05)`，检查跨符号翻转列留空；追踪往返和取消重画后光标无残影。
6. **USB MSC 模式测试**。按住 `F2` 开机进入 USB MSC 模式，挂载后拷贝测试文件，在主机上安全弹出后再按设备的 `Views` 键。重新进入数据模式后核对测试文件，验证写入和刷盘结果。
   - **Python 传输**：用上面的 F2 数据盘复制 [hello.py](examples/python/hello.py) 到根目录和子目录。切勿用 F3 维护方式传脚本。主菜单 `2` 进 Python，ENTER 仅预览，F5 运行，检查末行 `5 25`；在 Files 打开子目录版本同测。长循环用 ON/F6 停止，再跑内置示例和 Calc；检查内存低水位、栈余量、关闭延时。只运行可信脚本。
   - **Python 数据**：`HOME → 2 → F5 → F4 → F3` 查 a=2、b=3。取消或报错后 F4 只应打开帮助，重跑、退回后检查原列表不变。
   - **Python 交互**：用 [scale.py](examples/python/scale.py) 试 `34`、`-1.25e1` 得 `-425.0`；输入时等超过 30 秒、退格、取消、HOME、APPS、重跑，确保任务收回且没有误提交下一行。
   - **Python 查错**：预览长脚本后滚到中段，F5 执行、F6 核对原位置；用有 CRLF、超 40 列注释和嵌套除零的脚本，验证 F1 Locate 指向内层实际出错行，切回脚本列表 F3 不误选相邻文件。
   - **英文旧盘**：旧配置即使存中文选项也要保留其他偏好并显示英文；检查旧文件名以转义形式列出且读取不改名。勿在用户原盘测试删除。
   - **时钟**：Set → Clock 设定时间，记下外部时钟，电池保持在位、断开 USB，正常关机至少 10 分钟后重启，确认没有归零且按实际间隔前进。重复多轮，记录 RTC STAT/P0；不要拔电池来测试软件保时。
7. **刷回原生系统**：在任何界面按 `ON + F5` 进入恢复菜单选择全盘格式化，完成后重启即可在 Windows 环境下用官方工具刷回原厂 HP 39gII 固件。

## 6. 复核修复与验收

> **[opt38 仅模拟通过](RELEASE_CANDIDATE.md#opt38)**，未继承 opt37 的实机结论。请按完整 SHA-256 区分，不能只看版本文案或 Git 提交号。两套均用各自完整配对，USB 充电关闭。

> **2026-12-13 实机状态**：`opt37`（GCC 10.3.1：`OSLoader.sb = 101,008 B`、`ExistOS.sys = 3,619,644 B`，符号哈希 `6c81a0b7`，完整 SHA-256 见 [RELEASE_CANDIDATE.md](RELEASE_CANDIDATE.md)）已完成 HP 39gII 实机检测，运行效果良好。

| 路径 | 行为与验证 |
| :--- | :--- |
| 求和的作用域和工作量 | [四参数 sum](Libs/src/khicas/intg.cc) 按语法树白名单匹配。整系数低次式闭式求和，有限实数 DEC 子集最多流式计算 10,000 项，逐项检查中断；反向区间、其他步长与极点回退 Giac。覆盖端点 INT_MAX、已绑定 x、嵌套、RAD/DEG 和运行中取消保留 Ans。不能以此提高任意列表或符号展开上限。 |
| 有效数字与极值 | [数值测试](tests/arm/numeric.py) 对照 Python 的 1,270 次带符号整浮转换、舍入和极端范围。超范围非零字面量不覆盖变量，DEC 最终转换失败不覆盖 Ans；不保证任意中间运算不会下溢。仅标量小数和 F<>D 预览用显示偏好，旧快照、变量、M/L 编辑及图形不使用该舍入文本。[按键测试](tests/arm/keypad.py) 验配置保存重开与旧配置缺项回退。 |
| 固件正文与引导元数据 | 编程后逐页回读并比对。引导元数据先更新备份副本，再更新主副本。回读复用 MTD 服务已有页缓冲，元数据写入临时分配 2,067 B，正文校验无需额外分配页缓冲。宿主机已覆盖正文差异、元数据差异、不可纠正 ECC 和空白填充页。[正文写入](OSLoader/start.c) · [MTD 回读](OSLoader/HAL/mtd_up.c) · [元数据写入](OSLoader/stmp37xxNandConf.c) |
| 刷盘与 TRIM | LLAPI 将 FTL 返回值传至 FatFs。刷盘失败后，文件状态仍可用于重试。`fsync`、MSC 停止介质和同步缓存均报告失败。退出数据模式时拒绝新的数据访问，等待在途读写结束后再刷盘。宿主机并发测试已覆盖退出期间的读改写。[LLAPI](OSLoader/LowLevelAPI/llapi.c) · [FatFs](System/filesystem/fatfs/diskio.c) · [MSC](OSLoader/msc_disk.c) |
| TinyUSB 错误恢复 | 多块 `WRITE10` 中途失败时停止剩余 OUT 数据，主机清除端点 Halt 后发送失败状态。最后一块失败可直接返回状态。宿主机状态机测试已覆盖中途失败、末块失败、写保护和下一条命令恢复。[MSC 状态机](OSLoader/Component3rd/tinyusb/class/msc/msc_device.c) |
| USB 维护 | 启动时采样 `F3`，普通模式下 EDB 的 MSC 卷为只读，CDC 的电源关闭、清理数据操作也要求维护授权；未安装系统界面支持按住 `F3` 现场授权并触发 USB 重枚举，避免只读死胡同。按 `F2` 启动的数据盘仍可写入。[启动授权](OSLoader/start.c) |
| 配置恢复 | `/existos_config.json` 与 `/existos_config.bak` 交替保存。启动时选取最新有效副本，保留读取旧配置和旧 `.tmp` 文件的路径。宿主机已验证旧配置、部分写入和失败后重试。[配置保存](System/core/SystemConfig.c) |
| 文件系统与 POSIX | 仅在 FatFs 判断文件系统不存在时提供格式化。FD 表已满时，在打开文件前返回 `EMFILE`。每次追加写入前定位文件尾。宿主机已验证截断保护和追加写入，格式化提示待真机验收。[格式化入口](System/graphics/UICore.cpp) · [POSIX 包装](System/filesystem/warpper.c) |
| 键盘扫描与栈安全 | `stmp_gpio.c` 开启 `HW_PINCTRL_PULL1` 列线上拉并在全行 Hi-Z 时执行 2 µs 列预充与 25 µs 稳定延时，消除同列鬼键；`No System Installed` 界面改为直读实时按键矩阵解锁 `F3`；移除 `parseCDCCommand()` 中全部 `sscanf`（消除 `TinyUSB` 1,024 B 栈溢出并回收 4 KB SRAM）且将 `TinyUSB` 栈扩至 1,536 B、`FTL` 栈扩至 1,280 B。**真机实测 `DIN1=1edf0000`、按 `F3` 正常切换 `RO=0` 且无栈溢出。**[键盘驱动](OSLoader/drivers/input/stmp_gpio.c) · [命令解析](OSLoader/start.c) |
| 真机刷写与冷启动 | **旧版真机记录**：`OSLoader.sb`（104,752 B，页 1408 + 备份/主副本 NCB/LDLB/DBBT，1,489 KB/s）与含原生 `Calc` 的 `ExistOS.sys`（5,211,992 B / 5,212,152 B，页 1984..4528，1,424 KB/s）均通过逐页回读校验无报错。原生 Calc 早期版本另有持续运行 16 分钟 CDC 遥测：`Allocate MEM: 19 KB`（桌面）/ `33 KB`（运行 `Calc`，长期稳态不增长）、`SRAM Heap Pre-allocated: 38 KB`、`ZRAM: 27/104 KB`、`UICore` 栈余量 `747/1024 words`、`CalcEval` 栈余量 `10,150/10,240 words`、`Flash ECC FATAL: 0`、`PWD_BATTCHRG: 1`、`RO=1`。 |
| Giac 解析栈与源码重编 | `giac_cas` 直接从源码裁剪重编（移除 `plot3d`/`tex`/`help`/`mathml`/`cocoa`/`pari`/`isom`/`quater`/`k_cppsdk` 9 个模块），`HP39` 模式生效 `YYINITDEPTH=200` / `YYMAXDEPTH=201`。当前 `CalcEval` 静态栈为 28 KiB，UI 自然排版在 4 KiB 的 `UICore` 任务栈上执行。[解析器](Libs/src/khicas/input_parser.cc) · [构建脚本](System/CMakeLists.txt) · [任务栈](System/core/main.c) · [UI 任务](System/graphics/SystemUI.c) |
| 原生 `Calc` 与 2D 绘图器 | `CalcEngine` 负责异步求值，绘图支持双精度显式 RPN、ARM `-O2` 二级自适应 Marching Squares 通用方程光栅化（`3,136 B` 1-bit 位图、边中点极点过滤与 `CalcEval` 后台按行扫描）、`Auto↔1:1` 双向重采样及 Giac 1D/2D 回退；`CalcPretty`/`CalcApp` 对 `>=3` 行及高 2D 矩阵收紧行距并扩展历史卡片至 `77 px`；修复 Giac `delete_ref_vecteur()` 动态缓冲区永久泄漏、`>=4` 根号超限空指针崩溃与异步中断全链路安全退出（宿主机 LSan `0 B` 泄漏、`15×47` 异步中断、ASan 绘图与排版单测全部通过）。历史与变量分别交替写入各自的 `.txt` 和 `.bak`，读取时按代次和 CRC32 选择有效记录。[CalcPlotRpn.h](System/applications/user/calc/CalcPlotRpn.h) · [CalcEngine.cpp](System/applications/user/calc/CalcEngine.cpp) · [CalcApp.cpp](System/applications/user/calc/CalcApp.cpp) · [CAS 复核修复与验证](HANDOFF.md#24-calc-复核修复与验证) |
| 大整数与进制 | [四进制对照与低内存](tests/arm/radix.py)、[M/L 边界](tests/arm/calc.py)：检查 32 位补码、64 位歧义、两槽拒写及撤销、ENTER 手感。 |
| 显函数分析 | [双版按键与中断](tests/arm/analysis.py)、[数值测量](tests/plot/plot.cpp)、[像素与缓存](tests/ui/ui.cpp)：有限网格、域边界、尖点、极点、完整重绘和实测点回读。 |
| 2D 查看与复用 | [真实按键回放](tests/arm/formula.py)、[排版尺寸及无内存回退](tests/pretty/pretty.cpp)：上下标、异高矩阵、视口像素、首尾键、卡片回退和复制。 |
| Calc 与 SYMB 编辑 | [ARM 按键及脏区](tests/arm/editor.py)验证提交后的模拟 LCD、光标与历史。宿主逐像素比较完整重绘和局部更新，包含空格、合并按键与滚动。 |
| 3D 旋转与追踪 | [ARM 双版像素回放](tests/arm/orbit.py)：快捷角度、阴影、框线、孔洞、按键突发；宿主 `tests/ui/ui.cpp` 用两片独立三角形核对 16,384 组面片。 |
| 脚本阅读与查错 | [ARM 交互回归](tests/arm/python_flow.py)：F3 刷新、按名定位、异常行、快照重跑、滚动强制全帧比对；禁用自动运行及用户脚本磁盘写入。 |
| 隐式绘图 | [ARM 采样和按键](tests/arm/implicit.py)、[宿主回放](tests/plot/implicit_replay.cpp)：整图、范围、混合表达式与中止后恢复。 |
| 箱线与散点 | [ARM 真实按键](tests/arm/box.py)：中位数口径、异常输入、两列切换、散点帧逐一对照 opt16，读数不调用 CAS、不写槽。 |
| 列表统计 | [ARM 按键与计算](tests/arm/stats.py)：精确槽回读、退化列、错误位置、取消、Ans 与拟合；[宿主数值](tests/stats/stats.cpp) 独立对照。 |
| 显函数整图 | [双版逐帧](tests/arm/projection.py)：`F1 F1`、`+ −`、平移、`sqrt(x)` 负轴及 `1/x`。临界点仍走双精度；实机另查极点断线、按键等待和 LCD 残影。 |
| Trace 精确往返 | [按键](tests/arm/anchor.py)：`PLOT → 0 → 右 → 左 → + → − → NUM` 回 0；`6 → 5 → ENTER → F1 → + → F1` 不得显示窗外旧值；`1e15..1e15+20` 拒改且保留原窗。 |
| 图上有符号积分 | [回放](tests/arm/integral.py)：`x² → PLOT → 9 → F3 → ENTER` 与 `F4 → ENTER` 应为 ±1/3，F2 取当前 x。检查等限、极点、窄峰、DEG、ON 取消后重跑、F6 返回原坐标，隐式或 Giac 不冒充有效估计。 |
| Trace 实时斜率 | [回放](tests/arm/slope.py)：`PLOT → 5`、方向键、`1..4`、再按 `5`，核对坐标、标记和标题恢复。`x+10^15` 在 0 斜率 1，`abs(x)+10^15` 在 0 不误报为 0，隐式与 Giac 不残留前值；慢显函数另试 `MATH → 5`。 |
| 菜单与列表翻页 | [真实按键](tests/arm/menu.py)：`MATH → F4 → ↓ → F5` 后补 `x²` 得 385。核对前后翻、筛选、清空和首末，连按与逐个输入焦点一致，F5 菜单滚动不盖住 Close。 |
| 4bpp 字串和裁剪 | [成组与逐字](tests/ui/ui.cpp) 在非零底色上核对全缓冲及脏矩形，空裁剪和屏底竖线不越界；[实按键](tests/arm/text.py) 核对 Python 源码、3D 帮助、Calc 模式与公式。实机再查细字左右边缘、首末行、横移和缩进。 |
| 数学符号边缘 | [symbols](tests/arm/symbols.py)：`+oo`、`-oo`、`1/0`、`int(1/(1+x^2),x,-oo,oo)`，查行内与全屏双圈、原式上/下限、角号、希腊字母顶底与 `SHIFT + ←/→` 两端；视窗移出和字形自身缺笔须区分。 |
| 根式与列表 | [radicals](tests/arm/radicals.py)：手输 `rref([sqrt(3),sqrt(2),1],[1,2,3])`，切换完整 2×3 后再取第三列精确值。验证强消去保护、列表类型、模式、ON 取消与无写回。 |
| 配对跳转 | [jump_pair](tests/arm/jump_pair.py)：长式两端观察左右边缘指针，`SHIFT → F2` 往返后插入数字，并查空括号、错配、粘贴、引号、SYMB 与 CopyR。 |
| 大矩阵 | [精确消元对照](tests/arm/compact.py)：5×5、6×6 逆矩阵确认整张预览、滚动条、`~N sig`、保留 `ans`、长原卡错误标记和 191 B CopyR 边界。8×8 为计算结果形状上限，不承诺所有组合能塞入 255 B。 |
| 配对编辑 | [按键](tests/arm/pairs.py)：在 Calc 与 SYMB 试 `sin(`、嵌套 `([{}])`、空对退格和覆盖自动闭符；粘贴及调回的右括号不得被自动吞掉。核对反白错配、横滚、闪烁、视图跳转及长草稿未误算。 |
| opt38 待实测：输入排版 | [实键模拟](tests/arm/stable_card.py)：自然显示下算 `rref([sqrt(3),sqrt(2),1],[1,2,3])`，连按 F3 八次，检查根号首屏即有、位置不动、无残影。复测 DEC 首屏、长输入横滚、2D Both、切回线性、CopyR 和精确 Ans。 |
| 矩阵 F<>D | [按键与工作线程](tests/arm/matrix_fd.py)：EXACT 下求 `inv([[1,2],[3,4]])`，F3 应将 `3/2` 显示成 `1.5`，原 `ans[1,0]` 仍为 `3/2`。复查全屏、CopyR、M/L 槽、纯小数 DEC 不反推、超长不截断和关闭重开无临时表示。 |
| 临时 F<>D | [真实按键](tests/arm/fd.py) 核对 EX/DEC、复制所见、赋值无重跑、Ans 不变、旧卡/错误/取消不复用、退出重开不写配置。若要改后续模式，在 Modes 第二行设置，不能借转换键改。 |
| Python 内存草稿 | [真实入口与 VM](tests/arm/scratch.py)：`HOME → 2 → SYMB` 写 `print(2**2)` 得 4，出错按 F1 修正；复制原件后比较定位及换行不变。检查 1,024 B、制表符和非 ASCII 拒绝只影响编辑；输入、运行、退出、内存不足、按键连发、自动关机都不写盘。用原件复核，不留重要草稿。 |
| PLOT 直接求根 | [按键与 worker](tests/arm/inverse.py)：仅限有界显式程序，原式复验所有窗内候选，等距取左；未命中回 128 格。检查切点、密集根、正极小值、极点、零因子、开方域、取消和立即 NUM。无解提示只说没找到。 |
| 3D 截面 | [PLOT / SHIFT+F5](tests/arm/section.py)：取已提交行列，保持面缺口及相机；退格复位、方向键长按、截面转 Trace 后实机查触点。仅对已知完整白底的偶数起点 6×8 读数做整字节差分，剪裁边界或模式切换必须完整重绘。 |
| 历史保存 | [双槽与退役区](tests/arm/history_io.py)：仅在 `CalcEngine::stop()` 同步删除任务后借用，仍经 `SystemAcquireCasStack` 互斥，失败不释放他人所有权。坏行不覆写。实机连续切换 Python/Calc，复测满历史、低内存及存储异常。 |
| 历史可读性 | [长算式和末位](tests/arm/history_browse.py)：分别核对最大长度输入、答案和错误的末位，普通、自然两模式及首尾切换。实机核查按住方向键、返回编辑时的卡片和光标。 |
| 列表录入 | [补行和缺值](tests/arm/list_edit.py)：中间留空须在提示显示后再次确认，尾空自动略过。实机复核连按保存、插行、长按翻页与失败恢复。 |
| Trace 分支 | [曲线切换](tests/arm/selection.py)：上下可逆，覆盖隐式分支、换曲线、标签重叠和 Pan 过渡；待实测光标覆盖左下图例时是否残影。 |
| NUM 可读性 | [按键与屏幕](tests/arm/row.py)：大偏移、单行读数、四曲线极点和定位回退；实机核对 `x-Base` 跨段滚动与 `~` 标识。 |
| Trace / NUM | [ARM 按键](tests/arm/table.py)：单行与翻页、曲线切换、精确跳点、确认和取消；宿主机比较局部重绘和全刷。 |
| Python 数据 | [数据/快照与退出](tests/arm/python_data.py)：同版本文件名表可用 `vendor.sh` 复现；覆盖低内存、重复发布、输入中止、超时和堆回收。 |
| Python 输入输出 | [双编译器交互与回显](tests/arm/python_input.py)：强制整帧对照、64 字符上限、EOF、时钟回绕、超时、按键与退出；实机核验抢先通知、自动关机和首按。 |
| Python | [按键和 Worker](tests/arm/python_app.py)：覆盖 8 KiB 边界、GC、异常、限时、原生迭代取消及回收。仅使用 24 KiB 按需 GC 堆，不建立第二套静态工作栈。 |
| 英文与 RTC | [旧配置和旧文件](tests/arm/english.py)及[引导器寄存器模型](tests/arm/rtc.py)检查同步超时、时钟源与秒数；真机保时另验。 |
| 3D Plot 与求值中返回主菜单 | [3D ARM 回归](tests/arm/surface.py)检查桌面入口、像素、旋转零采样和失败回退；[Calc 按键](tests/arm/keypad.py)覆盖在途求值切回、完成与取消。3D 主状态按需 5,976 B，不启动 CalcEval。[对照及限制](HANDOFF.md#27-2026-12-12-性能复核与回归) |
| M/L 槽位、VIEWS 与恢复保护 | [原生键路](tests/arm/keypad.py)走桌面和 Calc 实际入口，含重开、取消、失败和求值。[18 槽回放](tests/arm/slots.py)核对提交字节与模拟重开，读取失败不当空盘，完整 CRC 内坏行不发布前半份。138 份宿主 4bpp 帧一致，提交像素比整屏绘制少 82.8%。满槽改单格提交的 ARM 模拟执行块数下降 61%–63%。四组 VROM 模拟读取总变化 GCC 10 为 +0.43%，GCC 14 为 −0.35%。[指标与边界](HANDOFF.md#27-2026-12-12-性能复核与回归)。未刷机。 |
| 显式重采样与混合曲线 Auto Y | 保留 256 列和原分位定义，8,192 组边界逐位对照、12 条 ARM 曲线样本与 93 项 CAS 输出通过。拟合按视窗结算，可用 `F4` 取消。部分工作负载模拟读页上升。[完整数据和复现方式](HANDOFF.md#27-2026-12-12-性能复核与回归) |
| PLOT / NUM 健壮性与分页复核 | 平移与步长越界不提交。求根按 Trace 距离剪枝，线段按轴跳过无效裁剪。确认每套工具链 53 项输出和 2,044 份 4bpp 帧前后一致；新分页回放在安装钩子后清除既有翻译缓存，不和此前统计直接比较。[回归与待实机验证项](HANDOFF.md#27-2026-12-12-性能复核与回归) |
| Calc 与 Files 交互复核 | 历史数字切换复用已保存的表示。四曲线分槽排队，`NUM` 标记 Giac 插值。Files 路径、预览和 FatFs 低内存场景返回错误提示。[宿主机与 ARM926 验证](HANDOFF.md#25-calc-交互绘图与文件浏览复核) |
| 输入响应、脏区刷屏与现代灰阶桌面 | OSLoader 按 10 ms 周期轮询按键，提供 FIFO 与 Fast SWI。System 采用 4bpp 帧缓冲与脏矩形提交。[键盘](OSLoader/drivers/input/keyboard_up.c) · [显示](OSLoader/drivers/display/display_up.c) · [UI](System/graphics/UICore.cpp) |
| 2026-12-12 复核 | 修复重复缺页时丢弃脏缓存、过时 ZRAM 副本、Giac 解析诊断引用失效及长结果截断。VARS 禁止按截断名删除。双槽按代次校验、完整读取后使用。新增 [宿主回归](tests/run.sh)、[ARM 求值测试](tests/arm/calc.py) 与 [VROM 回放](tests/arm/vrom.py)。[详细计数及已知限制](HANDOFF.md#27-2026-12-12-性能复核与回归) |
| 2026-12-12 当前复核 | [按键和真实帧缓冲测试](tests/ui/ui.cpp) 验证局部刷新与整屏像素一致、草稿保护、清除确认和过期请求。[ARM 跨会话测试](tests/arm/calc.py) 覆盖快照变量名生命周期、普通等号改值和退出重载。[VROM 模型](tests/arm/vrom.py) 的 35 项读页由 15,747 降至 12,576。详见 [HANDOFF §2.7](HANDOFF.md#27-2026-12-12-性能复核与回归)。 |
| 2026-12-12 四曲线对照版本 `d04be850` | `tlsf` 切 ARM `-O2` 并补全 `MAX_FLI`/`REAL_FLI`/`calloc_ex` 溢出保护；`vmMgr_ReleaseAllPage()` 重置 ZRAM 池并优化只读 VRAM 页驱逐；Giac 12 KB 槽升级为 `tab32`（384×32 B 向量池，+50% 容量），扩展 `small_rref` 支持 `c*sqrt(n)` 与分数行；`CalcPretty` 递归限 12 并抽离 `noinline` 矩阵/回退函数（`measure=48 B`、`draw=120 B`）；升级 4 曲线纯实线 16 级灰阶绘图（`0/68/119/153`）、按需 `implicit_bits` 指针与紧凑 RPN 常量池（`CalcState=27,696 B`、`PlotVarGuard` 防 `x`/`y` 遮蔽、显式+隐式交点）；激活 HP 39gII `SYMB`/`PLOT`/`NUM` 三位一体与 `SHIFT+4` 矩阵 / `SHIFT+7` 列表 / `SHIFT+Vars` 符号 / Setup / Modes / Help 全键位。宿主机 7 套件 + LSan、GCC 10.3.1/14.2.1 双构建（`OSLoader.sb = 98,640 B`、`__HEAP_START = 0x00077000`、`ExistOS.sys = 3,712,716 B`）与 ARM926 `calc.py`/`vrom.py` 全通过。 |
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
