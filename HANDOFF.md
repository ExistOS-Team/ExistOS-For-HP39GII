# ExistOS for HP 39gII — 项目交接文档 (`refactor/hardening`)

> [当前版本、校验与实机状态](RELEASE_CANDIDATE.md)
>
> **最后更新**：2026-12-13\
> **重构说明**：本分支由 **Gemini + GPT** 协同完成架构重构、安全加固、交叉代码审计与文档编写  
> **代码仓库**：`<workspace>/ExistOS-For-HP39GII`  
> **工作分支**：`refactor/hardening`（基于上游 `main` @ `af62335`，未改动 `main`）  
> **目标硬件**：HP 39gII（STMP3770 / ARM926EJ-S @ 432 MHz 适度超频 / 216 MHz HCLK，512 KB 片上 SRAM，128 MB SLC NAND，256×127 8-bit 灰阶 LCD，49 键矩阵键盘）

---

## 1. 当前状态与里程碑总览

当前版本为 **`opt37`（2026-12-13）**：纯英文 4bpp 固件、原生 `Calc`（M/L 槽位、列表统计/箱线图/散点图、四曲线 Q20 显式重绘、实时斜率 `5`、有符号定积分 `9`、精确定位 `0`/`6`、标量/矩阵/列表临时 `F<>D` 预览、括号实时配对与 `SHIFT + F2` 跳转、无穷号 `∞` 与上下标修复、大整数进制）、独立 `3D Plot`（含 `X-Z`/`Y-Z` 截面）、`MicroPython 1.28.0` embed（内存草稿、`input()`、`show_data()`）以及 `OSLoader` 自适应 DVFS 与 RTC 超时/晶振加固。**`opt37` 已通过 GCC 10.3.1 / 14.2.1 双工具链构建、镜像校验、宿主 9 组 ASan/UBSan/LSan 回归、每套 47 项 ARM926 模拟以及 HP 39gII 实机检测，运行效果良好。**详见 [本轮指标与限制](#27-2026-12-12-性能复核与回归) 及 [历史真机记录](HARDENING_GUIDE.md#61-2026-12-11-真机刷写与复位冒烟phase-7)。

### 主要提交里程碑（`refactor/hardening`）

| 里程碑 | 核心内容 |
| :--- | :--- |
| `fa3d7f8`..`86f935e` | Phase 0–5 全链路安全加固：宿主机工具（`sbtools`/`edb-unix`/`sysigner`）修复、NAND 逐页写后回读校验、引导元数据备份/主副本双写、FTL/FatFs/MSC 刷盘错误传播、`F3` 开机维护模式写保护、双槽交替 JSON 配置（`existos_config.json`/`.bak`）、USB 充电默认编译关闭、键盘列线上拉/鬼键修复、`TinyUSB` 栈溢出消除与真机首次冷启动验收。 |
| `99c51f1` | KhiCAS 崩溃与退出修复：捕获实机 `SYS StackOverflowHook:KhiCAS` 根因（原版 `giac_yyparse` 40.5 KB 栈帧），OSLoader VM 池重平衡为 `128 KB VROM + 40 KB VRAM + 104 KB ZRAM`（`312 KB` 片上逻辑 RAM），修复 `__malloc_lock()` 嵌套解锁与 `file_exists()` 栈上 `FIL`，实现零堆 `UI_CrashScreen()` 及 `existos_kcas_main()` 修复 `HOME` 菜单退出误报 `memory error`。 |
| `e8f83c8` | 输入/显示加速 + 现代灰阶 UI + 静态栈防碎片里程碑：OSLoader 10 ms 键盘轮询 + 32 槽 FIFO + Fast SWI（`POP_KEY` / `IS_KEY_DOWN`）+ 零 `malloc` 显示队列；KhiCAS 16 行查表脏区条带刷屏（光标闪烁 127→1 SWI，空闲 0 缺页）+ 260/45 ms 长按连发 + `BUSY` 指示灯；ExistOS 现代灰阶桌面（单次 DMA 帧缓冲、文件预览器、交互终端、系统仪表盘、统一设置页）；全部 KhiCAS 任务静态化 + `Bfile_CloseAll()` 句柄回收。 |
| `9015afc` | Giac `YYINITDEPTH=200` 栈瘦身 + 原生现代灰阶 `Calc` 计算器与 2D 绘图器 + 长期内存/VRAM 稳定化：覆盖编译 `input_parser.cc` 将 `giac_yyparse` 栈帧从 40.5 KB 降至 ~2.4 KB；分离 31.75 KB 永久 `g_ui_framebuffer` 与 40 KB 共享静态 `g_cas_stack`（净增 **+24.1 KB** 连续动态堆）；新增原生 `CalcEngine` + `CalcApp`（异步 Giac CAS + `<2ms` 纯 C RPN 2D 绘图器 + `ON/C` 实时中断）；局部 16 行光标闪烁消除空闲 VRAM 缺页；`Calc` 状态改用非致命 `malloc`/`std::nothrow`。 |
| **Phase 1（已验证）** | **OSLoader 物理 SRAM 压榨、Seg-0 缓存、VM/ZRAM/NAND/LCDIF/WFI 全面升级**：移除死区 `VM_SYS_ROM` 4 张 L2 页表并将 `VM_RAM` 收缩至 1 MB（7 段完美契合 STMP3770 硬件 DFLPT 7 槽，消除 MPTE 槽位抖动）；12 个子库补齐 `-ffunction-sections -fdata-sections` + `SORT_BY_ALIGNMENT` 消除 6.3 KB 对齐空洞；纯 C 切 `-mthumb` + 消除软浮点 `__aeabi_f*` + TLSF 改 ARM `CLZ` & 缩表（ZRAM 内立省 2.35 KB）；压缩 `CachePageInfo_t` 32→8 B & `ZRAMOffset_Tab` 16-bit + 全零页 0 字节存储 + `free+malloc` 替代 `tlsf_realloc`；合并 `GPMI_DataBuffer` 到 `MTD_PageBuffer` 并启用 1 页 NAND 读缓存；合并 4 个杂项任务 + 收缩异常栈 + `stdout` 零缓冲；`TOTAL_MEM_PAGE` 由 272 扩至 **324 KB**（`128 VROM + 64 VRAM + 132 ZRAM = 396 KB` 片上逻辑 RAM，**+84 KB**）；启用 OSLoader Seg-0 Coarse L2 局部 I/D-Cache（`.text` + `.cached_bss`）；修复双重 WFI 功耗 Bug（`LL_FAST_SWI_SYSTEM_IDLE` 改 `vTaskDelayInSWI(1)` + 无条件 `WFI`）；键盘 10× 空闲快速扫描；LCDIF 258× 指示灯 DMA 合并、820 ms 初始化并行化与新增 `LL_SWI_DISPLAY_FLUSH_4BPP` / `LL_SWI_DISPLAY_SET_CONTRAST` / `LL_SWI_PWR_RESET` 接口。 |
| **Phase 2（已验证）** | **彻底移除老式 KhiCAS UI、System 内存/体积深度压榨与核心稳定性修复**：删除 `System/applications/user/khicas/`、`System/utils/test.cpp`、`System/graphics/GuiLite.h` 并断链 `libkcasgui.libcpp` 与 `tjpgd`，新建 `CasStubs.cpp` 接管 Giac 28 KB Slab（`0x02000000..0x02006FFF`，回收 4 KB `screen_1bpp`）与全部运行时桩函数；`System` 启用 `--specs=nano.specs`、`-mthumb -mthumb-interwork`、`--gc-sections`、`-fno-exceptions -fno-rtti -fno-use-cxa-atexit`（补齐 GCC 14 `newlib-nano` 弱宽字符桩）；帧缓冲改 4bpp（`16,256 B`，减半）+ 2D 脏矩形刷屏 + `orp_Ascii_6x12` 字体；`g_cas_stack` 缩至 28 KB、`FF_FS_TINY=1` + `FF_MIN_SS=2048`、非递归 `FS_DeleteIntFile()`、`CrashLog` 延迟建目录；`sys.elf` `.text` 暴降 **-794 KB**、`.bss` 暴降 **-54.4 KB**、片上连续动态堆由 `154.1 KB` 跃升至 **`302.8 KB`（近翻倍）**；修复 `CalcApp` 输入/BUSY 局部重绘、1 Hz 顶栏无变化零刷屏、历史落盘、`CalcEngine` 并发安全与整数幂快路径、设置页 LCD 对比度/自动关机与低电保护、终端 `reboot`/`ps`/4 条历史、文本预览器 GBK16 与 4 KB 截断提示。 |
| **Phase 3（历史，当前已移除双语）** | **原生现代 CAS 全面超越老式 KhiCAS & 中英双语精修**：新增 12×12 UI 汉字点阵表（`ui_hanzi12.c`，176 字仅 `4.5 KB .rodata`、0 B RAM），12px 顶栏/底栏/列表中文零裁切；`Calc` 异步冷启动（`<30 ms` 首帧秒开，`CalcEval` 后台初始化 Giac）；新增可搜索 CAS 命令目录（`CalcCatalog`，125 条常用指令、8 分类、直打字母实时筛选）、`VARS` 变量管理与 `/calc_vars.txt` 跨会话持久化、2D 数学公式自然排版查看器（`CalcPretty`，分式/上标/根号/绝对值/希腊符号/2D 矩阵 + 方向键平移）、双函数 `f1(x)`/`f2(x)` 同图绘制（实线/虚线区分）+ 数值求根/极值/交点 + `NUM` 函数值表格（`MODE_TABLE`）。GCC 10.3.1 与 14.2.1 双工具链全量通过，`__HEAP_START = 0x020174B0`（Phase 3 全套新功能仅增 +16 B 静态 RAM）。 |
| **Phase 4（已验证）** | **UTF-8 `π` 丢失、Python 兼容模式 `x**2` / `x+x` 未化简、定积分 `at_int` 修复、全场景 2D 排版与全局 UI 对齐/矢量品牌焕新**：① 修复 `CalcEngine` UTF-8 数学符号规范化、`python_compat(0)` + `autosimplify("regroup")`、`wrapAutoSimplify()`（含 2 元 `at_sto` 右值，`factor`/`expand`/`diff` 豁免）、`at_int` 定积分化简（`int(sqrt(1-x^2),x,0,1)` -> `pi/4`）及 `CalcPretty`/RPN 对 `^`/`**` 双支持；扩展全场景 2D 自然数学排版（`∫`/`∑`/`∏`/`lim`/`d/dx`/`ⁿ√`/`e^u`/二项式/下标/`{}`/`!`/`'`/矩阵/括号）、默认行内 2D 历史卡片、全屏查看器（`Both`/`Res`/`In` + `<Prev`/`Next>` + `SHIFT+F4`）、`([{}])` 栈补全与 125 条 `CalcCatalog`。② **全局 12px 字体基线对齐与移除旧版栅格 `Exist` 图标**：排查 `vgafont.c`（`orp_Ascii_6x12` 大写行 `3..9`、中心 `6.0`）与 `ui_hanzi12.c`（全 176 字第 11 行为空、行 `0..10` 偏高 `1 px`），在 `UICore.h` 将 `draw_char_GBK12()` 字模下移 `1 px` 使中英 12px 视觉中心严丝合缝于 `6.0`，同步修正桌面/文件/`Calc`/`Plot`/`Table`/`Storage` 顶栏（`y=0`，使 `"Apps"`/`"Calc"`/`"应用"` 与 `"RAD"`/`"4.2V"`/`"22:31"` 同轴对齐）、底部软键栏（`y=UI_SOFTKEY_Y+1`）、主屏 `Calc` Hero 与均分 `6 px` 间距 2×2 瓷砖、文件列表、设置页（对齐开关与时钟编辑胶囊）、`CalcMenu`/`Plot Analysis` 弹出菜单行高（`12→13 px` 杜绝汉字触框）及 `ExistOS CAS` 欢迎卡；彻底删除老旧模糊栅格 `System/graphics/ExistOSlogo.h` 与 `OSLoader/Include/logo.h`（节省 2×1,250 B `.rodata` 并扩大 `OSLoader` SRAM 堆 +4 KB），在 `Info`、`Shutdown` 与 `OSLoader` 引导/恢复屏改为纯矢量计算器标志、`IEC` 电源图标与极简居中排版/进度条。 |
| **CAS 输出安全与 2D 缓存优化（已验证）** | **确保 Giac CAS 语义回传安全并修复 `list[]`/`set[]`/`matrix[]`/`oo`/`∠` 排版与历史重绘分配**：① `CalcEngine` 保持原始 `list[...]` / `matrix[...]` / `set[...]` / `poly1[...]` / `oo` / `-oo` 语义完整（保证 `CopyR`、`SHIFT+ENTER` 及 `/calc_vars.txt` 重载时 `+oo` 不变成 `unsigned_inf`、`set[...]` 不变成 `xcas_mode=0` `{...}` 语句块）；新增 `formatGiacSafe()` 将极坐标复数（`_CPLX` / `_VECT` 嵌套）输出为 Giac 原生可解析的 `polar_complex(r,theta)`，并在 `calcNormalizeMathUtf8()` 中保留 `∠`/`∡`（映射为 `polar` 角分隔符）与 4 字节 UTF-8 虚数 `𝐢`（映射为 `i`），不再静默丢弃。② `CalcPretty` 支持词边界识别 `oo`（`∞`）、`list[`（`allow_matrix=false`，保留多元求解元组列表分隔逗号）、`matrix[`（2D `NK_MATRIX`）、`set[` / `set[ ]`（`{}` / `{ }`）、`polar_complex(r,theta)`（6×10 `∠` 字模）、`NK_INDEX` 无缝后缀下标（`poly1[...]`、`seq[...]`、`a[0]`）与顶层逗号序列 `,`，并复用单块按需堆分配的 `PrettyCtx` 缓冲（退出 `Calc` 时 `calcPrettyReleaseCache()` 释放）。③ `CalcApp` 为每条历史卡片缓存 `CalcHistCardLayout`（按 `layout_valid` 与 `layout_inner_w` 失效），消除重绘/滚动时的重复解析与 4.2 KB `malloc/free` 抖动。宿主机 ASan/UBSan 双套件与 GCC 10.3.1/14.2.1 交叉构建通过，`__HEAP_START = 0x020174C0`。 |
| **Phase 5（已验证编译/单测与真机热修复）** | **全栈深度性能优化（Fast SVC SWI + 混合分页 MMU + 流式双缓冲 LCDIF DMA + ARM 热路径/VROM 聚类 + 1D/极坐标输出补齐）**：① **原位 SVC 快路径**：新增 `mmu_is_user_range_mapped()` 与 ARM 模式 `llapi_try_fast_swi_in_svc()`，将 `LL_SWI_ENABLE_IRQ`（消除每次 `malloc`/`free` 触发的 4 次 OSLoader 上下文切换）、`GET_CONTEXT`/`SET_CONTEXT`/`RESTORE_CONTEXT`（L2 驻留校验 + 缺页安全回退 `LLAPI_Task`）及 `SWI 0`/`0xAC` 全部原位完成，100% 兼容原有 SWI ABI；同步移除 `MTD_Task` 与 `waitIRQ` 中默认 `'S'` 模式触发的 10× 降频陷阱。② **混合 ARMv5 MMU 与 O(1) 缓存区 VM**：VROM 6 段改 **4 KB Coarse L2**（回收 **18 KB** 页表 SRAM，直接 GPMI DMA 零拷贝读入 2×2 KB、4× TLB 覆盖、固定钉住首 16 KB 超热核），VRAM 保留 **1 KB Fine L2** 并扩至 **`76 KB`**（`TOTAL_MEM_PAGE = 336`：`128 KB VROM + 76 KB VRAM + 132 KB ZRAM = 396 KB` 逻辑 RAM）；新增 O(1) 直接索引表 `VromVaToCache`/`VramVaToCache`、`.cached_bss` 1 KB `zram_staging_buf` 缓存中转 MiniLZO、VRAM Clock 二手机会置换；`vmmgr`/`vmmgr_mmu`/`minilzo` 切 `-marm -O2/-O3`。③ **流式乒乓 LCDIF DMA 与实机死锁修复**：重写 `portDispFlushAreaBuf4bpp()`（`-marm -O2`）为单次 `0x2A/0x2B/0x2C` 窗口 + 3 像素列对齐零 `0x2E` 读改写 + 双缓冲 `lineBuffers[2][288]` 乒乓 DMA 与查表成对解包；**真机排查修复**：首刷时发现行间仅等 APBH DMA 完成会在 `TXFIFO_EMPTY == 0` / `HW_LCDIF_CTRL.B.RUN == 1` 期间覆盖写 `HW_LCDIF_CTRL`，导致第 0 行后 APBH CH0 永久死锁停在引导页，现已将 `LCDIF_checkSendFinish()` 补齐 `HW_LCDIF_CTRL.B.RUN == 0U`、行间改为统一等待 `LCDIF_WaitIdleFast()`（DMA + TXFIFO + `RUN == 0`）并新增超时自恢复 `LCDIF_RecoverStall()`。④ **System 热路径 ARM `-O2` 与 VROM 三层聚类**：`SysIRQ`/FreeRTOS/`newlib_stub`/`CalcPretty` 切 `-marm -O2`、`CalcEngine::evalRpnAt()` 切 ARM `-O2`；`sys_ld.script` 将内核/软浮点精确聚类在首 16 KB 钉住区（实证 `IRQ_ISR`/`SWI_ISR`/`SysIRQ_Handler`/`xTaskIncrementTick`/`vTaskSwitchContext`/`__malloc_lock`/`__aeabi_dmul` 全落 `0x00100000..0x00103FFF`）。⑤ **CAS 输出收尾**：`formatGiacSafe()` 改用 `rewritePolarComplex()`（经 `giac::at_polar_complex` 递归覆盖 `_CPLX`/`_VECT`/`_SYMB`），新增零堆 `calcFormatPlainDisplay()` 接入 1D 历史/`CalcPretty` 回退/`VARS` 预览。宿主机 ASan/UBSan 14+22 项单测与 GCC 10.3.1/14.2.1 双工具链全通过，`rom.elf` `__HEAP_START = 0x00077000`（GCC 14 为 `0x00076000`）、`sys.elf` `__HEAP_START = 0x020174C0`（`0 B` 静态 RAM 增量）。 |
| **Phase 6（已完成真机刷写与 CDC 复位遥测）** | **Giac 源码裁剪重编与安全适度超频**：从源码构建 `tommath_hp39` 与裁剪 9 模块后的 `giac_cas`，断链无用 `libgmp.libcpp` 与预编译归档；修正 Giac 源码层 `identificateur.cc`/`global.cc`/`gen.cc`/`rpn.cc` 输出根因（`pi`、`python_compat=0`、`polar_complex`）；`--stub-group-size=65536` 局部化跨模式跳板；`POWER_VDDD_TARGET_MV=1475 mV` + `CPUFRAC=20`（`432 MHz` CPU / `216 MHz` HCLK）；2026-12-11 联合刷入 HP 39gII 真机并实测 `432 MHz / 216 MHz`、`Core Temp 26–27 C`、`Flash ECC 0`、`PWD_BATTCHRG 1`、`RO=1`（见 [加固指南 §6.1](HARDENING_GUIDE.md#61-2026-12-11-真机刷写与复位冒烟phase-7)）。 |
| **Phase 7（已完成真机双刷与 CDC 复位遥测）** | **根治符号计算 VROM 抖动 + 零 SWI 堆解锁 + 热微核 ARM / 紧凑 Giac Thumb 混编**：针对 Phase 5/6 实机反馈“部分符号计算反而变慢”，定位两大真因：① 4 KB Coarse VROM 将可驱逐槽位从 128 压至 28 槽（FIFO、每次缺页串行读 2×2 KB NAND）在分散调用图上严重抖动；② 大体积 `giac_cas` 切 ARM 膨胀 `+500 KB` 加剧 128 KB VROM 与 16 KB I-Cache 压力。现已完成四项根治改造：① **1 KB Fine L2 VROM + 10 KB 独占 L2 Victim/预取缓存**：`VM_ROM_SIZE` 收缩为 `4 MB`（4 段 Fine L2）、`VROM_PAGE_SIZE=1024U` 恢复 **128 × 1 KB** L1 槽位（首 16 KB 钉住 + 112 可驱逐槽）并新增 `.cached_bss` **`10 KB`（10 × 1 KB）独占 LRU L2 Victim + 2 KB 同页另一半（`page_va ^ 1024`）预取缓存**（片上可同时驻留 **138 个独立 1 KB 代码页**，冷缺页仅 1 次单页 2 KB 直接 GPMI DMA 读入非缓存 `vrom_dma_buf[2048]`）；同步将 `NUM_CACHEPAGE_VRAM=68U`、`ZRAM=112 KB`（`336 KB` 片上逻辑 RAM，~`241.7 KB` 连续动态堆），并修复 `OSLoader/start.c` 中 `vMainThread_thumb_entry()` `setCPUDivider(2)` 覆盖 `System` 432 MHz 时钟的竞态。② **零 SWI 堆解锁**：在 `tasks.c`（Tier 1 ARM `-O2`）新增 `vTaskResumeAllFast()` 并接入 `newlib_stub.c` `__malloc_unlock()`，配合 `prvSchedulerEffectivelySuspended()` 在 ~99.9%+ 堆分配中完全跳过 SVC 临界区，同时保持重检/回退窗口内的 tick 与上下文切换安全，仅在窗口内发生节拍/唤醒竞态时回退完整 `xTaskResumeAll()`。③ **紧凑 Thumb `-Os` `giac_cas` + 热微核 ARM `-O2`**：将全部 40 个裁剪后 `giac_cas` 模块与 `calc_engine`（保留 `CalcEngine::evalRpnAt` 显式 ARM `-O2`）切回 `-Os -mthumb -mthumb-interwork`（`.text` 立减 **`-515 KB`**），保留 `tommath_hp39`（119 `.c`）、`SysIRQ`/`newlib_stub`/FreeRTOS/`CalcPretty` 为 `-marm -O2`，并在 `sys_ld.script` 将 `vmROM` 设为 `4M` 且把 `libtommath_hp39` 提升至 Tier 2 紧随 `ui_hanzi12`。④ 宿主机 ASan/UBSan（`5/5` VROM L1+L2、`4/4` `vTaskResumeAllFast`、`14/14`+`22/22`+`31/31` CAS/排版）与 GCC 10.3.1/14.2.1 双工具链全通过，`OSLoader.sb = 98,304 B`（`__HEAP_START = 0x00076000`，`36.31 KB` 堆）、`ExistOS.sys = 3,658,332 B`（`3.49 MiB`，4 MB 内余 `536 KB`，`__HEAP_START = 0x02017910`），并于 2026-12-11 完成 HP 39gII 真机单会话双刷与复位 CDC 遥测验收（`432 MHz / 216 MHz`、`Core Temp 28 C`、`Free PhyMem 18,696 B`、`Flash ECC 0`、`PWD_BATTCHRG 1`、`RO=1`，见 [加固指南 §6.1](HARDENING_GUIDE.md#61-2026-12-11-真机刷写与复位冒烟phase-7)）。 |
| **原生 2D 通用方程绘图补齐（已编译/宿主机 ASan 验证，待真机实测）** | **在不引入 Giac `plotimplicit` 巨型 2D `vector` 网格碎片的前提下补齐 `F(x,y)=G(x,y)` 通用方程绘图**：① 新增 [CalcPlotRpn.h](System/applications/user/calc/CalcPlotRpn.h)，`preparePlotEquation()` 自动识别显式（`f(x)`、`y=RHS` 且 RHS 不含独立 `y` → 零回退保持 `<2 ms` 256 列极速路径）与通用方程（`LHS=RHS` / 含独立 `y` 隐式式 → 归一为 `(LHS)-(RHS)=0` 并扩充 `OP_VAR_Y`）。② 实现流式单行缓存在内（旧版栈帧 `1,176 B`，本轮已迁移至 `CalcEval`）的 **ARM `-O2` 二级自适应 Marching Squares（`64×24` 粗网格 → 活跃 `4×4 px` 细分 `2×2 px` 子格）**：自带格心鞍点消歧（Case 5/10）、局部 `NaN` 定义域边界二分、网格零值线保持，以及**边中点极点跳变过滤**（`|fm| > 1.6·min(|fa|,|fb|)` 抑制 `y=tan(x)`/`1/x` 渐近线误连）；`CalcPlotData` 内嵌 `3,136 B` 1-bit 位图（`implicit_bits`，按需 32-bit 跳过空字 + 方向性 2 px 加粗绘制 `f1`），不含不支持算符时自动回退至 Giac `32×12` 二维采样（`ON/C` 可中断）。③ 补全交互闭环：`f1/f2` 编辑器 `F3/F4` 软键一键输入 `y` / `=`；`Trace` 沿列扫描分支并用 `16` 步二分精修 `y`（无 `f2` 时 `UP/DOWN` 切换上下分支）；`Pan`/`Auto`/`1:1` 重绘自动刷新隐式位图；`Root` 支持求解 `F(x,0)=0`；`NUM` 对方程槽位显示 `eq`。 |
| **根式矩阵 `rref` 崩溃/泄漏根治 + 2D 矩阵布局 + `Auto↔1:1` 刷新修复（已验证）** | ① **根治含根号矩阵 `rref` 极慢、卡死与崩溃**：修复 `ALLOCSMALL && IMMEDIATE_VECTOR`（ARM32 启用）下 `gen.cc` `delete_ref_vecteur()` 仅调用 `imvector::clear()` 却未释放 `_begin_immediate_vect`（宿主机 LeakSanitizer 实测单次 4×5 3 根号 `rref` 泄漏 `~1.42 MB` → 现 `0 B`）及 `exact_div()` 堆漏 `polynome`；防护 `mrref_impl` 等处因 `>=4` 独立根号超 `MAX_COMMON_ALG_EXT_ORDER_SIZE=16` 返回错误串时的空 `_VECTptr` 解引用并安全回退 `RREF_GAUSS_JORDAN`（数值预筛 + 有界 `normal` 零主元判定）；`factor_shared_int_sqrts()` 按互素基分解 `sqrt(6)/sqrt(10)/sqrt(15)` 等合数根式、`divide_pivots_in_field()` 在 `_EXT` 域内完成枢轴归一化；为 `rref`/`common_EXT`/`common_minimal_POLY`/`Tsqff_char0`/`TDivRem`/`TDivRem1`/`ducos_e1`/`subresultant`/`egcdpsr`/`cantor_zassenhaus`/`subst`/`proot` 补齐 `control_c()` 轮询与中断边界安全防护（宿主机 `15×47` 异步 `SIGALRM` 中断扫频、LSan、12 项边界与 10 项微基准全部通过）。② **2D 矩阵历史显示完整性**：`CalcPretty` 对 `>=3` 行矩阵收紧行距 `2 px` 与括号留白 `+2 px`；`CalcApp` 对高 2D 结果（`rb.height > 34`）采用紧凑 `10 px` 单行输入头并将卡片上限延展至 `77 px`（结果区最高 `63 px`），实测 `3×3`/`4×4` 及 `3×3` 分式根号矩阵完整显示无裁切。③ **`KEY_F4` 二次切换 `Auto → 1:1` 消失修复**：返回 `1:1`（`st->plot_y_fitted`）及进入 `Auto` 含隐式 `f2` 时显式调用 `resamplePlot(st, false)`，消除隐式曲线因 Y 区间失配而空白直到缩放才复现的问题。④ **GCC 10.3.1 验证**：`ExistOS.sys = 3,687,044 B`（签名 `311f46c8`，`__HEAP_START = 0x02017910` 未增静态 RAM），待真机刷写实测。 |
| **低电开机自适应 DVFS 与欠压保护 + RTC 关机保时修复（已通过双工具链构建，待真机实测）** | **历史低电与时钟修复，后续 RTC 超时与晶振处理见 §2.7，真机待验**：① **三档自适应 DVFS + 平滑步进升压**：`stmp_power.c` 新增 `HIGH`（`432 MHz / 1475 mV`，USB 5V 或 `>=1220 mV`）、`MID`（`288 MHz / 1375 mV`，`1080..1219 mV`）、`LOW`（`144 MHz / 1300 mV`，`<1080 mV`）三档（带 `1180/1050 mV` 降档与 `1130/1260 mV` 升档迟滞），`VDDD` 按 `+25 mV / 100 µs` 分步爬升（爬升期间临时屏蔽 `ENIRQ_VDDD_BO` 防电容充电误触发）并重算匹配 `DCFUNCV`、`BO_OFFSET=4`（100 mV 预警），严格遵守降频→降压、升压→200 µs 稳定与无 BO 校验→升频顺序。② **开机中频护航与集中式分频下限**：`stmp_clkctrl.c` 在 `setCPUDivider_locked()` 内统一强制 `max(1, boot_floor, power_floor, brownout_floor)`，引导期间（FTL + ST7586S 8× 电荷泵上电 + System 启动 + 1 s 稳态）保持 `DIV_CPU >= 2`（216/144 MHz）。③ **欠压中断即时降频 + 无锁序列号竞态修复 + 安全低电关机**：`VDDD/VDDIO/VDDA/BATT` 欠压中断内 `<2 µs` 拉高 `DIV_CPU`（`2→3→4`）；`portPowerService100ms()` 改用单调递增 `g_pwr_bo_seq` 并先清 `g_pwr_5v_change_pending`（带内存屏障）再采样 5V 状态，彻底消除 ISR-任务竞态；5 s 冷却恢复重武装 `*_BO` 中断，深度欠压或无 5V 连续 `<880 mV` 自动 `FTL_Sync()` 并安全关机。④ **RTC 关机保时修复与诊断**：移除 `stmp_board.c` `RTC_Init()` 开机强行脉冲 `SFTRST=1`（改为仅释放 `SFTRST`/`CLKGATE` 并等待就绪）；`stmp_rtc.c` 将跨时钟域同步超时由 `100000U` 空循环改为硬件微秒 `50 ms`（避免 432 MHz 下提前超时丢弃 `XTAL32KHZ_PWRUP`/`CLOCKSOURCE` 或 `rtc_set_seconds`），`portRTC_init()` 先等 `STALE_REGS==0` 且幂等更新 `PERSISTENT0`（显式清 `XTAL32_FREQ`/`XTAL24MHZ_PWRUP`/`AUTO_RESTART`），`portBoardPowerOff()` 断电前调用 `rtc_sync_before_poweroff()` 等待 `NEW_REGS==0`；`printTaskList()` 新增 `RTC:... STAT:... P0:...` 便于真机区分硬件断电与软件配置。⑤ **电池采样与 USB 5V 热拔出修复**：`battery_mon_step()` 无条件刷新 `portLRADCConvCh(7, 2)`，USB 5V 拔出立即清 `DISABLE_FET=0`、置 `ENABLE_DCDC=1` 并临时 `DIV_CPU>=2`。GCC 10.3.1 `rom.elf` `__HEAP_START = 0x00077000`（`32.31 KiB` 堆，0 软浮点），GCC 14.2.1 `__HEAP_START = 0x00077000`（`32.31 KiB` 堆，0 软浮点）。 |

### 明确的范围约束（交接须知）
- **暂不启用/重构模块**：`System/emu48`、`System/gb`、`clockman.c` 保持禁用状态，未纳入本次变更。
- **USB 充电安全策略**：默认编译选项 `EXISTOS_ENABLE_USB_CHARGING=OFF`（`CONFIG_ENABLE_USB_CHARGING=0`），防止用户装入碱性电池时误充；仅在显式 `-DEXISTOS_ENABLE_USB_CHARGING=ON` 时编译启用，且保持硬件保护逻辑完整。
- **源码构建与工作目录清理说明**：自 Phase 6 起 `System/CMakeLists.txt` 直接从 `Libs/src/khicas`（裁剪 9 个无用模块）与 `Libs/src/libtommath-0.39` 源码编译 `giac_cas` 与 `tommath_hp39` 并静态链接（`HP39` 模式下自动生效 `input_parser.cc` 的 `YYINITDEPTH=200`）；已彻底清理不再使用的历史预编译归档 `Libs/libcas.libcpp`/`libgmp.libcpp`/`libtommath.libcpp`、未使用的 `Libs/src/gmp-6.1.2/` 源码树（仅保留 `Libs/src/gmp/include/` 头文件）、无用的 `tools/sys_signer/libelf/`、废弃的 `libkcasgui.libcpp`/`libgiac.libcpp`/`libmpy.libc`、`System/KLib/`、`System/disable/`、旧 `Libs/src/micropython-master/`、空 `fonts/` 目录以及旧版 `build/dot-opt4..36` 与过时顶层构建目录（`build/` 当前仅保留实机验收的 `build/dot-opt37/`），并已在 `System/third_party/micropython/` 与 `System/applications/user/python/` 独立接入洁净的 **MicroPython 1.28.0 embed (`MIT`)**；`tools/edb-unix` 内置为常规源码目录。

---

## 2. 内存架构与长期运行稳定性审计结论

### 2.1 SRAM 与虚拟内存布局（GCC 10.3.1 发布基线）

- **OSLoader（512 KB 物理 SRAM，含 Phase 7 1 KB Fine L2 VROM + 10 KB 独占 L2 缓存、低电自适应 DVFS/欠压保护与 RTC 关机保时修复）**：
  - `rom.elf`（GCC 10.3.1）为 `98,759 / 2,024 / 386,640 B`（text / data / bss），`OSLoader.sb` 为 `101,008 B`，`__HEAP_START = 0x00077000`（`32.31 KiB` 运行时堆，`HEAP_END = 0x0007F140`），零软浮点；GCC 14.2.1 为 `96,974 / 2,008 / 388,440 B`（`OSLoader.sb = 99,216 B`，`__HEAP_START = 0x00077000`，`32.31 KiB` 运行时堆）。真机验收需复测空闲物理堆低水位、低电量冷启动稳态与电池在位关机 RTC 保持。
  - Seg-0 缓存布局（Coarse L2 4 KB 页）：`.text` 与 `.cached_bss`（`ZRAM` / `MiniLZO` / `zram_staging_buf` / `10 KB` 独占 L2 VROM Victim+预取缓存 / O(1) `VromVaToCache` & `VramVaToCache` / VM 元数据）启用 `C=1, B=1`；`.rodata`/`.data`/常规 `.bss`（含 32 B 对齐的 2 KiB `vm_dma_buf`）/DMA 缓冲/`CachePageTotal`/`mmu_tables`/堆保持 `C=0, B=0`。
  - 4 MB Fine L2 VROM + 10 KB 独占 L2 缓存与 `TOTAL_MEM_PAGE = 308` 内存池：`VM_ROM_SIZE` 精确匹配 4 MB（4 段 1 KB Fine L2 = 16 KB + VRAM 1 段 1 KB Fine L2 = 4 KB + Seg-0 = 1 KB），主缓冲池为 **`128 KB VROM L1（128×1 KB，首 16 KB 固定钉住 + 112 可驱逐槽）` + `10 KB .cached_bss 独占 L2 Victim/预取缓存（10×1 KB，单次 2 KB 直接 GPMI DMA 预取同页另一半，共 138 个独立 1 KB 代码页驻留片上）` + `68 KB VRAM（68×1 KB，Clock 二手机会置换）` + `112 KB ZRAM`** → 向 `System` 提供 **`336 KB` 片上逻辑 RAM**（开启 Flash Swap 后总上限为 1 MiB）。
- **System（虚拟内存 `0x02000000` 起，当前 GCC 10.3.1 发布基线）**：
  - `0x02000000..0x02006FFF`（28 KB）：Giac 固定快速小块分配表 `tab16` / `tab24` / `tab32`（由 `CasStubs.cpp` 中 `giac_ensure_slab_init()` 幂等初始化；原 4 KB `screen_1bpp` 已彻底回收）。
  - `0x02007000..0x02015F98` 含 1,492 B `.data`、4 B 对齐与 59,840 B `.bss`。主要对象如下。
    - `g_cas_stack`（`0x02007810`）：28 KiB 静态栈，CalcEval 和 Python 互斥借用。
    - `g_ui_framebuffer`（`0x0200E8D0`）：**15.88 KB**（`16,256 B`，`256 × 127` 4bpp 打包 16 级灰阶帧缓冲，空间与 VRAM 占用减半，配合 2D 脏矩形刷屏）。
  - `0x02015F98..0x02016F98`：4 KiB 系统异常/IRQ/SVC 栈，另留 8 B 对齐。
  - `0x02016FA0..0x02054000`：连续逻辑堆上限约 244.1 KiB。GCC 14.2.1 下 `__HEAP_START = 0x02017050`，详见加固指南 §4.3。

### 2.2 早期原生 Calc 的真机遥测

早期 312 KiB 逻辑 RAM、104 KiB ZRAM、40 KiB CalcEval 栈的构建，在 HP 39gII 上运行了 16 分钟以上，覆盖符号计算、绘图、桌面与设置。下表为当时通过 `/dev/ttyACM0` 采集的结果。

| 指标 | 实机稳态实测值 | 评估 |
| :--- | :--- | :--- |
| 桌面动态堆占用 (`Allocate MEM`) | `19 / 312 KB` | 极低，退出 `Calc` 后自动回落 |
| `Calc` 运行期动态堆占用 (`Allocate MEM`) | `33 / 312 KB`（含 `~13.5 KB` `CalcState` + Giac 上下文） | 持续稳态不漂移，片上动态堆余量 **`~121 KB`** |
| `SRAM Heap Pre-allocated` (`_sbrk` 水位) | `38 KB`（持续平坦无上涨） | 采样期间水位保持稳定 |
| `Swap Heap Pre-allocated` | `0 KB` | 完全无需触发 Flash 交换 |
| ZRAM 物理占用 | `27 / 104 KB`（压缩率 `0.38`） | 仅占用 26%，裕量充裕 |
| `UICore` 任务栈最低余量 | `747 / 1024 words`（约 `3.0 KB` 空闲） | 当次操作最低余量约 3 KiB |
| `CalcEval` 任务栈最低余量 | `10,150 / 10,240 words`（仅用 ~360 B 基础栈，解析峰值 ~2.4 KB） | 较 `YYINITDEPTH=4000` 时代拥有 **10 倍以上余量** |
| NAND ECC 错误 | `Flash ECC Count: 0` / `FATAL: 0` | 闪存健康无错误 |

### 2.3 早期版本的运行优化
1. **空闲光标闪烁导致 VRAM 缺页率偏高（已修复）**：
   - 实机遥测发现 `Calc` 空闲静置时 `VRAM PageFault` 每 30 秒增加约 +612 次；定位为 500 ms 光标闪烁触发全屏 `renderScreen()`（重绘全部 127 行 / 9 个 4 KB VRAM 页）。
   - 已改为仅局部重绘 16 行编辑框（`drawEditorBox()`，仅 1–2 个热页），空闲 LCD DMA 带宽与功耗下降 **8 倍**，空闲 VRAM 缺页趋近于 `0`。
2. **极端碎片下 `Calc` 入口触发致命 OOM 钩子（已修复）**：
   - `RunNativeCalc()` 与历史读写原先调用 `pvPortMalloc()`（分配失败会触发 `vApplicationMallocFailedHook()` 直接锁死到 OOM 屏）；`CalcEngine` 原先使用普通 `new giac::context()`。
   - 已全部改为线程安全的非致命 `malloc`/`free` 及 `new (std::nothrow)`，避免直接触发分配失败钩子。后台初始化失败后的任务收尾见 §2.4。
3. **跨应用切换与泄漏边界验证**：
   - `Calc` 正常退出时停止求值任务、以双槽保存历史并释放 `CalcState`。文件校验及恢复路径见 §2.4。
   - `Files` 与文本预览器离开页面时全量释放；`Term` 仅分配固定 ~616 B `SimpShell` 结构体无动态增长。
   - **超大符号对象**：若用户在单次 `Calc` 会话中刻意构造超大符号对象（如 `expand((x+y+z)^20)` 或 `10000!`），可按 `ON/C` 立即中断，或按 `F5: Menu -> Restart CAS` 一键重置上下文释放堆内存；如需常态处理超大符号表达式，可在 `F5 Set -> Memory Swap` 开启 Flash 交换，将虚拟 RAM 总上限提高至 1 MiB。

### 2.4 Calc 复核修复与验证

| 修复 | 当前行为 |
| :--- | :--- |
| 自然排版的任务栈 | 语法递归计数和排版树深各限制为 12。超限公式使用可横向平移的文本显示。GCC 10.3.1 的 ARM 测量、绘制栈帧分别为 48 B 和 120 B。 |
| CAS 任务退出 | 工作任务在释放 Giac、文件等资源后发出完成信号。UI 统一删除任务并释放静态栈。异步初始化分配失败时显示 `CAS unavailable` 并返回桌面。 |
| 变量和历史保存 | `/calc_vars.txt` 与 `/calc_vars.bak`、`/calc_history.txt` 与 `/calc_history.bak` 分别交替保存。记录头保存代次和 CRC32，加载时选择最新的有效记录。支持读取旧版纯文本，旧版 `.tmp` 仅作恢复来源。备份时保留同一组的两个文件。 |
| 自然排版的完整性 | 最多八列的规则矩阵使用二维矩阵排版。更宽或不等长的矩阵使用可平移的完整列表。三参数积分及字符串进制转换保留函数调用的全部参数。 |
| 绘图求根和交点 | CAS 工作任务使用 RPN 或 Giac 直接求值，候选点通过有限值和残差检查后才显示。 |
| 化简和 `ans` | `ans` 取当前 CAS 会话的最后一个有效结果。超过 256 个树节点的结果报告 `Result too large` 并清空续算值，重启 CAS 也会清空续算值。 |

- 宿主机回归覆盖普通分式、幂、积分和宽矩阵的显示，以及平坦函数、边界根、极点和跳跃点的求根行为。文件故障注入检查了 325 个短写位置及读、同步、关闭失败。
- ARM926 QEMU 使用项目自带的 Giac 和实际 Calc 求值代码，确认 `x+x → 2*x`、`int(sqrt(1-x^2),x,0,1) → 1/4*pi`、分数续算、256/257 节点边界和 Giac 绘图求根。模拟 FreeRTOS 调度检查了初始化内存不足、重复停止、初始化期间停止与静态栈重入。
- 历史版本已完成真机 NAND 刷写和复位冒烟。LCD、按键、断电冷启动与 Calc 交互待验收。[构建结果](HARDENING_GUIDE.md#43-工具链实测对照gcc-1031-vs-gcc-1421)

### 2.5 Calc 交互、绘图与文件浏览复核

| 路径 | 行为变化 |
| :--- | :--- |
| 编辑与历史 | 后台结果到达时保留用户后来编辑的内容。历史保留最多 191 字节的输入。`F<>D` 仅临时查看最近有效结果的另一种表示，不重算、不改模式、`ans` 或历史正文，旧卡不能切换。旧格式记录仍可打开。普通文本结果直接排版，浏览时每张卡片只测量一次。 |
| 绘图与 `NUM` | 四个槽分别排队，平移、缩放和角度变化后只显示与当前设置一致的样本。每个槽在 `SYMB` 中独立编辑，`ENTER` 或 `F5` 保存当前槽。RPN 表值在指定横坐标直接计算，Giac 采样的插值标为 `~`，采样窗之外为 `--`。Auto-Y 对有限样本排序，合并启用的显式曲线范围。 |
| 存储与 Files | Calc 快照校验时逐字节比较已有内容，内容未变化时跳过写盘。Files 用单个有界缓冲保存当前路径，过长路径和读写失败会显示提示。FatFs 长文件名工作区或预览分配失败时返回错误。递归删除在操作前拒绝超过 255 字节的目录路径。 |

宿主机回归覆盖历史格式兼容、20 条满长度记录、后台编辑保留、双槽短写和空快照、曲线切窗与取消、`NUM` 插值、Auto-Y 内存不足、Files 长路径和预览错误释放。ARM926 模拟使用项目自带 Giac，覆盖 `1/3`、`sqrt(2)` 和 `pi/4` 的两种显示，并重跑 §2.4 的化简、续算和任务退出检查。

### 2.6 Calc 输出安全与 2D 排版/缓存优化验证

- **根因定位（`list[...]` 与容器语法）**：[CalcEngine.cpp](System/applications/user/calc/CalcEngine.cpp) 已设置 `python_compat(0, ctx)`；`csolve` / `solve` 输出 `list[...]`、`matrix[...]`、`set[...]`、`poly1[...]`、`oo`/`-oo` 均来自原预编译 `libcas.libcpp` 中 `giac::os_shell = true` 与 `-DKHICAS` 默认格式，而非 Python 模式。直接切换 `os_shell=false` 会连带使虚数单位变为 4 字节 UTF-8 `"𝐢"`、科学计数法变为 `*10^`；而在存储层剥离 `set[...]`/`oo` 会破坏 `CopyR` 或 `/calc_vars.txt` 回传语义（`xcas_mode=0` 下 `{...}` 为语句块而非集合，`infinity` 为 `unsigned_inf` 而非 `oo` `plus_inf`）。
- **验证方式**：宿主机 `g++ -Wall -Wextra -Werror -fsanitize=address,undefined` 回归覆盖 `CalcPretty.cpp` 全部既有 39+7+5 用例与新增用例：`list[-i,i]`/`list[]`/`list[[1,1],[-1,-1]]`/`matrix[[1,2],[3,4]]`/`set[1,2]`/`set[ ]`/`poly1[1,0,1]`/`a[0]^2`/`2[1,2]`/`oo`/`-oo`/`int(exp(-x^2),x,-oo,oo)`/`polar_complex(2,pi/4)`/`2|_pi/4`/顶层逗号序列、`"floor(3.5)"`/`"bool(x)"`/`"my_list[0]"` 防误判、以及多轮 `PrettyCtx` 复用与 `calcPrettyReleaseCache()` 释放后重入（无内存泄漏/UB）；GCC 10.3.1 与 GCC 14.2.1 双工具链 `EXISTOS_ENABLE_USB_CHARGING=OFF` 全量编译与 `sbtoelf`/`nm`/`objdump` 二进制核对全通过。待上真机实测 UI/Calc 交互。

<a id="27-2026-12-12-性能复核与回归"></a>
### 2.7 2026-12-12 ~ 2026-12-13 性能复核与功能演进（opt4..opt38）

<a id="opt38"></a>
#### 2026-12-13 · opt38 候选：F<>D 固定原式排版，复用同一座公式缓存

- 实际按键输入 `rref([sqrt(3),sqrt(2),1],[1,2,3])`：opt37 的 `measureHistCard` 遇结果高度 >34 就放弃自然输入。精确结果高 49、小数高 23，F3 重新测量，于是同一行原式跟着跳。实际小号原式高 11，连同较高结果与边距仅 68/77 px。现按两种答案中较高者和实际输入宽高一次决定布局；两种顺序均可。旧卡不留备用几何；滚动后、弹窗或混合脏位仍完整刷新，单次切换只刷结果带。修复 Both 页分隔线边缘随结果翻动、长输入配短结果滚不到尾端。求值、复制文本、Ans、设置和磁盘格式不变。
- [CalcPretty](System/applications/user/calc/CalcPretty.cpp) 在现有 192 槽内最多保留四棵小树与各自的完整文本副本；按字号和全文命中，不借历史环或工作线程指针。装不下就清空重试一次，单式仍可用满 192 槽；长度仅作淘汰提示。20 张卡的布局从每张 48 B 缩到 12 B，只有当前备用结果另占 8 B。ARM 状态分配 27,808→27,096 B，公式区 4,244→4,264 B，两项合计净减 692 B，并非整机峰值。4bpp `fillBand` 保留边缘半字节和裁剪，异常对齐回退。
- [双版按键回放](tests/arm/stable_card.py)：`PYTHONPATH=/tmp/hp39-sim python3 -B tests/arm/stable_card.py --baseline build/dot-opt38/evidence/opt37-10.elf build/dot-opt38/evidence/opt38-10.elf`；另一套把两个 `-10` 换成 `-14`。每套 392 帧同摘要 `bc73528e80fbd1dc`，71 个非目标对照帧与基线一致。下表为实际键路的 **ARM926 模拟执行块**，不是实机时间；首算含 ENTER、两次轮询与首绘。

|路径|GCC 10.3.1：opt37→opt38|GCC 14.2.1：opt37→opt38|
|---|---:|---:|
|上述 RREF 首算|252,876→255,723|256,970→259,879|
|同式连续 F3 ×8|122,668→42,880|124,044→41,680|
|1/3 连续 F3 ×8|34,352→9,424|35,000→8,800|
|5×5 三对角逆矩阵 F3 ×8|175,112→72,932|176,008→71,044|
|6×6 同类逆矩阵 F3 ×8（两树无法共存）|234,540→210,177|236,052→211,653|
|2D 历史横移 12 步|55,524→40,974|56,188→42,028|
|普通编辑 30 键|13,230→13,290|12,900→12,870|

- 典型 RREF 八次切换 LCD 提交面积 161,792→101,592 px；代价是首算约 +1.1%，所测稠密 5×5 首算约 +2.1%。9 组宿主 ASan/UBSan/LSan：4,096 次冷热排版对照、23,142 个带状裁剪、1,040 次冷绘与增量对照（含 304 次切换）。两版各 48 项 ARM：根式/Ans/复制/历史 424 帧，∞ 等符号 213 帧不变；93 个 CAS 输出相同，2 KiB 读取模型 47,474→47,327 / 44,495→44,923。静态 RAM 和堆起点不变，SYS 增 2,080 / 2,088 B。未刷机；[候选校验与基线来源](RELEASE_CANDIDATE.md#opt38)。

#### 2026-12-13 · opt37：无穷号不再缺右边，修复同路径字形与量框

- [CalcPretty](System/applications/user/calc/CalcPretty.cpp) 旧 ∞ 右边三点存在 `0x92` 的 bit 1，排版和绘制却只取高 6 位。现仅 ∞ 共用 7 列测绘宽度，其余 19 种仍为 6 列；补齐 `inf` 的行内识别。小号字单元自基线 −6 开始，按墨迹使用第 1–8 或 2–9 行；β 用单独 8 行，恢复 θ/δ/Δ/λ 等顶部与 μ 下伸。求和、连乘与极限下标按共同基线分别取最大上伸及下伸，避免 `sum(x,x_1,x^4,oo)` 一类组合截去下沿。未改 Giac、精度、历史或复制内容。
- [UICore](System/graphics/UICore.h) 仅为 6/7 列透明数学符号加入定宽掩码入口：每字裁剪一次，最多 4 个字节/行，保留共享字节的另一半；通用 ASCII 字体与向量符号沿用原路径。宿主 [pretty](tests/pretty/pretty.cpp) 复核全部 20 种掩码；[UI](tests/ui/ui.cpp) 逐像素比较 5,712 组奇偶起点/边缘/空裁剪及 896 组 ∞ 子视窗，含屏幕左右端。预留 6 像素保护区的 1,594 组双字号公式中，存在量框外墨点的例数由 133（61 顶、72 底）降至 0；原 ∞ 缺笔另以独立位图验证，不能靠越界数判断。
- [真实按键和画面](tests/arm/symbols.py)：`python3 -B tests/arm/symbols.py --baseline "$OPT36" "$ELF"`。双版各 213 帧 `e99aad59f257f046`；从 APPS 进 Calc 实输 `1/0`、`+oo`、`-oo`、`sqrt(oo)`、`1/oo`、无穷上下限积分和正负无穷列表，历史卡及双栏/结果/输入共 42 处恢复完整图样，43 个其余对照帧逐像素一致；积分仍得 π。平移六次（不含启动、首屏）：π 列表 ARM 基本块 94,495→46,548 / 90,347→47,027，首尾 ∞ 列表 94,119→47,837 / 90,003→48,318；各组 LCD 103,806 像素未变，仅为对应测试工作量。
- 宿主 9 组、ARM 两版各 47 项通过。93 个 CAS 样本结果一致，2 KiB 读取模型 47,165→47,474 / 45,244→44,495。系统 3,619,644 / 3,668,552 B（各减少 1,008 B），静态 RAM 和堆起点不变。新增回放 UI/工作栈触及 1,860/8,396 B、1,952/8,476 B，非全局最坏值。真实 LCD 的对比度、残影和按键时延仍需上机确认。

#### 2026-12-13 · opt36：根式矩阵、列表预览与配对跳转

- **原例与原因**：`rref([sqrt(3),sqrt(2),1],[1,2,3])` 与标准嵌套写法都能给出精确 2×3。旧根式首格 `taille=25`、需要深度 11，超过旧门槛 24/6，不是矩阵维数或屏幕放不下。[CalcRadical](System/applications/user/calc/CalcRadical.h) 从已算出的树读取整数、有理数、π、负号、加乘、倒数、实平方根/半次幂等，按数学树限制深度 8、节点预算 80、每组至多 16 项。检查有限性、非零消失和估计相对误差（阈值 2e-13）；不是形式化误差证明。避免把 `sqrt(10^24+1)-10^12` 等强消去结果当可信预览；显式 DEC 仍是 Giac 有限精度求值，不能靠增加显示位数补救。简单分数与根式直接取近似，一般函数仍走原有小范围 Giac 后备。序列只开放普通实向量/列表至 24 项，保留显式 `list`/`matrix` 前缀，矩阵至 8×8；保留 255 B 视图、191 B 粘贴及原 20 张历史卡，不二次执行赋值。
- **实按键**：用两套同编译器的 `python3 -B tests/arm/radicals.py --baseline "$OPT35" "$ELF"`，再用 [jump_pair](tests/arm/jump_pair.py) 同参数。[根式测试](tests/arm/radicals.py) 两版各 424 帧 `c8775c24eeccb0c1`，含手输原例、70 位十进制独立行列式对照、精确索引、两种模式、溢出与中途取消。6 个测试系统可切换 0→6，工作线程 ARM 基本块 2,324,730→2,376,949 / 2,342,235→2,379,587；原例 ENTER 加两拍 245,085→252,776 / 250,639→256,904，增加约 3.1% / 2.5%。8 个普通标量 113,013→113,605 / 122,789→123,148；20 个有理矩阵 2,734,484→2,581,119 / 2,786,516→2,648,549。
- **括号**：`SHIFT → F2` 仅在 Calc/SYMB 编辑时对跳，不吞手填括号，也不把粘贴内容当自动生成。引号、错配、空括号、中间位置、可见边缘箭头和 CopyR 均实测。双版各 355 帧 `f48a9ed14cd5c5b9`；186 字节长式跨 57 字符往返（不含初始定位）114→4 键，模拟基本块 218,919→17,825 / 205,682→17,688，提交像素 217,488→20,288。代价是 [pairs](tests/arm/pairs.py) 普通 30 键动态指令 68,757→70,677 / 66,381→69,111，含转义的长式移动 LCD 面积 7,152→9,708。宿主检查 378 种视口边界、4,560 层对跳、9,583 次混合键/闪烁。
- **资源**：两版 USB 充电关闭，系统 3,620,652 / 3,669,560 B（+3,112 / +3,120），静态 RAM、堆起点和历史布局不变。本套 UI/工作栈触及 2,308/10,732 与 2,396/10,892 B；最大实测工作栈距 28,672 B 尚余 17,780 B，并非全局最坏情况。宿主 9 组、每版 46 项 ARM 测试，93 CAS 样本输出一致，2 KiB 读取模型 46,044→47,165 / 44,788→45,244，有布局代价。尚未实机验证 LCD、长按、低内存和时延。

#### 2026-12-13 · opt35：紧凑矩阵结果与括号编辑

- **矩阵**：[CalcEngine](System/applications/user/calc/CalcEngine.cpp) 的求值邮箱从 332 B 增至 524 B，主文本和备选文本各 255 B。只有最新结果借用已发布的备用串，下一次创建求值请求即退役，其他作图与目录任务不覆盖；UI 的临时结果仍落在原有排序暂存联合体内。20 张历史卡不扩容，矩阵临时视图不落盘。保留原始计算值、模式和历史状态；完整求值但原文本过长的卡保留 `!` 与 `Result too long - use ans`，允许临时看小数再切回，不能把真正的报错、取消、重开历史伪装成新结果。
- 槽位仍 5×5。结果最大 8×8，规则实数矩阵；整数/分子/分母单项至多 2,048 位（另受 Giac 总复杂度 256 限制），普通表达式深度 6、每格至多 24 节点，未知变量、复数和列表不自动转。复用一次 `evalf` 后的向量，按全矩阵统一有效位数（用户设置与 13/8/5/4/3/2 分档较小者），过长再减位，通常下限 2；仍不够就拒绝整张。`~` 标注近似，`↑ → F4 → F2` 查看行列、位数和滚动条。191 B 编辑器超长复制整次拒绝，不截断或改写 `ans`。
- **编辑**：[CalcPairs.h](System/applications/user/calc/CalcPairs.h) 每编辑器 24 B 位图只标自动右括号；匹配栈上界 192 B。处理键入/模板、空对退格、引号和转义、滚屏、已有文本以及 191 B 边界。临近容量先回收末尾未确认的自动闭符，不丢用户数字；提交时超限仍不求值。只刷文本受损后缀、光标和高亮变化处。宿主比较 **9,230** 次 Calc/SYMB 混合操作、错配、滚动、延迟多键和闪烁的局刷与禁用配对缓存的整刷，逐帧相同。
- **复现**：在系统 ELF 同编译器、同模拟器下分别执行 `python3 -B tests/arm/compact.py --baseline "$OPT34" "$ELF"` 和 `python3 -B tests/arm/pairs.py --baseline "$OPT34" "$ELF"`。[矩阵](tests/arm/compact.py) 为 2–6 阶各 4 例（1/3、连续整数除 7、三对角与稠密逆），用 Python 分数消元逐格独立核对。可切换由 9/20 至 20/20，仅为这批可复现样本；5×5 四例由 0 至 4。两版各 170 帧摘要 `d211bebaf73be1ff`；长 6×6 逆矩阵原卡仍是 `!`，预览时取 `ans[0,0]` 仍得 `6496/46353`。旧 9 例 ARM 模拟基本块 647,182→589,087 / 669,053→605,617；5×5 778,953→730,234 / 799,588→742,016；全 20 例 2,749,727→2,734,484 / 2,829,674→2,786,516。另跑 [matrix_fd](tests/arm/matrix_fd.py) 830 帧核对 M/L、Ans、DEC、CopyR、撤销与重开。
- [括号](tests/arm/pairs.py) 两版各 518 帧摘要 `dfe05fbd8ab9d09c`。30 键 ARM 动态指令（非基本块，排除启动）：普通录入 71,652→68,757 / 69,246→66,381；普通左右移动 80,773→67,299 / 79,545→65,377；**括号内连续录入分担配对代价**，72,483→74,840 / 70,137→72,311。这三组均 4,680 像素。含转义的长表达式左右移动 88,718→83,761 / 88,202→81,224，但高亮两端让 LCD 提交面积 **4,632→7,152 像素**。不能把这些数换算成真机总提速或延迟。
- 宿主 9 组、两版 ARM 各 44 项通过，93 个原 CAS 样本逐项一致，2 KiB 读取模型 46,688→46,044 / 44,994→44,788。系统 3,617,540 / 3,666,440 B（+4,168 / +6,208），静态 RAM 和堆起点不变。`slots.Probe` 配 `keypad.run(path, volume, ". HOME")` 测首次进入 Calc 的最大单次申请 27,536→27,808 B（+272 B，非堆峰值）；本轮新回放最高 UI/工作栈触及 2,004/4,208 B、2,076/4,216 B，不是全局最坏值。双版 USB 充电关闭，未刷机；实机需复核光标、LCD 残影、滚动、低内存、长按与断电保存。

#### 2026-12-13 · opt34：只修刚求值矩阵的 F<>D

- 旧版 [CalcEngine](System/applications/user/calc/CalcEngine.cpp) 明确排除了 `_VECT`；在旧板载代码的模拟器中按 `F3 → ↑ → F2`，复制的仍是原矩阵。现在只检查一次求值后的 `gen`：1–5 行 × 1–5 列，矩形，实数格采用标量纯运算白名单（深度 6、每格至多 24 节点、全体至多 128）。EXACT 为有分数等可转格的矩阵准备按有效位/SCI 显示的整张小数视图；DEC 原输出照旧，只在各格均有精确来源时保留整体精确显示，绝不从已有浮点反求。列表、复数、含变量、超范围和过长时不做局部替换。DEC 的有限大整数、有理数或整数/有理数指数的 `exp` 明确溢出或非零变零时报错并保留上一 `ans`；不是任意中间运算的精度保证，也不撤销原表达式本身的赋值。
- [结果卡](System/applications/user/calc/CalcHistory.h) 沿用 256 B，两个 NUL 结尾串总正文最多 254 B；矩阵预览仅驻留于当前结果，退出不新增历史字段。标量仍各 ≤63 B。历史/全屏/CopyR 按显示视图，复制到编辑器上限 191 B，拒绝截断。`CalcEvalResult` 仍 332 B；新标志用原有填充字节，无新常驻预览区。切换不求值、不改模式、槽或 `ans`。未改 M/L 编辑器。
- [真实入口回归](tests/arm/matrix_fd.py)：`python3 -B tests/arm/matrix_fd.py --baseline "$OPT33" "$ELF"`（同编译器两份 ELF）。双版各 841 帧摘要 `0109ce7e953efaf1`，APPS 进入 Calc 后验证自然/线性、全屏、矩阵求逆、赋值、暂停及取消、满 20 卡轮换/删除、重开、编辑器 191/192 B、双串合计 254/256 B。相同主结果有无切换及旧版 FatFs 写次数与文件字节一致。样本 UI/worker 栈触及 1,868/4,168 B、1,948/4,176 B，并非全局上限。宿主含合计 255 B 拒绝与局刷对照。
- 代价：`[[1/3,0],[2,1/2]]` 从 ENTER 到两次空轮询，ARM926 模拟基本块 61,184→66,283 / 64,191→69,530（约 +8.3%）；10 次 F3 从无可转换提示变为实质重绘，62,430→83,930 / 63,720→85,315，不能当作同功能提速。每版 42 项模拟、宿主 9 组通过。93 个 CAS 输出相同；2 KiB 读模型 46,485→46,688 / 44,732→44,994。系统 3,613,372 / 3,660,232 B（+2,240 / +1,224），静态 RAM、堆起点未变。未刷机；真机 LCD 延迟、低内存和 NAND 掉电仍待实测。

#### 2026-12-13 · opt33：显函数整图重绘（原优化阶段终点）

- [投影](System/applications/user/calc/CalcPlotProjection.h)只读原有 binary32 样本：一列一个点、纵向缩放指数 −126..100、截距不超过 512 像素时，以 24×32 位乘积投到 Q20；只取明确的行或同侧离屏。截距和乘积各截断不到一个单位，系数误差在 1,025 px 以内小于 0.51 单位；半像素与裁剪界两侧各留四个单位。相同有限值可复用上一行；其他点要求浮点差可精确回加且含两端取整仍严格小于 30% 跳变阈值。边界、NaN、斜跳、末列和未满足条件的窗口保留原双精度/裁剪分支。未改采样、求值、Trace、NUM、隐式位图、屏幕面积，不加堆或曲线缓存。
- [宿主](tests/ui/ui.cpp)：1,403,119 次定点判断与双精度分类完全相同，299,631 次触发回退，另有 480 对四曲线整图逐字节相同。涵盖正负全屏穿越、恰在半像素及其两侧、重复常值、NaN 与无穷断线、极端尺度和非整列。双版 [ARM](tests/arm/projection.py) 用 `python3 -B tests/arm/projection.py --baseline "$OPT32" "$ELF"`；比较同一编译器、逐帧画面和提交面积。121 帧同摘要 `9195f18f45428bc5`，含显隐混合、跨屏直线和 `sqrt(x)` 的负半轴。该回放样本 UI/工作栈峰值分别 1,488/7,536 B 与 1,496/7,584 B，非理论上限。
- **Unicorn ARM926 整个按键帧的动态基本块**（依次 GCC 10 / 14；不是指令数、CPU 周期或秒）。四曲线 `F1 F1` 两次整刷 375,760→180,984 / 369,363→170,357（2.08×/2.17×），都提交 65,024 px；单 `sin(x)` 161,296→104,078 / 158,823→100,353。四曲线含重采样的 `+ −` 880,123→685,780 / 878,261→679,760；含缩放、平移、跳零和 NUM 的 12 键 2,721,275→1,845,100 / 2,702,028→1,806,924。反向核对：30 键编辑 84,723→84,735 / 83,813→83,819；13 键历史 57,634→57,646 / 58,498→58,498；22 键 NUM 210,438→210,415 / 213,629→213,678（各项变化绝对值 <0.03%）。
- 两版 USB 充电关闭；系统 3,611,132 / 3,659,008 B（+1,024 / +0），静态 RAM 和堆起点不变。双工具链 ARM 各 41 项、宿主 9 组通过。93 项 CAS 输出逐项一致；布局代价：2 KiB 读模型 46,181→46,485（+0.66%）/ 44,725→44,732（+0.02%），其中常用 35 项 +182 / +45。 本轮未刷机、未测真实 LCD 延迟、NAND 等待、续航和并发中断。校验与成对镜像见 [候选索引](RELEASE_CANDIDATE.md)。

#### 2026-12-13 · opt32：Trace 定位、往返、缩放和大坐标

- `PLOT → 0` 定原点，`6` 或 `MATH → 6` 打开 x 输入；Shift、长按重复、输入框与其他模式不抢键。屏幕列是最近列，不是数学坐标。记录 x 与该列，以列差直接重算而非重复加减；锚点列优先于窗口端点，其他两端列取精确界限。同一横轴换函数只共享 x，已测 y 仍按槽及 x 验证。显式 RPN/导数读实际 x，采样插值及隐式近似标 `y~`。横移、Pan 缩放、从 Calc/SYMB 重入释放旧锚点。
- [宿主](tests/ui/ui.cpp)：±1e15，跨 2⁵⁰ ULP 加倍，256 列恰一步一 ULP 时可用。取端点朝内的最大间距，不足一整格拒改并说明原因（跨幂时保守）；旧算法会接受 1e15..1e15+20，出现 95 个重复 x。2,048 趟全列严格递增、位级返回含负零、缩放拒绝不动原窗，1,760 帧含合并按键对照强制全刷。
- [ARM](tests/arm/anchor.py)：`python3 -B tests/arm/anchor.py --baseline "$OPT31" "$ELF"`，同编译器配对，双版 181 帧同 `590029b8286cbaa6`。旧跳 0 往返实际变 0.02549，再缩放两次进 NUM 为 0.06757，现在都为 0；跳 5 再 Pan 放大不再读取窗口外 5。四曲线回原点 4→1 键，模拟块 418,557→4,854 / 411,719→4,798，提交 108,624→3,716 px。跳 1 共 4→3 键，419,256→212,697 / 412,404→209,855；16 步无锚点普通走动 89,680→89,984 / 88,288→88,864（+0.34%/+0.65%），画面相同。
- 双版 ARM 各 40 组、宿主 9 组通过，系统 3,610,108 / 3,659,008 B（+104/+1,120），静态内存和堆起点不变。93 项 CAS 输出相同，2 KiB 读取模型 46,188→46,181 / 44,799→44,725，分组中 GCC 10 代数 20 项 +206，GCC 14 常用 35 项 +74。 未上机，模拟量不是实际时间。

#### 2026-12-13 · opt31：直接从 PLOT 求有符号定积分

- `9` 或 `MATH → 9`，`F2` 取 Trace x、`F3` 设 0..1、`F4` 交换、`ENTER` 计算；符号反转而非几何面积。结果和上下限留在表单，可修改重算。当前显函数与角度制，原工作线程轮询取消，`ON/F6` 停止；不查像素、不重跑输入、副作用或 Giac，不改 Ans、x、历史、Trace/NUM。
- [数值内核](System/applications/user/calc/CalcPlotIntegral.h)：受限 RPN 区间检查，分母含零、相位过宽、陡变等要求继续细分或拒算；算法对照 [Gauss 7/Kronrod 15 节点与权重](https://netlib.org/quadpack/dqk15.f)。显式深度优先栈限 24 层、127 面板、最多 1,907 次点值，无递归和动态分配，补偿求和与全局误差/消去检查。显示 `~`；小于估计噪声的残差显示约零。不是严格误差界、主值或全域证明；浮点舍入、相关区间放宽、极小结构仍可能漏检或拒算。等限仅在该点正常时给 0。
- [宿主](tests/plot/plot.cpp) 2,062 组解析对照、87 组拒报/取消，含非节点和近对称极点、平方极点、混叠、窄峰和整体下溢；[表单](tests/ui/ui.cpp) 92 帧与整刷一致。[ARM 回放](tests/arm/integral.py) `python3 -B tests/arm/integral.py "$ELF"`，70 帧同摘要 `373ad886123b1543`。x² 单位区间 17 次点值，半圆 1,187 次；sin 第 73 次调用挂起，实按 ON 取消，再算成功。重置后不能重用旧表达式。按键样本 UI 高点 1,480/1,496 B，工作栈 28,672 B（7,168 字），x² 往返和取消重跑触及 3,272/3,336 B；含 Giac 曲线编译后拒绝积分的整组高点 8,332/8,452 B，样本剩余 20,340/20,220 B，非最坏栈保证。
- x² 从打开表单到 0..1、交换重算、关闭，GCC 10/14 模拟块：本轮**同功能初版整刷对照**（可选 `--control`，不是 opt30）MATH → 9 为 737,798/727,300；同按键局刷 348,311/347,392；直接 9 为 229,288/229,960。LCD 像素分别 264,712、238,088、205,576。系统 +8,600 / +7,568 B，静态 RAM 与加载器尺寸不变；93 项 CAS 同输出，2 KiB 模型读取 45,889→46,188（+0.65%）/42,956→44,799（+4.29%）。未验证实体时延、低电量和硬件并发。

#### 2026-12-13 · opt30：沿 Trace 实时读斜率，不把舍入台阶当作水平线

- [表达式求导](System/applications/user/calc/CalcPlotSlope.h)：只走有限的常数/x、正负加减乘、除直接非零常量、平方立方、sin/cos（含角度链因子）与 exp；16 对双数，值的运算顺序与 RPN 相同，不拦截采样器。深栈、变量分母或未知算子走原三层双侧检查；若数值误差已覆盖单位及观测斜率，保守拒报。不是任意精度，复合表达式中间量仍受舍入影响。实修 `1e15+x` 在 0 由 0→1，`1e10+x` 由 1.008→1，`1e15+abs(x)` 由误报 0→不稳定。
- [数字 5](System/applications/user/calc/CalcApp.cpp) 切换白字 `d/dx` 顶栏，不遮图。普通移动无求导，换曲线/位置即时更新，慢曲线、隐式、尖点和越界清为 `undef`，不在绘制时调用 Giac。`MATH → 5` 仍可单次测量。宿主 2,057 组导数对照、y 逐位一致，混合按键与整刷一致；[双工具链回放](tests/arm/slope.py) `python3 -B tests/arm/slope.py --baseline "$OLD" "$NEW"` 共 48 帧同摘要 `85c8bc453116ef25`，含负小数、Shift、关闭复原、角度和混合图。
- ARM926 模拟块：8 次 MATH 斜率内核 GCC 10/14 为 21,283→2,081 / 20,865→2,047，连菜单重画仅快约 1%。同 8 个 sin(x) 横坐标，反复进菜单 23 键改实时 9 键（含关闭），1,452,989→47,033 / 1,433,894→46,329，LCD 送出 546,288→33,264 像素。这是工作流差异，不是整机倍数。系统 +32 / +3,160 B，静态 RAM 与加载器尺寸不变。93 项 CAS 同结果，2 KiB 读取 46,050→45,889（−0.35%） / 43,592→42,956（−1.46%）。未测实体 LCD、长按与时延。

#### 2026-12-13 · opt29：MATH 翻页与菜单方向键

- [Calc](System/applications/user/calc/CalcApp.cpp)：MATH 可用 F4 向后翻 5 项，SHIFT+F4 向前，SHIFT+↑/↓ 直达首末。以已筛选结果为准，空列表不移动。CAS、Func、Menu、Modes、目录仅更新上次已画焦点与最终焦点，换页清正文/滚动条，其他脏区或通知保留完整重画。修复菜单阴影覆盖 Close 首行 9 个字节。
- [ARM 回放](tests/arm/menu.py) `python3 -B tests/arm/menu.py --baseline "$OLD" "$NEW"`：双版 165 帧同摘要 `5852c0b86feda72f`。新旧共用操作除 Page 标签和上述 9 字节外同图；另实按求和得 385、微分得 2*x。76 次方向键的动态指令（不含打开、筛选和求值）GCC 10/14 为 9,414,977 → 2,393,774 / 9,282,125 → 2,333,798；LCD 像素 1,996,288 → 732,269。该组 UI 栈触及 1,536 / 1,600 B，非上限。[宿主](tests/ui/ui.cpp) 619 帧与强制重绘逐像素一致，含 487 帧局刷。
- 系统 +1,024 / +0 B，静态 RAM 和加载器尺寸不变。93 个 CAS 同结果，2 KiB 模型读 46,771 → 46,050（−1.5%） / 43,398 → 43,592（+0.4%）。未测真机键盘长按、LCD 和时延。

#### 2026-12-13 · opt28：跨应用文字排版与局刷

- [4bpp](System/graphics/UICore.h)：透明 6×8/6×12 字串以 2–4 个字符为组，六位字模查 ROM 遮罩表，以对齐字合并到原帧；奇数起点及短组不改相邻像素。只有小端、对齐、组内完全可见才走新路径；其余仍逐字裁剪。空裁剪不提交 LCD；竖线到达最后一行时不再形成越界指针。局刷跳过共同前缀并成对展开两行，[Python 草稿](System/applications/user/python/PythonApp.cpp) 复用当前行起点。
- [实按键回放](tests/arm/text.py)：`PYTHONPATH=/tmp/hp39-sim python3 -B tests/arm/text.py --baseline "$OLD" "$NEW"`。两工具链各 75 帧与 opt27 旧图一致，摘要 `08e584d55769a2d7`。另有 [12,160 组](tests/ui/ui.cpp) 字串/像素/提交区域对照，包括短字符串末尾、控制字节、非零底色、奇数宽和裁剪边界。无新增堆申请。
- 下列为 ARM 模拟执行指令数（独立于基本块钩子），GCC 10/14：混合 75 帧 9,714,932 → 6,310,252 / 9,802,667 → 6,302,466；其中 Python 预览 511,962 → 238,298 / 510,529 → 227,961，3D 帮助 187,173 → 66,635 / 187,892 → 63,927；普通数字编辑 17,864 → 17,932 / 16,851 → 16,911（约 +0.4%）。Python 任务 UI 栈探针 824 → 832 / 816 → 816 B，并非上限。另测 [68 键草稿](tests/arm/scratch.py)：普通局刷基本块 179,237 → 136,495 / 176,613 → 140,813，强制整刷 860,440 → 476,496 / 878,072 → 492,936，两路径传输 70,144 / 2,210,816 像素。不能外推为整机加速。
- 系统 +1,552 / +3,608 B，静态 RAM、加载器尺寸不变。93 个 CAS 同结果，2 KiB 模型读 46,463 → 46,771（+0.7%） / 43,486 → 43,398（−0.2%）。未测真机时延、分页和实物 LCD。

#### 2026-12-13 · opt27：把 F<>D 和默认模式分开

- 旧实现即使空历史或在草稿中也会改默认模式，还可能交换历史里的 E/A 标志和两串正文。现在 [卡片](System/applications/user/calc/CalcHistory.h) 的临时视图复用填充字节；[Calc](System/applications/user/calc/CalcApp.cpp) 的自然/线性、历史焦点、2D 结果和复制读同一显示串，保存仍用原值。已落盘的旧记录按文件原样恢复，不推测先前是否切换过。
- 只保留引擎在原求值时给出的不同表示，两个字符串各至多 63 字节。支持部分有限实标量（分数、根式、π 等）；DEC 有真正的精确备用串才可查看，不从舍入文本反推。提交下一次计算时收回视图，取消或错误也不恢复旧卡。复制得到所见文本；循环使用 `ans` 则取原运算模式的值，DEC 不会因此变成 EXACT。
- [F<>D 按键回放](tests/arm/fd.py)：`PYTHONPATH=/tmp/hp39-sim python3 -B tests/arm/fd.py --baseline "$OLD" "$NEW"`。两套各 338 帧同摘要 `0b8eeeaac148f87c`。含 `1/3 → F3 → 3*ans = 1`、赋值不重跑、两种格式、剪贴板/CopyR、2D 输入页、错误、真实 DEC 求和进行中按 F3 和 ON、重入零写入。十次切换的历史内容区与 opt26 同像素，GCC 10/14 模拟基本块 80,900 → 46,465 / 82,855 → 47,580；LCD 238,080 → 202,240 像素，模式设置调用 10 → 0，只有初始 ENTER 触发求值。
- 系统 +144 / +136 B，静态 RAM、加载器不变。93 个 CAS 同结果，2 KiB 模型读 46,155 → 46,463（+0.7%） / 44,285 → 43,486（−1.8%）。未测真机时延、实物键盘或掉电。

#### 2026-12-13 · opt26：MicroPython 内存草稿

- [键盘编辑器](System/applications/user/python/PythonScratch.h)按需分配 1,172 B，`HOME → 2 → SYMB` 空白新建；`ENTER → F1 Edit` 从预览复制，遇 `F1 Locate` 可改用 `SYMB`。仅接受最多 1,024 字节的打印 ASCII 与换行。保留来源、原换行、原预览索引、阅读位置与错误定位；完全不写文件。`F5` 交给现有 VM，任务回收前禁止改动、释放或确认丢弃，保留 `input()`、`show_data`、停止和运行预算。手动离开脏稿要先显示确认再响应；自动关机不等确认，草稿丢失。
- `python3 -B tests/arm/scratch.py --baseline "$OLD" "$NEW"` 用 opt25 的原脚本预览、运行和返回作对照。普通键只恢复被光标覆盖的字形、变化的 6×8 单元和状态栏；换行、菜单、批量按键、强刷等回整帧。**新编辑器内部**对照 68 个相同按键的强制全刷和正常路径，GCC 10 / 14 分别为 860,520 → 175,701 / 878,140 → 176,550 模拟块；LCD 面积均 2,210,816 → 70,144。原有文件执行三步 57,378 → 57,749 / 58,198 → 58,564；双版 710 帧摘要一致。宿主含 20,000 次字符串模型差分。模拟 UI/worker 各最大栈触及 1,040 / 1,104 B，仅为本组，不是设备上限。
- 系统 +5,168 / +5,152 B，静态 RAM 及加载器不变。93 个 CAS 同结果，2 KiB 模型读 46,470 → 46,155 / 43,988 → 44,285；未测真机时间、实物按键、USB 或断电。

#### 2026-12-13 · opt25：PLOT 求根与交点

- [显式 RPN 反解](System/applications/user/calc/CalcPlotInverse.h)仅在支持的结构生成至多两个候选。字面量四则、平方、绝对值、平方根及乘积为零等情形可命中；所有窗内候选都必须在原式算得有限值和**零残差**。分母依赖 x、零因子、多分支、域外或任一复验失败均回旧搜索，不在任意“很小”的谷底宣称有根。仅涉及纯 RPN 时按键同步命中，不改 Giac、Ans、角度、常规 `solve` 或存储。
- `python3 -B tests/arm/inverse.py --baseline "$OLD" "$NEW"` 对照 opt24。原先漏掉 `(x-0.123)^2`、`(x-0.123)*(x-0.124)`，现按 Trace 取近，可接 `NUM`。另测水平线双顺序交点、开方定义域、零因子、正极小值、极点、Giac、复验中断和恢复。宿主 4,096 对生成样本另加边界；旧搜索 2,048 例仍等价。稳定画面打开分析菜单只恢复光标，待处理按键、提示或未就绪时整帧重画。
- GCC 10/14，四例 `MATH → 1 → 结果` 含一次完成轮询，模拟块 1,463,196 → 570,531 / 1,460,735 → 565,024。两例为纠错，79 帧结果之前逐像素一致。只看原来也找对的直线与平方两例：720,072 → 286,568 / 715,843 → 283,593。无根及极点回退的独立 worker 各多约 0.5–0.9% 模拟块。两版系统各 +2,048 B，静态 RAM 不变，93 个 CAS 同结果，2 KiB 模型读 45,630 → 46,470 / 43,360 → 43,988。非设备计时。

#### 2026-12-13 · opt24：3D 截面

- `PLOT` 在已提交网格上取 X-Z/Y-Z 截面，`ENTER` 带同一点回 3D。每步最多算一个读数，投影与缺口只看已提交高度及相邻有效面，不读取消后可能被改写的暂存数组。它不是重新求出的连续曲线，两采样点之间未检出的极点仍可能漏掉。
- `python3 -B tests/arm/section.py --baseline "$OLD" "$NEW"` 对照 opt23。24 步 Trace 画面一致，GCC 10/14 模拟基本块 149,035 → 68,793 / 149,363 → 67,226，LCD 提交 76,495 → 23,791 像素。两版截面 135 帧摘要 `ca8010951cb124e8`，实际重建 4bpp 刷新区；宿主核 10,000 个截面坐标、断点、撤销、同帧按键和局刷等价。未测真机延迟。
- 应用分配 5,976 → 6,016 B，截面栈触达 1,216 / 1,232 B，静态 RAM 不变。两版镜像 +3,448 B，93 个 CAS 同结果，2 KiB 模型读 44,916 → 45,630 / 44,179 → 43,360。

#### 2026-12-13 · opt23：历史存档

- `python3 -B tests/arm/history_io.py --baseline "$OLD" "$NEW"` 对照 opt22。有效 CRC 但坏行或字段装不下时转为只读，不再丢行并覆盖备份。保留旧两字段、模式、双槽 CRC、代际回绕与相同内容零写。宿主覆盖短读/短写/关闭等失败，ARM 另验独占、申请失败及断点重开。
- 停止并删除 CAS 任务后才非阻塞借回同一独占区；Python 或 Calc 占用时仍用旧分配路径。UI 临时区分批核对旧照。满 9,000 B 历史新增 `7` 后退出，读取 73 → 11 次、写仍 2 次；退出额外申请 8,557 → 0 B，模拟分配器堆边界高水位 37,732 → 29,164 B（非活跃对象总量）。GCC 10/14 的 UI 栈触达 1,356/1,348 B，CAS 退役前 3,808/3,800 B。
- 提交函数模拟块 36,793 → 9,387 / 36,873 → 9,402，含其余退役后路径的指令 672,966 → 533,044 / 673,537 → 533,701。双版镜像 +960 B，静态 RAM 不变，93 个 CAS 同结果，2 KiB 模型读 44,745 → 44,916 / 43,624 → 44,179。未测实体任务交接、NAND 与断电。

#### 2026-12-13 · opt22：读完长历史

- `python3 -B tests/arm/history_browse.py --baseline "$OLD" "$NEW"` 对照 opt21。旧版长输入不滚动，结果栏在 256 字节缓存里先拼前缀，255 字节答案/错误的末 2/4 字节被截。现在分绘标签，分行限位，末尾继续按键不刷屏；返回编辑时看最新一页。覆盖 191 字节输入、255 字节结果、错误、20 条首尾定位和草稿保留。宿主 547 帧同全刷，ARM 双版 1,146 帧摘要 `c71c2734ebecdac2`。
- 同一组 12 次水平移动，`125!` 普通排版模拟块 GCC 10/14 为 191,173 → 72,478 / 195,755 → 72,963，提交 242,688 → 35,856 像素；自然排版 208,033 → 81,190 / 210,299 → 82,383。宽分数仍重画整张焦点卡，约 1.88×。双版镜像 +1,016 B，静态 RAM 和 CalcState 27,536 B 不变，93 项 CAS 同结果，2 KiB 模型读 45,488 → 44,745 / 43,581 → 43,624。未测真机。

#### 2026-12-13 · opt21：列表录入与缺值

- `python3 -B tests/arm/list_edit.py --baseline "$OLD" "$NEW"` 对照 opt20。复现清空 L1 第 2 项并保存，`[1,2,3]` 直接变 `[1,3]`，L2 不动。UI 现须在显示提示后单独确认移位；同帧双按不会跳过。尾行仍可留空，底层压缩与原快照不变。双版回读、补行、多缺口、失败、自动插入与求值共 283 帧摘要 `c1242eecb20ec5c5`；对照录入序列仅页脚提示文字变化。宿主另有 122 帧同全刷。
- 只追加空行时重画计数和可见列表。23 次 `ENTER` 模拟块 GCC 10/14 分别 1,041,725 → 313,116 / 1,052,711 → 308,160，提交 747,776 → 404,287 像素；连同 24 个数字为 1,144,531 → 416,375 / 1,156,037 → 411,871。镜像 +88 / +1,104 B；静态 RAM 和 CalcState 27,536 B 不变。93 项 CAS 同结果，2 KiB 模型读 45,326 → 45,488 / 43,497 → 43,581。未测真机。

#### 2026-12-13 · opt20：多曲线 Trace

- `python3 -B tests/arm/selection.py --baseline "$OLD" "$NEW"` 对照 opt19。原 f1 正弦、f2 圆的组合从 f1 上下各一次会落在下半圆；逆向进入末支后恢复原点。稳定画面只还原 37 个游标像素、改两个标签再画新点；合并按键、Pan 或待重绘画面不降级。宿主 1,359 组同全刷，ARM 双版 91 帧同摘要 `471db27d2f71adad`。
- 四曲线切换 32 次，相同画面 GCC 10/14 模拟块 6,172,152 → 225,468 / 6,132,744 → 225,684，LCD 提交面积 1,040,384 → 134,536 像素；水平 32 步 337,738 → 213,610 / 337,984 → 213,256。CalcState 27,616 → 27,536 B，双版镜像大小及静态 RAM 不变；93 项 CAS 同结果，2 KiB 模型读 45,248 → 45,326 / 44,456 → 43,497。未测真机。

#### 2026-12-13 · opt19：NUM 宽量程与单行读数

- `python3 -B tests/arm/row.py --baseline "$OLD" "$NEW"` 对照 opt18。同工具链重建旧 System 时以其 UTC 时间设 `SOURCE_DATE_EPOCH`，两枚 `ExistOS.sys` 与归档逐字节一致。`10^9`、`10^15` 起点的 0.5 步长，原来首列 6 行只有 1 种字形，现均有 6 种。满宽时按 1,000 行分段显示相对坐标，差值用实际采样 x 计算，跨段/换格式整刷。`NUM` 在 6 行网格和 1 行多曲线详情间切换，不更改游标、步长或精度。
- 双 ARM 92 帧摘要 `a2f857825f127619`，双曲线 24 次单步模拟块 146,960 → 117,445 / 147,129 → 116,910，四次翻页 149,391 → 116,163 / 151,482 → 117,684。宿主 5,974 组有效坐标、798 帧全刷一致。CalcState 27,616 B 与静态 RAM 不变；系统 +2,160 / +1,144 B。93 项 CAS 同结果，2 KiB 模型读取 45,559 → 45,248 / 43,447 → 44,456（GCC 14 增 2.32%）。未刷机。

#### 2026-12-13 · opt18：脚本数据视图

- `show_data(x[,y])` 只接收 1–24 行等长列表/元组，校验后复制二进制数，结果复用统计视图。脚本结束才计算一次；不猜测 print、不访问 L 槽。首次提交分配 576 B；新运行、报错、停止、退出结果均回收。Python App 5,068 → 5,072 B，GC 仍 24 KiB。两版 [python_data.py](tests/arm/python_data.py) 67 帧同摘要 `a2945f3eebdd35a1`，48 次移动相对强制重绘 172,070/1,283,942 与 172,748/1,275,190 块。此组 UI/worker 栈触及 1,176/1,112 和 1,184/1,136 B。
- [统计显示](System/applications/user/calc/CalcDecimal.h) 不再触发 newlib 首次格式化的任务缓存（样本保留 232–1,344 B，并非逐次泄漏）。与 `%g` 对照宿主 50,918 项；`python3 -B tests/arm/python_data.py --baseline "$OLD" "$NEW"` 对照 opt17，378 项常用/边界工作 249,805 → 103,985 / 252,819 → 104,689 模拟块；112 项宽指数慢约 4%。不改 CAS 精度、存储格式。系统 +5,488/+4,464 B，静态 RAM +0/+16 B，93 个 CAS 模型读 45,334 → 45,559 / 43,464 → 43,447。

#### 2026-12-13 · opt17：箱线图与散点读数

- [CalcStats.h](System/applications/user/calc/CalcStats.h) 同一回复保留单列原值，打开箱线页才在栈内排序副本。Q1/3 用 `ceil(n·p)` 一基秩，偶数中位取平均，须线含极值；十进制近似，极大值先减半，极窄坐标先减原点再求中点。Giac 数学模式未变；在原有 `misc.cc` 排序前拒绝空列表与零列，避免对空结果取首项。`median([1,2])` 仍是 1，箱线图是 1.5。
- [box.py](tests/arm/box.py)：`python3 -B tests/arm/box.py --baseline "$OLD" "$NEW"`（opt16 同编译器）。双 ARM 312 帧同摘要 `96bf96257d091596`；含 12 个非法输入、单项、并列、离群、精确大整数、实际 XY 按键与 Ans/槽不变。192 次散点切换逐帧同旧版，仅恢复标记边框下的 24 像素和刷新坐标；LCD 提交 6,242,304 → 547,112 像素，ARM926 模拟块 8,636,994 → 637,714 / 8,679,104 → 642,018。非真机用时。宿主 12,000 列数值对照、2,048 次相同帧，含按键合并、提示和重叠。
- CalcState 27,616 B 与静态 RAM 不变；系统 +3,200 / +2,184 B。93 个 CAS 结果相同，2 KiB 读 44,953 → 45,334（+0.85%）/ 43,599 → 43,464（−0.31%）。未刷机。

#### 2026-12-13 · opt16：MicroPython 交互式参数与输出

- [scale.py](examples/python/scale.py) 由 `HOME → 2 → F5` 实测。上游 `input()` 只接 HP39 的 64 字符前台编辑器，ALPHA 键位与 Calc 共用；不引入控制台/VFS。一次等待独占 worker 通知槽 0，先到的通知会保留，用户思考时不需定期唤醒该 worker。显示后才能提交，EOF 可捕获，ON/F6 强制中断不受 `except` 影响。输入会显示在最近 64 行内。等候不计入 30 秒，仍受原有自动关机、低电量与总检查次数限制。
- [python_input.py](tests/arm/python_input.py)：`python3 -B tests/arm/python_input.py --baseline "$OLD" "$NEW"`。覆盖时钟回绕、两次各等 37 s、空行/长度/退格、抢先 Enter、取消、超时、重跑、收回资源后才切换目标。实际 ARM UI 和 VM；通知与目的应用、时间、文件、键盘、LCD 均模拟。双版 121 帧同摘要 `878c76baff45236f`；输入编辑局部重画与强制全刷等像素，8,704 对 32,512 像素/键，70,481 对 169,549 / 71,479 对 171,645 块。
- 从 worker 到结果帧，复用 336 字符长行输出 80 次，模拟 ARM 块 GCC10 388,091 → 178,353，GCC14 388,195 → 179,663；180 次多参数短行只降约 3% / 2%。六种脚本输出和结果帧与旧版一致。Python 前台对象 4,920 → 5,068 B，8 KiB 源码缓冲 8,193 B、GC 24 KiB、静态 RAM 不变；交互组 UI/worker 栈触及 792/1,040 与 784/1,056 B，递归等原组 worker 最高 12,680 / 12,664 B，非保证上限。
- 系统镜像 +2,256 / +4,312 B。93 个 CAS 相同，2 KiB 模型读 45,444 → 44,953 / 44,661 → 43,599。已从校验后的 1.28.0 发布包复现供应目录；`vendor.sh` 只多带一个 readline 控制码头，不链接控制台实现。未刷机，真实调度、耗电和长按手感仍需实测。

#### 2026-12-13 · opt15：精确大整数、进制与变量回读

- HP39 的 28 位 LibTomMath 路径：十进制每 8 位读入，输出按半字分块除以 100000，每次取 5 位；二/八/十六进制直接取位。修正 0 的二进制容量、八进制缺 `0o`、大整数二进制输出和显式十进制下 `10^400` 紧凑显示。不会就地改变操作数；十进制大数的临时工作区分配失败时，原有缓冲足够输出精确十六进制。原有 32 位补码语义不变。
- [ARM 入口回归](tests/arm/radix.py)：`python3 -B tests/arm/radix.py --baseline "$OLD" "$NEW"`。215 个正负、分块边界与随机数 × 四进制，对照 Python 整数并验证输出哨兵和输入不变。`2^800` 在 GCC10 的 worker 860,982 → 18,423 块，64 位无符号除法 7,094 → 2；`125!` 676,399 → 17,573。普通 `1/7` 12,444 → 12,435，GCC14 13,369 → 13,397。
- **真实 APPS → Calc，ENTER 加随后两帧**：`2^800` 模拟 ARM 块 917,937 → 62,705 / 918,777 → 64,555；`10^400` 1,733,342 → 57,753 / 1,734,146 → 59,352。29 帧和历史原字节一致，摘要 `307152c952879842`。不是整机/真机时间。93 次 CAS 一致，2 KiB 模型读 44,979 → 45,444（+1.0%）/ 45,286 → 44,661（−1.4%）。把转换循环置于算术库对齐边界前，避免 GCC10 最初 +7.5% 的回退。固件 +2,120 / +128 B，静态 RAM 和 CalcState 均不变。未刷机。
- [M/L](tests/arm/calc.py)：`2^91` 和 `-2^87` 可编码成恰好 25 字符的十六进制单元格；读取、原样再保存和重开保持精确；多一位则拒绝，旧值不变。普通变量 96 字节及槽位 431 字节的文本预算不变。

<a id="integer-recovery"></a>
**歧义整数恢复**。旧版八进制大数曾输出不带 `o` 的 `0200000000000000000000047`。在自动进制下，前导零按八进制扫描，超过有符号 64 位后，原解析器却按十进制回退。`#Calc1` 只注明代次及校验，不能证明作者意图。新版拒绝这种歧义，报告 `VARS!`，不自动转换、不覆盖任一槽；原先能正常读入的 `021` 仍是 17。遇到此状态：
1. 在电脑上备份全部 `calc_vars.txt`、`calc_vars.bak` 和可能存在的 `calc_vars.tmp`，保留原件。仅在副本核对最新有效负载。若有 `#Calc1` 头，CRC32 覆盖 `#Calc1 <8位代次> `（末尾空格）与正文，不含校验值和头部换行。不要直接改带校验的文件。
2. 按原始计算核实每一项。例如上例若源于 `2^70+39`，应为 `0o200000000000000000000047`（1180591620717411303463）；若原意是十进制，去掉前导零。不可确认则停止，不猜测。
3. 核对后将两槽及临时文件另存电脑、从设备移开，单独放回一份**无头**的 `calc_vars.txt`（保留各行变量名、原制表符和修正后的值）。安全弹出，开机检查变量与 M/L；原备份保留至确认无误。

#### 2026-12-13 · opt14：曲线测量与整帧绘图

- [显函数测量](System/applications/user/calc/CalcPlotAnalysis.h)不再求 64 点插值折线的斜率和最值。慢曲线进可取消 worker；`max((x-0.123)^2,x-0.25)` 原报极小点 x=0.07647、x=0.25 斜率 0.2866，现为 0.123 和 0.254。慢路径用更多直接代入换准确性，不承诺提速。最近一次测量值接入 Trace / NUM，改式或换采样即失效。三档左右割线拒绝常见尖点、极点和不稳定结果。
- 快曲线复用同窗 256 列定位候选，浮点宽并列改 129 点直接扫描。二次插值与单点收缩细化，含边界，不保证找到所有窄峰和未采样间断。绘制时复用上一个纵坐标；末列、裁剪、陡坡、精度不足仍走原路径。宿主 4,096 组二次曲线、256 个极点和 57,624 条定向线段通过。
- [双编译器按键](tests/arm/analysis.py)：`python3 -B tests/arm/analysis.py --baseline "$OLD" "$NEW"`。`sin(x)`、`(x-0.123)^2`、`sin(2*x)+cos(x)` 三组 **MATH + 2/3 整按键含重绘**，模拟 ARM 块 GCC10 2,146,480 → 800,717，GCC14 2,128,093 → 790,604；求值 561 → 144。测量前 62 帧与旧版逐字节相同（`1c3f5639d00e32e7`），慢曲线中途取消后原绑定、Ans 和下次测量正常。
- 双版镜像各 +5,144 B，静态 RAM 不变，CalcState 27,592 → 27,616 B；本组 UI 栈触及 1,488 → 1,528 / 1,520 → 1,560 B，worker 8,332 / 8,452 B 不变（非上限）。93 次 CAS 输出一致；2 KiB 模型读 GCC10 45,078 → 44,979，GCC14 46,321 → 45,286。非硬件计时，未刷机。

#### 2026-12-13 · opt13：2D 公式、矩阵与历史复用

- `SHIFT+方向` 直达边缘，边界空操作不重画。平移只更新公式区，不重复解析 Both 的输入行；跳过不可见字形，6 像素透明字形按行展开。无排版内存时纯文本也能滚到末尾。矩阵按同一行最大上伸和下伸之和排版，修正高下标、根指数和异高分式重叠。宿主 162 组混合基线、低内存及 82 帧与全重绘一致。
- 输入页和报错卡片用 `CopyE`，其余 `CopyR`，按 F1 或 ENTER 在光标处插入；相同错误草稿不重复粘贴。F2 标出下一页，F3 只在有可用转换时显示。F4/F5 切卡后退出定位到当前卡；从编辑器直达则保留草稿与焦点。转换或换页重置视口。
- [双版按键](tests/arm/formula.py)：`python3 -B tests/arm/formula.py --instructions --baseline "$OLD" "$NEW"`。预置历史中 125! 的 12 次平移、根式列表 10 次、8×8 矩阵 4 次，30 帧公式区像素相同（`36219498dff32729`；标题、软键及选中卡片有意改变）。GCC10 / 14 模拟指令：4,794,438 → 615,831 / 4,396,157 → 612,360；1,691,547 → 620,065 / 1,657,710 → 619,484；846,315 → 423,511 / 841,671 → 416,900。不含开窗或求值，非硬件延时。
- 本组 UI 栈触及 1,712 → 1,748 / 1,752 → 1,820 B（非上限）；未另辟字形缓存。对齐后 System −1,024 / −8 B，静态 RAM 不变。93 次 CAS 输出一致，2 KiB 模型读 GCC10 45,128 → 45,078，GCC14 45,459 → 46,321。未刷机。

#### 2026-12-13 · opt12：日常输入与函数编辑

- Calc/SYMB 记住实际绘制的 40/36 个字位，兼容一帧多键、左右滚动、行尾插入点和奇偶像素。光标与顶栏同时更新不再漏一次闪烁。切换焦点、弹窗、队列结果走原完整路径。Calc 的 ENTER 不再只记八层括号，复用 UI 暂存区，跳过双引号字符串，空间不够不改草稿也不计算；已不配对的输入原样给 Giac。
- [按键和模拟 LCD 回放](tests/arm/editor.py)：`python3 -B tests/arm/editor.py --instructions --baseline "$OLD" "$NEW"`。逐次模拟提交脏区，再与帧缓冲比较；线性/自然、精确/近似、错误和历史复用等 219 帧与 opt11 一致（`62b8fb1d547e877e`）。宿主另有 9,230 帧对照全重画及 10,752 组不同字节、奇偶起点和光标组合。
- GCC10 / 14，模拟指令数：普通短式 12 键 234,817 → 25,941 / 236,442 → 24,684；满行后 12 键 852,122 → 257,676 / 858,923 → 236,720；已打开 SYMB 后 16 键 4,532,396 → 34,937 / 4,562,233 → 32,673。三组 LCD 提交面积分别 58,368 → 1,944、58,368 → 34,740、520,192 → 2,592 像素。开框仍全绘（GCC10 270,197 → 270,283 指令）。非真机时延、总线吞吐或整机倍速。
- ARM `RunNativeCalc` 堆请求两版 27,552 → 27,592 B；静态 RAM 不变，System +1,048 / +2,072 B。93 次 CAS 输出相同，2 KiB 模型读 GCC10 44,427 → 45,128；GCC14 46,218 → 45,459。未刷机。

#### 2026-12-13 · opt11：3D 旋转、快捷视角和追踪

- 旋转视图 `4/6` 代替连续六次方向键，`2/8` 直达 15°/75°。编辑时仍是数字。F5/ENTER/NUM 切入追踪，F6/ON 返回旋转；不变底图只恢复 7×7 标记及状态区，同帧出现转动或缩放时重绘。旋转仍不重采样；填色按行求一对原三角形的覆盖并集，不填折叠面的空隙；线框和边线采用局部 4bpp 批绘，越界段回退。宿主独立逐点对照 16,384 组折叠、裁切、扁平四边形。
- [真实按键回放](tests/arm/orbit.py)：`python3 -B tests/arm/orbit.py --baseline "$OLD" "$NEW"`。6 类曲面、78 帧像素一致（`fb268b370c340817`），含孔洞、快速按键、视角边缘。默认视角向右，GCC10 / 14 的 ARM 动态块 288,423 → 119,937 / 271,942 → 114,172；由于条件执行，模拟指令数 1,430,312 → 965,528 / 1,401,258 → 1,031,991，降幅 32% / 26%。从此视角进入追踪 1,468,624 → 51,225 / 1,439,798 → 51,960 指令，退出 1,486,927 → 75,634 / 1,458,481 → 76,637；各次 LCD 提交 32,512 → 6,975 像素。非真机帧率。
- 追踪中移一点多 6 个动态块，仍提交 3,254 像素。3D 主状态 5,976 B、静态 RAM 不变，System 两版均 +3,120 B。93 次 CAS 输出相同，2 KiB 模型读 GCC10 45,000 → 44,427，GCC14 45,626 → 46,218；保留布局，不为单一编译器迁移代码。

#### 2026-12-13 · opt10：Python 查错、重跑和滚动

- 目录左右每页 5 项，长名称补显末尾；F3 重扫和读目录失败后重试按精确文件名找回条目，消失不按旧序号替换。源码与结果页左右每页 10 行，F2/F3 首尾，ON/F6 停止运行，F5 重跑只读快照。结果页 ENTER/F6 恢复源码阅读位置。F1 Locate 从 VM 最内层 `<stdin>` traceback 的物理行号定位，高亮首个折行；不是解析输出。无可定位行则不显示。内部 `hp39_mpy_run` 增加可空行号输出，仅传回整数；第三方 vendor 未改。
- [按键回放](tests/arm/python_flow.py)：`python3 -B tests/arm/python_flow.py --baseline "$OLD" "$NEW"`。物理行与屏幕行区分，含长行、CRLF、嵌套错误、伪造输出、中断、重跑、长名、目录插入/删除/读错。每 64 B 一枚索引，不变行移位；与强制全重绘逐帧一致，内容摘要 `8eb7d0f1`。末尾上 8 行再下 8 行：GCC10 / 14 的 36 行脚本 359,144 → 91,520 / 354,256 → 83,226 ARM 动态块，8 KiB 混合长短行 1,507,385 → 117,615 / 1,501,209 → 110,079；行解码 4,768 → 28，提交 520,192 → 339,968 像素。建索引令混合脚本首次打开 +1.1%，全部空行的极端样例约 +8% 至 +9%。
- ARM 两编译器实测 Python 界面按需分配 4,324 → 4,920 B；最大文件测试另请求源码 8,193 B、GC 区 24,576 B，退出恢复（非全系统堆峰值）。`python_app.py` 触及 UI 栈 712 / 728 B，工作栈 12,672 / 12,656 B，屏幕摘要 `a25f28c5`。静态 RAM 不变；System +1,096 / +1,088 B。93 次 CAS 回放输出相同，2 KiB 模型读 44,660 → 45,000 / 46,646 → 45,626。未刷机，未实测 USB、硬件时延或功耗。

#### 2026-12-13 · opt9：隐式曲线重采样

- 保持 64×24 粗网格、细分、鞍点和极点判定。二进制浮点按位分类，接近阈值仍用原公式。仅纯 RPN 在相邻格复用同方向的交点及拒绝标记，混合表达式复用坐标数组；Giac 回退不缓存求值。可见 Y 仅在最后转换两个端点。准备坐标时短暂的取消信号也会保留。
- `./tests/run.sh` 增加 65,536 组边界分类和中断。`g++ -std=c++11 -O2 -ffp-contract=off -I"$TREE/System/applications/user/calc" tests/plot/implicit_replay.cpp -o "$TMP/replay" && "$TMP/replay" | sha256sum`：`TREE` 分别指向 opt8 与当前源码，6,080 例有效性、自动范围和位图均为 `5b0c6b52839b2e883098ea730e41db2b1a7072dd9190d72092b7b7553acc4fe3`（本机 x86_64、同一 libm）。
- `python3 -B tests/arm/implicit.py --baseline "$OLD" "$NEW"`：11 个方程编译后各重采样一次，GCC10 / 14 的 ARM926 动态块数 10,270,792 → 4,585,782 / 10,136,343 → 4,860,528。圆 2.39× / 2.21×，`sin(x*y)=0.5` 1.85× / 1.77×。真实菜单键首绘、两次缩放、平移四组（含 UI）合计 2,354,623 → 1,261,907 / 2,330,960 → 1,312,878；29 帧、12 张位图与边界逐字节一致，第 193 次 sin 处中断、丢弃未完成图并恢复。不是整机耗时。
- 代价：该按键组 Worker 栈触及 6,284 → 7,536 / 6,396 → 7,584 B（分配 28 KiB），不新增堆和常驻数组。System −2,032 / −4,184 B，93 次 CAS 回放输出相同，模拟 2 KiB 读 45,599 → 44,660 / 45,430 → 46,646（GCC14 +2.7%；试验过的链接重排未能双端同时改善，未采用）。真机等待、供电与 NAND 尚未验证。

#### 2026-12-13 · opt8：列表统计、散点追踪与整数 ABI

- `GRID_STATS` 直接读取当前 L 槽，不解析显示字符串、不调用自定义函数、不改 Ans、历史及存档；编辑中先完成保存。限 1–24 个有限实数；等长配对，不丢行。接受普通整数、小数、分数及受限纯数表达式；拒绝无法无损转为 double 的大整数、符号项及复数。小数受已存 Giac 数值精度限制，超出 binary64 的离散度或拟合系数提示范围。使用 2 的幂缩放、补偿求和及二次中心化。总体 SD 除以 n、样本 SD 除以 n−1（本版 Giac 分别为 `stddev`、`stddevp`）。常数 X 无唯一拟合；常数 Y 的相关系数无定义。散点图按列各自最值映射，读点不发新请求。
- `CalcEngine.cpp`、`CasStubs.cpp` 的 `giac.h → first.h` 原先早于配置，错选 GNU GMP 头文件。改为同核心顺序并静态断言。双 GCC 的 39 + 2 个包含 `first.h` 的编译单元实查均启用 `USE_GMP_REPLACEMENTS` 和 `HAVE_LIBTOMMATH`，链接无 `__gmp*`；禁用命令、精确大整数及分数存取已回放。BSS 各少 2,672 B，System 比 opt7 增 5,184 / 5,176 B。Calc UI 代码移到热点数学代码之后，LibTomMath 对齐 2 KiB，93 个 VROM 回放答案相同，模拟读 46,911 → 45,599 / 45,775 → 45,430；GCC14 日常集 5,390 → 5,453 略增。
- `./tests/run.sh` 加入 6,000 组 long double 参考。`python3 -B tests/arm/stats.py --baseline "$OLD" "$NEW"`：APPS → 目录 → NUM → Fit → Plot → 返回，双编译器帧摘要 `b4aadddc`，这组 UI / Worker 栈最高触及 1,336 / 2,308 与 1,360 / 2,284 B。24 行 X=0..23、Y=5X+1，与 opt7 单条 DEC 聚合表达式比较，单列 189,879 → 12,515 / 193,940 → 13,785，配对 524,885 → 28,147 / 532,059 → 29,630。统计返回二进制报告，旧表达式还包括解析和格式化；这是 Worker ARM926 动态块数，不是同一指令、全机或实机耗时。未刷机。

#### 2026-12-13 · opt7：Trace ↔ NUM、绘图弹窗与 4bpp

- Trace 以内部 x（含精确跳点）定位表格，首行可返回图上；`F6` 不提交定位。固定起点 + 有符号行号生成 6 个 x，拒绝步长被舍入、行号越界和无法表示的重定位。单步只搬 5 行并算入屏一行；跨页、积压按键、曲线编译、覆盖提示等走完整绘制。4bpp 字形掩码、填充和同屏搬移保留剪裁、奇偶像素及重叠语义。编辑数值弹窗只重画弹窗范围。
- `ASAN_OPTIONS=detect_leaks=1 ./tests/run.sh`：9,120 个字形样例、512 个填充样例，1,063 个表格/弹窗交互与强制全刷同帧。`python3 -B tests/arm/table.py --baseline "$OLD" "$NEW"`（安装 Unicorn 和 pyelftools，参数为 opt6、新版的同工具链 `sys.elf`，可省略 `--baseline "$OLD"`）：真实 APPS→SYMB→PLOT→NUM 按键，GCC 10 / 14 帧摘要均 `39778bec`。
- ARM926 模拟动态块数（非真机时延）：双列 32 次滚动 3,273,228 → 228,721 / 3,276,346 → 225,400，点求值 384 → 64；两次整页翻页 203,419 → 95,102 / 203,649 → 94,407。四曲线 Jump X 编辑 `-0.1` 的 4 帧 2,952,987 → 54,374 / 2,915,024 → 53,449（不含首次进入和提交）。该组 UI / Worker 栈触及最高 1,504 / 3,280 和 1,528 / 3,340 B，非全程序峰值。
- `CalcEngine` 与 UI 之间隔 1 KiB 页界，93 个 VROM 回放答案相同，模拟 2 KiB 读合计 46,294 → 46,911（+1.33%，仍有回退）/ 46,768 → 45,775（−2.12%）；两版静态 RAM 与堆起点不变，System 镜像 +96 / −2,968 B。实机 LCD、长按队列和 NAND 时延待验。流程基准见 [工作流对标](WORKFLOW_BENCHMARK.md)。

#### 2026-12-13 · MicroPython、英文固件、3D 热路径与 RTC

**独立 Python。** [桌面入口](System/graphics/UICore.cpp)走 `HOME → 2` 或 Python 磁贴；`F4` 仍是桌面 Sys。传输及脚本示例见 [README §4.4](README.md#44-访问内部存储usb-大容量存储模式) 和 [hello.py](examples/python/hello.py)。引导 F2 数据盘由主机独占，先在主机安全弹出再按设备 VIEWS。F3 维护盘不是脚本盘。[应用](System/applications/user/python/PythonApp.cpp)仅在前台读取文件，关闭成功后才允许执行，`ENTER` 预览不自动运行。F5 使用同一份只读快照，换文件或 F3 重扫再打开才载入修改。上限定义在 `HP39_MPY_SOURCE_MAX`，8 KiB 含可选 UTF-8 BOM；根目录最多扫描 512 项，列出前 24 个有效 ASCII 名（≤63 B），更长或嵌套路径走 Files。输出保留末尾 64×40 字符，非 ASCII 以占位符显示。

- [运行时](System/third_party/micropython/hp39_mpy.c)来自 [MicroPython 1.28.0 embed](https://github.com/micropython/micropython/tree/v1.28.0/ports/embed)，带 [MIT 许可](System/third_party/micropython/vendor/LICENSE)，普通构建无需联网。独立复现：取 [v1.28.0 源码包](https://codeload.github.com/micropython/micropython/tar.gz/refs/tags/v1.28.0)，在项目根目录执行 `sh System/third_party/micropython/vendor.sh /absolute/path/v1.28.0.tar.gz /tmp/hp39-mpy-verify`，然后 `diff -qr System/third_party/micropython/vendor /tmp/hp39-mpy-verify`。脚本校验 SHA-256，套用 [检查点补丁](System/third_party/micropython/hp39-guards.patch) 再按固定配置生成，本轮独立重建逐字节一致。仅在 MicroPython target 重命名 `mp_init` 为 `hp39_vm_init`，避免覆盖 LibTomMath；两套工具链均以 `nm -g --defined-only` 核对两侧全局定义交集为空。
- 每次 F5 新建 VM 与 24 KiB GC 区，互斥借用 Calc 的 28 KiB 静态栈与 TCB。任务完成、出错或取消后由 UI 收回任务、堆和栈，不能并发占用。启用 double、math、MPZ，不开 VFS、JIT、FFI 或自动运行（opt16 增加交互输入）。源码长度不是编译成功保证。VM 设 12 KiB 栈检查阈值，留出 C 调用余量；集成测试最高触碰 UI 栈 712/728 B、工作栈 12,664/12,648 B（GCC 10/14，非硬上界）。ON/F6、30 s 计时、100 万检查点预算都经安全点终止；`except:` 无法吞掉强制停止，但单次 C 库调用可延迟响应。只执行可信脚本，不把资源限制当作沙箱。
- [ARM 按键测试](tests/arm/python_app.py)覆盖启动页快捷键、磁贴、Files 子目录、预览期间磁盘内容改变、短读及 4,097/8,192/8,193 B 边界。不执行空文件或含 NUL 文件。验证示例输出、大整数和 GC、递归/内存/语法异常及重跑、长循环与原生 sum 取消、超时、HOME 回收。两编译器共同帧摘要前缀 `ea8d0535`。

**3D。** [投影](System/applications/user/surface/SurfacePlot.h)保留 25×25 采样，缓存视图不变的中间量；单轴表达式复用同一行或列。对最外层除法、分母只依赖单轴时，跨分母变号的面片留空，避免 `1/(x-0.05)` 中间的假墙。不能识别所有未采到的极点（例如偶重零点）。[交互](System/applications/user/surface/SurfaceApp.cpp)显示方位 A、仰角 E 和缩放比例，长按连移，忽略边界空操作。追踪复原光标下的 7×7 像素，不重画整个网格；取消新图保留旧图和光标。按需主状态由 5,120 B 增到 5,976 B，退出释放；UI 栈触碰 1,272/1,296 B。

| ARM926 同输入，上一轮 → 本轮 | GCC 10.3.1 翻译块 | GCC 14.2.1 翻译块 | 额外核对 |
|---|---:|---:|---|
| 默认首图 | 794,030 → 563,087 | 774,028 → 544,850 | 两版均 50 次 RPN |
| 向右旋转一次 | 346,734 → 317,620 | 325,912 → 302,061 | 都不重新采样；LCD 提交 32,512 → 25,088 像素 |
| 追踪一步 | 347,059 → 13,871 | 326,194 → 13,825 | 一次读点；LCD 提交 32,512 → 3,254 像素 |
| 单轴 sin(x) 重建 | 946,909 → 546,851 | 919,751 → 526,888 | RPN 625 → 25 次 |

宿主 3,600 组投影用例，ARM 回放对照新旧默认网格与旋转像素、局部追踪对整帧、无效输入和内存不足回退。新版本两编译器共同帧摘要 `b283ad68`。约 96% 的翻译块下降仅适用于追踪，旋转下降约 7–8%，均非实机帧率。

**英文与体积。** 字形表共 261,696 + 4,576 B；只去掉字库、译文和显示支持的同路径控制构建，镜像分别少 272,464 / 273,488 B，静态 data+bss 少 224 / 208 B。纳入 Python、3D 等全部改动后，相对上轮实物，System 3,741,556 → 3,558,068 B、3,786,296 → 3,608,016 B，净省 183,488 / 178,280 B；静态 data+bss 均净增 224 B，逻辑堆上界均少 224 B。这不是多出同等容量的 SRAM 或 USB 盘。保留 FatFs CP936 是为了读旧盘，不再渲染汉字；Files 仅对显示副本使用 `\xHH`，访问仍用原字节。旧 `language=1` 配置正常恢复其他字段，下次保存写 0 兼容旧格式。

**RTC。** 旧版启动已经不再脉冲 SFTRST，开机不会写零秒数。原逻辑仍有两个可重现问题：NEW_REGS 超时后继续清 AUTO_RESTART，以及无 32.768 kHz 晶振标志时清除 24 MHz 供电。[修订](OSLoader/drivers/stmp_rtc.c)仅在复位和时钟门释放、NEW/STALE 同时就绪后写寄存器，每步等待上限 50 ms。只有单独读侧滞后允许尝试 FORCE_UPDATE；没有 32 kHz 标志保持振荡器配置，有标志时先选新源再停旧源。启动、关机、显式设时及微秒计数回绕都用链接后的 [寄存器模型](tests/arm/rtc.py) 回放。超时会放弃后续写入，不会为保时无限阻塞关机。保留模拟秒数不等于真机晶振在关机后仍运行，需电池在位实测；完全失电无法靠软件保证保时。

**复现。** 两份独立构建均 `EXISTOS_ENABLE_USB_CHARGING=OFF`，安装 Unicorn、pyelftools 后按编译器分别设置 `OLD`（上轮同工具链 sys.elf）、`NEW`（本轮 sys.elf）、`ROM`（本轮 rom.elf）。不连硬件、不刷机。

```sh
ASAN_OPTIONS=detect_leaks=1 ./tests/run.sh
python3 -B tests/arm/rtc.py "$ROM"
python3 -B tests/arm/surface.py --baseline "$OLD" "$NEW"
for t in english python_app keypad calc numeric; do python3 -B tests/arm/$t.py "$NEW" || exit 1; done
for t in segments sampling slots; do python3 -B tests/arm/$t.py "$OLD" "$NEW" || exit 1; done
for mode in '' --supplement --algebra --practice; do python3 -B tests/arm/vrom.py $mode --check "$OLD" "$NEW" || exit 1; done
```

8 组宿主与双工具链各 14 组 ARM 测试通过；12 条 2D 曲线、2,044 段线、18 个满槽和 93 项 CAS 结果通过同编译器对照。93 项 2 KiB 模拟读数 GCC 10 为 46,806 → 46,294（−1.1%），GCC 14 为 46,348 → 46,768（+0.9%，代数子集 21,199 → 21,636）。真机 USB 往返、RTC、NAND、实际 LCD 帧率与任务调度仍须按加固指南验收。

#### 2026-12-13 · 上轮：主菜单、在途求值与独立 3D Plot

- **入口与生命周期**。[桌面](System/graphics/UICore.cpp)的 `HOME` 回应用页，`APPS` 进 Calc，`3` 在应用页进入 3D。Calc 内 `APPS` 回编辑器，`SHIFT+HOME` 仍是模式页。普通表达式计算时按 `HOME` 不打断求值：[同一个 UI 循环](System/applications/user/calc/CalcApp.cpp)暂时画启动器，方向键可选卡片，`APPS` 返回原会话，`ON` 请求取消。此时不启动其他应用、不读写桌面文件、不创建第二个键盘消费者。留在主菜单等完成会按原路径接收结果、记一次历史、保存并退出，解除锁定。重新进入 Calc 可看历史与已保存变量，不保留临时 Ans、草稿或图形会话。结果恰在按键前到达也要先接收再销毁。不是多任务切换；不把此机制扩展到绘图或 M/L 写入，保留编辑保护。
- **3D 取舍**。[3D Plot](System/applications/user/surface/SurfaceApp.cpp)直接复用 UI 栈与 4bpp 帧缓冲，不启动 Giac 或新任务。进应用分配 5,120 B 主状态，退出释放；实际测试触碰 UI 栈 1,208 / 1,240 B（GCC 10 / 14，栈共 4 KiB，非最坏上界）。[采样器](System/applications/user/surface/SurfacePlot.h)只接受 `z=f(x,y)` 右侧实数 RPN、弧度、显式乘号，95 字节、72 条操作、16 个常量，单独限制解析深度。每轮推进一行，25×25 含边界；先算 staging，再提交 16 位归一化高度。取消、语法错误或没有有效四边形均不替换上次可用网格。分离加、减、乘的独立 x/y 子树，不调换操作数。纯旋转和缩放用 Q8 平行投影，不再采样；Trace 只重算读数点。无效或超出 float 范围的样本使邻接面留空，不能保证发现网格之间的极点。适屏投影并非等比例，按远近画面片，无深度缓冲，不是 Giac plot3d、隐式面或任意实体建模。退出不保存公式。
- **成本与回归**。按本轮开始时工作区重建（含已有 RTC/电源修复，未改 OSLoader），系统镜像分别增加 8,208 / 9,240 B，静态 data、bss 和堆起点不变。与本轮未批绘的首版 3D 原型比较，默认 `sin(x)*cos(y)` 首屏 50 次子式求值，ARM926 翻译块 993,568 → 793,916 / 977,924 → 773,908；右转零次求值，538,547 → 346,715 / 532,114 → 325,892。按裁剪区一次标脏、短跨度直接填充；首屏与旋转像素不变，两编译器整组帧摘要同为 `cab20d99…`。八组宿主含 LSan/ASan/UBSan 通过，新增 2,520 种投影与裁剪像素对照。分别对照本轮前两套 ELF，93 项 CAS 输出、12 条 2D 样本/范围、2,044 份线段帧及 18 满槽通过。四组模拟 2 KiB 读取合计 48,414 → 46,806（−3.32%）/ 45,501 → 46,348（+1.86%；代数 20 项 20,539 → 21,199）。2D 重采样块数 858,440 → 866,245 / 858,904 → 858,178。翻译块和读页不是实机耗时。未刷机，RTC、长按、并发抢占、LCD 与真机栈余量待验。
- **复现**。详见下文既有回归；另运行以下命令。两个 ELF 可分别或同时传给 surface.py。该脚本经实际桌面启动，检查首屏、转动、编辑、失败回滚、取消及交接；keypad.py 在求和执行中延迟工作线程，覆盖切回、完成与取消。若留存同 UI 的早期 3D 原型，可用 `--baseline 原型.elf` 对照。

```bash
ASAN_OPTIONS=detect_leaks=1 tests/run.sh
python3 -B tests/arm/surface.py build/System/sys.elf
python3 -B tests/arm/keypad.py build/System/sys.elf
```

**上轮 MicroPython 可行性原型（本轮已集成，见本节首段）**。独立内置应用比常驻或加载外部 ELF 更合适。临时 [v1.28.0 embed](https://github.com/micropython/micropython/tree/v1.28.0/ports/embed) 示例用 GCC 10、ARM926EJ-S Thumb `-Os -mfloat-abi=soft`、nano/nosys、分段回收。最小编译器与 GC 的 text 为 63,500 B；开启 double、math（无 special functions）及 MPZ 后 text/data/bss 为 100,032/100/17,544 B，含 16 KiB GC 区和 768 B 测试输出。Unicorn 可执行正弦、根号、`10**40`、200 项列表与 GC；测试栈约 1,000 B，并非 VM 深递归上界。此试验没有计设备 UI、文件和设备运行时适配。建议仅前台按需分配 GC 区、退回释放，不启用 JIT/FFI；接入前需验证 Ctrl+C 安全点、解析/递归栈、低内存回收、受限文件访问与真机分页。不要在 4 KiB UI 栈上直接运行任意脚本。

#### 上轮复核 · 求和、科学计数与极值

对照同一工作区上轮 GCC 10.3.1 / 14.2.1 的 `d0f930fd` / `8092e2ac`；新镜像为 `8bd4e61f` / `dc188908`。只改主系统、测试和文档，没有刷机。两套主系统分别增加 5,408 / 4,392 B，静态 data、bss 和堆起点不变。保留一个 CalcEval、原 Giac 变量表、历史与槽位格式。

**输入和边界**。`SHIFT++` 与 `F2 → 7` 共用 `sum(,x,1,10)` 模板。`MATH` 的求和、连乘、序列一并对齐实体 `x` 键；`linsolve` 初始光标移进第一对方括号。手输 `k` 仍可用；`i` 是虚数单位。旧版 `sum(x,x,1,1000)` 成功，1,001 至 100,000 项内的典型输入会碰到列表上限，100,001 或一百万项反而可能进入闭式算法。`Result too large` 是结果结构复杂度保护，`Result too long` 是显示文本限制，都不同于浮点范围。

- [求和入口](Libs/src/khicas/intg.cc)只匹配带引号的 Giac 语法树、单个小写变量（不含 e/i）、有序且能精确表示为 int32 的整数端点、默认单位步长。至多八个扁平整数系数单项式、次数 0–3，可用前缀差直接算；三角数用有符号 64 位，后续乘法进入 Giac 大整数。`sum(x^2,x,1,1000000)` 在 EXACT 得 `333333833333500000`。不依赖全局 `x`，不对任意表达式做文本替换。
- DEC 只对 `sin(x)`、`cos(x)`、`sqrt(x)`、`1/x` 和 `1/x^2` 等已识别实数形式走 10,000 项以内的 Neumaier 补偿求和，逐项检查中断；整数度数先按象限归约。无整列临时结果。对 1,001–100,000 项中原会撞列表上限的这批形式区分 `try DEC` 和 `DEC limit 10000`。更长区间仍可能触发 Giac 的其他算法，不保证成功。未放大全局 `seq` / `product` 的列表上限，未将 EXACT 静默改成 DEC。
- 非单位步长、反向、奇点、负数实根域外、未识别函数和嵌套作用域回到 Giac；例如 `sum(x,x,5,3) = -4`。`sum(1/x,x,-1,1)` 未绑定 `x` 时返回 Pole；若先 `x:=42`，原生回退返回 infinity，前后相同，快速路径不会将其算成有限数。通用短区间长度用宽整数，避免在 INT_MAX 结尾自增溢出；端点裁剪也响应中断。

**数值和呈现**。在 [Modes](System/applications/user/calc/CalcApp.cpp) 增加 Auto/SCI、CAS/6/9/12/13 位偏好，配置缺项和非法位数回默认。`Digits(6)` 在 CAS 档生效，`scientific_format(1)` 在 Auto 下也可请求科学显示；用 `scientific_format(0)` 恢复。新标量小数和 S<>D 预览默认从旧的约 9 位改为最多 12 位，SCI 去冗余尾零和指数前导零。嵌套表达式仍用 Giac 自身打印。输出字符串不回灌变量、槽位、旧历史或绘图。Giac 仍是打包浮点，尾部位数受限，未引入 MPFR；低于正常数范围时有效位继续减少，`1e-320` 的实际存值显示约 `9.96036342016e-321`。

[大整数转换](Libs/src/khicas/gmp_replacements.h)从 LibTomMath 位段直接提取 53 位，结合舍入位与剩余位做最近偶数舍入，保留正负号；不再把大整数转十进制再读回。旧版大于 1,023 位一概返回正无穷；现在 `±2^1023` 与 `±10^308` 均可近似。巨大分母按 2 的幂缩放再倒数，`10^(-309)` 不会提前归零。非零字面量若越界或在打包时消失，解析阶段拒绝，`q:=1e-400` 不覆盖旧 `q`。DEC 最终转换能识别非有限小数和可确认的非零分数/指数式下溢，不覆盖旧 `ans`；不承诺发现任意复合表达式早已发生的中间下溢。EXACT 只将超长的纯十进制幂和倒数缩写为可回输的 `10^400`、`10^(-400)` 等，`170!` 等其他过长结果仍须用 `ans` 续算。

**可复测工作量**。下表用 [numeric.py](tests/arm/numeric.py) 的固定顺序在初始化后装钩并清空 TB 缓存，统计 ARM926 Unicorn 的翻译块执行次数，不等于真机时钟、耗时或整体加速比。短算式可能更慢：EXACT 本来就可直接给答案，DEC 还可能需要转换；两种模式都可能计算 S<>D 备用表示。选择模式应以是否要精确结果为先。

| 输入与模式 | GCC 10.3.1 上轮 → 本轮 | GCC 14.2.1 上轮 → 本轮 |
| --- | ---: | ---: |
| `1/7` EXACT | 11,633 → 12,503 | 12,558 → 13,452 |
| `1/7` DEC | 11,654 → 12,027 | 12,572 → 12,962 |
| `sum(x^2,x,1,999)` EXACT | 800,301 → 15,234 | 789,113 → 16,341 |
| 同上 DEC | 800,581 → 15,733 | 789,373 → 16,822 |
| `sum(sin(x),x,1,1000)` DEC，RAD | 1,715,163 → 409,215 | 1,703,980 → 401,850 |
| `sum(1/x^2,x,1,33)` DEC | 769,384 → 21,436 | 765,199 → 22,574 |
| `sum(sqrt(x),x,1,15)` DEC | 146,530 → 19,825 | 147,253 → 21,261 |
| `sum(x,x,1,1000000)` EXACT | 230,771 → 37,896 | 229,187 → 38,829 |
| `2^900` DEC | 542,514 → 16,095 | 539,190 → 17,243 |
| `solve(x^2=2,x)` EXACT / DEC，本轮 | 132,951 / 55,138 | 132,282 / 56,045 |

11 次直接 `mpz_get_d` 微基准：GCC 10 从 1,157,062 降到 1,227 块，调用栈触碰 848 → 96 B；GCC 14 从 1,148,736 降到 1,110 块，856 → 104 B。不是整机或整次求值指标。两套 ARM 均对照 Python `float(int)` 测 1,270 个正负样本，含中点、跨 limb 和溢出边界；逐项求和以 Python 大整数及 `math.fsum` 对照。真实 worker 在第 73 次 `sin` 调用处模拟 UI 取消，旧 `ans` 保留，下一题可算。

四组 [VROM](tests/arm/vrom.py) 按标准 / supplement / algebra / practice 独立冷启动共 93 项，GCC 10 模拟 2 KiB 读页 12,680/7,549/21,341/5,839 → 12,733/7,846/21,864/5,971，总计 47,409 → 48,414（+2.1%）；GCC 14 为 12,125/7,099/21,600/5,364 → 12,085/7,323/20,539/5,554，总计 46,188 → 45,501（−1.5%）。同编译器前后只变 6 个标量小数输出，已按数学库 12 位参考值校验；跨编译器仅 `int(x*exp(x),x)` 两因子次序不同，旧构建亦然。`--check` 仍做严格字符串对照，故不能声称这些差异逐字相同。

宿主 8 组（含 ASan/UBSan 和泄漏检测）、两套 ARM 的 calc/keypad、18 槽、12 组绘图、分段像素均通过。按键回放含三种求和入口、配置保存重开、缺项和异常值回退，UI / Worker 栈触碰最高 1,580 / 3,808 B（GCC 10）、1,604 / 3,800 B（GCC 14），不是完整应用最坏栈界。真机响应、NAND、按键中断延迟仍待验收。复跑时给 `NEW` 和 `OLD` 指定同工具链的当前/上轮 `System/sys.elf`，需 Unicorn 2 和 pyelftools；只有新 ELF 时去掉 `--baseline "$OLD"` 即可验证正确性。

```bash
ASAN_OPTIONS=detect_leaks=1 tests/run.sh
python3 -B tests/arm/numeric.py --baseline "$OLD" "$NEW"
for t in calc keypad; do python3 -B "tests/arm/$t.py" "$NEW"; done
for t in slots sampling segments; do python3 -B "tests/arm/$t.py" "$OLD" "$NEW"; done
for dataset in '' --supplement --algebra --practice; do
  python3 -B tests/arm/vrom.py $dataset "$OLD" "$NEW"
done
```

#### 上一轮 · 小数持久化、历史恢复与输入性能

复核对象是本次接手时已有六项 VIEWS 和恢复保护的工作区。GCC 10.3.1 / 14.2.1 的对照镜像为 `f2458d09` / `8d86d446`，新镜像为 `d0f930fd` / `8092e2ac`。保留单个 CAS 任务、共用 Giac 变量表、双文件快照与 3×3 目录。已在 ARM 回放验证桌面 HOME、APPS、VIEWS、保存后重开、命令行修改、求值和撤销。具体按键见第 4 节。未刷机。

- **小数**。旧版用显示字符串保存，`1.000000000001` 重开成了 `1`，`0.1234567890123` 只剩 `.123456789`。现在普通浮点标量和标准 M/L 向量中的独立双精度单元用可还原为同一 Giac 浮点值的十进制文本，编辑器也使用该表示。该轮显示精度不变，本轮改为标量显示可调。混合分数、科学计数法和计算得到的长小数已测试。嵌套符号表达式、复数及特殊向量仍走 Giac 打印，未承诺任意对象无损往返。旧快照已舍入的位数无法恢复。
- **范围**。单元文本上限 15 → 25 字节，整槽求值后的文本仍限 431 字节，超限保留草稿与原绑定。目录和清除只交换元数据。编辑器与工作任务分别复用各自的 VARS 缓冲，静态 RAM 和堆起点不变。拒绝非有限单元值和注释分隔符。修正 [Giac 数字打印](Libs/src/khicas/gen.cc)对最小负整数取反和大浮点数先转整数的问题。
- **历史**。[存储层](System/applications/user/calc/CalcStorage.cpp)以 1 KiB 分块校验和解析，复用首帧前的空闲 UI 缓冲。切换 CRC 候选时先重置临时记录。无法可靠读取时显示 `HIST!`，本次会话禁止覆盖旧历史，退出时若有改动会提示。变量与历史彼此独立。保存历史仅申请实际正文长度加一字节。两份 9,000 B 历史正文下，GCC 10 ARM 回放启动时 FatFs 读取 109 → 11 次，18,050 → 9,050 B。另测双槽回退、瞬时读错后恢复、CRLF、无末尾换行和精确/近似双表示。
- **输入**。编辑器已有未保存标记时，继续输入或退格重画当前单元，ENTER 在尺寸不变时更新焦点和数值条。同一帧涉及多个编辑位置时整屏重绘。宿主 138 帧（含上轮 94 帧和 44 帧输入、退格及前进）逐帧等于整屏绘制，提交矩形总面积 4,486,656 → 772,226 像素（−82.8%）。Trace 510 帧对照通过。

[18 槽 ARM 回放](tests/arm/slots.py)仍使用 4,342 B 整数数据。原 Thumb 版本每位调用两次除法辅助函数，现仅将十进制整数写入函数编为 ARM `-O2`，两套工具链均生成 `UMULL`。修改后正文逐字节相同，相同内容零写入。下表为 Unicorn 翻译块执行数，不能换算成真机耗时。

| 操作 | GCC 10.3.1 | GCC 14.2.1 |
| --- | ---: | ---: |
| 打开两个目录并读取全部 18 槽 | 188,194 → 76,730（−59.2%） | 204,298 → 88,005（−56.9%） |
| 改一格并提交 | 183,110 → 67,833（−63.0%） | 187,924 → 72,812（−61.3%） |
| 相同内容保存 | 188,188 → 72,481 | 193,006 → 77,464 |
| 该回放工作栈触碰，字节 | 1,608 → 1,904 | 1,608 → 1,896 |

[原生键盘回放](tests/arm/keypad.py)包含满历史时，UI / Worker 栈触碰最高分别为 1,332 / 3,808 B 和 1,308 / 3,800 B。8 组宿主 ASan、UBSan 和独立泄漏检查通过。两套 ARM 的 12 条曲线、2,044 帧线段和 93 项 CAS 结果均与对照一致。模拟 2 KiB 读页按原 35 项、补充、代数、课堂依次为 12,680 / 7,549 / 21,341 / 5,839 和 12,125 / 7,099 / 21,600 / 5,364。合计 47,204 → 47,409（+0.43%）和 46,348 → 46,188（−0.35%）。镜像增加 1,104 / 1,088 B。未调整 VROM 容量、时钟或充电设置。真实 FatFs 栈、按键时序、低电量、断电和 NAND 延迟仍需真机验收。

复现沿用下节命令。仅第一份 ELF 使用旧版 16 字节单元布局时，槽位命令改为 `python3 -B tests/arm/slots.py --base16 "$BASE" "$NEW"`。只测当前固件可直接运行 `python3 -B tests/arm/slots.py "$NEW"`。

#### 上一轮 · M/L 槽位、恢复保护与 VIEWS

基线为上一轮 `83b84b7d` / `d801c3a4`，本轮为 `f2458d09` / `8d86d446`，依次为 GCC 10.3.1 / 14.2.1。隔离构建，USB 充电关闭。镜像分别增加 2,408 / 2,424 B，静态 RAM、堆起点和 OSLoader 大小均不变。未刷机。

- **现有能力与改动**：`bb78f4c` 已有 3×3 槽位目录、Giac 绑定、双快照与桌面 `HOME` 直达入口。保留这些实现，修复文档中的旧键位描述。`VIEWS` 在 Calc 打开六项视图选择器，不再只逐级退回。从该菜单看图不会把草稿塞进曲线槽。从图表进入 M/L 后，插入或求值会回计算页；只浏览后返回则留在原视图。旧版在“放弃修改？”上按 `HOME` 会显示“F5 保存”却仍执行放弃，现先解除确认状态。按键详见第 4 节。
- **复现与保护**：旧版在恢复含 `M1=[[41]]` 的文件时若发生读错，目录会显示全空。恢复 I/O 后保存 `L1=[5]`，新快照只剩 L1。现在[读取层](System/applications/user/calc/CalcStorage.cpp)区分三条路径均不存在、成功读取与读失败。CRC 损坏时可退回另一个完整代次；不可读、分配失败或载入记录不完整则不发布部分变量，不允许本次会话覆盖变量文件。用 `HOME` 退出、检查存储后 `APPS` 重试。兼容旧文本和 `.tmp`，历史仍走原分块读取。Giac 对恢复内容求值，只使用可信备份。
- **提交**：仍使用同一 Giac 表，目录保存/清除会连同可持久化的其他变量一起提交。命令行 `M1:=2^2000` 等超限值不再在另一次保存时被静默略过；整份快照拒绝提交，先化简或清除超限槽。普通变量仍为小对象限额策略。取消检查覆盖序列化结束至写盘前；开始 FatFs 写入后以实际返回为准。短写、取消或失败不丢编辑草稿，提交失败回滚当前绑定。若设备在写入完成但同步/关闭返回错误，掉电后可能选中新旧两个完整代次之一，不承诺物理原子性。
- **内存与算术**：校验时仅为所选正文分配长度加一字节，回退前释放失败候选；没有文件时不预留 12 KiB。保存按当前绑定估算单个有界缓冲，普通变量最多 24 项、4 KiB 预算，命名槽另计 18 项。整数编解码只加速默认十进制、无特殊子类型、绝对值不超过 999,999,999 的小整数；其他情况仍走原 Giac 打印和解析。没有新建常驻的 18 份副本。

[ARM 槽位回放](tests/arm/slots.py)使用同一份 4,342 B 变量正文，包含 9 个 5×5 矩阵和 9 个 24 项列表。两版提交结果逐字节相同，不改内容时零写。下表的翻译块是 Unicorn 执行工作量，不等于真机周期或毫秒。

| 操作 | GCC 10.3.1 | GCC 14.2.1 |
| --- | ---: | ---: |
| 两目录及读完 18 槽，翻译块 | 364,978 → 188,194（−48.4%） | 385,685 → 204,298（−47.0%） |
| 改一格并提交，翻译块 | 340,296 → 183,110（−46.2%） | 380,989 → 187,924（−50.7%） |
| 恢复阶段最大单次 malloc（空盘 / 10 B / 满槽正文） | 12,289 → 488 / 488 / 4,343 B | 同左 |
| 满槽提交最大单次 malloc | 11,944 → 7,849 B | 同左 |
| 该回放 Worker 栈触碰（填充法） | 2,744 → 1,608 B | 同左 |

[原生按键回放](tests/arm/keypad.py)从桌面 `keyMsg` 经 `launchCalc` 进入 `RunNativeCalc`，通过 FIFO 接口送键，在任务边界串行调度真实 Worker。覆盖首次桌面 VIEWS、HOME、M9 创建/重开/改写、L8 创建、撤销、写错、清除及 APPS 返回；最后从目录求 `mean(L8)`，校验历史正文 `E<TAB>mean(L8)<TAB>6`。此组 UI/Worker 栈最大触碰 GCC 10 为 1,168/3,752 B，GCC 14 为 1,160/3,752 B。最大单次分配不是总堆峰值；这些工作栈不含真实 FatFs、抢占和中断。文件仅在 [FatFs 边界](tests/arm/fatfs.py)替身化，保留固件 CRC、代次选择与序列化。另测截断头、读错、合法 CRC 内坏行、短写和不经退出直接重开。未模拟物理 NAND、FTL 时序或断电损坏。

[宿主按键测试](tests/ui/ui.cpp)以整屏为参照，94 次目录、视图、矩阵、列表滚动与合并按键逐帧 4bpp 一致。只更新第一次离开的焦点、最后到达的焦点及必要的数值条或滚动区，提交像素 3,056,128 → 649,142（−78.8%）。8 组宿主回归含泄漏检查通过。12 条显式曲线、2,044 个分段像素结果和 93 项 CAS 结果与基线一致。分段单独回放的翻译块变化为 +2.61% / −0.05%。

**代价**：链接位置变化使四组 VROM 回放的模拟 2 KiB 读取合计 GCC 10 为 46,142 → 47,204（+2.30%），GCC 14 为 45,352 → 46,348（+2.20%）；本轮按原 35 项、补充、代数、课堂顺序分别为 12,442 / 7,568 / 21,421 / 5,773 和 12,016 / 7,228 / 21,654 / 5,450。`int(1/sqrt(1-x^2),x)` 一项分别增加 453 / 481 次。未用针对这些样本的额外链接填充，也未改变缓存或电源参数。

复核时指定同工具链的 `BASE`（上一轮 ELF）和 `NEW`（本轮 ELF），在仓库根目录执行，ARM 模拟需 Unicorn 2、pyelftools：

```bash
ASAN_OPTIONS=detect_leaks=1 tests/run.sh
python3 -B tests/arm/calc.py "$NEW"
python3 -B tests/arm/keypad.py "$NEW"
python3 -B tests/arm/slots.py "$BASE" "$NEW"
python3 -B tests/arm/sampling.py "$BASE" "$NEW"
python3 -B tests/arm/segments.py "$BASE" "$NEW"
for group in '' --supplement --algebra --practice; do
  python3 -B tests/arm/vrom.py --check $group "$BASE" "$NEW"
done
```

#### 前一阶段：显式重采样、混合曲线与 Auto Y

本轮以上一轮完整工作区的 `bfdfdd35`（GCC 10.3.1）和 `66eed6b6`（GCC 14.2.1）为基线，不是直接对比 `bb78f4c`。本次签名头第 4 字分别为 `83b84b7d` 和 `d801c3a4`。均隔离构建、关闭 USB 充电，未刷机。下表是 Unicorn ARM926 的**翻译块执行次数**，不等于真机周期、耗时或帧率。

| 同一批 12 条显式曲线，256 列 | GCC 10.3.1 | GCC 14.2.1 |
| --- | ---: | ---: |
| 整次 `evalPlotFast`（含 Auto Y） | 1,237,327 → 861,040（−30.4%） | 1,244,909 → 861,253（−30.8%） |
| 其中单独回放 Auto Y | 402,955 → 68,224（−83.1%） | 411,892 → 67,835（−83.5%） |
| Auto Y 的单精度软浮点比较调用 | 37,727 → 99 | 37,727 → 99 |
| 独立重采样调用的最大栈触碰（填充法，非整个 UI 任务） | 776 → 776 B | 848 → 856 B |
| `ExistOS.sys` 增量 | +1,056 B | +2,080 B |

- **数值路径**：[CalcPlotRange.h](System/applications/user/calc/CalcPlotRange.h) 将已过滤的有限 binary32 样本映射到保序整数键，通过 `memcpy` 取位，复用原 1 KiB 临时区。单调序列无须分区；无序序列只选原定义的两个四分位，判断确有长尾时才选 5% 和 95% 附近的原有秩。未改极点保护、裁剪和边距。8,192 组对照的上下界逐位相同，覆盖 ±0、次正规数、NaN、无穷、±1e12 邻值、重复值和排序方向。
- **只优化绘图 RPN**：字面指数 2、3 使用同样运算顺序的乘法，未改变右结合、负指数、溢出校验或 Giac 精确算术。无 `x` 依赖的显式程序每次请求只算一次再填满 256 列，定义域错误也保持一致。GCC 10 的 `x^2` 重采样 85,688 → 33,510 块，`3` 为 29,829 → 1,261 块，`sqrt(x)` 只降到 49,903（原 56,573）。[ARM 回放](tests/arm/sampling.py)逐字节比较样本、边界和范围。两版 `.data`、`.bss`、堆起点、OSLoader 尺寸不变。
- **操作**：[按键回归](tests/ui/ui.cpp)复现原实现中最后失败的曲线挡住前面有效曲线的拟合。现在按视窗统一结算，单槽失败不会触发无效重试；只有隐式曲线或没有可用的显式实数样本时保留视窗并提示。等待时 `F4` 显示 `Cancel`，再按取消拟合，不取消曲线本身。平移、缩放、手工窗口和 `BACKSPACE` 重置优先于迟到的拟合请求。

**取舍**：短小 Giac 标量与分配入口聚类依据 `--algebra` 的缺页记录。每套工具链的 93 个回放结果逐项一致，但链接位移会影响模拟读页。每组独立从空缓存开始，组内保留缓存。下表为模拟 2 KiB 读取次数，不能按题数直接外推日常速度。

| [VROM 回放](tests/arm/vrom.py) | GCC 10.3.1 | GCC 14.2.1 |
| --- | ---: | ---: |
| 原 35 项 | 12,030 → 12,328（+2.48%） | 12,504 → 11,872（−5.05%） |
| `--supplement` 18 项 | 7,319 → 7,412（+1.27%） | 7,188 → 7,127（−0.85%） |
| `--algebra` 20 项 | 20,994 → 20,713（−1.34%） | 21,158 → 20,961（−0.93%） |
| `--practice` 另 20 项 | 5,514 → 5,689（+3.17%） | 5,380 → 5,392（+0.22%） |

例如 GCC 10 原序列中的一次 `sqrt(2)+sqrt(8)` 读取 262 → 319，GCC 14 课堂序列的 `15!` 为 110 → 140。2,044 条线段的完整帧累计摘要不变，软件除法仍为 1,707 次，但独立线段回放块数分别上升 3.18% 和 0.07%。实际重绘延迟、同时按键和 NAND 回读仍待真机检查。宿主机 8 套及双工具链 ARM 的 Calc、快照、网格回归均通过。

复核方式：用本轮测试脚本和下节的命令，`BASE` 指向上一轮同工具链的 `sys.elf`，`NEW` 指向本轮链接结果，另跑：

```bash
python3 -B tests/arm/sampling.py "$BASE" "$NEW"
python3 -B tests/arm/vrom.py --check --algebra "$BASE" "$NEW"
python3 -B tests/arm/vrom.py --check --practice "$BASE" "$NEW"
```

#### 前一阶段：PLOT / NUM 数值边界、Trace 求根与 VROM 布局

以 `bb78f4c` 为基线，使用相同工具链、相同长度的源码路径和 `EXISTOS_ENABLE_USB_CHARGING=OFF` 分别隔离构建。两个版本的 `ExistOS.sys` 均增加 1,032 B；`.data`、`.bss`、堆起点、钉住页数和 OSLoader 尺寸不变。完整尺寸见[加固指南 4.3](HARDENING_GUIDE.md#43-工具链实测对照gcc-1031-vs-gcc-1421)。该轮没有改电源参数、刷机或在真机上计时。

- **数值边界**：[界面回归](tests/ui/ui.cpp)通过实际按键路径复现原来在 `[0, 1.7e308]` 向右平移时端点溢出。现在两端均合法才提交；拒绝时保留原视窗，不发起错误采样。NUM 逐行检查 6 行及下一页边界，防止 `x=1e16, step=1.25` 等浮点舍入导致相邻行重复。步长无效时保留旧值。单条隐式曲线的上下分支切换按分支数回绕。
- **数值求根 / 交点**：[求根器](System/applications/user/calc/CalcPlotRoot.h)仍用原来 128 个网格区间及最多 48 步二分，从离 Trace 最近的采样点向两侧检查。根据未访问区间到光标的距离下界剪枝，不在第一个变号处停下，等距选左侧。保留非有限值和极点过滤。这是 opt25 的回退路径：不能直接反解的切根或同一格内的多个根仍可能漏掉。[对照全扫描](tests/plot/plot.cpp)的 2,048 例找到与否、坐标和残差一致，求值次数 588,846 → 202,092（−65.7%）。不保证每个函数都能少算。
- **绘图**：线段某一轴的两端都在视窗内时，跳过该轴的两个裁剪除法，保留原端点重建与取整。[ARM 线段回放](tests/arm/segments.py)逐段清屏并对 2,044 幅完整 4bpp 帧计算累计 SHA-256，四份 ELF 均相同。1,020 条视窗内线段的软件双精度除法从 4,080 降到 0，GCC 10/14 的 Unicorn 翻译块执行次数分别减少 29.2% / 30.1%；加入裁剪边界样本后，全部线段的除法从 7,291 降到 1,707。不是整帧耗时或 FPS。
- **分页**：[链接脚本](Script/sys_ld.script)把小型分配、字符串与 Giac 高频包装函数集中在相邻的 1 KiB 页。[VROM 回放](tests/arm/vrom.py)在 CAS 初始化、安装钩子后执行 `ctl_flush_tb()`，避免漏计初始化时已翻译的代码；本次前后版本均使用修正脚本，**不能直接与下方历史数字比较**。两组从空页缓存分别起跑，组内保留缓存；同工具链的 35 + 18 个输出逐项一致。

| 工具链 / 工作负载 | 模拟缺页（旧 → 新） | 模拟 2 KiB 读取（旧 → 新） | 读取降幅 |
| --- | ---: | ---: | ---: |
| GCC 10.3.1 / 原 35 项 | 18,199 → 16,631 | 13,073 → 12,030 | 8.0% |
| GCC 10.3.1 / 另 18 项 | 10,474 → 9,836 | 7,717 → 7,319 | 5.2% |
| GCC 14.2.1 / 原 35 项 | 19,072 → 17,144 | 13,975 → 12,504 | 10.5% |
| GCC 14.2.1 / 另 18 项 | 10,458 → 9,720 | 7,976 → 7,188 | 9.9% |

复核用当前树的测试脚本，`BASE` 和 `NEW` 设为同一工具链的前后两份 `sys.elf`，不是签名后的 `ExistOS.sys`。需 Unicorn 2（带 `ctl_flush_tb`）及 pyelftools。宿主机 8 组通过，含 336 组位图/坐标范围和 510 次 Trace 移动逐帧对照。两种 ARM 构建均通过 Calc、快照和网格回归。

```bash
ASAN_OPTIONS=detect_leaks=1 tests/run.sh
python3 -B tests/arm/calc.py "$NEW"
python3 -B tests/arm/segments.py "$BASE" "$NEW"
python3 -B tests/arm/vrom.py --check "$BASE" "$NEW"
python3 -B tests/arm/vrom.py --check --supplement "$BASE" "$NEW"
```

分页结果会随编译器、路径内嵌字符串长度、链接布局和题目变化。真机需另测冷启动、按键连发、四曲线平移、NAND 时序、电池在位关机 RTC 保持及低内存。此前指出的[电源服务](OSLoader/drivers/stmp_power.c) `portPowerService100ms` 5 V 采样与欠压标志竞态已在当前工作区修复（改为单调递增 `g_pwr_bo_seq` 与先清 `g_pwr_5v_change_pending` 再采样 5 V），仍需在真机热插拔 5 V 时实测确认。

#### 更早的四曲线操作与稳定性复核

该轮以四曲线工作区 `d04be850` 对照当时的 GCC 10.3.1 镜像 `b0bdc647`。以下数字来自宿主机和 ARM926 模拟。真机仍需验证 4bpp 局部刷新、按键连发、低内存、断电恢复及真实 NAND 时序。此前的多轮基线保留在下文。

| 同一测试条件 | 本次接手时的四曲线镜像 `d04be850` | 当时的 `b0bdc647` |
| --- | ---: | ---: |
| 35 项 CAS 模拟 VROM 缺页 | 21,194 | 17,360 |
| 35 项模拟 2 KiB 读页 | 15,747 | 12,576 |
| 去掉两题根式矩阵的其余 33 项读页 | 12,630 | 10,780 |
| 前十项读页 | 7,109 | 5,220 |
| 两题根式矩阵分别读页 | 974 / 2,143 | 576 / 1,220 |
| `factor(x^4-1)` / `diff(sin(x)^2,x)` 读页 | 453 / 263 | 421 / 232 |
| `factor(1234567)` 读页 | 164 | 183 |
| OSLoader 运行时堆上限 | 32.31 KiB | 36.31 KiB |
| `RunNativeCalc` 入口堆申请 | 27,696 B | 27,552 B |

- **SRAM 布局**。[引导器链接脚本](Script/ldr_ld.script) 在页表之后放置 32 B 对齐的 `vm_dma_buf`，两套 ELF 均为 `[0x53440, 0x53C40)`，完整落在缓存区起点 `0x54000` 之前。分页池大小与 DMA 请求长度不变。
- **布局与架构**。保留单个 28 KiB CAS 工作栈、四槽合并队列、紧凑 Thumb 主体及 ARM 热函数。对比多组临时链接布局后，在 [链接脚本](Script/sys_ld.script) 中集中放置 Giac 高频构造、比较、上下文访问函数，并让常用运算符指针与别名从 1 KiB 页边界开始。35 项输出一致，模拟读页下降 20.1%，去掉两题根式矩阵后下降 14.6%。整数分解一项增加 19 页。增益取决于工作负载和链接位置，未更改缓存容量、时钟、电压或充电策略。
- **交互与刷新**。[按键与帧缓冲回归](tests/ui/ui.cpp) 使用固件的按键分发、排版、字形和 4bpp 渲染器，以模拟工作任务控制返回时机。水平 Trace 保存 11×11 光标底图，单独提交顶栏和光标脏区。四曲线从左到右再返回的 510 次移动与强制全量重绘逐帧一致，提交矩形面积合计 16,581,120 → 1,895,168 像素（−88.6%）。这是驱动入口面积，未计 LCD 窗口命令及 DMA 开销。终端 79 字符调入和清行各刷新一次，跨行清除后恢复原帧。
- **绘图状态**。切换视图合并同槽、同版本、同角度和同视窗的在途请求。改变角度后重新采样，求值和删除变量后失效依赖 Giac 的曲线。切换视图或移动光标后忽略迟到的求根定位。跳转保留原始 X 值，移动时恢复逐列追踪。已发布的隐式图直接移交位图所有权，省去每次接收时的 3,136 B 复制和额外分配。四条隐式曲线仍需要四张位图，重采样期间还可能有一张临时位图。
- **变量与历史**。Giac 符号表的键是借用的字符指针。旧加载器释放快照后，变量名可能失效。现经词法器的符号表保留名字，并识别普通等号对已有变量的改写。两套 ARM 固件均模拟了加载、`a=4`、退出、重新加载、函数和矩阵恢复以及无修改退出。两份 4,096 B 有效快照的 [FatFs 模拟](tests/storage/storage.cpp) 中，变量读取含校验由 35 次、8,242 B 降至 3 次、4,146 B。损坏或短读时校验另一槽。历史继续分块读取以控制峰值。变量快照保存至多 24 项，正文限 4 KiB，只保存小型可打印值（打印长度不超过 96 B）。恢复时 Giac 会求值，外部导入请使用可信备份。
- **边界修复**。修复 TLSF 非对齐池尾、超大 `realloc`、写保护故障排队期间原页被驱逐、重复初始化 ZRAM、单行矩阵被拆成参数及 Unicode 负指数丢位。精确消元增加分数与三因子乘积，例如 `rref([[1/2,-3*sqrt(2)/4,1/3]])` 得 `[[1,-3/2*sqrt(2),2/3]]`。中间值越界仍回退 Giac。RPN 拒绝残缺小数、非有限中间值和 `0^0`，修复保存过 `x`、`y` 后回退求根时的变量遮蔽。
- **回归**。`tests/run.sh` 共八组，ASan、UBSan 和独立 LSan 运行通过。包含 336 组光栅结果与范围对照、5,000 组随机矩阵（4,417 组完成快路比较、583 组触发回退），以及取消、跨视图、输入超限、确认窗口与按键状态。ARM 求值测试与 VROM 回放仍需单独运行，命令见本节末。LSan 只覆盖宿主测试中的对象。

#### 前期性能复核记录

保留 1 KiB 细页、首 16 KiB 固定驻留、10 KiB 二级缓存和现有时钟。实际访问轨迹中，两个小型根式矩阵占原十项工作负载约 87% 的模拟读页。先减少代数扩域和分配次数，再把 Giac 高频对象操作与常量集中链接。现有样本不足以认定这套缓存容量对所有应用最优。继续调整缓存策略前，需要测量真机冷启动、连续运算、滚动历史及双曲线平移，记录时间、缺页、二级命中与读页增量。

- **Giac** 的 16 / 24 / 48 字节池改用两级位图，32 字节向量复用 48 字节槽。默认精确 `rref` 对至多 5 行、6 列的整数和简单正整数平方根矩阵尝试无分数消元。每个根号内的整数上限为 32767，共用至多四个不同的素因子。按独立根式乘积表示系数，零判定不依赖浮点容差。中间值超界、非支持表达式、指定其他算法或要求显示步骤均保留 Giac 路径。结果的等价根式写法可能改变。
- **绘图** 的显式 RPN 保留同步重采样。隐式重绘交给 28 KiB 的 `CalcEval` 执行，允许取消，按窗口合并待处理请求。可分离的方程按轴计算 129 个 X 值及 49 个 Y 值，边界细化仍用完整表达式。修复 Giac 回退丢失方程类型、鞍点连线方向、过大 Auto-Y 范围倒置、异步发布与过期 Trace。显式样本及排序工作区与位图互斥，结果只复制一次。GCC 10 的 `RunNativeCalc` 入口堆申请由 38,288 B 降至 28,704 B，减少 9,584 B。系统静态堆起点上移 16 B。
- **2026-12-12 四曲线更新记录（对照版本 `d04be850`）**：
  - **OSLoader VM & TLSF**：`tlsf` 切 `-marm -O2` 并内联 ARM `CLZ`；拦截 `size == 0 || size >= (1U<<MAX_FLI)`、`fl >= REAL_FLI` 与 `calloc_ex` 乘法溢出；`vmMgr_ReleaseAllPage()` 在 `zram_lock()` 下重置 `ZRAMOffset_Tab`/`ZRAMSize_Tab` 并重建 ZRAM TLSF 池；修复 `save_cache_page()` Swap 写回 `VRAM_PAGE_SIZE`；对未脏只读 VRAM 页驱逐改为仅 `mmu_invalidate_dcache()`。
  - **Giac Slab (`tab32`) & `small_rref`**：将 `0x02004000..0x02006FFF`（12 KB）由 `tab48`（256×48 B）升级为 **`tab32`（`ALLOC32=384`×32 B，向量槽位 +50%、0 B 额外 RAM、`offset>>5`）**；修复 `vecteur.cc:7523`（走 `tab32` 池）、`vecteur.cc:7209` `is_undef(factor_gj)` 校验与 `input_lexer.cc:5725/5729` `i+1<l` 边界检查；扩展 `try_small_rref()` 支持 `c*sqrt(n)` 与整分数行（行 LCM 缩放 + `INT32_MAX` 溢出防护）并在 `_rref()` 合并单遍 `lvar` 扫描。
  - **`CalcPretty` 4 KB 栈安全与单遍加速**：递归上限 `16 -> 12`、`noinline` 抽离 `renderPrettyPlainFallback()`（消除 256 B 栈缓冲）与 `measureMatrix()`/`drawMatrix()`（`PrettyCtx::measure = 48 B`、`PrettyCtx::draw = 120 B`），修正 `NK_DIFF` 高阶导数高度，重写 `calcPrettyHasRichMath()` 为单遍线性扫描并补齐 `"mu"`；`drawHistPlainResult()` 零栈缓冲复用 `st->scratch`。
  - **4 曲线实线 16 级灰阶绘图 & 紧凑内存**：扩展至 4 条曲线槽位（`f1..f4` 分别使用 `0 / 68 / 119 / 153` 四阶纯实线 2 px 灰阶，取消虚线掩码，淡化网格/坐标轴并带底部色块图例）；`CalcPlotData::implicit_bits` 改为按需堆指针 + RPN 紧凑常量池（24 项去重），`sizeof(CalcState)` 反而由 `28,704 B` 降至 **`27,696 B`**、`sizeof(CalcEngine) = 5,776 B`；`CalcPlotRpn.h` 新增括号深度 `>=32` 防护、粗格边中点缓存（`sin(x*y)=0.2` `191.5 -> 173.1 us`、`x^2+y^2=1` `42.4 -> 33.4 us`）与 `calcEvalSimpleNumeric()`；`CalcEngine.cpp` 新增 `PlotVarGuard` 防止用户变量 `x`/`y` 遮蔽绘图求值、支持已存方程变量后置隐式识别及显式+隐式曲线交点（`beginPlotRootForSlots`）。
  - **HP 39gII 原生操作体系与全键盘激活**：完整启用 `SYMB`/`PLOT`/`NUM` 三位一体视图（新增全屏 `MODE_SYMB` 4 行 `f1..f4` 勾选/色块/编辑页、非破坏性 `enterPlotMode`、8 项 `Plot Analysis` 含斜率 `dy/dx` 与 `Jump to x`、多列 `NUM` 表格），以及 `SHIFT+4`（5×5 矩阵编辑器）、`SHIFT+7`（24 项列表/统计编辑器）、`SHIFT+Vars`（20 项特殊符号）、`SHIFT+PLOT`/`SHIFT+NUM`（视窗/表格设置）、`SHIFT+(`/`)`（剪贴板复制/粘贴）、`SHIFT+HOME`/`SHIFT+SYMB`（模式与实时对比度 `20..110`）、`SHIFT+VIEWS`/`SHIFT+0`（2 页键位帮助）、`SHIFT+1`（`:=`）、`SHIFT+(-)`（`abs()`）、`SHIFT++`（`sum()`）、`SHIFT+-`（`|_`）、`SHIFT+a b/c`（`*pi/180`）、`SHIFT+,`（剩余内存）与终端 `PAGE_TERM`（`ON` 清行、`LEFT` 退格、移位 `?`/`%`/`\`）。
  - **验证结果**：宿主机 7 组测试与 `ASAN_OPTIONS=detect_leaks=1 tests/run.sh` 全绿（`0` 泄漏，`rref` 4,417 组对照 + 583 组回退，`plot` 288/288 位一致）；GCC 10.3.1（`OSLoader.sb = 98,640 B`，`rom.elf __HEAP_START = 0x00077000`，`ExistOS.sys = 3,712,716 B` / `3.54 MiB`，签名 `d04be850`）与 GCC 14.2.1（`OSLoader.sb = 95 KB`，`__HEAP_START = 0x00077000`，`ExistOS.sys = 3.6 MB`）双工具链零警告通过；ARM926 `tests/arm/calc.py` 全通过（含 `rref([[2*sqrt(3),1/2],[1,sqrt(3)]])`、`PlotVarGuard`、变量隐式绘图与显式+隐式交点），`tests/arm/vrom.py` 21,194 缺页 / 15,747 读扇区（在预算内）。

#### 前期第二轮复核

- **解析和报错**。Flex 扫描器在解析期间持有诊断文本，销毁时清空引用。修复 UTF-8 短串检查、括号回退边界与错误后虚数模式恢复。输入 `1+*2` 可看到出错位置，原 `ans` 保留。普通 Xcas 单行输入跳过无关的 Python 转换，不含虚数标识符的 ASCII 输入省去整树搜索。
- **历史和编辑**。[CalcHistory.h](System/applications/user/calc/CalcHistory.h) 用 20 个槽号维护逻辑顺序，满历史追加只挪 19 B 索引。每条结果占 256 B，只有原值与转换值各自小于 64 B 时才共用缓冲，保留旧文件格式。输入仍限 191 B，结果可完整保留 255 B。复制超长结果时保留原输入并提示，超长变量名在 VARS 中用省略号标记且禁止按截断名插入或删除。公式查看器平移可直接复用同一字号和内容的布局，原文保存在节点区未用的尾部。矩阵行距改为单次测量后计算。
- **持久化**。双槽先读两份头，再校验较新候选，CRC 不符时回退另一份。两槽各 4,096 B 正文时，打开或保存的正常校验阶段从 66 次读取降至 34 次，8,242 B 降至 4,146 B。此值不含调用方读取选中正文。未变更时零写入。故障注入覆盖两种槽状态各 325 个短写位置及读、定位、同步与关闭失败。同一路径的写入仍由调用方串行处理，未做真机断电测试。
- **布局选择**。对照九种链接布局，保留集中放置常用运算符常量的方案。模拟给刚被逐出的 VROM 页额外保留机会，只在部分序列获益，且个别任务的读页数增加。本轮保留已有一级缓存置换规则，未调整页数或频率。

#### 测量方法

以接手时未提交工作区的 GCC 10.3.1 镜像（系统符号哈希 `311f46c8`）为基线。用 [ARM 测试](tests/arm/calc.py) 在 Unicorn ARM926 上执行已链接的 `sys.elf`，保留 Giac、Newlib、RPN 和工作任务栈，模拟调度、文件与平台调用。按 [固定顺序](tests/arm/vrom.py) 在初始化后从空缓存开始，跨任务保留缓存。跟踪翻译块所跨的代码页和 VROM 数据读取，按 128 页一级缓存、固定前 16 页、10 页独占二级缓存及 2 KiB 同页预取估算读页。模型不含中断、UI、TLB、真实 NAND 时序或 VRAM 争用。以下为模型计数，不能直接换算为耗时。

| GCC 10.3.1 同一任务序列 | 接手时 `311f46c8` | 首轮 `5411d2e0` | 前期第二轮 `cc879c28` |
| --- | ---: | ---: | ---: |
| 全部 35 项 VROM 缺页 | 61,885 | 22,088 | 20,490 |
| 全部 35 项 2 KiB 读页 | 46,050 | 16,821 | 15,183 |
| 前十项 VROM 缺页 | 49,242 | 10,600 | 9,978 |
| 前十项 2 KiB 读页 | 36,182 | 7,632 | 6,968 |
| `rref([[sqrt(2),sqrt(3),sqrt(6)],[1,2,3]])` 读页 | 13,629 | 1,066 | 928 |
| `rref([[sqrt(2),sqrt(3),sqrt(5),sqrt(7)],[1,2,3,4]])` 读页 | 17,806 | 2,294 | 2,166 |
| 除上述两题外的 33 项合计读页 | 14,615 | 13,461 | 12,089 |
| `factor(x^4-1)` 读页 | 488 | 495 | 462 |
| `diff(sin(x)^2,x)` 读页 | 265 | 272 | 262 |

前期第二轮相比 `311f46c8`，35 项模拟读页下降 67.0%，去掉两题根式矩阵后下降 17.3%。此固定序列含重复计算，输入分布和链接地址会影响结果。GCC 10.3.1 和 14.2.1 均通过 ARM 求值、语法错误恢复、变量名边界、溢出回退、绘图、取消恢复与 Giac 回退求根测试。64 位宿主机直接编译的 HP39 Giac 在解析器和矩阵上出现与 ARM 不同的行为，因此完整 CAS 测试直接运行 ARM 二进制。

宿主机 ASan/UBSan 与 LeakSanitizer 回归覆盖 20 万轮槽位操作、2 万次历史增删、排版缓存、双槽故障注入、168 页压力、288 组位图与范围逐项比较。5,000 组随机矩阵中，4,419 组由精确内核完成并通过独立浮点消元对照，581 组返回回退信号。ARM 测试另验代表性回退输入。宿主机 `-O2` 以同一光栅器切换按轴缓存，300 次变窗的单次均值，圆方程约 42.4 → 12.4 μs，`sin(x)+cos(y)=0.5` 约 126.3 → 41.9 μs，非分离式 `sin(x*y)=0.2` 约 191.5 → 191.5 μs。公式显示的宿主模拟测试中，同文平移单次约 459 → 92 ns，测量后绘制约 824 → 513 ns。交替绘制不同表达式时因缓存未命中，约 456 → 496 ns。尚未测量真机延迟。

[构建工作流](.github/workflows/build.yml) 已接入宿主机回归和 ELF 段权限检查。ARM 模拟需单独运行。仅在非 ptrace 环境下打开 LeakSanitizer。

```bash
tests/run.sh
ASAN_OPTIONS=detect_leaks=1 tests/run.sh
c++ -std=c++11 -O2 tests/plot/plot.cpp -o /tmp/hp39-plot
/tmp/hp39-plot bench
# Python 环境需安装 unicorn 2 与 pyelftools
python3 tests/arm/calc.py build/System/sys.elf
python3 tests/arm/vrom.py build/System/sys.elf
```

---

## 3. 核心代码目录导航

### 新增与核心模块（Calc、3D Plot、MicroPython）
- `System/applications/user/calc/CasStubs.cpp`：轻量级 Giac 运行时与平台桩层（彻底取代 `libkcasgui.libcpp` 与 `System/applications/user/khicas/`），初始化 28 KB `tab16/24/32`、接管 `back_key_pressed()` 中断与 `dConsolePut()` 输出。
- `System/applications/user/calc/CalcEngine.h` / `CalcEngine.cpp` / `CalcPlotRpn.h`：异步非阻塞启动 Giac CAS 工作线程（28 KB 静态栈、`ON/C` 即时中断、自动 `ans`、`python_compat(0)` + `autosimplify("regroup")`、`wrapAutoSimplify()` 自动合并代数项并保留 `factor`/`expand` 等 58 条指令不化简、`at_int`/`at_integrate`/`at_sum`/`at_limit` 精确结果后化简、`formatGiacSafe()` 极坐标复数转 `polar_complex(r,theta)`、`calcNormalizeMathUtf8()` 完整映射希腊/数学/极坐标/4 字节 `𝐢` 符号且保持 `oo`/容器标签回传语义完整、`VARS` 双槽持久化）+ 四槽（`f1..f4`）RPN 2D 绘图器引擎（支持显式 `f(x)`/`y=...` 极速路径与 `OP_VAR_Y` + ARM `-O2` 自适应 Marching Squares 通用方程 `(LHS)-(RHS)=0` 光栅化、极点跳变过滤与 Giac 1D/2D 回退）。
- `System/applications/user/calc/CalcCatalog.h` / `CalcCatalog.cpp`：125 条常用 Giac CAS 命令目录（8 分类，`.rodata` 零 RAM 占用，支持大小写无关前缀优先筛选）。
- `System/applications/user/calc/CalcPretty.h` / `CalcPretty.cpp`：192 节点 2D 数学公式自然排版渲染器（同时兼容 `^` 与 `**` 幂运算、积分 `∫`、求和 `∑`、连乘 `∏`、极限 `lim`、微分 `d/dx`、n 次根号、分式、上标、下标 `NK_INDEX`、`e^u`、二项式、绝对值、`list[...]`/`matrix[...]`/`set[...]`/`set[ ]` 无前缀容器、`oo`/`-oo` 转 `∞`、`polar_complex`/`|_` 转 6×10 `∠`、顶层逗号序列 `,`、阶乘/撇号、希腊/数学符号、2D 矩阵、隐式乘法与自适应圆括号，复用按需堆分配 `PrettyCtx` 并在退出时由 `calcPrettyReleaseCache()` 释放）。
- `System/applications/user/calc/CalcApp.h` / `CalcApp.cpp`：16 级灰阶现代计算器/绘图器/函数表格一体化 UI（脏区位掩码局部刷新、1 Hz 顶栏缓存、按 `layout_inner_w` 缓存历史卡片 2D 布局避免重复 AST 解析、自动 `ans` 续算、`([{}])` 栈式自动补全括号、历史双槽落盘与旧 UTF-8 历史读入兼容、默认开启的行内自适应 2D 自然排版历史卡片与 2D/1D 切换、可搜索 CAS 目录、`VARS` 管理器、`Both`/`Res`/`In` + `<Prev`/`Next>` 全屏 2D 公式查看器、`f1..f4` 灰阶绘制、矩阵与列表编辑 + 数值求根/极值/交点 + `NUM` 函数值表格）。
- `System/applications/user/surface/`：独立 3D 数值曲面与局部追踪。
- `System/applications/user/python/`、`System/third_party/micropython/`：独立脚本应用及嵌入式解释器。

### 关键修改文件
- `Libs/src/khicas/`（`input_parser.cc` / `identificateur.cc` / `global.cc` / `gen.cc` / `rpn.cc` / `vecteur.cc` / `sym2poly.cc` / `alg_ext.cc` / `gausspol.cc` / `modfactor.cc` / `subst.cc` / `poly.h`）：`input_parser.cc` 启用 `YYINITDEPTH=200`；`identificateur.cc` 停止在 `HP39` 下返回 UTF-8 `"π"`；`global.cc` 默认 `_python_compat_=false`；`gen.cc`/`rpn.cc` 修复极坐标复数 `polar_complex(r,theta)` 并解决 `delete_ref_vecteur()` 中 `imvector` 动态缓冲区泄漏与 `symgcd` 中断空向量崩溃；`vecteur.cc` 补齐 `mrref_impl` 越界防护、合数根式互素分解、`RREF_GAUSS_JORDAN` 安全回退与 `_EXT` 域内枢轴归一化；`sym2poly.cc` / `alg_ext.cc` / `gausspol.cc` / `modfactor.cc` / `subst.cc` / `poly.h` 补齐 `control_c()` 轮询及中断期间空多项式/零分母死循环防护。
- `System/CMakeLists.txt` & `Script/sys_ld.script`：源码构建 `tommath_hp39`（119 `.c` `-marm -O2`）与裁剪 9 模块后的 `giac_cas`（全部 40 `.cc` 紧凑 `-mthumb -Os`，保留 `SysIRQ`/`newlib_stub`/FreeRTOS/`CalcPretty`/`CalcEngine::evalRpnAt` 为 `-marm -O2`），断链预编译归档与无用 `libgmp.libcpp`，启用 `--specs=nano.specs`、`--gc-sections`、`--stub-group-size=65536`、`-fno-exceptions -fno-rtti`，`vmROM` 收缩为 `4M` 并将 `libtommath_hp39` 提升至 Tier 2、`*(.glue_7 .glue_7t)` 提前至 Tier 1、`vmRAM` 起始 `0x02007000`。
- `System/kernel/scheduler/freertos/core/tasks.c` & `System/utils/newlib_stub.c`：新增零 SWI 堆解锁快路径 `vTaskResumeAllFast()`，在 ~99.9%+ `malloc`/`free` 中跳过 SVC 临界区。
- `OSLoader/Config/SystemConfig.h` / `OSLoader/VmMgr/{mmu.c,vmMgr.c}` / `OSLoader/start.c`：4 MB 1 KB Fine L2 VROM（128×1 KB L1 槽位，首 16 KB 钉住）+ `.cached_bss` 10 KB 独占 LRU L2 Victim/预取缓存 + 非缓存 `vm_dma_buf[2048]` 单次 2 KB 直接 DMA + `68 KB VRAM` + `112 KB ZRAM`；修复 `vMainThread_thumb_entry()` `setCPUDivider(CPU_DIVIDE_NORMAL)` 时钟竞态。
- `OSLoader/drivers/stmp_power.c` & `stmp_clkctrl.c`：`POWER_VDDD_TARGET_MV=1475U`（`TRG=27`）与 `setCPUFracDivider(20)`（432 MHz CPU / 216 MHz HCLK 适度超频）。
- `System/core/main.c` & `System/third_party/freertos/include/SysConf.h`：4bpp `g_ui_framebuffer`（`16,256 B`）与 28 KB `g_cas_stack`，移除旧 `KhiCAS` / `PrintTask`，`main_thread` 初始化后自毁释放栈。
- `System/core/SystemConfig.h` / `SystemConfig.c`：两档开机自启（`Off` / `Calc`，兼容旧 JSON）、持久化 `contrast` / `auto_off_min` / `calc_deg` / `calc_approx` / `calc_pretty`、脏标志延迟落盘。
- `System/graphics/UICore.cpp` / `UICore.h` / `UI_English.h`：4bpp 英文 UI、六磁贴、Files 路径显示转义、4 KiB ASCII 预览和独立 .py 路径。

---

## 4. 真机操作速查

> 完整按键表、示例、边界与恢复说明请见 **[完整使用手册 (`USER_GUIDE.md`)](USER_GUIDE.md)**（[English](USER_GUIDE_en.md)）。

### 全局快捷键
| 按键 | 功能 |
| :--- | :--- |
| `F1`–`F6` | 桌面顶层直达切换：`Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| `HOME` | 返回主菜单；处理未保存的槽位草稿。普通求值可继续，详见第 2.7 节。开机按住可跳过自启。 |
| `APPS` | 直接打开 Calc；已在 Calc 内则回编辑器。求值中从主菜单切回原会话。 |
| `HOME → 2` | Python：`SYMB` 新建内存草稿、`ENTER` 预览、`F5` 运行/重跑、结果页 `F4 Data` 看 `show_data()` 图表、`F6` 返回、运行中 `ON`/`F6` 停止、`F4` 传输帮助。 |
| `HOME → 3` | 3D Plot：方向键旋转、`4`/`6` 转 90°、`2`/`8` 15°/75° 仰角、`+/-` 缩放、退格复位、`F1` 编辑、`F2` 示例、`F3` 线框/填色、`F4` 范围、`F5` 追踪、`PLOT`/`SHIFT+F5` 截面、`F6` 返回。 |
| `VIEWS` | Calc 选 `1 Calc / 2 SYMB / 3 Plot / 4 NUM / 5 Matrix / 6 List`；方向键加 `ENTER/F5` 也可。弹窗中返回；编辑函数时须先保存或取消。桌面返回上级或上次标签页。 |
| `SHIFT + ON` | 自动保存配置与历史并同步闪存后安全关机 |
| `ON + [+]` / `ON + [-]` | 实时调节 LCD 对比度 |
| `ON + F5` | 进入 OSLoader 恢复菜单（含全盘格式化回退原厂入口） |
| `ON + F6` | 硬件强制重启 |
| 开机按住 `F2` | 进入 USB 大容量存储数据模式（退出前在电脑安全弹出再按 `VIEWS`） |
| 开机按住 `F3` | 进入 `USB EDB Maintenance` 可写刷机模式（`RO=0`） |

### 原生 `Calc`、2D 公式、绘图器与函数表格快捷键

| 场景 | 操作 |
| --- | --- |
| 计算页 | `F1` 常用 CAS，`F2` 函数，`F3` 或空编辑栏的 `a b/c` 只切换最新结果的显示（含符合条件的实数矩阵与列表，`SHIFT+HOME` 改默认模式），`F4` 切角度，`F5` 菜单，`F6` 绘图。`MATH` 查目录，`VARS` 查变量，`SHIFT+VARS` 选符号。 |
| 编辑与退出 | `SHIFT+(` 复制编辑栏，空栏尝试复制最近结果。`SHIFT+)` 粘贴，`SHIFT+ENTER` 输入 `ans`，`SHIFT+F2` 在 Calc/SYMB 中跳转到配对括号。剪贴板限本次 Calc 会话。超长时原内容保留。`ON/C` 优先取消进行中的任务，其次关闭弹窗或退回编辑。`SHIFT+ON` 关机。 |
| M/L 目录 | 计算页 `SHIFT+4` 矩阵、`SHIFT+7` 列表，或从 `VIEWS` 进入。数字 `1–9` 直达，也可方向键选中后 `ENTER/F1`。空槽为 `Empty`，形状或类型不兼容为 `Other`。`F2/BACKSPACE` 清槽须确认，`F3` 换运算，`F4` 插入引用，`F5` 求值。未提供原厂 0 号槽或传输。 |
| M/L 编辑 | 矩阵 `F1/F2` 加行/列，配合 SHIFT 减（1–5），空格按 0；列表 `F1/F2` 追加/删除行，最多 24 行，空行跳过。每格 25 字节，整槽求值后限 431 字节，`ENTER` 前进，`SHIFT+BACKSPACE` 清单元。`F5` 保存，`F4` 插入、`SHIFT+F5` 求值，有改动先保存；`F6` 返回，有改动须确认放弃。所有确认框 `F5/ENTER` 确认、`F6` 取消。 |
| 列表统计 | 在 L 目录用方向键选 X，`NUM` 看一列，`1..9` 选 Y，`F5` 循环同长候选，`F1/F2` 切 X/Y，`F3` 拟合，`NUM` 切箱线图，`F4` 散点图（左右读原始点，上下首末），`F6` 回目录。 |
| 求和与显示 | `SHIFT++` 或 `F2 → 7` 插入 `sum(,x,1,10)`，`X,T,Φ,n → ENTER` 得 55。`SHIFT+HOME → ↑` 选有效位，从首行按两次 ↑ 选 Auto/SCI，左右切换，`F6` 返回。仅影响新的小数标量和预览。 |
| 模式和帮助 | `SHIFT+HOME` 或 `SHIFT+SYMB` 打开模式页，可改行内 2D、对比度等。`SHIFT+VIEWS` 或计算页 `SHIFT+0` 看帮助。`F5` 菜单中清空历史、重启 CAS 清变量均需用 `ENTER/F5` 确认，`F6` 取消。 |
| 历史与全屏公式 | `UP` 进入历史，左右滚动，`F1/F2` 复制算式/结果，`F3` 切换已缓存的表示，`F4` 全屏，`F5/BACKSPACE` 删除当前条，`F6/ON` 返回。全屏用方向键平移，`F2` 切 Both/Res/In，`F4/F5` 翻条目。计算页 `SHIFT+F4` 看最近一条。 |
| `SYMB` | 方向键选槽，`ENTER/F1` 编辑，`F2` 启停，`F3/BACKSPACE` 清槽，`F4` 视窗，`F5` 绘图。编辑中用 `F3/F4` 插入 y 和等号，`ENTER/F5` 保存。四槽全关时绘图、表格均提示先启用。 |
| `PLOT` | 从计算页导入编辑栏或选中历史的算式，优先复用相同曲线，其次空槽。满槽回到 `SYMB`，保留全部槽位和编辑栏内容。`F1` 切 Trace/Pan，左右追踪，`SHIFT+左右` 走 10 列，上下切分支和曲线，`1..4` 直选。`0`/`6` 精确跳 `x=0`/任意 `x`、`5` 沿曲线实时斜率 `d/dx`、`9` 有符号定积分。`F2/F3` 缩放，`F4` 切 Auto/1:1，退格重置。`MATH` 或 `SHIFT+F4` 打开 9 项分析（交点取当前和下一条启用曲线，至少一条须显式）。`SHIFT+PLOT` 设置视窗。 |
| `NUM` | 首行跟随 Trace；从 Pan / 计算页进入沿用表格位置。每页 6 行、两列函数，`1..4` 直选，超过两条曲线时 `F5` 换列；再按 `NUM` 查看单行全部曲线完整读数（至多 17 位有效数字，大坐标自动显示 `Base` 偏移）。上下滚动，`F1/F2` 翻页，`F3` 回零，左右 / `F4` 换步长，`SHIFT+NUM` 改起点和正步长。`ENTER/PLOT` 带首行返回 Trace，`F6` 取消定位。`eq` 是隐式方程，`~` 是插值，`--` 表示没有可用样本。 |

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
- `build/` 目录已清理旧版 `dot-opt4..36` 与过时顶层构建产物，保留已通过实机检测的 `build/dot-opt37/gcc10/` 与 `build/dot-opt37/gcc14/`（各含 `OSLoader.sb`、`ExistOS.sys`，不入库，不要混用两套工具链镜像）。另有 `build/dot-opt38/` 模拟候选与 `evidence/` 对照材料。上方构建的是当前工作区，不是已验收的 opt37 二进制。
- 按上述命令重建后的输出镜像（GCC 10.3.1 基线，完整验证仍应配套使用 `OSLoader.sb` 与 `ExistOS.sys`）：
  - `build/OSLoader/OSLoader.sb`（`101,008 B`，1 KB Fine L2 VROM + 10 KB 独占 L2 Victim/预取缓存 + 低电自适应 DVFS/欠压保护与引导中频护航 + Fast SVC SWI + 流式双缓冲 LCDIF DMA 与时钟竞态修复）
  - `build/System/ExistOS.sys`（opt38：`3,621,724 B`，符号哈希 `18e21107`）。两套工具链的尺寸与堆地址见[加固指南](HARDENING_GUIDE.md#43-工具链实测对照gcc-1031-vs-gcc-1421)。
- 关键二进制验证命令：
  ```bash
  ./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
  arm-none-eabi-nm -S build/System/sys.elf | grep -E " (__HEAP_START|g_ui_framebuffer|g_cas_stack|hp39_mpy_run|RunNativeCalc|IRQ_ISR|SWI_ISR|vTaskResumeAllFast)$"
  arm-none-eabi-objdump -d build/System/sys.elf | grep -A 10 "<_ZN4giac12giac_yyparseEPv>:"
  ```
  正常预期：`__HEAP_START = 0x02016FA0`（`336 KB` 逻辑 RAM 内片上连续动态堆 `~244.1 KiB`），`IRQ_ISR`/`SWI_ISR`/`vTaskResumeAllFast` 为偶数 ARM 地址，零旧版 KhiCAS/`tjpgd` 符号，且 `giac_yyparse` 含 `movs r3, #200`。

### 5.3 真机刷写命令

通过 `F3` 进入 EDB 维护模式后，先确认 `EOSRECDISK` 为 128 KiB 且 `RO=0`。若同步升级两件镜像，先刷引导器再刷主系统。支持逐页回读的 EDB 可按下列方式在同一次会话完成写入，成功后自动复位。

```bash
# 直接刷写当前实机验收配对固件（GCC 10.3.1）：
./tools/edb -r -s -f build/dot-opt37/gcc10/OSLoader.sb 1408 b -f build/dot-opt37/gcc10/ExistOS.sys 1984
# 或在重新编译 build/ 后刷写：
./tools/edb -r -s -f build/OSLoader/OSLoader.sb 1408 b -f build/System/ExistOS.sys 1984
```

仅更新主系统且设备上的 OSLoader 已兼容时，可执行 `./tools/edb -r -s -f build/System/ExistOS.sys 1984`。2026-12-11 已实测组合命令。复位后应重新枚举为 `cafe:4003`，并恢复只读 EDB 卷。[完整刷写流程](HARDENING_GUIDE.md#54-步骤-3刷入-nand-flash确认步骤-2-正常后执行) · [历史真机记录](HARDENING_GUIDE.md#61-2026-12-11-真机刷写与复位冒烟phase-7)

### 5.4 实时串口遥测（14400 bps `/dev/ttyACM0`）
OSLoader 的 USB CDC-ACM 读取路径使用 14400 bps，输出空闲堆、缺页计数、压缩率和 NAND ECC 等统计。Linux 可通过 `TCSETS2`（`BOTHER`）设置 14400 bps，置 `DTR=1, RTS=0` 后发送无行尾的 `getstatus`。

---

## 6. 后续可选演进方向
1. **长期使用观测与持续回归**。`opt37` 已完成 HP 39gII 实机检测运行效果良好；后续改动可继续按[加固指南 §5.5](HARDENING_GUIDE.md#55-步骤-4首次开机与核心功能验收清单) 复测四曲线、矩阵/列表、3D Plot、MicroPython 与变量重载，记录长期稳态堆水位与续航表现。
2. **真机电池端 USB PHY 动态功耗验证**：在实机热插拔测试下进一步压低电池待机电流。
3. **刷回原厂 / 救砖路径**：任何时候拔电池 + 按住 `ON/C` 插 USB 可进硬件不可变 `066f:3770` HID 恢复模式，用 `./tools/sbtools/sbloader build/OSLoader/OSLoader.sb -d` 即可恢复。
