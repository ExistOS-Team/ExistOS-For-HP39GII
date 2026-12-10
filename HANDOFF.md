# ExistOS for HP 39gII — 项目交接文档 (`refactor/hardening`)

> **最后更新**：2026-12-10  
> **重构说明**：本分支由 **Gemini + GPT** 协同完成架构重构、安全加固、交叉代码审计与文档编写  
> **代码仓库**：`<workspace>/ExistOS-For-HP39GII`  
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
| `9015afc` | Giac `YYINITDEPTH=200` 栈瘦身 + 原生现代灰阶 `Calc` 计算器与 2D 绘图器 + 长期内存/VRAM 稳定化：覆盖编译 `input_parser.cc` 将 `giac_yyparse` 栈帧从 40.5 KB 降至 ~2.4 KB；分离 31.75 KB 永久 `g_ui_framebuffer` 与 40 KB 共享静态 `g_cas_stack`（净增 **+24.1 KB** 连续动态堆）；新增原生 `CalcEngine` + `CalcApp`（异步 Giac CAS + `<2ms` 纯 C RPN 2D 绘图器 + `ON/C` 实时中断）；局部 16 行光标闪烁消除空闲 VRAM 缺页；`Calc` 状态改用非致命 `malloc`/`std::nothrow`。 |
| **Phase 1（已验证）** | **OSLoader 物理 SRAM 压榨、Seg-0 缓存、VM/ZRAM/NAND/LCDIF/WFI 全面升级**：移除死区 `VM_SYS_ROM` 4 张 L2 页表并将 `VM_RAM` 收缩至 1 MB（7 段完美契合 STMP3770 硬件 DFLPT 7 槽，消除 MPTE 槽位抖动）；12 个子库补齐 `-ffunction-sections -fdata-sections` + `SORT_BY_ALIGNMENT` 消除 6.3 KB 对齐空洞；纯 C 切 `-mthumb` + 消除软浮点 `__aeabi_f*` + TLSF 改 ARM `CLZ` & 缩表（ZRAM 内立省 2.35 KB）；压缩 `CachePageInfo_t` 32→8 B & `ZRAMOffset_Tab` 16-bit + 全零页 0 字节存储 + `free+malloc` 替代 `tlsf_realloc`；合并 `GPMI_DataBuffer` 到 `MTD_PageBuffer` 并启用 1 页 NAND 读缓存；合并 4 个杂项任务 + 收缩异常栈 + `stdout` 零缓冲；`TOTAL_MEM_PAGE` 由 272 扩至 **324 KB**（`128 VROM + 64 VRAM + 132 ZRAM = 396 KB` 片上逻辑 RAM，**+84 KB**）；启用 OSLoader Seg-0 Coarse L2 局部 I/D-Cache（`.text` + `.cached_bss`）；修复双重 WFI 功耗 Bug（`LL_FAST_SWI_SYSTEM_IDLE` 改 `vTaskDelayInSWI(1)` + 无条件 `WFI`）；键盘 10× 空闲快速扫描；LCDIF 258× 指示灯 DMA 合并、820 ms 初始化并行化与新增 `LL_SWI_DISPLAY_FLUSH_4BPP` / `LL_SWI_DISPLAY_SET_CONTRAST` / `LL_SWI_PWR_RESET` 接口。 |
| **Phase 2（已验证）** | **彻底移除老式 KhiCAS UI、System 内存/体积深度压榨与核心稳定性修复**：删除 `System/applications/user/khicas/`、`System/utils/test.cpp`、`System/graphics/GuiLite.h` 并断链 `libkcasgui.libcpp` 与 `tjpgd`，新建 `CasStubs.cpp` 接管 Giac 28 KB Slab（`0x02000000..0x02006FFF`，回收 4 KB `screen_1bpp`）与全部运行时桩函数；`System` 启用 `--specs=nano.specs`、`-mthumb -mthumb-interwork`、`--gc-sections`、`-fno-exceptions -fno-rtti -fno-use-cxa-atexit`（补齐 GCC 14 `newlib-nano` 弱宽字符桩）；帧缓冲改 4bpp（`16,256 B`，减半）+ 2D 脏矩形刷屏 + `orp_Ascii_6x12` 字体；`g_cas_stack` 缩至 28 KB、`FF_FS_TINY=1` + `FF_MIN_SS=2048`、非递归 `FS_DeleteIntFile()`、`CrashLog` 延迟建目录；`sys.elf` `.text` 暴降 **-794 KB**、`.bss` 暴降 **-54.4 KB**、片上连续动态堆由 `154.1 KB` 跃升至 **`302.8 KB`（近翻倍）**；修复 `CalcApp` 输入/BUSY 局部重绘、1 Hz 顶栏无变化零刷屏、原子历史落盘、`CalcEngine` 并发安全与整数幂快路径、设置页 LCD 对比度/自动关机与低电保护、终端 `reboot`/`ps`/4 条历史、文本预览器 GBK16 与 4 KB 截断提示。 |
| **Phase 3（已验证）** | **原生现代 CAS 全面超越老式 KhiCAS & 中英双语精修**：新增 12×12 UI 汉字点阵表（`ui_hanzi12.c`，176 字仅 `4.5 KB .rodata`、0 B RAM），12px 顶栏/底栏/列表中文零裁切；`Calc` 异步冷启动（`<30 ms` 首帧秒开，`CalcEval` 后台初始化 Giac）；新增可搜索 CAS 命令目录（`CalcCatalog`，125 条常用指令、8 分类、直打字母实时筛选）、`VARS` 变量管理与 `/calc_vars.txt` 跨会话原子持久化、2D 数学公式自然排版查看器（`CalcPretty`，分式/上标/根号/绝对值/希腊符号/2D 矩阵 + 方向键平移）、双函数 `f1(x)`/`f2(x)` 同图绘制（实线/虚线区分）+ 数值求根/极值/交点 + `NUM` 函数值表格（`MODE_TABLE`）。GCC 10.3.1 与 14.2.1 双工具链全量通过，`__HEAP_START = 0x020174B0`（Phase 3 全套新功能仅增 +16 B 静态 RAM）。 |
| **Phase 4（已验证）** | **UTF-8 `π` 丢失、Python 兼容模式 `x**2` / `x+x` 未化简、定积分 `at_int` 修复、全场景 2D 排版与全局 UI 对齐/矢量品牌焕新**：① 修复 `CalcEngine` UTF-8 数学符号规范化、`python_compat(0)` + `autosimplify("regroup")`、`wrapAutoSimplify()`（含 2 元 `at_sto` 右值，`factor`/`expand`/`diff` 豁免）、`at_int` 定积分化简（`int(sqrt(1-x^2),x,0,1)` -> `pi/4`）及 `CalcPretty`/RPN 对 `^`/`**` 双支持；扩展全场景 2D 自然数学排版（`∫`/`∑`/`∏`/`lim`/`d/dx`/`ⁿ√`/`e^u`/二项式/下标/`{}`/`!`/`'`/矩阵/括号）、默认行内 2D 历史卡片、全屏查看器（`Both`/`Res`/`In` + `<Prev`/`Next>` + `SHIFT+F4`）、`([{}])` 栈补全与 125 条 `CalcCatalog`。② **全局 12px 字体基线对齐与移除旧版栅格 `Exist` 图标**：排查 `vgafont.c`（`orp_Ascii_6x12` 大写行 `3..9`、中心 `6.0`）与 `ui_hanzi12.c`（全 176 字第 11 行为空、行 `0..10` 偏高 `1 px`），在 `UICore.h` 将 `draw_char_GBK12()` 字模下移 `1 px` 使中英 12px 视觉中心严丝合缝于 `6.0`，同步修正桌面/文件/`Calc`/`Plot`/`Table`/`Storage` 顶栏（`y=0`，使 `"Apps"`/`"Calc"`/`"应用"` 与 `"RAD"`/`"4.2V"`/`"22:31"` 同轴对齐）、底部软键栏（`y=UI_SOFTKEY_Y+1`）、主屏 `Calc` Hero 与均分 `6 px` 间距 2×2 瓷砖、文件列表、设置页（对齐开关与时钟编辑胶囊）、`CalcMenu`/`Plot Analysis` 弹出菜单行高（`12→13 px` 杜绝汉字触框）及 `ExistOS CAS` 欢迎卡；彻底删除老旧模糊栅格 `System/graphics/ExistOSlogo.h` 与 `OSLoader/Include/logo.h`（节省 2×1,250 B `.rodata` 并扩大 `OSLoader` SRAM 堆 +4 KB），在 `Info`、`Shutdown` 与 `OSLoader` 引导/恢复屏改为纯矢量计算器标志、`IEC` 电源图标与极简居中排版/进度条。宿主机 39 项 2D 公式 + 7 项富文本 + 5 项 UTF-8 单测与 GCC 10.3.1/14.2.1 双工具链全通过，`__HEAP_START = 0x020174B0`（System `0 B` 静态 RAM 增量，`OSLoader.sb = 91,184 B`）。 |

