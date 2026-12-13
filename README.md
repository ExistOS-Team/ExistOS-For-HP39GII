# ExistOS for HP 39gII（Gemini + GPT 重构版）

[English README](./README_en.md) | [v3.0 更新说明](./RELEASE_NOTES.md) | [使用手册](USER_GUIDE.md) | [深度重构与安全加固说明](./HARDENING_GUIDE.md) | [项目交接与架构文档](./HANDOFF.md) | [开源协议 (GPL-3.0)](./LICENSE)

> [当前版本与校验值](RELEASE_CANDIDATE.md) · 当前 **`v3.0`**（`opt38`，含 MicroPython 1.28.0、独立 3D 曲面绘图、四曲线 2D 绘图与 9 项分析、列表统计/箱线图、复合根式/矩阵/列表 `F<>D` 预览与原式稳定排版、多树公式缓存、括号配对与 `SHIFT + F2` 跳转、无穷号 `∞` 与上下标修复、低电自适应 DVFS）已通过双工具链、宿主机 9 组 ASan/UBSan/LSan、每套 48 项 ARM926 模拟及 HP 39gII 实机检测，运行效果良好。

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](./LICENSE)
[![Build & Release](../../actions/workflows/build.yml/badge.svg)](../../actions/workflows/build.yml)

> **版本定位与协作说明**：本仓库基于 [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)（`main` @ `af62335`）构建，由 **Gemini + GPT** 协同完成深度架构重构、安全加固与交叉代码审计；当前 `v3.0`（`opt37`）版本已完成双工具链、宿主机/ARM926 回归及 HP 39gII 实机检测，运行效果良好。项目采用 **GNU GPL v3.0** 协议独立开源发布；**首次从原厂系统或旧版 ExistOS（含 `v2.0`）升级时，请务必先刷入本版 `OSLoader.sb`，再刷入 `ExistOS.sys`**。

---

## 目录

