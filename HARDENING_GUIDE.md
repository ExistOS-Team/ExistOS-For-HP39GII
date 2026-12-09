# ExistOS-For-HP39GII 深度重构与安全加固说明（`refactor/hardening`）

本文档记录 `refactor/hardening` 分支（基于上游 `main` @ `af62335` / `build-125`）对 HP 39gII（STMP3770 / ARM926EJ-S，512 KB 片上 SRAM，128 MB SLC NAND）核心固件与宿主机刷机工具链的系统性代码审计、架构重构、安全加固、工具链验证以及真机 RAM 冒烟测试 / Flash 刷写操作指南。

---

## 1. 范围与安全策略

### 1.1 修复与加固范围
本分支聚焦**默认启用的核心固件与宿主机工具链**：
- 宿主机工具：`tools/edb-unix`（`tools/edb`）、`tools/sys_signer`（`tools/sysigner`）、`tools/sbtools`（`sbloader`、`elftosb`、`sbtoelf`）
- 引导与微内核：`OSLoader/`（链接脚本、纯汇编启动/异常向量、HAL 驱动、NAND/GPMI/ECC/Dhara FTL、电源/时钟/LRADC、USB DCD/MSC/CDC、MMU/VIVT Cache/VM/ZRAM、FreeRTOS 移植、LLAPI 隔离、启动服务同步）
- 主系统与核心应用：`System/`（启动与中断纯汇编、FreeRTOS 8 字节栈对齐移植、VROMLoader、动态内存分配器锁与 `_sbrk_r` 边界、CrashLog、SystemConfig、FatFs 挂载与 POSIX 包装、图形 UI、KhiCAS 移植层与链接脚本内存布局）

> 未启用/已注释的可选模块（`System/emu48`、`System/gb`、`OSLoader/drivers/clockman.c`）保持原样关闭，不纳入本次重构范围。

### 1.2 USB 充电安全策略（默认编译关闭）
- **硬件安全联锁已补齐**：`OSLoader/drivers/stmp_power.c` 补齐了 5 V VBUS 存在检测、`HW_POWER_CHARGE.STOP_ILIMIT` 截止电流、`ENABLE_FAULT_DETECT` 故障检测，并在关机/重启/进入 EDB 刷写或拔出 VBUS 时强制关闭充电器。
- **默认编译期禁用**：根 `CMakeLists.txt` 提供开关 `EXISTOS_ENABLE_USB_CHARGING`（默认 `OFF`，编译宏 `CONFIG_ENABLE_USB_CHARGING=0`）：
  - `OSLoader` 的 `portEnableCharge()`、`LL_SWI_CHARGE_ENABLE`、`parseCDCCommand()` 均在 `CONFIG_ENABLE_USB_CHARGING == 0` 时拒绝开启并保持硬件充电模块掉电；
  - `System` 入口初始化及 `SystemConfig` 加载时强制关闭充电，UI 的 `Status` 页面隐藏/禁用充电复选框，防止装有不可充碱性电池时误操作引发漏液或过热风险。
  - 若确认仅使用 1.2 V NiMH 充电电池且需启用，请在配置 CMake 时显式传入 `-DEXISTOS_ENABLE_USB_CHARGING=ON`。

---

## 2. 分阶段重构与修复摘要

