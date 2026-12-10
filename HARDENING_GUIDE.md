# ExistOS-For-HP39GII 深度重构与安全加固说明（`refactor/hardening`）

本文档记录 `refactor/hardening` 分支（基于上游 `main` @ `af62335` / `build-125`，由 **Gemini + GPT** 协同完成代码审计、重构与复核）对 HP 39gII（STMP3770 / ARM926EJ-S，512 KB 片上 SRAM，128 MB SLC NAND）核心固件与宿主机刷机工具链的系统性代码审计、架构重构、安全加固、工具链验证以及真机 RAM 冒烟测试 / Flash 刷写操作指南。

本轮修复覆盖对刷写、文件持久化、键盘扫描与栈安全及构建流程的全部复核发现。**`18337e8` 版 `OSLoader.sb` 与 `ExistOS.sys` 已完成真机 RAM 冒烟测试、`F3` 维护授权验证（`RO=1 → RO=0`）、逐页回读 NAND 全量刷写及冷启动验收**；首次数据区格式化、KhiCAS 与 `F2` MSC 模式可在真机界面按第 5.5 节继续验收。[修复与验收记录](#6-复核修复与验收)

---

## 1. 范围与安全策略

### 1.1 修复与加固范围
本分支聚焦**默认启用的核心固件与宿主机工具链**：
- 宿主机工具：`tools/edb-unix`（`tools/edb`）、`tools/sys_signer`（`tools/sysigner`）、`tools/sbtools`（`sbloader`、`elftosb`、`sbtoelf`）
- 引导与微内核：`OSLoader/`（链接脚本、纯汇编启动/异常向量、HAL 驱动、NAND/GPMI/ECC/Dhara FTL、电源/时钟/LRADC、USB DCD/MSC/CDC、MMU/VIVT Cache/VM/ZRAM、FreeRTOS 移植、LLAPI 隔离、启动服务同步）
- 主系统与核心应用：`System/`（启动与中断纯汇编、FreeRTOS 8 字节栈对齐移植、VROMLoader、动态内存分配器锁与 `_sbrk_r` 边界、CrashLog、SystemConfig、FatFs 挂载与 POSIX 包装、图形 UI、KhiCAS 移植层与链接脚本内存布局）

> 未启用/已注释的可选模块（`System/emu48`、`System/gb`、`OSLoader/drivers/clockman.c`）保持原样关闭，不纳入本次重构范围。

### 1.2 USB 充电安全策略（默认编译关闭）
- `OSLoader/drivers/stmp_power.c` 配置了 5 V VBUS 检测、`HW_POWER_CHARGE.STOP_ILIMIT` 截止电流和 `ENABLE_FAULT_DETECT` 故障检测，并在关机、重启、进入 EDB 刷写或拔出 VBUS 时关闭充电器。充电行为仍需真机测量。
- **默认编译期禁用**：根 `CMakeLists.txt` 提供开关 `EXISTOS_ENABLE_USB_CHARGING`（默认 `OFF`，编译宏 `CONFIG_ENABLE_USB_CHARGING=0`）：
  - `OSLoader` 的 `portChargeEnable()`、`LL_SWI_CHARGE_ENABLE`、`vBatteryMon()` 均在 `CONFIG_ENABLE_USB_CHARGING == 0` 时拒绝开启并保持硬件充电模块掉电；
  - `System` 入口初始化及 `SystemConfig` 加载时强制关闭充电，UI 的 `Status` 页面隐藏/禁用充电复选框，防止装有不可充碱性电池时误操作引发漏液或过热风险。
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
| `0x00000044 .. __HEAP_START` | `.text` + `.rodata` + `.data` + `.bss` | GCC 10.3：`__HEAP_START = 0x000732C0`；GCC 14.2：`0x00073400` |
| `__HEAP_START .. 0x0007DDFF` | OSLoader 运行时堆（`_sbrk`） | 约 42.5–42.8 KiB 总堆（`HEAP_END = 0x0007DE00`）；真机冷启动 `getstatus` 实测 `Free PhyMem: 18204 Bytes`（RAM 引导等待态 `15560 Bytes`） |
| `0x0007DE00 .. 0x0007FFFF` | 各特权模式异常栈（8 字节对齐） | `SYS`/`SVC`/`IRQ`/`FIQ`/`UND`/`ABT` 独立栈，`ABT` 栈顶 `0x00080000` |

### 3.2 ExistOS.sys 虚拟 RAM 布局（`VM_RAM_BASE = 0x02000000`）
| 虚拟地址范围 | 大小 | 用途 |
| :--- | :--- | :--- |
| `0x02000000 .. 0x02000FFF` | 4 KB | KhiCAS `screen_1bpp` 帧缓冲（`kcasporing_gl.c`，禁止 `vPortFree`） |
| `0x02001000 .. 0x02001FFF` | 4 KB | KhiCAS `giac::tab16`（预编译 `libkcasgui.libcpp` 固定地址） |
| `0x02002000 .. 0x02004FFF` | 12 KB | KhiCAS `giac::tab24`（预编译 `libkcasgui.libcpp` 固定地址） |
| `0x02005000 .. 0x02007FFF` | 12 KB | KhiCAS `giac::tab48`（预编译 `libkcasgui.libcpp` 固定地址） |
| `0x02008000 .. __data_end` | ~4.8 KB | `ExistOS.sys` `.data` 段（`Script/sys_ld.script` `vmRAM ORIGIN`） |
| `_sbss .. _ebss` | ~33 KB | `ExistOS.sys` `.bss` 段 |
| `_ebss .. SYSTEM_STACK` | 6 KB (`0x1800`) | `ExistOS.sys` 启动/IRQ/SVC 系统栈（8 字节对齐） |
| `__HEAP_START ..` | 片上余量 + 可选 Swap | FreeRTOS / Newlib 堆，受 `OnChipMemorySize` 与 OSLoader 3 MB `VM_RAM` 上限保护 |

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
复核使用 **GCC 10.3.1** 和 **Arm GNU Toolchain 14.2.Rel1（14.2.1）**，每版分别以 `EXISTOS_ENABLE_USB_CHARGING=OFF` 和 `ON` 全量构建。四组 `OSLoader.sb` 均通过 `sbtoelf -n -z -d` 的容器校验，四组 `ExistOS.sys` 的头部魔数、符号表哈希与 `giac_yyparse` 栈深（`YYINITDEPTH=200`）均通过检查。四组 ELF 的 `_sys_entry` 都位于 `0x00100010`，`__data_start` 都位于 `0x02008000`。下表为当前最新里程碑在充电关闭时的产物。

| 工具链 | `rom.elf` (text / data / bss) | `OSLoader` `__HEAP_START` | `sys.elf` (text / data / bss) | `System` `__HEAP_START` | `OSLoader.sb` `sbtoelf` 校验 | `ExistOS.sys` 产物大小 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **GCC 10.3.1（推荐刷机）** | `102535 / 1984 / 371320` | `0x000742C0`（满足 `-44K` 断言） | `5207175 / 4972 / 124368` | `0x02027790`（`154.1 KB` 纯动态堆） | Header SHA-1 / CBC-MAC / CRC / File SHA-1 **Ok** | `5,212,152 B`（头魔数 `ef5ae0ef fecdafde 00000000 19bb05aa`） |
| **GCC 14.2.1 (14.2.Rel1)** | `101192 / 1968 / 373000` | `0x00074400` | `5310727 / 6444 / 121064` | `0x02027070`（`155.9 KB` 纯动态堆） | Header SHA-1 / CBC-MAC / CRC / File SHA-1 **Ok** | `5,317,324 B` |

新增的 `CalcEngine.cpp` 与 `CalcApp.cpp` 在 GCC 10.3.1 和 14.2.1 下 `-Wall -Wextra -Werror` 均零警告。GCC 14.2 仍报告第三方 KhiCAS 头文件和 ELF 的 RWX LOAD 段警告。真机刷写优先使用 GCC 10.3.1，以匹配预编译 `Libs/*.libcpp` 的构建工具链。请配套使用同一版本的 OSLoader 和 System，以正确传递刷盘、TRIM 与快速按键 SWI。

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
也可从仓库根目录执行 `cmake --build build --target edb_flash_loader` 与 `cmake --build build --target edb_flash_sys`。如 EDB 报告编程或引导元数据确认超时，先查看设备日志并检查 NAND。OSLoader 在回读失败时返回错误，现有 EDB 在未收到成功确认时会中止刷写并跳过自动重启。

### 5.5 步骤 4：首次开机与核心功能验收清单
1. **首次格式化**。仅在确认数据区为空或已备份、确实需要初始化时，按提示使用 `F2` 格式化。出现挂载 I/O 错误时，可按 `Enter` 重试或按 `F6` 继续启动。
2. **USB 充电保护确认**：切换到 `Status` 页，确认默认配置下 USB 充电选项已隐藏/禁用；
3. **KhiCAS 启动与多次重入测试**：
   - 在 `Application` 页选择 `KhiCAS` 按 `ENTER` 启动；
   - 执行简单符号计算（如 `diff(sin(x),x)`、`int(x^2,x)`）验证无内存踩踏；
   - 按 `SHIFT` + `ON/C` 保存会话并退出回主界面，再重新启动一次 `KhiCAS`，验证任务清理与二次重入正常；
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
| 真机刷写与冷启动 | **真机持续实测通过**：`OSLoader.sb`（104,752 B，页 1408 + 备份/主副本 NCB/LDLB/DBBT，1,489 KB/s）与含原生 `Calc` 的 `ExistOS.sys`（5,211,992 B / 5,212,152 B，页 1984..4528，1,424 KB/s）均通过逐页回读校验无报错；实机持续运行 16 分钟 CDC 遥测：`Allocate MEM: 19 KB`（桌面）/ `33 KB`（运行 `Calc`，长期稳态不增长）、`SRAM Heap Pre-allocated: 38 KB`、`ZRAM: 27/104 KB`、`UICore` 栈余量 `747/1024 words`、`CalcEval` 栈余量 `10,150/10,240 words`、`Flash ECC FATAL: 0`、`PWD_BATTCHRG: 1`、`RO=1`。 |
| Giac 解析栈瘦身、防碎片与长期内存稳定性 | 通过 `OBJECT` 库 `giac_parser_hp39` 在 `System/CMakeLists.txt` 中优先链接 `HP39` 模式 `input_parser.cc`（`YYINITDEPTH=200` / `YYMAXDEPTH=201`，反汇编实证 `movs r3, #200`），将 `giac::giac_yyparse()` 单栈帧从 **40.5 KB 降至 ~2.4 KB**。据此将共享静态 CAS 栈 `g_cas_stack` 从 96 KB 下调至 **40 KB**（`KhiCAS_STACK_SIZE = 10 * 1024`，由原生 `Calc` 与经典 `KhiCAS` 经 `SystemAcquireCasStack` / `SystemReleaseCasStack` 互斥复用），同时独立出永久静态 31.75 KB `g_ui_framebuffer`，净回收 **+24.1 KB** 连续动态堆（总动态堆 `154.1 KB`）且彻底消除显存/栈重叠。`KhiCAS` 辅助任务（`vGLRefTsk` / `vGLConsoleTsk` / `khicas ChkTask`）均已静态化；`Bfile_CloseAll()` 回收预编译 `read_file()` 遗留的 2.1 KB `FIL` 句柄；`chkEsc()` 同步写入 `giac::ctrl_c` / `interrupted` / `kbd_interrupted`；`CalcApp` 使用非致命 `malloc`/`new (std::nothrow)` 防止极端碎片触发死锁 OOM，且 500 ms 光标闪烁仅局部重绘 16 行编辑框（消除空闲 VRAM 缺页与多余 LCD DMA 耗电）。[input_parser.cc](Libs/src/khicas/input_parser.cc) · [main.c](System/core/main.c) · [khicas_stub.cpp](System/applications/user/khicas/khicas_stub.cpp) · [test.cpp](System/utils/test.cpp) |
| 原生现代灰阶 `Calc` 计算器与 2D 绘图器 | 基于 Giac C++ CAS 引擎与 ExistOS 256 级灰阶 `UI_Display` 原生构建，零常驻静态 BSS（仅 `CalcEngine` 信号量 161 B）：`CalcEngine` 在 40 KB 共享静态栈上运行异步求值工作线程（支持 `ON/C` 实时中断、自动 `ans`、上下文重启），2D 绘图先由 Giac 符号化简再编译为纯 C 双精度 RPN 实现 `<2ms` 256 点重绘（特殊函数自动回退 Giac 采样并具抗渐近线自适应 Y 轴）；`CalcApp` 提供顶栏状态胶囊、可横滚历史卡片、CAS/Func/Menu 浮窗、`S<>D` 即时转换、`/calc_history.txt` 持久化及 Trace/Pan/Zoom/Auto 2D 绘图器。主屏 Hero 卡默认聚焦 `Calc`（一键 `ENTER`），右侧 2×2 磁贴保留 `KhiCAS` / `Files` / `Term` / `Set`，设置项支持 `Off` / `Calc` / `KhiCAS` 三档开机自启。[CalcEngine.cpp](System/applications/user/calc/CalcEngine.cpp) · [CalcApp.cpp](System/applications/user/calc/CalcApp.cpp) · [SystemConfig.c](System/core/SystemConfig.c) · [UICore.cpp](System/graphics/UICore.cpp) |
| 输入响应、脏区刷屏与现代灰阶桌面 | OSLoader 键盘扫描提速至 10 ms（100 Hz）并提取全矩阵变化至 32 槽环形 FIFO，新增 Fast SWI `LL_FAST_SWI_POP_KEY` / `LL_FAST_SWI_IS_KEY_DOWN`；显示队列内联参数消除每帧动态分配并将 `Display Svc` 优先级提至 `LLAPI Svc` 之上。KhiCAS 移植层实现行级脏区 + 16 行查表条带批量刷屏（光标移动从 127 次 SWI 降至 1 次、空闲零刷屏）、FIFO 防吞键 + 260 ms / 45 ms 长按连发、计算期自动点亮硬件 `BUSY` 指示灯。ExistOS 主界面采用帧级单次 DMA 批量提交与统一 `F1`–`F6` 导航（应用 / 文件+4 KB 文本预览器 / 可执行命令交互终端 / RAM-ZRAM-磁盘仪表盘 / 统一滚动设置含内联时钟编辑 / 关于与快捷键速查）。[keyboard_up.c](OSLoader/drivers/input/keyboard_up.c) · [display_up.c](OSLoader/drivers/display/display_up.c) · [kcasporing_gl.c](System/applications/user/khicas/kcasporing_gl.c) · [UICore.cpp](System/graphics/UICore.cpp) |
| 构建 | GCC 10.3.1 与 14.2.1 双工具链构建、`sbtoelf` 镜像校验、宿主机 39 项 2D 公式 / 7 项富文本检测 / 5 项 UTF-8 规范化单测及 `giac_yyparse` 反汇编（`YYINITDEPTH=200`）均已通过。Phase 1–4 全量优化后：`OSLoader` 移除旧版 `logo.h` 改为极简居中排版与边框进度条，`OSLoader.sb = 91,184 B`（`__HEAP_START=0x00076000`，零软浮点，`TOTAL_MEM_PAGE=324` / `396 KB` 片上逻辑 RAM，Seg-0 Coarse L2 局部 I/D-Cache）；`System` 彻底移除老式 `KhiCAS` UI、`tjpgd` 与旧 `ExistOSlogo.h` 栅格图，切换 `--specs=nano.specs` + `-mthumb` + `--gc-sections` + 4bpp 帧缓冲与 2D 脏矩形，新增 `python_compat(0)` + `autosimplify("regroup")` 自动代数合并（含 `at_sto` 右值，豁免 `factor`/`expand`/`diff` 等）、`at_int`/`at_integrate`/`at_sum`/`at_limit` 精确后化简、UTF-8 数学符号规范化、`CalcPretty`/`RpnCompiler` 双支持 `^` 与 `**`、全场景 2D 自然数学排版与默认行内 2D 历史卡片、125 条可搜索 CAS 目录、`VARS` 持久化、`f1/f2` 绘图/分析/`NUM` 表格、12×12 中英同轴对齐汉字、全局顶栏/底栏/瓷砖/列表/弹窗 UI 精校与纯矢量图标，`__HEAP_START=0x020174B0`（片上连续动态堆 **`302.8 KB`**，`ExistOS.sys = 3,709,940 B` / `~3.54 MiB`）。详见交接文档 [HANDOFF.md](HANDOFF.md)。[System](System/CMakeLists.txt) · [OSLoader](OSLoader/CMakeLists.txt) |
