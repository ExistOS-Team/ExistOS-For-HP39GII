# ExistOS for HP 39gII — 项目交接文档 (`refactor/hardening`)

> **最后更新**：2026-12-11\
> **重构说明**：本分支由 **Gemini + GPT** 协同完成架构重构、安全加固、交叉代码审计与文档编写  
> **代码仓库**：`<workspace>/ExistOS-For-HP39GII`  
> **工作分支**：`refactor/hardening`（基于上游 `main` @ `af62335`，未改动 `main`）  
> **目标硬件**：HP 39gII（STMP3770 / ARM926EJ-S @ 432 MHz 适度超频 / 216 MHz HCLK，512 KB 片上 SRAM，128 MB SLC NAND，256×127 8-bit 灰阶 LCD，49 键矩阵键盘）

---

## 1. 当前状态与里程碑总览

项目已完成**核心固件安全加固、底层输入/显示管线重构、现代 256 级灰阶桌面 UI、Giac 解析栈瘦身、ExistOS 原生现代灰阶 CAS 计算器与 2D 绘图器（`Calc`）以及长期运行内存稳定性审计**。基于 `d4d8c36` 的两轮修复已通过 GCC 10.3.1 与 14.2.1 各两组编译与镜像验证。第二轮覆盖 Calc 历史和绘图、Files 浏览与 FatFs 错误恢复。当前镜像已于 2026-12-11 完成 HP 39gII 真机刷写和复位冒烟，长时间运行遥测仍沿用 §2.2 的早期记录。[当前真机记录](HARDENING_GUIDE.md#61-2026-12-11-真机刷写与复位冒烟)

### 主要提交里程碑（`refactor/hardening`）

| 里程碑 | 核心内容 |
| :--- | :--- |
| `fa3d7f8`..`86f935e` | Phase 0–5 全链路安全加固：宿主机工具（`sbtools`/`edb-unix`/`sysigner`）修复、NAND 逐页写后回读校验、引导元数据备份/主副本双写、FTL/FatFs/MSC 刷盘错误传播、`F3` 开机维护模式写保护、双槽交替 JSON 配置（`existos_config.json`/`.bak`）、USB 充电默认编译关闭、键盘列线上拉/鬼键修复、`TinyUSB` 栈溢出消除与真机首次冷启动验收。 |
| `99c51f1` | KhiCAS 崩溃与退出修复：捕获实机 `SYS StackOverflowHook:KhiCAS` 根因（原版 `giac_yyparse` 40.5 KB 栈帧），OSLoader VM 池重平衡为 `128 KB VROM + 40 KB VRAM + 104 KB ZRAM`（`312 KB` 片上逻辑 RAM），修复 `__malloc_lock()` 嵌套解锁与 `file_exists()` 栈上 `FIL`，实现零堆 `UI_CrashScreen()` 及 `existos_kcas_main()` 修复 `HOME` 菜单退出误报 `memory error`。 |
| `e8f83c8` | 输入/显示加速 + 现代灰阶 UI + 静态栈防碎片里程碑：OSLoader 10 ms 键盘轮询 + 32 槽 FIFO + Fast SWI（`POP_KEY` / `IS_KEY_DOWN`）+ 零 `malloc` 显示队列；KhiCAS 16 行查表脏区条带刷屏（光标闪烁 127→1 SWI，空闲 0 缺页）+ 260/45 ms 长按连发 + `BUSY` 指示灯；ExistOS 现代灰阶桌面（单次 DMA 帧缓冲、文件预览器、交互终端、系统仪表盘、统一设置页）；全部 KhiCAS 任务静态化 + `Bfile_CloseAll()` 句柄回收。 |
| `9015afc` | Giac `YYINITDEPTH=200` 栈瘦身 + 原生现代灰阶 `Calc` 计算器与 2D 绘图器 + 长期内存/VRAM 稳定化：覆盖编译 `input_parser.cc` 将 `giac_yyparse` 栈帧从 40.5 KB 降至 ~2.4 KB；分离 31.75 KB 永久 `g_ui_framebuffer` 与 40 KB 共享静态 `g_cas_stack`（净增 **+24.1 KB** 连续动态堆）；新增原生 `CalcEngine` + `CalcApp`（异步 Giac CAS + `<2ms` 纯 C RPN 2D 绘图器 + `ON/C` 实时中断）；局部 16 行光标闪烁消除空闲 VRAM 缺页；`Calc` 状态改用非致命 `malloc`/`std::nothrow`。 |
| **Phase 1（已验证）** | **OSLoader 物理 SRAM 压榨、Seg-0 缓存、VM/ZRAM/NAND/LCDIF/WFI 全面升级**：移除死区 `VM_SYS_ROM` 4 张 L2 页表并将 `VM_RAM` 收缩至 1 MB（7 段完美契合 STMP3770 硬件 DFLPT 7 槽，消除 MPTE 槽位抖动）；12 个子库补齐 `-ffunction-sections -fdata-sections` + `SORT_BY_ALIGNMENT` 消除 6.3 KB 对齐空洞；纯 C 切 `-mthumb` + 消除软浮点 `__aeabi_f*` + TLSF 改 ARM `CLZ` & 缩表（ZRAM 内立省 2.35 KB）；压缩 `CachePageInfo_t` 32→8 B & `ZRAMOffset_Tab` 16-bit + 全零页 0 字节存储 + `free+malloc` 替代 `tlsf_realloc`；合并 `GPMI_DataBuffer` 到 `MTD_PageBuffer` 并启用 1 页 NAND 读缓存；合并 4 个杂项任务 + 收缩异常栈 + `stdout` 零缓冲；`TOTAL_MEM_PAGE` 由 272 扩至 **324 KB**（`128 VROM + 64 VRAM + 132 ZRAM = 396 KB` 片上逻辑 RAM，**+84 KB**）；启用 OSLoader Seg-0 Coarse L2 局部 I/D-Cache（`.text` + `.cached_bss`）；修复双重 WFI 功耗 Bug（`LL_FAST_SWI_SYSTEM_IDLE` 改 `vTaskDelayInSWI(1)` + 无条件 `WFI`）；键盘 10× 空闲快速扫描；LCDIF 258× 指示灯 DMA 合并、820 ms 初始化并行化与新增 `LL_SWI_DISPLAY_FLUSH_4BPP` / `LL_SWI_DISPLAY_SET_CONTRAST` / `LL_SWI_PWR_RESET` 接口。 |
| **Phase 2（已验证）** | **彻底移除老式 KhiCAS UI、System 内存/体积深度压榨与核心稳定性修复**：删除 `System/applications/user/khicas/`、`System/utils/test.cpp`、`System/graphics/GuiLite.h` 并断链 `libkcasgui.libcpp` 与 `tjpgd`，新建 `CasStubs.cpp` 接管 Giac 28 KB Slab（`0x02000000..0x02006FFF`，回收 4 KB `screen_1bpp`）与全部运行时桩函数；`System` 启用 `--specs=nano.specs`、`-mthumb -mthumb-interwork`、`--gc-sections`、`-fno-exceptions -fno-rtti -fno-use-cxa-atexit`（补齐 GCC 14 `newlib-nano` 弱宽字符桩）；帧缓冲改 4bpp（`16,256 B`，减半）+ 2D 脏矩形刷屏 + `orp_Ascii_6x12` 字体；`g_cas_stack` 缩至 28 KB、`FF_FS_TINY=1` + `FF_MIN_SS=2048`、非递归 `FS_DeleteIntFile()`、`CrashLog` 延迟建目录；`sys.elf` `.text` 暴降 **-794 KB**、`.bss` 暴降 **-54.4 KB**、片上连续动态堆由 `154.1 KB` 跃升至 **`302.8 KB`（近翻倍）**；修复 `CalcApp` 输入/BUSY 局部重绘、1 Hz 顶栏无变化零刷屏、历史落盘、`CalcEngine` 并发安全与整数幂快路径、设置页 LCD 对比度/自动关机与低电保护、终端 `reboot`/`ps`/4 条历史、文本预览器 GBK16 与 4 KB 截断提示。 |
| **Phase 3（已验证）** | **原生现代 CAS 全面超越老式 KhiCAS & 中英双语精修**：新增 12×12 UI 汉字点阵表（`ui_hanzi12.c`，176 字仅 `4.5 KB .rodata`、0 B RAM），12px 顶栏/底栏/列表中文零裁切；`Calc` 异步冷启动（`<30 ms` 首帧秒开，`CalcEval` 后台初始化 Giac）；新增可搜索 CAS 命令目录（`CalcCatalog`，125 条常用指令、8 分类、直打字母实时筛选）、`VARS` 变量管理与 `/calc_vars.txt` 跨会话持久化、2D 数学公式自然排版查看器（`CalcPretty`，分式/上标/根号/绝对值/希腊符号/2D 矩阵 + 方向键平移）、双函数 `f1(x)`/`f2(x)` 同图绘制（实线/虚线区分）+ 数值求根/极值/交点 + `NUM` 函数值表格（`MODE_TABLE`）。GCC 10.3.1 与 14.2.1 双工具链全量通过，`__HEAP_START = 0x020174B0`（Phase 3 全套新功能仅增 +16 B 静态 RAM）。 |
| **Phase 4（已验证）** | **UTF-8 `π` 丢失、Python 兼容模式 `x**2` / `x+x` 未化简、定积分 `at_int` 修复、全场景 2D 排版与全局 UI 对齐/矢量品牌焕新**：① 修复 `CalcEngine` UTF-8 数学符号规范化、`python_compat(0)` + `autosimplify("regroup")`、`wrapAutoSimplify()`（含 2 元 `at_sto` 右值，`factor`/`expand`/`diff` 豁免）、`at_int` 定积分化简（`int(sqrt(1-x^2),x,0,1)` -> `pi/4`）及 `CalcPretty`/RPN 对 `^`/`**` 双支持；扩展全场景 2D 自然数学排版（`∫`/`∑`/`∏`/`lim`/`d/dx`/`ⁿ√`/`e^u`/二项式/下标/`{}`/`!`/`'`/矩阵/括号）、默认行内 2D 历史卡片、全屏查看器（`Both`/`Res`/`In` + `<Prev`/`Next>` + `SHIFT+F4`）、`([{}])` 栈补全与 125 条 `CalcCatalog`。② **全局 12px 字体基线对齐与移除旧版栅格 `Exist` 图标**：排查 `vgafont.c`（`orp_Ascii_6x12` 大写行 `3..9`、中心 `6.0`）与 `ui_hanzi12.c`（全 176 字第 11 行为空、行 `0..10` 偏高 `1 px`），在 `UICore.h` 将 `draw_char_GBK12()` 字模下移 `1 px` 使中英 12px 视觉中心严丝合缝于 `6.0`，同步修正桌面/文件/`Calc`/`Plot`/`Table`/`Storage` 顶栏（`y=0`，使 `"Apps"`/`"Calc"`/`"应用"` 与 `"RAD"`/`"4.2V"`/`"22:31"` 同轴对齐）、底部软键栏（`y=UI_SOFTKEY_Y+1`）、主屏 `Calc` Hero 与均分 `6 px` 间距 2×2 瓷砖、文件列表、设置页（对齐开关与时钟编辑胶囊）、`CalcMenu`/`Plot Analysis` 弹出菜单行高（`12→13 px` 杜绝汉字触框）及 `ExistOS CAS` 欢迎卡；彻底删除老旧模糊栅格 `System/graphics/ExistOSlogo.h` 与 `OSLoader/Include/logo.h`（节省 2×1,250 B `.rodata` 并扩大 `OSLoader` SRAM 堆 +4 KB），在 `Info`、`Shutdown` 与 `OSLoader` 引导/恢复屏改为纯矢量计算器标志、`IEC` 电源图标与极简居中排版/进度条。 |
| **CAS 输出安全与 2D 缓存优化（已验证）** | **确保 Giac CAS 语义回传安全并修复 `list[]`/`set[]`/`matrix[]`/`oo`/`∠` 排版与历史重绘分配**：① `CalcEngine` 保持原始 `list[...]` / `matrix[...]` / `set[...]` / `poly1[...]` / `oo` / `-oo` 语义完整（保证 `CopyR`、`SHIFT+ENTER` 及 `/calc_vars.txt` 重载时 `+oo` 不变成 `unsigned_inf`、`set[...]` 不变成 `xcas_mode=0` `{...}` 语句块）；新增 `formatGiacSafe()` 将极坐标复数（`_CPLX` / `_VECT` 嵌套）输出为 Giac 原生可解析的 `polar_complex(r,theta)`，并在 `calcNormalizeMathUtf8()` 中保留 `∠`/`∡`（映射为 `polar` 角分隔符）与 4 字节 UTF-8 虚数 `𝐢`（映射为 `i`），不再静默丢弃。② `CalcPretty` 支持词边界识别 `oo`（`∞`）、`list[`（`allow_matrix=false`，保留多元求解元组列表分隔逗号）、`matrix[`（2D `NK_MATRIX`）、`set[` / `set[ ]`（`{}` / `{ }`）、`polar_complex(r,theta)`（6×10 `∠` 字模）、`NK_INDEX` 无缝后缀下标（`poly1[...]`、`seq[...]`、`a[0]`）与顶层逗号序列 `,`，并复用单块按需堆分配的 `PrettyCtx` 缓冲（退出 `Calc` 时 `calcPrettyReleaseCache()` 释放）。③ `CalcApp` 为每条历史卡片缓存 `CalcHistCardLayout`（按 `layout_valid` 与 `layout_inner_w` 失效），消除重绘/滚动时的重复解析与 4.2 KB `malloc/free` 抖动。宿主机 ASan/UBSan 双套件与 GCC 10.3.1/14.2.1 交叉构建通过，`__HEAP_START = 0x020174C0`。 |
| **Phase 5（已验证编译/单测与真机热修复）** | **全栈深度性能优化（Fast SVC SWI + 混合分页 MMU + 流式双缓冲 LCDIF DMA + ARM 热路径/VROM 聚类 + 1D/极坐标输出补齐）**：① **原位 SVC 快路径**：新增 `mmu_is_user_range_mapped()` 与 ARM 模式 `llapi_try_fast_swi_in_svc()`，将 `LL_SWI_ENABLE_IRQ`（消除每次 `malloc`/`free` 触发的 4 次 OSLoader 上下文切换）、`GET_CONTEXT`/`SET_CONTEXT`/`RESTORE_CONTEXT`（L2 驻留校验 + 缺页安全回退 `LLAPI_Task`）及 `SWI 0`/`0xAC` 全部原位完成，100% 兼容原有 SWI ABI；同步移除 `MTD_Task` 与 `waitIRQ` 中默认 `'S'` 模式触发的 10× 降频陷阱。② **混合 ARMv5 MMU 与 O(1) 缓存区 VM**：VROM 6 段改 **4 KB Coarse L2**（回收 **18 KB** 页表 SRAM，直接 GPMI DMA 零拷贝读入 2×2 KB、4× TLB 覆盖、固定钉住首 16 KB 超热核），VRAM 保留 **1 KB Fine L2** 并扩至 **`76 KB`**（`TOTAL_MEM_PAGE = 336`：`128 KB VROM + 76 KB VRAM + 132 KB ZRAM = 396 KB` 逻辑 RAM）；新增 O(1) 直接索引表 `VromVaToCache`/`VramVaToCache`、`.cached_bss` 1 KB `zram_staging_buf` 缓存中转 MiniLZO、VRAM Clock 二手机会置换；`vmmgr`/`vmmgr_mmu`/`minilzo` 切 `-marm -O2/-O3`。③ **流式乒乓 LCDIF DMA 与实机死锁修复**：重写 `portDispFlushAreaBuf4bpp()`（`-marm -O2`）为单次 `0x2A/0x2B/0x2C` 窗口 + 3 像素列对齐零 `0x2E` 读改写 + 双缓冲 `lineBuffers[2][288]` 乒乓 DMA 与查表成对解包；**真机排查修复**：首刷时发现行间仅等 APBH DMA 完成会在 `TXFIFO_EMPTY == 0` / `HW_LCDIF_CTRL.B.RUN == 1` 期间覆盖写 `HW_LCDIF_CTRL`，导致第 0 行后 APBH CH0 永久死锁停在引导页，现已将 `LCDIF_checkSendFinish()` 补齐 `HW_LCDIF_CTRL.B.RUN == 0U`、行间改为统一等待 `LCDIF_WaitIdleFast()`（DMA + TXFIFO + `RUN == 0`）并新增超时自恢复 `LCDIF_RecoverStall()`。④ **System 热路径 ARM `-O2` 与 VROM 三层聚类**：`SysIRQ`/FreeRTOS/`newlib_stub`/`CalcPretty` 切 `-marm -O2`、`CalcEngine::evalRpnAt()` 切 ARM `-O2`；`sys_ld.script` 将内核/软浮点精确聚类在首 16 KB 钉住区（实证 `IRQ_ISR`/`SWI_ISR`/`SysIRQ_Handler`/`xTaskIncrementTick`/`vTaskSwitchContext`/`__malloc_lock`/`__aeabi_dmul` 全落 `0x00100000..0x00103FFF`）。⑤ **CAS 输出收尾**：`formatGiacSafe()` 改用 `rewritePolarComplex()`（经 `giac::at_polar_complex` 递归覆盖 `_CPLX`/`_VECT`/`_SYMB`），新增零堆 `calcFormatPlainDisplay()` 接入 1D 历史/`CalcPretty` 回退/`VARS` 预览。宿主机 ASan/UBSan 14+22 项单测与 GCC 10.3.1/14.2.1 双工具链全通过，`rom.elf` `__HEAP_START = 0x00077000`（GCC 14 为 `0x00076000`）、`sys.elf` `__HEAP_START = 0x020174C0`（`0 B` 静态 RAM 增量）。 |
| **Phase 6（已完成真机刷写与 CDC 复位遥测）** | **Giac 源码裁剪重编与安全适度超频**：从源码构建 `tommath_hp39` 与裁剪 9 模块后的 `giac_cas`，断链无用 `libgmp.libcpp` 与预编译归档；修正 Giac 源码层 `identificateur.cc`/`global.cc`/`gen.cc`/`rpn.cc` 输出根因（`pi`、`python_compat=0`、`polar_complex`）；`--stub-group-size=65536` 局部化跨模式跳板；`POWER_VDDD_TARGET_MV=1475 mV` + `CPUFRAC=20`（`432 MHz` CPU / `216 MHz` HCLK）；2026-12-11 联合刷入 HP 39gII 真机并实测 `432 MHz / 216 MHz`、`Core Temp 26–27 C`、`Flash ECC 0`、`PWD_BATTCHRG 1`、`RO=1`（见 [加固指南 §6.1](HARDENING_GUIDE.md#61-2026-12-11-真机刷写与复位冒烟phase-5--phase-6--lcdif-死锁修复)）。 |
| **Phase 7（已完成真机双刷与 CDC 复位遥测）** | **根治符号计算 VROM 抖动 + 零 SWI 堆解锁 + 热微核 ARM / 紧凑 Giac Thumb 混编**：针对 Phase 5/6 实机反馈“部分符号计算反而变慢”，定位两大真因：① 4 KB Coarse VROM 将可驱逐槽位从 128 压至 28 槽（FIFO、每次缺页串行读 2×2 KB NAND）在分散调用图上严重抖动；② 大体积 `giac_cas` 切 ARM 膨胀 `+500 KB` 加剧 128 KB VROM 与 16 KB I-Cache 压力。现已完成四项根治改造：① **1 KB Fine L2 VROM + 10 KB 独占 L2 Victim/预取缓存**：`VM_ROM_SIZE` 收缩为 `4 MB`（4 段 Fine L2）、`VROM_PAGE_SIZE=1024U` 恢复 **128 × 1 KB** L1 槽位（首 16 KB 钉住 + 112 可驱逐槽）并新增 `.cached_bss` **`10 KB`（10 × 1 KB）独占 LRU L2 Victim + 2 KB 同页另一半（`page_va ^ 1024`）预取缓存**（片上可同时驻留 **138 个独立 1 KB 代码页**，冷缺页仅 1 次单页 2 KB 直接 GPMI DMA 读入非缓存 `vrom_dma_buf[2048]`）；同步将 `NUM_CACHEPAGE_VRAM=68U`、`ZRAM=112 KB`（`336 KB` 片上逻辑 RAM，~`241.7 KB` 连续动态堆），并修复 `OSLoader/start.c` 中 `vMainThread_thumb_entry()` `setCPUDivider(2)` 覆盖 `System` 432 MHz 时钟的竞态。② **零 SWI 堆解锁**：在 `tasks.c`（Tier 1 ARM `-O2`）新增 `vTaskResumeAllFast()` 并接入 `newlib_stub.c` `__malloc_unlock()`，配合 `prvSchedulerEffectivelySuspended()` 在 ~99.9%+ 堆分配中完全跳过 SVC 临界区，同时保持重检/回退窗口内的 tick 与上下文切换安全，仅在窗口内发生节拍/唤醒竞态时回退完整 `xTaskResumeAll()`。③ **紧凑 Thumb `-Os` `giac_cas` + 热微核 ARM `-O2`**：将全部 40 个裁剪后 `giac_cas` 模块与 `calc_engine`（保留 `CalcEngine::evalRpnAt` 显式 ARM `-O2`）切回 `-Os -mthumb -mthumb-interwork`（`.text` 立减 **`-515 KB`**），保留 `tommath_hp39`（119 `.c`）、`SysIRQ`/`newlib_stub`/FreeRTOS/`CalcPretty` 为 `-marm -O2`，并在 `sys_ld.script` 将 `vmROM` 设为 `4M` 且把 `libtommath_hp39` 提升至 Tier 2 紧随 `ui_hanzi12`。④ 宿主机 ASan/UBSan（`5/5` VROM L1+L2、`4/4` `vTaskResumeAllFast`、`14/14`+`22/22`+`31/31` CAS/排版）与 GCC 10.3.1/14.2.1 双工具链全通过，`OSLoader.sb = 98,304 B`（`__HEAP_START = 0x00076000`，`36.31 KB` 堆）、`ExistOS.sys = 3,658,332 B`（`3.49 MiB`，4 MB 内余 `536 KB`，`__HEAP_START = 0x02017910`），并于 2026-12-11 完成 HP 39gII 真机单会话双刷与复位 CDC 遥测验收（`432 MHz / 216 MHz`、`Core Temp 28 C`、`Free PhyMem 18,696 B`、`Flash ECC 0`、`PWD_BATTCHRG 1`、`RO=1`，见 [加固指南 §6.1](HARDENING_GUIDE.md#61-2026-12-11-真机刷写与复位冒烟phase-7)）。 |

### 明确的范围约束（交接须知）
- **暂不启用/重构模块**：`System/emu48`、`System/gb`、`clockman.c` 保持禁用状态，未纳入本次变更。
- **USB 充电安全策略**：默认编译选项 `EXISTOS_ENABLE_USB_CHARGING=OFF`（`CONFIG_ENABLE_USB_CHARGING=0`），防止用户装入碱性电池时误充；仅在显式 `-DEXISTOS_ENABLE_USB_CHARGING=ON` 时编译启用，且保持硬件保护逻辑完整。
- **预编译归档与源码构建说明**：保留仓库内历史预编译归档 `Libs/libcas.libcpp`、`Libs/libgmp.libcpp`、`Libs/libtommath.libcpp` 原样不动，自 Phase 6 起 `System/CMakeLists.txt` 改为直接从 `Libs/src/khicas`（裁剪 9 个无用模块）与 `Libs/src/libtommath-0.39` 源码编译 `giac_cas` 与 `tommath_hp39` 并静态链接（`HP39` 模式下自动生效 `input_parser.cc` 的 `YYINITDEPTH=200`）；已删除废弃的 `libkcasgui.libcpp`/`libgiac.libcpp`/`libmpy.libc`、`System/KLib/`、`System/disable/` 与 `Libs/src/micropython-master/`，并将 `tools/edb-unix` 内置为常规源码目录。

---

## 2. 内存架构与长期运行稳定性审计结论

### 2.1 SRAM 与虚拟内存布局（GCC 10.3.1 发布基线）

- **OSLoader（512 KB 物理 SRAM，Phase 7 1 KB Fine L2 VROM + 10 KB 独占 L2 缓存后）**：
  - `rom.elf`（GCC 10.3.1）：`text+rodata=96,075 B`、`data=2,000 B`、`bss=385,248 B`（`OSLoader.sb = 98,304 B`，含 ARM `-O2/-O3` 热路径 `vmmgr`/`vmmgr_mmu`/`minilzo`/`stmp_lcdif`/`llapi_try_fast_swi_in_svc`，零 `__aeabi_f*` 软浮点）；`__HEAP_START=0x00076000`、`HEAP_END=0x0007F140`（OSLoader 动态堆 **36.31 KB**；GCC 14.2.1 下 `OSLoader.sb = 96,640 B`、`__HEAP_START=0x00077000`、`32.31 KB` 堆）。
  - Seg-0 缓存布局（Coarse L2 4 KB 页）：`.text` 与 `.cached_bss`（`ZRAM` / `MiniLZO` / `zram_staging_buf` / `10 KB` 独占 L2 VROM Victim+预取缓存 / O(1) `VromVaToCache` & `VramVaToCache` / VM 元数据）启用 `C=1, B=1`；`.rodata`/`.data`/常规 `.bss`（含 2 KB 对齐 `vrom_dma_buf`）/DMA 缓冲/`CachePageTotal`/`mmu_tables`/堆保持 `C=0, B=0`。
  - 4 MB Fine L2 VROM + 10 KB 独占 L2 缓存与 `TOTAL_MEM_PAGE = 308` 内存池：`VM_ROM_SIZE` 精确匹配 4 MB（4 段 1 KB Fine L2 = 16 KB + VRAM 1 段 1 KB Fine L2 = 4 KB + Seg-0 = 1 KB），主缓冲池为 **`128 KB VROM L1（128×1 KB，首 16 KB 固定钉住 + 112 可驱逐槽）` + `10 KB .cached_bss 独占 L2 Victim/预取缓存（10×1 KB，单次 2 KB 直接 GPMI DMA 预取同页另一半，共 138 个独立 1 KB 代码页驻留片上）` + `68 KB VRAM（68×1 KB，Clock 二手机会置换）` + `112 KB ZRAM`** → 向 `System` 提供 **`336 KB` 片上逻辑 RAM**（外加可选 1 MB Flash Swap）。
- **System（虚拟内存 `0x02000000` 起，当前 GCC 10.3.1 发布基线）**：
  - `0x02000000..0x02006FFF`（28 KB）：Giac 固定快速小块分配表 `tab16` / `tab24` / `tab48`（由 `CasStubs.cpp` 中 `giac_ensure_slab_init()` 幂等初始化；原 4 KB `screen_1bpp` 已彻底回收）。
  - `0x02007000..0x02016910`：`.data`（`2,016 B`）+ `.bss`（`66,176 B`，含 4 KB `.sys_stack`），其中：
    - `g_cas_stack`（`0x020078C8`）：**28 KB**（`7 * 1024` words）静态栈，专供 `CalcEval` 工作线程使用。
    - `g_ui_framebuffer`（`0x0200E988`）：**15.88 KB**（`16,256 B`，`256 × 127` 4bpp 打包 16 级灰阶帧缓冲，空间与 VRAM 占用减半，配合 2D 脏矩形刷屏）。
  - `0x02016900..0x02017910`：4 KB 系统异常/IRQ/SVC 栈（`.sys_stack`）及堆对齐。
  - `0x02017910..0x02054000`：**`~241.7 KB` 纯连续片上动态堆**（在 `336 KB` 片上逻辑 RAM 内，相较 `9015afc` 的 `154.1 KB` 仍净增加 **+87.6 KB**，且外加 1 MB 可选 Flash Swap；GCC 14.2.1 下 `__HEAP_START = 0x020179B0`，产物详见加固指南 §4.3）。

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
   - **超大符号对象**：若用户在单次 `Calc` 会话中刻意构造超大符号对象（如 `expand((x+y+z)^20)` 或 `10000!`），可按 `ON/C` 立即中断，或按 `F5: Menu -> Restart CAS` 一键重置上下文释放堆内存；如需常态处理超大符号表达式，可在 `F5 Set -> Memory Swap` 开启 1 MiB Flash 虚拟内存。

### 2.4 Calc 复核修复与验证

| 修复 | 当前行为 |
| :--- | :--- |
| 自然排版的任务栈 | 语法递归计数和排版树深各限制为 16。超限公式使用可横向平移的文本显示。GCC 10.3.1 的 ARM 测量、绘制栈帧分别为 88 B 和 128 B。 |
| CAS 任务退出 | 工作任务在释放 Giac、文件等资源后发出完成信号。UI 统一删除任务并释放静态栈。异步初始化分配失败时显示 `CAS unavailable` 并返回桌面。 |
| 变量和历史保存 | `/calc_vars.txt` 与 `/calc_vars.bak`、`/calc_history.txt` 与 `/calc_history.bak` 分别交替保存。记录头保存代次和 CRC32，加载时选择最新的有效记录。支持读取旧版纯文本，旧版 `.tmp` 仅作恢复来源。备份时保留同一组的两个文件。 |
| 自然排版的完整性 | 最多八列的规则矩阵使用二维矩阵排版。更宽或不等长的矩阵使用可平移的完整列表。三参数积分及字符串进制转换保留函数调用的全部参数。 |
| 绘图求根和交点 | CAS 工作任务使用 RPN 或 Giac 直接求值，候选点通过有限值和残差检查后才显示。 |
| 化简和 `ans` | `ans` 取当前 CAS 会话的最后一个有效结果。超过 256 个树节点的结果报告 `Result too large` 并清空续算值，重启 CAS 也会清空续算值。 |

- 宿主机回归覆盖普通分式、幂、积分和宽矩阵的显示，以及平坦函数、边界根、极点和跳跃点的求根行为。文件故障注入检查了 325 个短写位置及读、同步、关闭失败。
- ARM926 QEMU 使用项目自带的 Giac 和实际 Calc 求值代码，确认 `x+x → 2*x`、`int(sqrt(1-x^2),x,0,1) → 1/4*pi`、分数续算、256/257 节点边界和 Giac 绘图求根。模拟 FreeRTOS 调度检查了初始化内存不足、重复停止、初始化期间停止与静态栈重入。
- 当前版本已完成真机 NAND 刷写和复位冒烟。LCD、按键、断电冷启动与 Calc 交互待验收。[构建结果](HARDENING_GUIDE.md#43-工具链实测对照gcc-1031-vs-gcc-1421)

### 2.5 Calc 交互、绘图与文件浏览复核

| 路径 | 行为变化 |
| :--- | :--- |
| 编辑与历史 | 后台结果到达时保留用户后来编辑的内容。历史保留最多 191 字节的输入。浏览历史时，标量有已保存的另一种表示才可用 `S<>D` 切换，切换不会重新求值或改写 `ans`。旧格式记录仍可打开。普通文本结果直接排版，浏览时每张卡片只测量一次。 |
| 绘图与 `NUM` | 两个函数分别排队，平移、缩放和角度变化后只显示与当前设置一致的样本。编辑框保留两个槽的草稿，`Enter` 或 `F5` 一起应用。RPN 表值在指定横坐标直接计算，Giac 采样的插值标为 `~`，采样窗之外为 `--`。Auto-Y 对有限样本排序，临时堆分配失败时回退到最小值和最大值。 |
| 存储与 Files | Calc 快照校验时逐字节比较已有内容，内容未变化时跳过写盘。Files 用单个有界缓冲保存当前路径，过长路径和读写失败会显示提示。FatFs 长文件名工作区或预览分配失败时返回错误。递归删除在操作前拒绝超过 255 字节的目录路径。 |

宿主机回归覆盖历史格式兼容、20 条满长度记录、后台编辑保留、双槽短写和空快照、曲线切窗与取消、`NUM` 插值、Auto-Y 内存不足、Files 长路径和预览错误释放。ARM926 模拟使用项目自带 Giac，覆盖 `1/3`、`sqrt(2)` 和 `pi/4` 的两种显示，并重跑 §2.4 的化简、续算和任务退出检查。

### 2.6 Calc 输出安全与 2D 排版/缓存优化验证

- **根因定位（`list[...]` 与容器语法）**：[CalcEngine.cpp](System/applications/user/calc/CalcEngine.cpp) 已设置 `python_compat(0, ctx)`；`csolve` / `solve` 输出 `list[...]`、`matrix[...]`、`set[...]`、`poly1[...]`、`oo`/`-oo` 均来自预编译 [libcas.libcpp](Libs/libcas.libcpp) 中 `giac::os_shell = true` 与 `-DKHICAS` 默认格式，而非 Python 模式。直接切换 `os_shell=false` 会连带使虚数单位变为 4 字节 UTF-8 `"𝐢"`、科学计数法变为 `*10^`；而在存储层剥离 `set[...]`/`oo` 会破坏 `CopyR` 或 `/calc_vars.txt` 回传语义（`xcas_mode=0` 下 `{...}` 为语句块而非集合，`infinity` 为 `unsigned_inf` 而非 `oo` `plus_inf`）。
- **验证方式**：宿主机 `g++ -Wall -Wextra -Werror -fsanitize=address,undefined` 回归覆盖 `CalcPretty.cpp` 全部既有 39+7+5 用例与新增用例：`list[-i,i]`/`list[]`/`list[[1,1],[-1,-1]]`/`matrix[[1,2],[3,4]]`/`set[1,2]`/`set[ ]`/`poly1[1,0,1]`/`a[0]^2`/`2[1,2]`/`oo`/`-oo`/`int(exp(-x^2),x,-oo,oo)`/`polar_complex(2,pi/4)`/`2|_pi/4`/顶层逗号序列、`"floor(3.5)"`/`"bool(x)"`/`"my_list[0]"` 防误判、以及多轮 `PrettyCtx` 复用与 `calcPrettyReleaseCache()` 释放后重入（无内存泄漏/UB）；GCC 10.3.1 与 GCC 14.2.1 双工具链 `EXISTOS_ENABLE_USB_CHARGING=OFF` 全量编译与 `sbtoelf`/`nm`/`objdump` 二进制核对全通过。待上真机实测 UI/Calc 交互。

---

## 3. 核心代码目录导航

### 新增与核心模块（原生现代灰阶 `Calc` + 12×12 中文 UI）
- `System/applications/user/calc/CasStubs.cpp`：轻量级 Giac 运行时与平台桩层（彻底取代 `libkcasgui.libcpp` 与 `System/applications/user/khicas/`），初始化 28 KB `tab16/24/48`、接管 `back_key_pressed()` 中断与 `dConsolePut()` 输出。
- `System/applications/user/calc/CalcEngine.h` / `CalcEngine.cpp`：异步非阻塞启动 Giac CAS 工作线程（28 KB 静态栈、`ON/C` 即时中断、自动 `ans`、`python_compat(0)` + `autosimplify("regroup")`、`wrapAutoSimplify()` 自动合并代数项并保留 `factor`/`expand` 等 58 条指令不化简、`at_int`/`at_integrate`/`at_sum`/`at_limit` 精确结果后化简、`formatGiacSafe()` 极坐标复数转 `polar_complex(r,theta)`、`calcNormalizeMathUtf8()` 完整映射希腊/数学/极坐标/4 字节 `𝐢` 符号且保持 `oo`/容器标签回传语义完整、`VARS` 双槽持久化）+ 双槽（`f1`/`f2`）纯 C RPN 2D 绘图器引擎（支持 `^`/`**`、整数幂快路径与 Giac 回退）。
- `System/applications/user/calc/CalcCatalog.h` / `CalcCatalog.cpp`：125 条常用 Giac CAS 命令目录（8 分类，`.rodata` 零 RAM 占用，支持大小写无关前缀优先筛选）。
- `System/applications/user/calc/CalcPretty.h` / `CalcPretty.cpp`：192 节点 2D 数学公式自然排版渲染器（同时兼容 `^` 与 `**` 幂运算、积分 `∫`、求和 `∑`、连乘 `∏`、极限 `lim`、微分 `d/dx`、n 次根号、分式、上标、下标 `NK_INDEX`、`e^u`、二项式、绝对值、`list[...]`/`matrix[...]`/`set[...]`/`set[ ]` 无前缀容器、`oo`/`-oo` 转 `∞`、`polar_complex`/`|_` 转 6×10 `∠`、顶层逗号序列 `,`、阶乘/撇号、希腊/数学符号、2D 矩阵、隐式乘法与自适应圆括号，复用按需堆分配 `PrettyCtx` 并在退出时由 `calcPrettyReleaseCache()` 释放）。
- `System/applications/user/calc/CalcApp.h` / `CalcApp.cpp`：16 级灰阶现代计算器/绘图器/函数表格一体化 UI（脏区位掩码局部刷新、1 Hz 顶栏缓存、按 `layout_inner_w` 缓存历史卡片 2D 布局避免重复 AST 解析、自动 `ans` 续算、`([{}])` 栈式自动补全括号、历史双槽落盘与旧 UTF-8 历史读入兼容、默认开启的行内自适应 2D 自然排版历史卡片与 2D/1D 切换、可搜索 CAS 目录、`VARS` 管理器、`Both`/`Res`/`In` + `<Prev`/`Next>` 全屏 2D 公式查看器、`f1`/`f2` 双曲线绘制 + 数值求根/极值/交点 + `NUM` 函数值表格、中英双语界面）。
- `System/graphics/ui_hanzi12.h` / `ui_hanzi12.c`：176 字 12×12 UI 汉字点阵表（`4,576 B .rodata`，0 B RAM），由 `UICore.h` 在 `fontSize==12` 时优先匹配渲染。

### 关键修改文件
- `Libs/src/khicas/`（`input_parser.cc` / `identificateur.cc` / `global.cc` / `gen.cc` / `rpn.cc`）：`input_parser.cc` 启用 `YYINITDEPTH=200`；`identificateur.cc` 停止在 `HP39` 下返回 UTF-8 `"π"`；`global.cc` 默认 `_python_compat_=false`（含全局静态与两处 `global::global()` 构造）；`gen.cc`/`rpn.cc` 对极坐标复数与 `at_polar_complex` 输出标准 `polar_complex(r,theta)`。
- `System/CMakeLists.txt` & `Script/sys_ld.script`：源码构建 `tommath_hp39`（119 `.c` `-marm -O2`）与裁剪 9 模块后的 `giac_cas`（全部 40 `.cc` 紧凑 `-mthumb -Os`，保留 `SysIRQ`/`newlib_stub`/FreeRTOS/`CalcPretty`/`CalcEngine::evalRpnAt` 为 `-marm -O2`），断链预编译归档与无用 `libgmp.libcpp`，启用 `--specs=nano.specs`、`--gc-sections`、`--stub-group-size=65536`、`-fno-exceptions -fno-rtti`，`vmROM` 收缩为 `4M` 并将 `libtommath_hp39` 提升至 Tier 2、`*(.glue_7 .glue_7t)` 提前至 Tier 1、`vmRAM` 起始 `0x02007000`。
- `System/kernel/scheduler/freertos/core/tasks.c` & `System/utils/newlib_stub.c`：新增零 SWI 堆解锁快路径 `vTaskResumeAllFast()`，在 ~99.9%+ `malloc`/`free` 中跳过 SVC 临界区。
- `OSLoader/Config/SystemConfig.h` / `OSLoader/VmMgr/{mmu.c,vmMgr.c}` / `OSLoader/start.c`：4 MB 1 KB Fine L2 VROM（128×1 KB L1 槽位，首 16 KB 钉住）+ `.cached_bss` 10 KB 独占 LRU L2 Victim/预取缓存 + 非缓存 `vrom_dma_buf[2048]` 单次 2 KB 直接 DMA + `68 KB VRAM` + `112 KB ZRAM`；修复 `vMainThread_thumb_entry()` `setCPUDivider(CPU_DIVIDE_NORMAL)` 时钟竞态。
- `OSLoader/drivers/stmp_power.c` & `stmp_clkctrl.c`：`POWER_VDDD_TARGET_MV=1475U`（`TRG=27`）与 `setCPUFracDivider(20)`（432 MHz CPU / 216 MHz HCLK 适度超频）。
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
- 输出镜像（GCC 10.3.1 基线，Phase 7 须同步刷入 `OSLoader.sb` 与 `ExistOS.sys`）：
  - `build/OSLoader/OSLoader.sb`（`98,304 B`，1 KB Fine L2 VROM + 10 KB 独占 L2 Victim/预取缓存 + Fast SVC SWI + 流式双缓冲 LCDIF DMA 与时钟竞态修复）
  - `build/System/ExistOS.sys`（`3,658,332 B` / `~3.49 MiB`，零 SWI `vTaskResumeAllFast()` + 默认 1:1 绘图/定义域端点与渐近线 ARM `-O2` 加速 + 紧凑 Thumb `-Os` `giac_cas` + ARM `-O2` `tommath_hp39`/热微核 + 4 MB `vmROM` 三层聚类，较原版 `5.2 MB` 缩减 **-1.54 MB**）
- 关键二进制验证命令：
  ```bash
  ./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
  arm-none-eabi-nm -S build/System/sys.elf | grep -E " (__HEAP_START|g_ui_framebuffer|g_cas_stack|ui_find_hanzi12|RunNativeCalc|IRQ_ISR|SWI_ISR|vTaskResumeAllFast)$"
  arm-none-eabi-objdump -d build/System/sys.elf | grep -A 10 "<_ZN4giac12giac_yyparseEPv>:"
  ```
  正常预期：`__HEAP_START = 0x02017910`（`336 KB` 逻辑 RAM 内片上连续动态堆 `~241.7 KB`），`IRQ_ISR`/`SWI_ISR`/`vTaskResumeAllFast` 为偶数 ARM 地址，零旧版 KhiCAS/`tjpgd` 符号，且 `giac_yyparse` 含 `movs r3, #200`。

### 5.3 真机刷写命令

通过 `F3` 进入 EDB 维护模式后，先确认 `EOSRECDISK` 为 128 KiB 且 `RO=0`。若同步升级两件镜像，先刷引导器再刷主系统。支持逐页回读的 EDB 可按下列方式在同一次会话完成写入，成功后自动复位。

```bash
./tools/edb -r -s -f build/OSLoader/OSLoader.sb 1408 b -f build/System/ExistOS.sys 1984
```

仅更新主系统且设备上的 OSLoader 已兼容时，可执行 `./tools/edb -r -s -f build/System/ExistOS.sys 1984`。2026-12-11 已实测组合命令。复位后应重新枚举为 `cafe:4003`，并恢复只读 EDB 卷。[完整刷写流程](HARDENING_GUIDE.md#54-步骤-3刷入-nand-flash确认步骤-2-正常后执行) · [当前真机记录](HARDENING_GUIDE.md#61-2026-12-11-真机刷写与复位冒烟)

### 5.4 实时串口遥测（14400 bps `/dev/ttyACM0`）
OSLoader 的 USB CDC-ACM 读取路径使用 14400 bps，输出空闲堆、缺页计数、压缩率和 NAND ECC 等统计。Linux 可通过 `TCSETS2`（`BOTHER`）设置 14400 bps，置 `DTR=1, RTS=0` 后发送无行尾的 `getstatus`。

---

## 6. 后续可选演进方向
1. **交互式矩阵与统计网格编辑器**：利用现有 `UI_Display` 与 Giac `rref`/`det`/`eigenvals`，增加原生灰阶电子表格/矩阵录入器。
2. **真机电池端 USB PHY 动态功耗验证**：在实机热插拔测试下进一步压低电池待机电流。
3. **刷回原厂 / 救砖路径**：任何时候拔电池 + 按住 `ON/C` 插 USB 可进硬件不可变 `066f:3770` HID 恢复模式，用 `./tools/sbtools/sbloader build/OSLoader/OSLoader.sb -d` 即可恢复。
