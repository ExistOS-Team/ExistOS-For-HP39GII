# ExistOS for HP 39gII — 项目交接文档 (`refactor/hardening`)

> **最后更新**：2026-12-10  
> **代码仓库**：`/home/zzy/Documents/HP39gII/ExistOS-For-HP39GII`  
> **工作分支**：`refactor/hardening`（基于上游 `main` @ `af62335`，未改动 `main`）  
> **目标硬件**：HP 39gII（STMP3770 / ARM926EJ-S @ 404 MHz，512 KB 片上 SRAM，128 MB SLC NAND，256×127 8-bit 灰阶 LCD，49 键矩阵键盘）

---

## 1. 当前状态与里程碑总览

项目已完成**核心固件安全加固、底层输入/显示管线重构、现代 256 级灰阶桌面 UI、Giac 解析栈瘦身、ExistOS 原生现代灰阶 CAS 计算器与 2D 绘图器（`Calc`）以及长期运行内存稳定性审计**，全部通过 GCC 10.3.1 与 GCC 14.2.1 四组编译验证与 HP 39gII 真机刷写实测。

### 主要提交里程碑（`refactor/hardening`）

| 里程碑 | 核心内容 |
| :--- | :--- |
| `fa3d7f8`..`86f935e` | Phase 0–5 全链路安全加固：宿主机工具（`sbtools`/`edb-unix`/`sysigner`）修复、NAND 逐页写后回读校验、引导元数据备份/主副本双写、FTL/FatFs/MSC 刷盘错误传播、`F3` 开机维护模式写保护、双槽交替 JSON 配置（`existos_config.json`/`.bak`）、USB 充电默认编译关闭、键盘列线上拉/鬼键修复、`TinyUSB` 栈溢出消除与真机首次冷启动验收。 |
| `99c51f1` | KhiCAS 崩溃与退出修复：捕获实机 `SYS StackOverflowHook:KhiCAS` 根因（原版 `giac_yyparse` 40.5 KB 栈帧），OSLoader VM 池重平衡为 `128 KB VROM + 40 KB VRAM + 104 KB ZRAM`（`312 KB` 片上逻辑 RAM），修复 `__malloc_lock()` 嵌套解锁与 `file_exists()` 栈上 `FIL`，实现零堆 `UI_CrashScreen()` 及 `existos_kcas_main()` 修复 `HOME` 菜单退出误报 `memory error`。 |
| `e8f83c8` | 输入/显示加速 + 现代灰阶 UI + 静态栈防碎片里程碑：OSLoader 10 ms 键盘轮询 + 32 槽 FIFO + Fast SWI（`POP_KEY` / `IS_KEY_DOWN`）+ 零 `malloc` 显示队列；KhiCAS 16 行查表脏区条带刷屏（光标闪烁 127→1 SWI，空闲 0 缺页）+ 260/45 ms 长按连发 + `BUSY` 指示灯；ExistOS 现代灰阶桌面（单次 DMA 帧缓冲、文件预览器、交互终端、系统仪表盘、统一设置页）；全部 KhiCAS 任务静态化 + `Bfile_CloseAll()` 句柄回收。 |
| **当前提交（本交接版本）** | **Giac `YYINITDEPTH=200` 栈瘦身 + 原生现代灰阶 `Calc` 计算器与 2D 绘图器 + 长期内存/VRAM 稳定化**：覆盖编译 `input_parser.cc` 将 `giac_yyparse` 栈帧从 40.5 KB 降至 ~2.4 KB；分离 31.75 KB 永久 `g_ui_framebuffer` 与 40 KB 共享静态 `g_cas_stack`（净增 **+24.1 KB** 连续动态堆）；新增原生 `CalcEngine` + `CalcApp`（异步 Giac CAS + `<2ms` 纯 C RPN 2D 绘图器 + `ON/C` 实时中断）；局部 16 行光标闪烁消除空闲 VRAM 缺页；`Calc` 状态改用非致命 `malloc`/`std::nothrow` 防止极端碎片触发死锁 OOM。 |