### 明确的范围约束（交接须知）
- **暂不启用/重构模块**：`System/emu48`、`System/gb`、`clockman.c` 保持禁用状态，未纳入本次变更。
- **USB 充电安全策略**：默认编译选项 `EXISTOS_ENABLE_USB_CHARGING=OFF`（`CONFIG_ENABLE_USB_CHARGING=0`），防止用户装入碱性电池时误充；仅在显式 `-DEXISTOS_ENABLE_USB_CHARGING=ON` 时编译启用，且保持硬件保护逻辑完整。
- **禁止修改预编译归档**：保留核心预编译归档 `Libs/libcas.libcpp`、`Libs/libgmp.libcpp`、`Libs/libtommath.libcpp` 原样不改（已删除废弃的 `libkcasgui.libcpp`/`libgiac.libcpp`/`libmpy.libc`、`System/KLib/`、`System/disable/` 与 `Libs/src/micropython-master/`，并将 `tools/edb-unix` 内置为常规源码目录）；Giac 解析器栈深覆盖通过 `System/CMakeLists.txt` 中的 `OBJECT` 库 `giac_parser_hp39` 在链接阶段干净覆盖实现。

---

## 2. 内存架构与长期运行稳定性审计结论

### 2.1 SRAM 与虚拟内存布局（GCC 10.3.1 发布基线）