| 阶段 | 提交摘要 | 核心修复项 |
| :--- | :--- | :--- |
| **Phase 0** | 环境、行尾与链接脚本 | 全仓恢复 LF 行尾并新增 `.gitattributes`；根 `CMakeLists.txt` 启用 `ASM` 与 `EXISTOS_ENABLE_USB_CHARGING`；重写 `Script/ldr_ld.script`（声明 512 KB `MEMORY`、补齐 `*(.text.*)`/`*(.rodata.*)`/`*(.data.*)`、静态 SRAM 预算 `ASSERT`，孤儿段 202 → 13）与 `Script/sys_ld.script`（`LOADADDR(.data)`、8 字节对齐 `SYSTEM_STACK`、`*(.text.*)`/`*(.rodata.*)`，孤儿段 21,356 → 19）；移除 `-fdelete-null-pointer-checks`（改为 `-fno-delete-null-pointer-checks`）、关闭 `kernel` LTO、修复静态库 `--start-group` 链接顺序、移除重复 `getentropy.c` 与 `-lrdimon`。 |
| **Phase 1** | 宿主机刷机与签名工具 | **`edb-unix`**：修复 `do..while` 末尾多擦写 32 KB、`last_block = UINT32_MAX`、`MKNCB` 向上取整 `(fsize+2047)/2048`、刷写中途 `SIGFPE`、POSIX `-1` 转 `bool` 误判、`O_DIRECT` 回退、`ping()` 死等、`pipe/fork/execvp` 替换 `popen`、校验 `edb.flash()` 返回值后再 `reboot()`、异步信号安全 `SIGINT`（通过 10 项 ASan/UBSan 模拟刷写测试）。<br>**`sys_signer`**：修复文件缓冲无 NUL 终止、任意行长解析并跳过未定义符号 `U`/`w`、头魔数校验、全路径 I/O 错误检查，移除 `-static -lstdc++` 和无用 `libelf`。<br>**`sbtools`**：修复 C++17 `std::byte` 冲突、现代 `libcryptopp` 与 `g++` 链接探测、`sbloader` 退出码/参数解析/探测顺序/多设备防误刷/HID 多字节项解析、`elftosb` 与 `sb.c` 边界与错误处理。 |
| **Phase 2** | OSLoader HAL 与驱动 | **NAND/FTL**：修复三层错误屏蔽（`MASK_AND_REFERENCE_VALUE=0x00010000`、写/擦 DMA 错链地址、Dhara 负错误码）；所有 `*err` 改用 `dhara_set_error()`（消除写穿 `0x00000000` 复位向量）；`FTL_Sync`/`FTL_ClearAllSector` 串行化入队；DMA 完成等待由只写 `INCREMENT_SEMA` 改为 `PHORE`；移除 `probe[16]=0x23` 死锁；同步读 ECC 与 DMA 完成并检查 `STATUS_AUX`；32B 对齐 DMA 缓冲；坏块检测与 Dhara 边界检查（宿主机 Dhara 测试 4/4 通过）。<br>**电源/时钟/LRADC**：修正 `IRQ → LRADC → Power → CLKCtrl` 初始化顺序；修复 `portPowerIRQ` 原子清中断与极性翻转（允许无电池纯 USB 恢复启动）；修复 10 位 `DCFUNCV.VDDD`；原子 `HW_POWER_RESET=0x3E770001`（移除 `PWD_OFF=1`）并在关机/重启前安全 `FTL_Sync()`；时钟切换加临界区并等待 `PLL LOCK`/`BUSY`；回绕安全延时与 LRADC 互斥。<br>**中断/RTC/Timer/UART/音频/stub**：修复 `portEnableIRQ` 越界与按优先级 `portAckIRQ`；移除 ISR 中 `printf`；修正 32,768 Hz TIMROT 重载；修复 `regsapbx.h` 8 通道位掩码与音频双缓冲竞态；修复 `stub.c` `log_buf[512]` 越界、`_sbrk` 溢出及 `__malloc_lock`。<br>**显示/键盘/USB**：消除 `DisplayFlushArea` 栈 UAF；LCDIF 正确等待 `PHORE && AHB && APB` 并修复右边界截断；键盘未选行切高阻并使用 `_SET/_CLR`（消除按键串扰与 3.3V-GND 短路）；修复 MSC `buffer[-1]` 下溢、`binBuf` 1536B 越界、`SYNCHRONIZE_CACHE` 刷盘；移除 `OTGSC_VBUS_DISCHARGE`、补齐 `SETUP_TRIPWIRE` 与 `QHD_MAX=8`。 |
| **Phase 3** | OSLoader 汇编、VM/MMU、RTOS 与 LLAPI | 新增纯 ARM 汇编 `OSLoader/boot/core/boot_asm.S`（`0x0` 异常向量、D/I-Cache 与 TLB 清理、8B 对齐各模式栈、BSS 清零、含强制 `nop` 的 `arm_restore_context`），彻底消除 OSLoader 中所有 `naked` C 函数；重构 `mmu.c`/`vmMgr.c`/`mapList.c`（修正 CP15 `mrc` 输出约束与 `"memory"` clobber、完整 ARM926EJ-S VIVT D/I-Cache 一致性、首次缺页清零、ZRAM 压缩长度表与 `lzo1x_decompress_safe` + TLSF 互斥锁、`vmMgr_checkUserRangeValid` 拒绝 `< MEMORY_SIZE`）；FreeRTOS `portBYTE_ALIGNMENT=8`、`configCHECK_FOR_STACK_OVERFLOW=2`；支持 ARM+Thumb SWI 解码；补齐全部 LLAPI 用户指针校验与 `EventGroup` 启动服务同步屏障。 |
| **Phase 4** | System 核心、RTOS、分配器与文件系统 | 新增纯 ARM 汇编 `System/core/sys_startup.S`（精确 16B 头 + `_sys_entry` + `IRQ_ISR` + `SWI_ISR`），消除 `naked` C 函数；修复 `SysIRQ.c`/`port.c`/`portISR.c` 中 `ulCriticalNesting` 在 SWI/IRQ 间丢失、18 字上下文帧一致、Thumb SWI 解码、`vAppExitTrampoline` 任务态退出、移除 ISR `printf`；`KhiCAS_STACK_SIZE` 调为 `8*1024`（32 KB）；移除 `-Wl,--wrap=malloc/free`；实现递归 `__malloc_lock`/`__malloc_unlock` 与受 OSLoader 3 MB `VM_RAM` 上限保护的 `_sbrk_r`；修复 `CrashLog.c` 与 `SystemConfig.c` OOM 递归与静态缓冲、`enable_mem_swap` JSON 解析 `\n` 分隔符及原子保存；统一 `SystemFSInit()` 静态 `FATFS` 挂载时序；补齐 `warpper.c` FatFs POSIX FD 表。 |
| **Phase 5** | UI、KhiCAS 移植层与 `vmRAM` 重叠修复 | **重大内存重叠修复**：反汇编预编译 `Libs/libkcasgui.libcpp` / `Libs/libcas.libcpp` 发现 `kcas_main()` 将 `screen_1bpp`/`tab16`/`tab24`/`tab48` 固定映射于 `0x02000000..0x02007FFF`（共 32 KB），此前 `Script/sys_ld.script` `vmRAM ORIGIN = 0x02004000` 导致 KhiCAS 运行时直接踩坏 `ExistOS.sys` `.data`/`.bss`；现已将 `vmRAM ORIGIN` 上移至 **`0x02008000`** 彻底隔离。<br>**UI**：修复 `UI_Language.h` ODR、`UI_Task` 优先级与协作式挂起/恢复、`UI_Display` 8 象限直线/行裁剪/GBK 边界与 `emergencyBuffer()` 防误释放、`UICore.cpp` 纯 ASCII/UTF-8 编码与文件浏览器内存泄漏/越界、`CONFIG_ENABLE_USB_CHARGING=0` 隐藏充电开关。<br>**KhiCAS 移植层**：`kcasporing_gl.c` 不再 `vPortFree(screen_1bpp)` 且 1bpp 模式下跳过 32.5 KB `virtual_screen` 分配、修复 `orp_Ascii_6x12` 越界与区域裁剪、新增确定性 `vGL_DeInitialize()`、`vGL_getkey()` 休眠降功耗；`khicas_stub.cpp` 修复 `memory_load` 条件反转与泄漏、`Bfile_StrToName_ncpy` 越界、`file_exists` VLA 栈溢出与 `f_close` 泄漏、`Bfile_ReadFile_OS` 未初始化 `fr`、`Bfile_Find*` 目录句柄泄漏、分离 `IsKeyDown`/`GetKey` 修饰键消耗、修复 `SHIFT+ON` 退出后无法二次启动 KhiCAS（新增 `NotifyKhiCASExit()` + `kcas_timer_deinit()` + `vGL_DeInitialize()`）、`Sleep()` 改用 `vTaskDelay`、补齐 `Bdisp_DrawLineVRAM` 直线绘制与定时器并发保护；清理遗留 `.bak` 文件。 |