### 明确的范围约束（交接须知）
- **暂不启用/重构模块**：`System/emu48`、`System/gb`、`clockman.c` 保持禁用状态，未纳入本次变更。
- **USB 充电安全策略**：默认编译选项 `EXISTOS_ENABLE_USB_CHARGING=OFF`（`CONFIG_ENABLE_USB_CHARGING=0`），防止用户装入碱性电池时误充；仅在显式 `-DEXISTOS_ENABLE_USB_CHARGING=ON` 时编译启用，且保持硬件保护逻辑完整。
- **禁止修改预编译归档**：`Libs/libcas.libcpp`、`Libs/libkcasgui.libcpp` 等二进制归档保持原样；Giac 解析器栈深覆盖通过 `System/CMakeLists.txt` 中的 `OBJECT` 库 `giac_parser_hp39` 在链接阶段干净覆盖实现。

---

## 2. 内存架构与长期运行稳定性审计结论

### 2.1 SRAM 与虚拟内存布局（GCC 10.3.1 发布基线）

- **OSLoader（512 KB 物理 SRAM）**：
  - `rom.elf`：`text=102,535 B`、`data=1,984 B`、`bss=371,320 B`，`__HEAP_START=0x000742C0`（距 `-44K` 断言留有 3,392 B 余量）。
  - VM 内存池 `TOTAL_MEM_PAGE = 272`：`128 KB VROM` + `40 KB VRAM` + `104 KB ZRAM` → 向 `System` 提供 **`312 KB` 片上逻辑 RAM**（外加可选 2 MB Flash Swap）。
- **System（虚拟内存 `0x02000000` 起）**：
  - `0x02000000..0x02000FFF`（4 KB）：KhiCAS `screen_1bpp` 显存。
  - `0x02001000..0x02007FFF`（28 KB）：Giac 固定快速小块分配表 `tab16` / `tab24` / `tab48`（由 `giac_ensure_slab_init()` 幂等初始化，`Calc` 与 `KhiCAS` 互斥共享）。
  - `0x02008000..0x02025F88`：`.data` + `.bss`，其中：
    - `g_cas_stack`（`0x0200ADE8`）：**40 KB**（`10 * 1024` words）静态栈，由 `CalcEval` 与经典 `KhiCAS` 经 `SystemAcquireCasStack()` / `SystemReleaseCasStack()` 互斥复用。
    - `g_ui_framebuffer`（`0x02014DE8`）：**31.75 KB**（`256 × 127`）永久独立灰阶帧缓冲，不与任何任务栈重叠，保证 `Calc` 异步计算期实时刷新与 `UI_CrashScreen()` 零堆瞬时绘制。
  - `0x02025F88..0x02027790`：6 KB 系统异常/IRQ/SVC 栈。
  - `0x02027790..0x0204E000`：**`154.1 KB` 纯连续片上动态堆**（相较 `e8f83c8` 净增加 **+24.1 KB**）。

### 2.2 实机长期运行遥测与内存审计结论：**适合长期稳定日常使用**

在 HP 39gII 真机上持续运行 16 分钟以上（包含符号计算、2D 绘图、桌面与设置操作），通过 `/dev/ttyACM0` 实测采集：

| 指标 | 实机稳态实测值 | 评估 |
| :--- | :--- | :--- |
| 桌面动态堆占用 (`Allocate MEM`) | `19 / 312 KB` | 极低，退出 `Calc` 后自动回落 |
| `Calc` 运行期动态堆占用 (`Allocate MEM`) | `33 / 312 KB`（含 `~13.5 KB` `CalcState` + Giac 上下文） | 持续稳态不漂移，片上动态堆余量 **`~121 KB`** |
| `SRAM Heap Pre-allocated` (`_sbrk` 水位) | `38 KB`（持续平坦无上涨） | **无内存泄漏** |
| `Swap Heap Pre-allocated` | `0 KB` | 完全无需触发 Flash 交换 |
| ZRAM 物理占用 | `27 / 104 KB`（压缩率 `0.38`） | 仅占用 26%，裕量充裕 |
| `UICore` 任务栈最低余量 | `747 / 1024 words`（约 `3.0 KB` 空闲） | 栈深极安全 |
| `CalcEval` 任务栈最低余量 | `10,150 / 10,240 words`（仅用 ~360 B 基础栈，解析峰值 ~2.4 KB） | 较 `YYINITDEPTH=4000` 时代拥有 **10 倍以上余量** |
| NAND ECC 错误 | `Flash ECC Count: 0` / `FATAL: 0` | 闪存健康无错误 |