- **OSLoader（512 KB 物理 SRAM，Phase 1 升级后）**：
  - `rom.elf`（GCC 10.3.1）：`text+rodata=88,955 B`、`data=2,000 B`、`bss=392,368 B`（`OSLoader.sb = 91,184 B`，移除旧版 `logo.h` 栅格图改为极简居中排版+进度条后较先前再减 `-1.2 KB`，零 `__aeabi_f*` 软浮点）；`__HEAP_START=0x00076000`、`HEAP_END=0x0007F140`（OSLoader 动态堆扩至 **36.31 KB**；GCC 14.2.1 下 `rom.elf` `text+rodata=87,276 B`、`dec=483,324 B`）。
  - Seg-0 缓存布局（Coarse L2 4 KB 页）：`0x00000000..0x00013FFF`（`.text` 97%）与 `0x00054000..0x00076FFF`（`.cached_bss`：ZRAM/MiniLZO/VM 元数据）启用 `C=1, B=1`；`.rodata`/`.data`/DMA 缓冲/`CachePageTotal`/`mmu_tables`/堆保持 `C=0, B=0`。
  - VM 内存池 `TOTAL_MEM_PAGE = 324`：`128 KB VROM` + **`64 KB VRAM`**（+60%）+ **`132 KB ZRAM`**（+27%，且 TLSF 头缩减释放 +2.35 KB）→ 向 `System` 提供 **`396 KB` 片上逻辑 RAM**（较此前净增 **+84 KB**，外加可选 1 MB Flash Swap 空间；7 段 VM 页表刚好装满 7 个硬件 DFLPT MPTE 槽位）。