---

## 3. 内存布局与关键 ABI

### 3.1 OSLoader SRAM 布局（512 KB：`0x00000000 .. 0x00080000`）
| 地址范围 | 用途 | 备注 |
| :--- | :--- | :--- |
| `0x00000000 .. 0x00000043` | `.init.text` ARM 异常向量表与跳转池 | 位于 `OSLoader/boot/core/boot_asm.S` |
| `0x00000044 .. __HEAP_START` | `.text` + `.rodata` + `.data` + `.bss` | GCC 10.3：`__HEAP_START = 0x000772C0`；GCC 14.2：`0x00077400` |
| `__HEAP_START .. 0x0007DDFF` | OSLoader 运行时堆（`_sbrk`） | 约 26.5 ~ 27.4 KB 裕量（`HEAP_END = 0x0007DE00`） |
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

# 3. edb-unix (Exist Debug Bridge)
cmake -S tools/edb-unix -B tools/edb-unix/build
cmake --build tools/edb-unix/build
cp tools/edb-unix/build/edb tools/edb
```

### 4.2 固件编译（推荐 GCC 10.3.1 基线）
```bash
export PATH="/path/to/gcc-arm-none-eabi-10.3-2021.10/bin:$PATH"

# 默认配置：禁用 USB 充电（安全默认，保护碱性电池）
cmake -B build -DCMAKE_TOOLCHAIN_FILE=toolchain.cmake -DEXISTOS_ENABLE_USB_CHARGING=OFF
cmake --build build -j4
```
> 若仅使用 NiMH 充电电池并明确需要 USB 充电功能，可将 `-DEXISTOS_ENABLE_USB_CHARGING=OFF` 改为 `ON`。

### 4.3 工具链实测对照（GCC 10.3.1 vs GCC 14.2.1）
由于 Phase 0/3/4 根除了 `-fdelete-null-pointer-checks`、链接脚本漏段、`mmu.c` 内联汇编约束错误与 `naked` C 函数四类历史问题，本分支已在 **GCC 10.3.1** 与 **Arm GNU Toolchain 14.2.Rel1 (`14.2.1`)**（及 Ubuntu apt `gcc-arm-none-eabi 14.2.1` + `binutils 2.45`）下全部编译、链接、签名并校验通过：

| 工具链 | `rom.elf` (text / data / bss) | `OSLoader` `__HEAP_START` | `sys.elf` (text / data / bss) | `OSLoader.sb` `sbtoelf` 校验 | `ExistOS.sys` 签名头 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **GCC 10.3.1（推荐刷机）** | `105661 / 2128 / 380336` | `0x000772C0` (~27.4 KB 堆余量) | `5161699 / 4868 / 33664` | Header SHA-1 / CBC-MAC / CRC / File SHA-1 **Ok** | `ef5ae0ef fecdafde 00000000 e9be663b` |
| **GCC 14.2.1 (14.2.Rel1)** | `104401 / 2120 / 381920` | `0x00077400` (~26.5 KB 堆余量) | `5265703 / 6356 / 33336` | Header SHA-1 / CBC-MAC / CRC / File SHA-1 **Ok** | `ef5ae0ef fecdafde 00000000 94486ece` |

> **建议**：由于仓库预编译静态库 `Libs/libcas.libcpp`、`Libs/libkcasgui.libcpp`、`Libs/libgmp.libcpp`、`Libs/libtommath.libcpp` 最初使用 GCC 10.3 `libstdc++` 编译，**真机刷写 `ExistOS.sys` 仍推荐使用 GCC 10.3.1 构建产物（`build/`）**，以保持 C++ 标准库 ABI 完全一致；`OSLoader.sb` 为纯 C + ARM 汇编，两版编译器均 100% 兼容。

---

## 5. 真机安全验证与刷写流程（HP 39gII）

> **安全原则**：首次写入 NAND Flash 前，**必须先通过 `sbloader` 将 `OSLoader.sb` 仅加载到片上 SRAM 冒烟测试**，确认显示、按键与 USB 通信正常后再执行 Flash 刷写。

### 5.1 准备 udev 权限（Linux）
确认已配置针对 `066f:3770`（STMP3770 HID 恢复模式）与 `03f0:d507`（HP 39gII / ExistOS 常规模式）的 udev 规则（含 `MODE="0666"`、`ID_MM_DEVICE_IGNORE="1"`、`MTP_NO_PROBE="1"`、`power/control="on"`）。

### 5.2 步骤 1：进入 STMP3770 HID 恢复模式（`066f:3770`）
1. 拔出 USB 线，**取出计算器全部电池**使主板彻底断电；
2. **持续按住 `ON/C` 键不放**，插入 USB 数据线到电脑，等待约 1~2 秒后松开 `ON/C`；
3. 运行 `lsusb` 确认出现 `ID 066f:3770 SigmaTel, Inc.`（注：若显示 `03f0:d507` 则仍处于原生固件或已装系统，需重新断电按住 `ON/C` 进入恢复模式）。

### 5.3 步骤 2：RAM 冒烟测试（不修改 NAND Flash）
```bash
./tools/sbtools/sbloader build/OSLoader/OSLoader.sb -d
```
预期现象（此过程完全在 SRAM 运行，拔掉 USB 即恢复原状）：
- 计算器屏幕点亮并显示 ExistOS OSLoader 启动日志（若未刷过 `ExistOS.sys`，会提示找不到系统并停留在引导等待界面）；
- `lsusb` 重新枚举为 `03f0:d507`（或 ExistOS 复合设备），主机出现 `/dev/ttyACM*`；
- 按键 `ON + [+]` / `ON + [-]` 可调节屏幕对比度；
- 运行 `./tools/edb -r` 或查看串口日志确认 USB CDC/EDB 通信正常。

### 5.4 步骤 3：刷入 NAND Flash（确认步骤 2 正常后执行）
保持计算器处于 OSLoader 运行状态（不要断开 USB）：
```bash
# 1. 刷入 OSLoader.sb 到引导分区（页地址 1408，标记 boot）并自动重启
./tools/edb -r -s -f build/OSLoader/OSLoader.sb 1408 b