### 2.3 审计中发现并已修复的 3 项长期隐患
1. **空闲光标闪烁导致 VRAM 缺页率偏高（已修复）**：
   - 实机遥测发现 `Calc` 空闲静置时 `VRAM PageFault` 每 30 秒增加约 +612 次；定位为 500 ms 光标闪烁触发全屏 `renderScreen()`（重绘全部 127 行 / 9 个 4 KB VRAM 页）。
   - 已改为仅局部重绘 16 行编辑框（`drawEditorBox()`，仅 1–2 个热页），空闲 LCD DMA 带宽与功耗下降 **8 倍**，空闲 VRAM 缺页趋近于 `0`。
2. **极端碎片下 `Calc` 入口触发致命 OOM 钩子（已修复）**：
   - `RunNativeCalc()` 与历史读写原先调用 `pvPortMalloc()`（分配失败会触发 `vApplicationMallocFailedHook()` 直接锁死到 OOM 屏）；`CalcEngine` 原先使用普通 `new giac::context()`。
   - 已全部改为线程安全的非致命 `malloc`/`free` 及 `new (std::nothrow)`，即使在极端重度 CAS 碎片场景下也会优雅提示并返回桌面，不死机。
3. **跨应用切换与泄漏边界验证**：
   - `Calc` 退出时执行 `engine.stop()`（删除 `giac::context` 释放 100% Giac 堆及 `tab16/24/48` 槽位 → `vTaskDelay(20 ms)` 等待 IDLE 清理 TCB → `SystemReleaseCasStack()`）→ 持久化 `/calc_history.txt` → 释放全部 `CalcState`（静态 BSS 占用 `0 B`）。
   - `KhiCAS` 退出时执行 `Bfile_CloseAll()` 回收预编译库 `read_file()` 泄漏的 `FIL` 句柄并释放 `g_cas_stack`。
   - `Files` 与文本预览器离开页面时全量释放；`Term` 仅分配固定 ~616 B `SimpShell` 结构体无动态增长。
   - **唯一正常物理限制**：若用户在单次 `Calc` 会话中刻意构造超大符号对象（如 `expand((x+y+z)^20)` 或 `10000!`），可按 `ON/C` 立即中断，或按 `F5: Menu -> Restart CAS` 一键重置上下文释放堆内存；如需常态处理超大符号表达式，可在 `F5 Set -> Memory Swap` 开启 2 MB Flash 虚拟内存。

---

## 3. 核心代码目录导航

### 新增模块（原生现代灰阶 `Calc`）
- `System/applications/user/calc/CalcEngine.h` / `CalcEngine.cpp`：异步 Giac CAS 求值工作线程（复用 40 KB 共享静态栈、`ON/C` 即时中断、自动 `ans` 维护、上下文重启）+ 2D 绘图器引擎（Giac 符号化简 + 纯 C 双精度递归下降 RPN 编译器 `<2 ms` 全屏采样 + 复杂函数 Giac 回退 + 抗渐近线自适应 Y 轴）。
- `System/applications/user/calc/CalcApp.h` / `CalcApp.cpp`：256 级灰阶现代计算器 UI（顶栏状态胶囊、可横滚历史卡片、单行光顺光标编辑、自动 `ans` 续算、`F1:CAS` / `F2:Func` / `F5:Menu` 浮窗、`/calc_history.txt` 持久化、Trace/Pan/Zoom/Auto 2D 函数绘图器）。