- **System（虚拟内存 `0x02000000` 起，Phase 3 最终版）**：
  - `0x02000000..0x02006FFF`（28 KB）：Giac 固定快速小块分配表 `tab16` / `tab24` / `tab48`（由 `CasStubs.cpp` 中 `giac_ensure_slab_init()` 幂等初始化；原 4 KB `screen_1bpp` 已彻底回收）。
  - `0x02007000..0x020164B0`：`.data`（`1,692 B`）+ `.bss`（`60,936 B`，较 `9015afc` 缩减 **-54.4 KB**），其中：
    - `g_cas_stack`（`0x020078D8`）：**28 KB**（`7 * 1024` words）静态栈，专供 `CalcEval` 工作线程使用。
    - `g_ui_framebuffer`（`0x0200E998`）：**15.88 KB**（`16,256 B`，`256 × 127` 4bpp 打包 16 级灰阶帧缓冲，空间与 VRAM 占用减半，配合 2D 脏矩形刷屏）。
  - `0x020164B0..0x020174B0`：4 KB 系统异常/IRQ/SVC 栈（`.sys_stack`）。
  - `0x020174B0..0x02063000`：**`302.8 KB` 纯连续片上动态堆**（相较 `9015afc` 的 `154.1 KB` 净增加 **+148.7 KB，几乎翻倍！**；`sys.elf` `.text = 2,886,728 B`、`.rodata = 808,888 B`、`.ARM.exidx = 8 B`、`ExistOS.sys = 3.6 MB`；GCC 14.2.1 下 `__HEAP_START = 0x020175A0`）。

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

### 新增与核心模块（原生现代灰阶 `Calc` + 12×12 中文 UI）
- `System/applications/user/calc/CasStubs.cpp`：轻量级 Giac 运行时与平台桩层（彻底取代 `libkcasgui.libcpp` 与 `System/applications/user/khicas/`），初始化 28 KB `tab16/24/48`、接管 `back_key_pressed()` 中断与 `dConsolePut()` 输出。
- `System/applications/user/calc/CalcEngine.h` / `CalcEngine.cpp`：异步非阻塞启动 Giac CAS 工作线程（28 KB 静态栈、`ON/C` 即时中断、自动 `ans`、`python_compat(0)` + `autosimplify("regroup")`、`wrapAutoSimplify()` 自动合并代数项并保留 `factor`/`expand` 等 58 条指令不化简、`at_int`/`at_integrate`/`at_sum`/`at_limit` 精确结果后化简、`calcNormalizeMathUtf8()`、`VARS` `/calc_vars.txt` 原子持久化）+ 双槽（`f1`/`f2`）纯 C RPN 2D 绘图器引擎（支持 `^`/`**`、整数幂快路径与 Giac 回退）。
- `System/applications/user/calc/CalcCatalog.h` / `CalcCatalog.cpp`：125 条常用 Giac CAS 命令目录（8 分类，`.rodata` 零 RAM 占用，支持大小写无关前缀优先筛选）。
- `System/applications/user/calc/CalcPretty.h` / `CalcPretty.cpp`：192 节点 2D 数学公式自然排版渲染器（同时兼容 `^` 与 `**` 幂运算、积分 `∫`、求和 `∑`、连乘 `∏`、极限 `lim`、微分 `d/dx`、n 次根号、分式、上标、下标、`e^u`、二项式、绝对值、集合 `{}`、阶乘/撇号、希腊/数学符号、2D 矩阵、隐式乘法与自适应圆括号，支持行内测量/截断渲染与全屏平移，按需堆分配、零空闲 RAM）。
- `System/applications/user/calc/CalcApp.h` / `CalcApp.cpp`：16 级灰阶现代计算器/绘图器/函数表格一体化 UI（脏区位掩码局部刷新、1 Hz 顶栏缓存、自动 `ans` 续算、`([{}])` 栈式自动补全括号、原子 `/calc_history.txt` 落盘与旧 UTF-8 历史自动修复、默认开启的行内自适应 2D 自然排版历史卡片与 2D/1D 切换、可搜索 CAS 目录、`VARS` 管理器、`Both`/`Res`/`In` + `<Prev`/`Next>` 全屏 2D 公式查看器、`f1`/`f2` 双曲线绘制 + 数值求根/极值/交点 + `NUM` 函数值表格、中英双语界面）。
- `System/graphics/ui_hanzi12.h` / `ui_hanzi12.c`：176 字 12×12 UI 汉字点阵表（`4,576 B .rodata`，0 B RAM），由 `UICore.h` 在 `fontSize==12` 时优先匹配渲染。