# 等待计算器重启并重新枚举 USB 后：
# 2. 刷入 ExistOS.sys 主系统（页地址 1984）并自动重启
./tools/edb -r -s -f build/System/ExistOS.sys 1984
```
> **提示**：也可直接在 `build/` 目录执行 `cmake --build build --target edb_flash_loader` 与 `cmake --build build --target edb_flash_sys`。

### 5.5 步骤 4：首次开机与核心功能验收清单
1. **首次格式化**：首次进入主系统时，界面提示格式化数据区为 FAT16，按 `ENTER` 确认并等待完成（约半分钟）；
2. **USB 充电保护确认**：切换到 `Status` 页，确认默认配置下 USB 充电选项已隐藏/禁用；
3. **KhiCAS 启动与多次重入测试**：
   - 在 `Application` 页选择 `KhiCAS` 按 `ENTER` 启动；
   - 执行简单符号计算（如 `diff(sin(x),x)`、`int(x^2,x)`）验证无内存踩踏；
   - 按 `SHIFT` + `ON/C` 保存会话并退出回主界面，再重新启动一次 `KhiCAS`，验证任务清理与二次重入正常；
4. **USB MSC 模式测试**：按住 `F2` 开机进入 USB MSC 模式，挂载后拷贝测试文件并务必执行**安全弹出（`umount` / eject）**以触发 `SYNCHRONIZE_CACHE` 同步 FTL；
5. **刷回原生系统**：在任何界面按 `ON + F5` 进入恢复菜单选择全盘格式化，完成后重启即可在 Windows 环境下用官方工具刷回原厂 HP 39gII 固件。