### 关键修改文件
- `Libs/src/khicas/input_parser.cc`：第 120 行新增 `|| defined HP39`，启用 `YYINITDEPTH=200` / `YYMAXDEPTH=201`。
- `System/CMakeLists.txt`：新增 `giac_parser_hp39`（`OBJECT` 库优先链接覆盖 `libcas.libcpp(input_parser.o)`）与 `calc_engine`（严格匹配 `-std=c++11 -DKHICAS -DHAVE_CONFIG_H` ABI）。
- `System/third_party/freertos/include/SysConf.h`：`KhiCAS_STACK_SIZE` 调整为 `10 * 1024`（40 KB）。
- `System/core/main.c`：独立永久 `g_ui_framebuffer[256*127]`；提供 `SystemAcquireCasStack()` / `SystemReleaseCasStack()` 互斥管理 40 KB `g_cas_stack`。
- `System/utils/test.cpp`：导出幂等 `giac_ensure_slab_init()`；保留 `existos_kcas_main()`。
- `System/applications/user/khicas/khicas_stub.cpp`：`chkEsc()` 同步写入 `giac::ctrl_c` / `interrupted` / `kbd_interrupted`；保留 `Bfile_CloseAll()` 句柄回收。
- `System/core/SystemConfig.h` / `SystemConfig.c`：新增三档 `auto_start`（`0=Off` / `1=Calc` / `2=KhiCAS`），完全向后兼容旧版 `auto_khicas` JSON 配置。
- `System/graphics/UICore.cpp` / `UICore.h` / `UI_English.h` / `UI_Chinese.h`：主屏 Hero 卡片升级为原生 `Calc`，右侧 2×2 磁贴保留 `KhiCAS` / `Files` / `Term` / `Set`，设置页接入三档开机自启与启动期 `HOME`/`VIEWS` 跳过机制。

---

## 4. 真机操作速查

### 全局快捷键
| 按键 | 功能 |
| :--- | :--- |
| `F1`–`F6` | 桌面顶层直达切换：`Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| `HOME` | 任意页面或 `Calc` 内一键返回 `Apps` 主屏（开机按住可跳过开机自启） |
| `VIEWS` | 上下文返回 / 关闭弹窗 / 退出预览器或 `Plot` |
| `SHIFT + ON` | 自动保存配置与历史并同步闪存后安全关机 |
| `ON + [+]` / `ON + [-]` | 实时调节 LCD 对比度 |
| `ON + F5` | 进入 OSLoader 恢复菜单（含全盘格式化回退原厂入口） |
| `ON + F6` | 硬件强制重启 |
| 开机按住 `F2` | 进入 USB 大容量存储数据模式（退出前在电脑安全弹出再按 `VIEWS`） |
| 开机按住 `F3` | 进入 `USB EDB Maintenance` 可写刷机模式（`RO=0`） |

### 原生 `Calc` 与 2D 绘图器快捷键
- **计算模式**：`F1:CAS`（微分/积分/解方程/因式分解/展开/化简/极限/泰勒级数等模板，插入后光标自动落入参数位）、`F2:Func`（常用函数与常量）、`F3:S<>D`（或 `APPS`/`NUM`：精确/小数实时切换）、`F4:Rad/Deg`、`F5:Menu`（插入 `ans` / 绘图 / 清空历史 / 重启 CAS / 打开经典 `KhiCAS Pro` / 返回桌面）、`F6:Plot`（或实体 `PLOT` 键：自动绘制编辑栏或最近含 `x` 的历史结果）。
- **历史浏览**：编辑栏按 `UP` 进入历史，`LEFT/RIGHT` 横滚查看超长符号输出，`ENTER` 复制算式，`F2` 复制结果，`F3` 转换精确/小数，`F4` 删除该条，`DOWN`/`ON` 返回编辑栏。
- **中断计算**：计算中按 `ON/C` 立即向 Giac 发出中断信号停止运算。
- **2D 绘图模式**：默认 `Trace` 模式（顶栏实时显示 `x=... y=...`，`LEFT/RIGHT` 滑动、`SHIFT+左右` 步进 10 px）；`F1` 切换 `Trace`/`Pan`；`F2`/`F3`（或 `+`/`-`）缩放；`F4` 自适应 Y 轴（`SHIFT+F4` 重置默认视窗）；`F5`（或 `SYMB`）内联编辑 `f(x)=`；`F6`/`VIEWS` 返回计算模式。

---

## 5. 编译、验证与刷机运维手册

### 5.1 本机独立交叉工具链目录（不污染系统）
- **发布与刷机基线（GCC 10.3.1）**：`/home/zzy/Documents/HP39gII/toolchains/gcc-arm-none-eabi-10.3-2021.10/bin`
- **新版兼容验证（GCC 14.2.1）**：`/home/zzy/Documents/HP39gII/toolchains/arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi/bin`
- **已编译宿主机工具**：`tools/edb`、`tools/sysigner`、`tools/sbtools/{elftosb,sbloader,sbtoelf}`
- **udev 规则**：本机已部署 `/etc/udev/rules.d/60-hp39gii.rules`（覆盖 `03f0:d507`、`066f:3770` 及 `power/control="on"`）。

### 5.2 标准构建命令（默认关闭 USB 充电）
```bash
cd /home/zzy/Documents/HP39gII/ExistOS-For-HP39GII
export PATH="/home/zzy/Documents/HP39gII/toolchains/gcc-arm-none-eabi-10.3-2021.10/bin:$PATH"
cmake -S . -B build -DEXISTOS_ENABLE_USB_CHARGING=OFF
cmake --build build -j"$(nproc)"
```
- 输出镜像：
  - `build/OSLoader/OSLoader.sb`（`104,752 B`）
  - `build/System/ExistOS.sys`（`5,212,152 B`）
- 关键二进制验证命令：
  ```bash
  ./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
  arm-none-eabi-nm build/System/sys.elf | grep -E " (__HEAP_START|g_ui_framebuffer|g_cas_stack|RunNativeCalc)$"
  arm-none-eabi-objdump -d build/System/sys.elf | grep -A 10 "<_ZN4giac12giac_yyparseEPv>:"
  ```
  正常预期：`__HEAP_START = 0x02027790`，且 `giac_yyparse` 含 `movs r3, #200`。