### 关键修改文件
- `Libs/src/khicas/input_parser.cc`：第 120 行启用 `|| defined HP39`，`YYINITDEPTH=200` / `YYMAXDEPTH=201`。
- `System/CMakeLists.txt` & `Script/sys_ld.script`：断链 `libkcasgui.libcpp` / `tjpgd`，全量启用 `--specs=nano.specs`、`-mthumb -mthumb-interwork`、`--gc-sections`、`-fno-exceptions -fno-rtti`，`vmRAM` 起始 `0x02007000`（368K）。
- `System/core/main.c` & `System/third_party/freertos/include/SysConf.h`：4bpp `g_ui_framebuffer`（`16,256 B`）与 28 KB `g_cas_stack`，移除旧 `KhiCAS` / `PrintTask`，`main_thread` 初始化后自毁释放栈。
- `System/core/SystemConfig.h` / `SystemConfig.c`：两档开机自启（`Off` / `Calc`，兼容旧 JSON）、持久化 `contrast` / `auto_off_min` / `calc_deg` / `calc_approx` / `calc_pretty`、脏标志延迟落盘。
- `System/graphics/UICore.cpp` / `UICore.h` / `UI_English.h` / `UI_Chinese.h`：4bpp + 2D 脏矩形 + `orp_Ascii_6x12` + 下移 `1 px` 基线对齐的 12×12 UI 汉字；移除旧版栅格 `ExistOSlogo.h` 改为纯矢量计算器标志与 `IEC` 电源图标；顶栏/软键/瓷砖/文件/设置/弹窗全局视觉居中对齐；主屏 Hero `Calc` + 均分 `6 px` 间距 2×2 磁贴（`Files` / `Term` / `Sys` / `Set`）；设置页对比度/自动关机/低电保护；终端 `reboot`/`ps`/4 条历史；文本预览器 GBK16 与 4 KB 截断提示。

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

### 原生 `Calc`、2D 公式、绘图器与函数表格快捷键
- **计算模式**：
  - `F1:CAS`（常用微积分/代数模板；弹窗内按 `F2` 直达完整目录）、`F2:Func`（常用函数与常量）、`F3:S<>D`（或 `APPS`/`NUM`：精确/小数切换）、`F4:Rad/Deg`、`F5:Menu`（CAS 目录 / 变量 VARS / 2D 公式查看器 / 2D 历史排版开关 / 绘图 f1/f2 / 插入 `ans` / 清空历史 / 重启 CAS / 返回桌面）、`F6:Plot`（或实体 `PLOT` 键）、`SHIFT+F4` 直开当前最近一条结果的 2D 公式查看器。
  - 实体 `MATH` 键：直开**可搜索 CAS 目录**（`LEFT/RIGHT` 切 8 分类，直接按字母键实时过滤无需切 ALPHA，`ENTER` 插入模板）。
  - 实体 `VARS` 键：打开**变量管理器**（`ENTER` 插入变量名，`BACKSPACE`/`F4` 删除变量；用户变量退出时自动持久化到 `/calc_vars.txt`）。
- **历史浏览 & 2D 自然排版**：历史区默认开启**行内自适应 2D 自然排版**（积分/求和/极限/分式/根号/矩阵等直接以 2D 卡片渲染，可在 `F5:Menu` 一键切换 2D/1D）。编辑栏按 `UP` 进入历史，`LEFT`/`RIGHT` 横向平移超宽算式或结果，`F1` 复制算式，`F2` 复制结果，`F3` 转换精确/小数，**`F4` 打开全屏 2D 自然排版公式卡片**（方向键平移、`F2` 切换 `Both`/`Res`/`In`、`F4`/`F5` 切换上一条/下一条历史、`S<>D` 复位视角），`F5`/`BACKSPACE` 删除该条，`F6`/`ON` 返回编辑栏。
- **中断计算**：计算中按 `ON/C` 立即向 Giac 发出中断信号停止运算。
- **2D 多函数绘图模式（`f1`/`f2`）**：默认 `Trace` 模式（顶栏显示 `f1/f2 x=... y=...`，`LEFT/RIGHT` 滑动、`SHIFT+左右` 步进 10 px，`UP/DOWN` 在 `f1`/`f2` 间切换追踪曲线、`SHIFT+上下` 平移 Y）；`F1` 切换 `Trace`/`Pan`；`F2`/`F3`（或 `+`/`-`）缩放；`F4` 自适应 Y 轴；`SHIFT+F4` 或 `MATH` 打开**图形分析菜单**（求根 `f1=0` / 最小值 / 最大值 / 交点 `f1=f2` / 函数表格）；`F5`（或 `SYMB`）编辑 `f1(x)`/`f2(x)`（`F1`/`UP`/`DOWN` 切换槽位）；`NUM` 键直开 **`NUM` 函数值表格**（`UP/DOWN` 滚动、`LEFT/RIGHT`/`F4` 切步长、`F3` 重置 `x=0`）；`F6`/`VIEWS` 返回。