- [1. 项目简介与硬件规格](#1-项目简介与硬件规格)
- [2. 本版本核心改进与特性](#2-本版本核心改进与特性)
  - [2.1 原生现代 16 级灰阶 CAS 计算器 (`Calc`)](#21-原生现代-16-级灰阶-cas-计算器-calc)
  - [2.2 四曲线灰阶绘图、表格与矩阵/列表统计](#calc-views)
  - [2.3 独立 3D 曲面绘图器 (`3D Plot`) 与 MicroPython 1.28.0](#23-独立-3d-曲面绘图器-3d-plot-与-micropython-1280)
  - [2.4 现代灰阶桌面与低延迟输入/显示管线](#24-现代灰阶桌面与低延迟输入显示管线)
  - [2.5 OSLoader 内核内存压榨与安全加固](#25-osloader-内核内存压榨与安全加固)
- [3. 仓库目录结构](#3-仓库目录结构)
- [4. 下载、首次安装与升级刷机](#4-下载首次安装与升级刷机)
  - [4.1 刷机安全须知](#41-刷机安全须知)
  - [4.2 从 HP 原厂固件首次安装（Linux / Windows）](#42-从-hp-原厂固件首次安装linux--windows)
  - [4.3 已有 ExistOS 升级刷写](#43-已有-existos-升级刷写)
  - [4.4 访问内部存储（USB 大容量存储模式）](#44-访问内部存储usb-大容量存储模式)
  - [4.5 救砖与刷回 HP 原厂系统](#45-救砖与刷回-hp-原厂系统)
- [5. 操作指南与快捷键速查](#5-操作指南与快捷键速查) · [完整使用手册](USER_GUIDE.md)
- [6. 从源码编译（Linux / Windows）](#6-从源码编译linux--windows)
  - [6.1 安装交叉工具链与宿主机依赖](#61-安装交叉工具链与宿主机依赖)
  - [6.2 配置 udev 规则（Linux）](#62-配置-udev-规则linux)
  - [6.3 编译宿主机工具与固件](#63-编译宿主机工具与固件)
  - [6.4 构建校验与遥测调试](#64-构建校验与遥测调试)
- [7. 实验性功能与范围说明](#7-实验性功能与范围说明)
- [8. 开源协议与致谢](#8-开源协议与致谢)

---

## 1. 项目简介与硬件规格

ExistOS 是面向 **HP 39gII** 图形计算器的开源第三代自制固件（Bootloader/微内核 + 操作系统）。针对目标硬件极为苛刻的片上 SRAM 限制，本分支重写并优化了底层 MMU/ZRAM/缓存/键盘/LCD 管线，移除了老旧卡顿的 Legacy KhiCAS 移植壳与冗余 GUI 框架，提供原生灰阶界面、Giac 计算与绘图。

| 硬件子系统 | 规格 | 本版固件关键配置 |
| :--- | :--- | :--- |
| **SoC / CPU** | STMP3770 (ARM926EJ-S @ 自适应 144/288/432 MHz) | 电池电压三档自适应 DVFS（`1300/1375/1475 mV` + 开机中频护航 + 欠压中断即时降频与安全关机）；OSLoader Seg-0 L2 缓存 + 热微核 ARM `-O2` 与紧凑 `giac_cas` Thumb `-Os` 混编 |
| **片上 SRAM** | 512 KB | 308 KB VM 池 + 10 KB L2 VROM 缓存 (`128 KB L1 + 10 KB L2 1 KB Fine VROM + 68 KB VRAM + 112 KB ZRAM`) → **`336 KB` 片上逻辑 RAM** |
| **NAND 闪存** | 128 MB SLC NAND | Dhara FTL + 逐页写后回读校验 + 主/备引导元数据双写 + 单次 2 KB 直接 GPMI DMA 读入与同页预取 |
| **显示屏** | 256 × 127 灰度 LCD | 4bpp 打包 16 级灰阶帧缓冲 (`16,256 B`) + ST7586S 单窗口双缓冲乒乓异步 DMA 刷新 |
| **键盘** | 49 键物理矩阵 | 100 Hz (10 ms) 轮询 + 列线预充防鬼键 + 32 槽 FIFO + `260/55 ms` 桌面 / `260/45 ms` Calc 连发 |
| **USB** | High-Speed OTG | TinyUSB CDC 遥测 + MSC 盘符（默认 `RO=1`，仅开机按住 `F3` 进入可写 `RO=0` EDB 模式） |

---

## 2. 本版本核心改进与特性

### 2.1 原生现代 16 级灰阶 CAS 计算器 (`Calc`)

彻底移除旧版 `System/applications/user/khicas/` 与 `Libs/libkcasgui.libcpp`，以原生 [CalcEngine](./System/applications/user/calc/CalcEngine.cpp) + [CalcApp](./System/applications/user/calc/CalcApp.cpp) + [CalcPretty](./System/applications/user/calc/CalcPretty.cpp) + [CalcCatalog](./System/applications/user/calc/CalcCatalog.cpp) + [CasStubs](./System/applications/user/calc/CasStubs.cpp) 替代，直连 Giac 符号引擎：

- **异步秒开与防碎片架构**：主界面按下 `ENTER`（或开机自启）即显示编辑界面，后台 `CalcEval` 线程在专用 `28 KB` 静态栈 `g_cas_stack` 上完成 Giac 初始化；`CMakeLists.txt` 直接从源码编译裁剪后的 `giac_cas` 与 ARM `-O2` `tommath_hp39`（生效 `input_parser.cc` `YYINITDEPTH=200`，将 `giac_yyparse` 栈帧由 `40.5 KB` 降至 `~2.4 KB`）。
- **源码级输出修正、根号矩阵加固与语义安全**：直接从 `Libs/src/khicas` 源码层修复 `identificateur.cc`（`HP39` 下输出 `"pi"` 而非 UTF-8 `"π"`）、`global.cc`（默认 `python_compat(0)`，输出标准幂 `^` 与积分语法）、`gen.cc`/`rpn.cc`（极坐标复数输出原生 `polar_complex(r,theta)`）、并根治 `delete_ref_vecteur()` 动态数组永久泄漏、超限根号矩阵 `rref` 空指针崩溃与全链路 `ON/C` 异步中断防护；上层再配合 `autosimplify("regroup")`、`wrapAutoSimplify()`、`at_int` 定积分精确后化简及 `formatGiacSafe()`/`calcNormalizeMathUtf8()` 保持 `list[...]`/`set[...]`/`poly1[...]`/`oo` 回传 `CopyR` 与变量重载语义完整。
- **默认行内 2D 自然数学排版 + 全屏 2D 查看器**：历史卡片默认以自适应 2D 数学公式呈现并按条目缓存卡片布局与复用解析 arena（可在 `SHIFT+HOME` 切换 2D/1D 并写入配置；高 2D 矩阵自动收紧行距并扩展历史结果区至 `63 px`），支持积分 `∫`（含上下限与 `dx`）、求和 `∑`、连乘 `∏`、极限 `lim`、微分 `d/dx`、n 次根号、分式、矩阵（含无前缀 `matrix[...]`）、列表/求解元组（无前缀 `list[...]`）、集合（`set[...]`/`set[ ]` → `{}`）、极坐标复数 `∠`、`oo`/`-oo`（`∞`/`−∞`，小号与常规字号均保留闭合的双圈）、下标/索引（`poly1[...]`/`a[0]`）、绝对值、`e^u`、二项式、希腊符号、顶层逗号序列 `,`、隐式乘法与自适应括号；长公式可开全屏 2D 查看器上下左右平移，并在 `Both`/`Res`/`In` 与上一条/下一条历史间切换。
- **125 条可搜索 CAS 目录 (`MATH`)**：按 8 大分类（`All` / `Calc` / `Alg` / `Solve` / `Mat` / `Trig` / `Num` / `Stat`）组织，支持直接键入字母实时前缀过滤与光标自动落位插入。
  - `MATH` 目录内 `F4 Page` 下翻 5 项，`SHIFT+F4` 上翻，`SHIFT+↑/↓` 跳到首项/末项。左右换分类，`F3` 清搜索。试 `MATH → F4 → ↓ → F5` 插入 `sum(,x,1,10)`，填 `x²` 再按 `ENTER` 得 385。
- **变量、历史持久化与进制/显示控制 (`VARS`)**：`M1..M9` 和 `L1..L9` 为 Giac 持久化槽位，目录保存或清除时立即提交变量快照，退出 Calc 时保存其余变量与历史（`/calc_vars.txt`/`.bak`、`/calc_history.txt`/`.bak`）；支持实时临时 **`F3 F<>D`** 分数/小数预览（覆盖标量与刚求值的实数矩阵（至 8×8）与一维列表（至 24 项），不改 `ans` 与默认求值模式）、可配置有效位数与 `Auto`/`SCI` 显示、精确大整数与 `0b`/`0o`/`0x` 进制输出（`integer_format(2/8/10/16)`）、`([{}])` 即时配对、高亮、`SHIFT + F2` 对跳与提交补全、`ON/C` 异步中断与当前会话 `ans` 续算。

默认精确 `rref` 对至多 5×6 的整数、分数和带有理系数的简单平方根矩阵尝试专用消元，遇到不支持的项或中间值超界自动回退至 Giac。隐式曲线在后台重绘，可按 `ON/C` 取消。详见 [本轮测试与限制](HANDOFF.md#27-2026-12-12-性能复核与回归)。当前 `v3.0`（`opt37`）构建已通过宿主机回归、ARM926 模拟与 HP 39gII 实机检测。

<a id="calc-views"></a>

### 2.2 四曲线灰阶 2D 绘图器 (`SYMB` / `PLOT` / `NUM`) 与矩阵/列表编辑器

- **4 条曲线实线 16 级灰阶同图绘制**：充分利用 16 级灰阶 LCD，以四阶纯实线 2 px 灰度（`f1` 纯黑 `0`、`f2` 深灰 `68`、`f3` 中灰 `119`、`f4` 浅中灰 `153`，取代虚线）同图绘制显式 `y=f(x)` 与一般隐式方程 `F(x,y)=G(x,y)`（如 `x^2+y^2=1`、`sin(x)+cos(y)=0.5`、`y=x+sin(y)`），并配淡化网格/坐标轴与底部灰阶色块图例。
- **显式采样与 ARM `-O2` 通用方程光栅化**：显式表达式编译为紧凑双变量 RPN 字节码并按 `256` 列采样；一般方程由 **ARM `-O2` 二级自适应 Marching Squares（`64×24 → 2×2 px`）**配合粗格边中点缓存与极点跳变过滤流式光栅化（按需分配 `3,136 B` 位图），不支持指令自动回退 Giac 1D/2D 精确求值（内置 `PlotVarGuard` 防止用户变量 `x`/`y` 遮蔽，可随时 `ON/C` 中断）。
- **全图重绘**：显函数沿用原采样，普通窗口只加速已能确定显示行的点，临界值回到双精度。四曲线切换 Trace/Pan 的模拟基本块约为上版的 46%–48%，含重采样的连续缩放约 77%–78%；不是整机加速倍数。
- **HP 39gII `SYMB`/`PLOT`/`NUM` 三位一体与 9 项图形分析**：`SYMB` 全屏管理 `f1..f4`（勾选开关、灰阶色块、行内编辑）；`PLOT` 默认 `1:1` 等比例坐标系，支持 `Trace`（`UP/DOWN` 切换隐式分支与启用的 `f1..f4`，`1`–`4` 键直跳对应曲线）、`Pan`、缩放、`Auto Y`、**精确定位（`0` / `6`）**、**沿曲线实时双精度链式斜率（`5`）**与**有符号定积分（`9`）**；按 `MATH`/`SHIFT+F4` 打开 9 项 **Plot Analysis**（求根、极小值、极大值、交点（含显式+隐式）、斜率 `dy/dx`、跳转 `x=...`、视窗设置、函数表格、有符号定积分）；`NUM` 支持大坐标 `Base` 偏移与再按 `NUM` 查看单行完整读数（至多 17 位有效数字）；`SHIFT+PLOT` / `SHIFT+NUM` 直达视窗/表格设置（支持 `pi`、`e` 等表达式）。
- **自动调节纵轴**：`PLOT` 中按 `F4`，合并有效显式曲线的范围。某条曲线无实数值不会挡住其余曲线；若只有隐式曲线，原视窗保留。等待时再按 `F4` 只取消拟合，已完成后再按则恢复 `1:1`。手动设置和重置优先。
- **隐式曲线**：`SYMB → ENTER`，用 `F3` 输入 y、`F4` 输入等号，例如 `x^2+y^2=1`。`ENTER → PLOT` 后左右追踪、上下切分支，`F2/F3` 放大/缩小，`ON/C` 中断重绘。有限网格无法保证检出每条细小分支，`NUM` 对隐式槽显示 `eq`。
- **求根与数值边界**：`PLOT → MATH → 1` 找离 Trace 最近的根，等距取左。像 `(x-0.123)^2` 这样的切点，或 `(x-0.123)*(x-0.124)` 这样的近根对，能直接反解并回代；再按 `NUM` 可在该 x 查看原函数。`MATH → 4` 也能处理与水平常数线相切的情况。其他形式仍按采样或变号搜索，可能漏掉网格间的根；“未找到”不是无解证明。平移溢出或表格步长过小时保留原设置。
- **激活 HP 39gII 实体键位与列表统计**：`SHIFT+4` 打开 5×5 **Matrix 编辑器**（`M1..M9`，`rref`/`det`/`inv`/`tran`/`eig`），`SHIFT+7` 打开 24 项 **List 统计编辑器**（`L1..L9`，内置单/双列统计、五数摘要与箱线图、最小二乘拟合 + Pearson `r` 与散点追踪），`SHIFT+Vars` 打开 24 项特殊符号网格，`SHIFT+(`/`)` 全局剪贴板复制/粘贴，`SHIFT+HOME` 模式与实时对比度，`SHIFT+VIEWS`/`SHIFT+0` 2 页快捷键帮助。

### 2.3 独立 3D 曲面绘图器 (`3D Plot`) 与 MicroPython 1.28.0

- **独立 3D 曲面绘图器 (`3D Plot`，`HOME → 3`)**：内置 `25×25` 数值 RPN 曲面采样器（支持 `z=f(x,y)`，零 CAS 依赖，按需堆 `< 6 KiB`）与 Q16 倒数乘法光栅化器；提供旋转（方向键、`4/6` 90° 快转、`2/8` 低/高仰角）、缩放、填色/线框切换、6 个内置示例、局部重绘 `Trace` 读点，以及按 `PLOT` / `SHIFT+F5` 切入的 **`X-Z` / `Y-Z` 二维截面**（共用全图 Z 尺度与缺口保护）。
- **MicroPython 1.28.0 embed (`Python`，`HOME → 2`，MIT)**：内置双精度浮点、`math`、大整数与 GC，与 `CalcEval` 互斥共用 28 KiB `g_cas_stack`（按需 24 KiB GC 堆，无第二套静态栈）；支持 **1,024 B 仅存内存草稿**（`SYMB` 新建或复制试改）、经 `F2` USB 数据盘拷入至多 **8 KiB** `.py` 脚本、交互式 `input()`（阻塞通知等待不耗运行预算）、**`show_data()`** 单/双列散点/拟合/箱线视图，以及 30 秒 / 100 万次检查点协作式停止（`ON/C` 随时中止）。

### 2.4 现代灰阶桌面与低延迟输入/显示管线

- **英文灰阶界面**：保留 16 级灰阶、16,256 B 的 4bpp 帧缓冲和脏矩形更新。已移除中文界面、语言选项和两套字库。旧配置自动用英文，其余偏好保留。Files 以 `\xHH` 显示非 ASCII 文件名字节，原路径仍交给 FatFs，不重命名。
- **无痛桌面工作台**：统一 `F1`–`F6` 顶层导航（`Apps` 主屏、`Files` 文件浏览与 4 KB ASCII 文本 预览器、`Term` 交互终端、`Sys` 实时性能仪表盘、`Set` 滚动设置页、`Info` 系统信息）。
- **低功耗空闲与防误触**：顶栏仅在分钟或电池 `0.1V` 变化时局部重绘；`Calc` 和 `SYMB` 打字仅更新变化的字符、滚动标记及光标，单独闪烁只重绘光标所在的一个字位；OSLoader 空闲调用修复双重 WFI 功耗 Bug。

### 2.5 OSLoader 内核内存压榨与安全加固

- **内存空间大幅释放**：
  - `OSLoader` 采用 **4 MB 1 KB Fine L2 VROM + 10 KB `.cached_bss` 独占 LRU L2 Victim/预取缓存**（128 × 1 KB L1 槽位含首 16 KB 固定钉住 + 10 × 1 KB L2 缓存，单次 2 KB 直接 GPMI DMA 预取同页另一半，共 **138 个独立 1 KB 代码页**驻留片上，减少分散 CAS 调用产生的重复读页），搭配 **`68 KB` 物理 VRAM（Clock 二手机会置换）+ `112 KB` ZRAM = `336 KB` 片上逻辑 RAM**；配备 O(1) 页映射查找表、`.cached_bss` 1 KB 缓存中转 MiniLZO（`-marm -O3`）、SVC 原位快路径（`LL_SWI_ENABLE_IRQ`/`GET_CONTEXT`/`SET_CONTEXT`/`RESTORE_CONTEXT`/`SWI 0`）、无 10× 降频陷阱的 `MTD_Task`/`waitIRQ`、启动时钟竞态修复与 ST7586S 单窗口双缓冲乒乓异步 DMA。
  - `System` 新增零 SWI 堆解锁快路径 `vTaskResumeAllFast()`（~99.9%+ `malloc`/`free` 零 SVC 开销）；直接从源码裁剪重编紧凑 Thumb `-Os` `giac_cas`（裁除 9 个非计算器模块并断链 `libgmp.libcpp`）与全 ARM `-O2` `tommath_hp39`（119 `.c` 提升至 Tier 2），对 `SysIRQ`/FreeRTOS/`newlib_stub`/`CalcPretty`/`CalcEngine::evalRpnAt`（含通用方程自适应 Marching Squares）启用 ARM `-O2`，启用 `--stub-group-size=65536` 本地跳板与首 16 KB 钉住聚类（opt37 的 `ExistOS.sys` 约 **`3.45 MiB` (`3,619,644 B`)**，保留 **`~244.1 KiB`** 片上连续动态堆）。
- **全链路存储与刷写保护**：
  - 修复 NAND/GPMI/ECC/Dhara 三层错误屏蔽与 DMA 同步问题；固件写入逐页回读比对，引导元数据先写备份再写主副本，并传播刷盘失败至 FatFs / USB MSC；
  - 默认 Bootloader 将 EDB 卷锁定为只读 `RO=1`，只有开机持续按住 `F3` 进入 `USB EDB Maintenance` 才解锁 `RO=0`；
  - 配置使用 `/existos_config.json` 与 `/existos_config.bak` 双槽交替保存，启动自动回退最新有效副本，并支持 OOM 安全降级与无堆 `UI_CrashScreen()`。
- **低电自适应 DVFS、欠压保护与 RTC 关机保时**：开机引导（FTL + ST7586S 8× 电荷泵上电 + System 初始化）全程运行在安全中频（`DIV_CPU >= 2`，216/144 MHz），按实测电池电压分三档平滑调节频压（`432 MHz / 1475 mV`、`288 MHz / 1375 mV`、`144 MHz / 1300 mV`，带迟滞与 `+25 mV/100 µs` 步进升压）；`VDDD`/`VDDIO`/`VDDA`/`BATT` 欠压中断触发即时 `<2 µs` 降频（`DIV_CPU 2→3→4`）、无锁事件序列号防丢、5 s 冷却恢复与深度低电安全 `FTL_Sync()` 关机，修复纯电池 LRADC 采样冻结与 USB 5V 热拔出 DC-DC 切换；引导只释放 RTC 复位，不写秒数。开机和关机按 50 ms 上限等待读写同步，超时不覆盖待写寄存器；未报告 32.768 kHz 晶振时保留原时钟源。寄存器模型已通过，电池在位关机保时仍待真机验证；完全断电可能丢失时间。
- **USB 充电安全隔离**：根 `CMakeLists.txt` 默认设置 `EXISTOS_ENABLE_USB_CHARGING=OFF`（`CONFIG_ENABLE_USB_CHARGING=0`），防止用户装入不可充碱性电池时意外触发充电；硬/软件保护及 VBUS 检测逻辑完整保留。

---

## 3. 仓库目录结构

已清理所有失效链接库、冗余压缩包与废弃 UI 代码，仓库自包含、无需额外拉取子模块：

```text
ExistOS-For-HP39GII/
├── .github/workflows/build.yml   # GitHub Actions 自动编译与 Release 发布工作流
├── CMakeLists.txt                # 根构建入口（含 EXISTOS_ENABLE_USB_CHARGING 开关）
├── toolchain.cmake               # arm-none-eabi 交叉工具链配置
├── 99-hp39gii.rules              # Linux udev 设备权限规则（066f:3770 / 03f0:d507 / cafe:*）
├── llapi_code.h                  # OSLoader <-> System 软中断 ABI 定义
├── RELEASE_NOTES.md                   # v3.0 中/英文更新说明与快速上手（同步附于 GitHub Release）
├── USER_GUIDE.md / USER_GUIDE_en.md   # 中/英文完整按键与操作手册（同步附于 GitHub Release）
├── RELEASE_CANDIDATE.md               # 当前版本、SHA-256 校验与实机验收状态
├── HANDOFF.md / HARDENING_GUIDE.md / WORKFLOW_BENCHMARK.md
├── examples/python/                   # MicroPython 示例脚本（hello.py / scale.py / fit.py）
├── tests/                             # 宿主机 ASan/UBSan/LSan 回归与 ARM926 模拟测试套件
├── OSLoader/                     # 引导加载器与微内核（运行于 512 KB 物理 SRAM）
│   ├── boot/core/                # 纯汇编启动/向量 (boot_asm.S) 与启动管理
│   ├── boot/services/            # 异步 LLAPI/MTD/FTL/显示/按键/USB/VM 服务
│   ├── drivers/                  # STMP3770 LCDIF、GPIO 矩阵键盘、GPMI NAND、电源/时钟/RTC/USB
│   ├── HAL/                      # 硬件抽象层、Dhara FTL、MTD 回读校验
│   ├── VmMgr/                    # ARM926EJ-S MMU、VIVT Cache 一致性、MiniLZO ZRAM、TLSF
│   └── LowLevelAPI/              # SWI / Fast-SWI 分发与用户空间指针合法性校验
├── System/                       # 操作系统与用户应用（运行于 0x02000000 虚拟空间）
│   ├── core/                     # 纯汇编中断入口 (sys_startup.S)、main、VROMLoader、双槽配置
│   ├── applications/user/calc/   # 原生现代灰阶 Calc / Plotter / Pretty-Print / Catalog / CasStubs
│   ├── applications/user/surface/ # 3D Plot
│   ├── applications/user/python/  # MicroPython UI
│   ├── third_party/micropython/   # v1.28.0 embed, MIT
│   ├── graphics/                  # 4bpp UI, ASCII
│   ├── filesystem/               # FatFs R0.14b + POSIX 包装（littlefs 保留参考未启用）
│   ├── crush/                    # 崩溃捕获与零堆蓝屏诊断 (CrashLog)
│   └── emu48/, gb/, applications/system/clockman.c  # 上游未启用实验模块（保持禁用）
├── Script/                       # 链接脚本 (ldr_ld.script, sys_ld.script) 与 elftosb 引导描述
├── Libs/                         # Giac/LibTomMath 编译源码 (Libs/src/khicas, libtommath-0.39) 与 GMP 头文件 (Libs/src/gmp/include)
├── tools/                        # 宿主机刷写与打包工具（均已内置源码，不再依赖外部子模块）
│   ├── edb-unix/                 # 已加固版 Linux EDB 源码（GPL-3.0）
│   ├── sbtools/                  # elftosb / sbloader / sbtoelf（支持现代 Crypto++ 与多设备防误刷）
│   ├── sys_signer/               # ExistOS.sys 符号表签名器
│   └── edb.exe, sysigner.exe, sbtools_win/  # 上游保留的 Windows 二进制工具
└── Image/                        # 安装/USB/硬件实验参考截图
```

---

## 4. 下载、首次安装与升级刷机

### 4.1 刷机安全须知

1. **OSLoader 与 System 须配套升级**：本版本在 `OSLoader` 中升级了 VM 分池布局与 `LL_SWI_DISPLAY_FLUSH_4BPP` / `LL_SWI_DISPLAY_SET_CONTRAST` / `LL_SWI_PWR_RESET` 等底层接口。**首次安装或从旧版 ExistOS 升级时，必须先刷入本版 `OSLoader.sb`，再刷入配套的 `ExistOS.sys`**。
2. **仅使用推荐刷机工具**：Linux 下请使用本仓库编译出的 `tools/edb` 与 `tools/sbtools/sbloader`（已修复擦写越界、未校验返回值直接重启等致命 Bug）。
3. **默认只读保护**：新版 `OSLoader` 正常开机时 EDB 卷为只读（`RO=1`），必须开机按住 **`F3`** 进入 `USB EDB Maintenance`（`RO=0`）后才允许写 Flash。

---

### 4.2 从 HP 原厂固件首次安装（Linux / Windows）

1. 从本仓库 [Releases](../../releases) 下载最新 `v3.0` 发布的 `OSLoader.sb`、`ExistOS.sys` 以及随附的 `RELEASE_NOTES.md` / `USER_GUIDE.md`（Linux 用户可一并下载/编译 `sbloader` 和 `edb`；Windows 用户可使用仓库内 `tools/sbtools_win/sb_loader.exe` 与 `tools/edb.exe`，或配合 [ExistOS Updater v2](https://github.com/ExistOS-Team/ExistOS_Updater_v2/releases)）。
2. **进入芯片内置 HID 恢复模式**：
   - 取出计算器全部电池使其完全断电；
   - **按住 `ON/C` 键不放**，插入 USB 数据线连接电脑，随后松开 `ON/C`；
   - 电脑应识别到 USB HID 设备 **`066f:3770`**（Windows 设备管理器中显示为“USB 输入设备”）。
   
   ![HID Recovery Mode](Image/0.png)

3. **将 `OSLoader.sb` 临时载入 RAM**：
   - **按住计算器 `F3` 键不放**，同时在电脑执行：
     ```bash
     ./tools/sbtools/sbloader OSLoader.sb -d
     ```
     （Windows：`sb_loader.exe -f OSLoader.sb`）
   - 保持按住 `F3`，直到计算器屏幕亮起并显示 **`USB EDB Maintenance`** 后松开；此时系统会枚举出一个 128 KiB 的可写维护卷（Linux 可用 `lsblk -dn -o NAME,VENDOR,MODEL,SIZE,RO,TRAN` 确认 `RO=0`）。
4. **刷入永久引导与主系统**：
   ```bash
   # 第一步：按住 F3 执行，刷写 OSLoader.sb 到引导区（页地址 1408，标记 boot 并重启）
   ./tools/edb -r -s -f OSLoader.sb 1408 b
   ```
   > 刷完 `OSLoader.sb` 后计算器会自动重启，请**继续按住 `F3`** 直到屏幕再次出现 **`USB EDB Maintenance`**（`RO=0`），再执行第二步：
   ```bash
   # 第二步：刷写 ExistOS.sys 主系统（页地址 1984）并自动重启
   ./tools/edb -r -s -f ExistOS.sys 1984
   ```
5. **首次开机格式化数据区**：
   - 首次从空白/原厂数据区进入桌面时，系统提示检测不到 FatFs 文件系统，按 **`F2`** 执行格式化即可进入桌面（已有数据的设备可按 `Enter` 重试挂载或 `F6` 跳过）。

---

### 4.3 已有 ExistOS 升级刷写

- **如果已刷过本分支同代 `OSLoader` 且仅更新 `ExistOS.sys`**：
  1. 按住 **`F3`** 同时按 **`ON + F6`** 重启，保持按住 `F3` 直到屏幕显示 `USB EDB Maintenance`（确认 `RO=0`）。
  2. 执行：
     ```bash
     ./tools/edb -r -s -f ExistOS.sys 1984
     ```
     约 4 秒完成写入并逐页回读校验，随后自动重启进入新系统。
- **若同时更新了 `OSLoader`**：按 4.2 第 4 步先刷 `OSLoader.sb`（保持按住 `F3` 等待重枚举），再刷 `ExistOS.sys`。

---

### 4.4 访问内部存储（USB 大容量存储模式）

1. 关机或按 **`ON + F6`** 重启时，**按住 `F2` 键不放**直到屏幕出现 **`USB MSC Mode`**。

   ![USB MSC Mode](Image/38.png)

2. 连接电脑后会挂载出约 80 MB 的 FAT32 U 盘，可备份历史和变量各自的 `.txt`、`.bak` 快照，管理 `/existos_config.json`，或拷入文本文件供 `Files` / `Term` 查看。
3. **安全退出**：请务必先在电脑系统里点击**“安全弹出/卸载磁盘”**，等待主机卸载完成后再按计算器 **`VIEWS`** 键；固件会等待在途读写结束并将 FTL 元数据完整刷盘后退出。

![MSC Drive](Image/39.png)
![MSC Size](Image/40.png)

[MicroPython 传输与运行示例](USER_GUIDE.md#python)

---

### 4.5 救砖与刷回 HP 原厂系统

- **硬件 ROM 恢复**：拔掉电池 → 按住 `ON/C` 插 USB → 用 `sbloader OSLoader.sb -d` 从硬件 ROM 启动。
- **刷回 HP 39gII 原厂固件**：
  1. 在系统任意界面或启动时按 **`ON + F5`** 进入 `Maintenance Menu`。
  2. 按 **`F2`**（`Erase All Flash`）并二次确认擦除全片 Flash（注意：此操作不可撤销，会清除所有用户数据）。
  3. 待屏幕提示擦除完成后重启，即可在 Windows 下使用 HP 官方刷机工具刷回原厂系统。

---

## 5. 操作指南与快捷键速查

主菜单 **`F1: Apps`** 6 格布局：上排 **Calc / Files / Term**，下排 **3D Plot / Python / Set**。

| 快捷键 / 路径 | 用途 |
| :--- | :--- |
| `HOME` / `APPS` | 回主菜单 / 直达 Calc（Calc 内 `VIEWS` 切 6 大视图不导入草稿） |
| `HOME → 2` / `HOME → 3` | 直达 **MicroPython** / **3D Plot** |
| `F1`–`F6`（桌面） | 顶层切换 `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| `F3`（Calc `F<>D`） / `SHIFT + F2` | 临时切换最新结果分数/小数（含实数矩阵与列表，不改 `ans`）/ Calc 与 SYMB 括号配对跳转 |
| `SHIFT + 4` / `SHIFT + 7` | 5×5 矩阵目录 (`M1..M9`) / 24 项列表与统计目录 (`L1..L9`，`NUM` 进统计与箱线图) |
| `SYMB` / `PLOT` / `NUM` | 四曲线绘图三位一体（`PLOT` 内 `0`/`6` 定点、`5` 实时斜率、`9` 定积分、`MATH` 9 项分析） |
| `SHIFT + ON` / `ON + [+]/[-]` | 保存配置/历史/变量并安全关机 / 实时调节 LCD 对比度 |
| 开机按住 `F2` / `F3` | `USB MSC` 数据盘（拷 `.py` 或备份） / `USB EDB` 可写刷机模式（`RO=0`） |

完整按键表、示例与限制请见 **[完整使用手册 (`USER_GUIDE.md`)](USER_GUIDE.md)**：
[五分钟上手](USER_GUIDE.md#quick-start) · [全局与开机键](USER_GUIDE.md#keys) · [主菜单与 3D Plot](USER_GUIDE.md#launcher) · [Calc / 矩阵列表 / 统计 / 2D 绘图](USER_GUIDE.md#calc) · [MicroPython](USER_GUIDE.md#python) · [精度、上限与存档恢复](USER_GUIDE.md#limits)

---

## 6. 从源码编译（Linux / Windows）

### 6.1 安装交叉工具链与宿主机依赖

- **推荐发布基线交叉编译器**：`gcc-arm-none-eabi` **10.3-2021.10**（默认发布基线，Giac 与 LibTomMath 自 Phase 6 起均从源码编译；[ARM 官方 Linux 下载](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-x86_64-linux.tar.bz2) · [Windows 下载](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-win32.exe?rev=29bb46cfa0434fbda93abb33c1d480e6&hash=B2C5AAE07841929A0D0BF460896D6E52)）。
  - 本分支亦已完成 **GCC 14.2.1** 四组构建及镜像校验兼容验证（详见 [HARDENING_GUIDE.md](./HARDENING_GUIDE.md)）。
- **Linux (Debian / Ubuntu) 宿主机编译依赖**：
  ```bash
  sudo apt-get update
  sudo apt-get install -y build-essential cmake make pkg-config libcrypto++-dev libusb-1.0-0-dev
  ```
- **Windows 编译依赖**：安装 `gcc-arm-none-eabi 10.3` 与 [Ninja](https://github.com/ninja-build/ninja/releases) 并加入 `PATH`（Windows 下 `tools/` 已包含预编译 `.exe`）。

### 6.2 配置 udev 规则（Linux）

```bash
sudo cp 99-hp39gii.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
```
规则同时覆盖 STMP3770 HID 恢复模式（`066f:3770`）、原厂模式（`03f0:d507`）与 ExistOS USB CDC/MSC/EDB 模式（`cafe:*`），并屏蔽 ModemManager / MTP 误探测。

### 6.3 编译宿主机工具与固件

```bash
git clone https://github.com/1538zhangziye/ExistOS-For-HP39GII.git
cd ExistOS-For-HP39GII

# 1. 编译 Linux 宿主机工具（已全部内置源码，无需 submodule）
make -C tools/sbtools -j"$(nproc)" && make -C tools/sbtools clean
cmake -S tools/sys_signer -B /tmp/sys_signer_build && cmake --build /tmp/sys_signer_build -j"$(nproc)"
cp /tmp/sys_signer_build/sysigner tools/sysigner && rm -rf /tmp/sys_signer_build
cmake -S tools/edb-unix -B /tmp/edb_build && cmake --build /tmp/edb_build -j"$(nproc)"
cp /tmp/edb_build/edb tools/edb && rm -rf /tmp/edb_build

# 2. 加入 GCC 10.3.1 到 PATH 并编译固件（默认关闭 USB 充电）
export PATH="/path/to/gcc-arm-none-eabi-10.3-2021.10/bin:$PATH"
cmake -S . -B build -DEXISTOS_ENABLE_USB_CHARGING=OFF
cmake --build build -j"$(nproc)"
```

> 若使用独立目录存放 `libcrypto++`/`libusb`（不污染系统路径），可通过 `PKG_CONFIG_PATH` 或向 `make -C tools/sbtools` 传入 `CRYPTOPP_*` / `LIBUSB_*` 变量完成编译。

Windows 下构建固件示例：
```powershell
cmake -S . -B build -G Ninja -DEXISTOS_ENABLE_USB_CHARGING=OFF
cmake --build build
```

### 6.4 构建校验与遥测调试

按上述命令重建当前 opt38 候选，GCC 10.3.1 参考构建产物位于 `build/OSLoader/OSLoader.sb`（`101,008 B`）与 `build/System/ExistOS.sys`（`3,621,724 B`；已验收的 opt37 为 `3,619,644 B`），可用下列命令核验固件完整性：

```bash
./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
arm-none-eabi-nm -S build/System/sys.elf | grep -E " (__HEAP_START|g_ui_framebuffer|g_cas_stack|hp39_mpy_run|RunNativeCalc|IRQ_ISR|SWI_ISR|vTaskResumeAllFast)$"
arm-none-eabi-objdump -d build/System/sys.elf | grep -A 12 "<_ZN4giac12giac_yyparseEPv>:"
```
- 预期输出：`sbtoelf` 校验全部 `Ok`；`__HEAP_START = 0x02016FA0`（`336 KB` 逻辑 RAM 内片上连续动态堆 `~244.1 KiB`）；`IRQ_ISR`/`SWI_ISR`/`vTaskResumeAllFast` 为偶数 ARM 地址；`giac_yyparse` 含 `movs r3, #200`。
- 若需实时查看 OSLoader 任务水位、ZRAM 压缩率与 NAND ECC 统计，可通过 USB CDC 串口（`14400 bps`，Linux 下用 `TCSETS2` 置 `BOTHER 14400` 并开启 `DTR=1, RTS=0`）连接 `/dev/ttyACM0`。

---

## 7. 实验性功能与范围说明

- **USB NiMH 电池充电（默认编译关闭）**：通过 SoC 内部升降压电路输出约 1.4V 充电；**严禁在装有不可充碱性电池时启用**，否则存在漏液、过热与危险。本版本已内置 VBUS、故障检测与 `STOP_ILIMIT` 保护代码并默认通过 `-DEXISTOS_ENABLE_USB_CHARGING=OFF` 关闭及隐藏开关；仅当确认只使用 1.2V NiMH 充电电池并愿自行承担硬件测试风险时，方可通过 `-DEXISTOS_ENABLE_USB_CHARGING=ON` 重新编译启用（历史测试图表见 `Image/41.png`–`43.png`）。

  ![Charging Test](Image/41.png)

- **Windows 模拟器**：可使用上游 [ExistOS Emulator](https://github.com/ExistOS-Team/ExistOS-Emulator/releases/tag/Latest)（`Image/46.png`）体验，但注意底层硬件特性与新版 `OSLoader` 行为以真机为准。
- **未启用模块**：`System/emu48`、`System/gb`、`System/applications/system/clockman.c`、`System/filesystem/littlefs` 保持原样禁用未编译，未纳入本次重构范围。

---

## 8. 开源协议与致谢

本项目严格遵循 **[GNU General Public License v3.0](./LICENSE)** 开源发布。

### 致谢
- **上游社区**：[ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) 全体贡献者
- **核心开源组件**：[Giac / Xcas](http://www-fourier.ujf-grenoble.fr/~parisse/giac.html)（感谢 [parisseb](https://github.com/parisseb)）、[MicroPython 1.28.0](https://micropython.org/)（[MIT License](System/third_party/micropython/vendor/LICENSE)）、[FreeRTOS](https://github.com/FreeRTOS/FreeRTOS)、[TinyUSB](https://github.com/hathach/tinyusb)、[FatFs](http://elm-chan.org/fsw/ff/00index_e.html)、[dhara](https://github.com/dlbeer/dhara)、[MiniLZO](https://www.oberhumer.com/opensource/lzo/)、[TLSF](http://www.gii.upv.es/tlsf/)、[GMP](https://gmplib.org/)、[LibTomMath](https://github.com/libtom/libtommath)、[edb-unix](https://github.com/ExistOS-Team/edb-unix)（[yuuki410](https://github.com/yuuki410)）
- **AI 协同重构声明**：本社区加固与现代 CAS 重构版本由 **Gemini + GPT** 协同完成深度代码审计、架构改造、单元测试与真机验收记录整理。