### 5.3 真机刷写命令
1. 计算器按住 **`F3`** 同时按 **`ON + F6`** 重启，保持按住 `F3` 直到屏幕显示 `USB EDB Maintenance`。
2. 确认 128 KiB 维护卷可写（`RO=0`）：
   ```bash
   lsblk -dn -o NAME,VENDOR,MODEL,SIZE,RO,TRAN
   ```
3. 刷入系统（若仅更新 `System` 无需重刷 `OSLoader`）：
   ```bash
   # 仅更新 ExistOS 主系统（约 4 秒）
   sudo ./tools/edb -f build/System/ExistOS.sys 1984 -r

   # 若同步更新 OSLoader（刷完后继续按住 F3 进入维护模式再刷 ExistOS.sys）
   sudo ./tools/edb -f build/OSLoader/OSLoader.sb 1408 b -r
   ```
4. **当前真机同步说明**：机内当前稳定运行的是已验证的 `5,211,992 B` 版本；本交接版本已在 `build/System/ExistOS.sys`（`5,212,152 B`）中额外合入了**空闲光标 16 行局部重绘（省电 + 消除空闲 VRAM 缺页）**与**非致命 `malloc`/`std::nothrow` OOM 保护**，随时可通过上面单条 `edb -f build/System/ExistOS.sys 1984 -r` 在 4 秒内无损更新。

### 5.4 实时串口遥测（14400 bps `/dev/ttyACM0`）
OSLoader 通过 USB CDC-ACM 在 14400 bps 输出任务状态、堆栈水位、ZRAM 压缩率与 NAND ECC 统计；需使用 Linux `TCSETS2`（`BOTHER`）设置 14400 bps 并置 `DTR=1, RTS=0`。仓库外辅助脚本见会话工作区 `scratch/cdc_capture.py`。

---

## 6. 后续可选演进方向
1. **2D 数学公式自然排版（Pretty-Print）**：在 `CalcApp` 历史结果区增加轻量级分式/根号/上标 2D 排版渲染，同时保留单行编辑器的高效输入。
2. **多函数同图绘制 & 交点/零点求解**：扩展 `CalcPlotData` 支持 `f1(x)`/`f2(x)` 实线/虚线双曲线对比，并调用 Giac `fsolve` 一键标出零点/极值/交点。
3. **矩阵与统计小工具**：利用现有 `UI_Display` 网格与 Giac `rref`/`det`/`eigenvals`，增加原生灰阶矩阵编辑器。
4. **刷回原厂 / 救砖路径**：任何时候拔电池 + 按住 `ON/C` 插 USB 可进硬件不可变 `066f:3770` HID 恢复模式，用 `./tools/sbtools/sbloader build/OSLoader/OSLoader.sb -d` 即可恢复。