---

## 5. 编译、验证与刷机运维手册

### 5.1 本机独立交叉工具链目录（不污染系统）
- **发布与刷机基线（GCC 10.3.1）**：`<workspace>/toolchains/gcc-arm-none-eabi-10.3-2021.10/bin`
- **新版兼容验证（GCC 14.2.1）**：`<workspace>/toolchains/arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi/bin`
- **已编译宿主机工具**：`tools/edb`、`tools/sysigner`、`tools/sbtools/{elftosb,sbloader,sbtoelf}`
- **udev 规则**：本机已部署 `/etc/udev/rules.d/60-hp39gii.rules`（覆盖 `03f0:d507`、`066f:3770` 及 `power/control="on"`）。

### 5.2 标准构建命令（默认关闭 USB 充电）
```bash
cd <workspace>/ExistOS-For-HP39GII
export PATH="<workspace>/toolchains/gcc-arm-none-eabi-10.3-2021.10/bin:$PATH"
cmake -S . -B build -DEXISTOS_ENABLE_USB_CHARGING=OFF
cmake --build build -j"$(nproc)"
```
- 输出镜像（GCC 10.3.1 基线）：
  - `build/OSLoader/OSLoader.sb`（`91,184 B`，移除旧版 `logo.h` 并扩大片上 SRAM 堆）
  - `build/System/ExistOS.sys`（`3,709,940 B` / `~3.54 MiB`，较原版 `5.2 MB` 缩减 **-1.5+ MB**）
- 关键二进制验证命令：
  ```bash
  ./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
  arm-none-eabi-nm -S build/System/sys.elf | grep -E " (__HEAP_START|g_ui_framebuffer|g_cas_stack|ui_find_hanzi12|RunNativeCalc|IRQ_ISR|SWI_ISR)$"
  arm-none-eabi-objdump -d build/System/sys.elf | grep -A 10 "<_ZN4giac12giac_yyparseEPv>:"
  ```
  正常预期：`__HEAP_START = 0x020174B0`（片上连续动态堆 `302.8 KB`），`IRQ_ISR`/`SWI_ISR` 为偶数 ARM 地址，零旧版 KhiCAS/`tjpgd` 符号，且 `giac_yyparse` 含 `movs r3, #200`。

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
4. **刷机注意事项**：本版本同步升级了 `OSLoader`（`TOTAL_MEM_PAGE=324` + `LL_SWI_DISPLAY_FLUSH_4BPP` + `LL_SWI_DISPLAY_SET_CONTRAST` + `LL_SWI_PWR_RESET`），首次升级时**必须先刷 `OSLoader.sb` 再刷 `ExistOS.sys`**。

### 5.4 实时串口遥测（14400 bps `/dev/ttyACM0`）
OSLoader 通过 USB CDC-ACM 在 14400 bps 输出任务状态、堆栈水位、ZRAM 压缩率与 NAND ECC 统计；需使用 Linux `TCSETS2`（`BOTHER`）设置 14400 bps 并置 `DTR=1, RTS=0`。仓库外辅助脚本见会话工作区 `scratch/cdc_capture.py`。

---

## 6. 后续可选演进方向
1. **交互式矩阵与统计网格编辑器**：利用现有 `UI_Display` 与 Giac `rref`/`det`/`eigenvals`，增加原生灰阶电子表格/矩阵录入器。
2. **真机电池端 USB PHY 动态功耗验证**：在实机热插拔测试下进一步压低电池待机电流。
3. **刷回原厂 / 救砖路径**：任何时候拔电池 + 按住 `ON/C` 插 USB 可进硬件不可变 `066f:3770` HID 恢复模式，用 `./tools/sbtools/sbloader build/OSLoader/OSLoader.sb -d` 即可恢复。
