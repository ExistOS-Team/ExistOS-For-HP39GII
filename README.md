# ExistOS for HP 39gII `v4.5 Datum`（GPT + Gemini 重构版）

> **当前版本：`v4.5 Datum`（2026-12-26，对应 `existos-datum-r11` 重大架构升级，先发布至个人仓库）** —— 完成 **Giac 分区 LTO 与死根裁剪 + 目录压缩 + 引擎拆解**（GCC 10.3.1 `ExistOS.sys` 降至 **`3,429,460 B`**，4 MiB 余量 **`764.8 KB`**，较 R10 净省 **530.8 KB** / **3.27×** 余量）、**256 行首次 `F2` 七模型拟合提速 8.56×–8.78×**（`43.5M → 5.08M` ARM 指令）、**日常算式与历史 VROM 页读大降 61%–87%**、**2D 图层独显/叠加革命**（消除出厂 `sin(x)` 污染，16 个混合对象 + 数据快照）、**FFT 幅度谱 / 控制波特与阶跃导出 / 动态参数极值追踪 / Python 科学计算桥**，并统一 **`MATH` `abc/123` 契约**、**真 12 px 希腊字形**及中文 UTF-8 渲染修复；继承 `53399be` 的异步 RTC 开机与 USB 电源复核加固（USB 充电默认关闭）。[v4.5 更新与对比](./RELEASE_NOTES.md) · [使用手册](./USER_GUIDE.md) · [自然输入与方程直解](./docs/NATURAL_INPUT.zh.md) · [发布校验台账](./docs/DEVICE_VALIDATION.md)

[English README](./README_en.md) | [v4.5 更新说明](./RELEASE_NOTES.md) | [使用手册](USER_GUIDE.md) | [自然输入](docs/NATURAL_INPUT.zh.md) | [界面设计规范](./docs/UI_DESIGN.md) | [弹窗布局](./docs/DATUM_DIALOGS.zh.md) | [本地化原则](./docs/DATUM_LOCALE.zh.md) | [重构与加固指南](./docs/HARDENING_GUIDE.md) | [发布校验台账](./docs/DEVICE_VALIDATION.md) | [开源协议 (GPL-3.0)](./LICENSE)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](./LICENSE)
[![Build & Release](../../actions/workflows/build.yml/badge.svg)](../../actions/workflows/build.yml)

![ExistOS v4.5 Datum Desktop, 2D Layers, Parameter Slider & 3D Plot](Image/showcase_v45_1.png)

![ExistOS v4.5 Datum Study Lab, 256-Row 7-Model Fit, FFT Spectrum & Python Science Bridge](Image/showcase_v45_2.png)

> **验证状态**：`v4.5 Datum`（`existos-datum-r11`）已完成**离线双工具链全门禁验证**（GCC 10.3.1 / 14.2.1 各 2 次洁净冷构建、35 项宿主回归、23 组强制 ARM 合同、106 题 CAS、71 项 GiacPlot、899 组高精度统计/拟合/残差、576 次独立 DFT、2,000+ 对逐像素比对），**尚未在 HP 39gII 物理真机上刷写验证**（先发布于个人仓库，待真机实测确认后同步上游）。

项目基于 [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)（`main` @ `af62335`），由 **GPT + Gemini** 协同重构与加固，采用 **GNU GPL v3.0** 协议独立开源；内置 MicroPython 1.28.0 采用 MIT 协议。

### `v4.5 Datum`（R11）相对 `v4.3` / `v4.0` / `v3.7.1` 核心跃迁

| 维度 | `v3.7.1` | `v4.0 Datum` | `v4.3 Datum`（R9） | **`v4.5 Datum`（当前版本，R11）** |
| :--- | :--- | :--- | :--- | :--- |
| **GCC 10.3.1 `ExistOS.sys`** | `3,795,396 B` | `3,909,008 B` | `3,933,608 B` | **`3,429,460 B`**（余 `764.8 KB`，较 R10 `−530.8 KB`） |
| **GCC 14.2.1 `ExistOS.sys`** | `3,849,952 B` | `3,961,364 B` | `3,984,892 B` | **`3,447,800 B`**（余 `746.5 KB`，较 R10 `−536.9 KB`） |
| **256 行首开 `F2` 七模型拟合** | — | — | `43.50M`（R10） | **`5.08M` ARM 指令（8.56×–8.78×）** |
| **日常页读（128×1 KiB 模型）** | — | — | 算式 `64` / 历史 `103` | **算式 `17–25` / 历史 `26–30`（−61% 至 −87%）** |
| **运行时堆高水位** | — | — | `31,188 B`（基础） | **`22,236 B`**（按需 8,960 B 历史环，短记录内联 448 B） |
| **2D 绘图与对象管理** | 4 槽固定 | 4 槽 + 示例正弦 | 4 槽 + 示例正弦 | **空册 + 短 `PLOT` 独显 / `SH+PLOT` 叠加 + 16 混合对象 + 快照** |
| **工程与科研闭环** | 基础绘图/统计 | 339 项拼音目录 | 矩阵/CSV/方程 | **+ FFT 幅度谱、波特/Nyquist/阶跃 CSV、参数极值追踪、Python 科学桥** |
| **品牌、`MATH` 与字形** | 仅英文 | 中/英 + 假行号 | 中/英 + 假行号 | **`ExistOS` 品牌、统一灰底徽标、`MATH abc/123`、真 12 px 希腊字形** |
| **验证状态** | 实机验证 | 实机验证 | 实机验证 | **离线双链全通，待真机刷写验证** |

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
| **USB** | High-Speed OTG | TinyUSB CDC；启动按 `F2` 是可写用户数据盘；EDB 默认只读，启动按 `F3` 才进可写维护模式（`RO=0`） |

---

## 2. 本版本核心改进与特性

### 2.1 原生现代 16 级灰阶 CAS 计算器 (`Calc`)

彻底移除旧版 `System/applications/user/khicas/` 与 `Libs/libkcasgui.libcpp`，以原生 [CalcEngine](./System/applications/user/calc/CalcEngine.cpp) + [CalcApp](./System/applications/user/calc/CalcApp.cpp) + [CalcPretty](./System/applications/user/calc/CalcPretty.cpp) + [CalcCatalog](./System/applications/user/calc/CalcCatalog.cpp) + [CasStubs](./System/applications/user/calc/CasStubs.cpp) 替代，直连 Giac 符号引擎：

- **异步秒开与防碎片架构**：主界面按下 `ENTER`（或开机自启）即显示编辑界面，后台 `CalcEval` 线程在专用 `28 KB` 静态栈 `g_cas_stack` 上完成 Giac 初始化；`CMakeLists.txt` 直接从源码编译裁剪后的 `giac_cas` 与 ARM `-O2` `tommath_hp39`（生效 `input_parser.cc` `YYINITDEPTH=200`，将 `giac_yyparse` 栈帧由 `40.5 KB` 降至 `~2.4 KB`）。
- **源码级输出修正、根号矩阵加固与语义安全**：直接从 `Libs/src/khicas` 源码层修复 `identificateur.cc`（`HP39` 下输出 `"pi"` 而非 UTF-8 `"π"`）、`global.cc`（默认 `python_compat(0)`，输出标准幂 `^` 与积分语法）、`gen.cc`/`rpn.cc`（极坐标复数输出原生 `polar_complex(r,theta)`）、并根治 `delete_ref_vecteur()` 动态数组永久泄漏、超限根号矩阵 `rref` 空指针崩溃与全链路 `ON/C` 异步中断防护；上层再配合 `autosimplify("regroup")`、`wrapAutoSimplify()`、`at_int` 定积分精确后化简及 `formatGiacSafe()`/`calcNormalizeMathUtf8()` 保持 `list[...]`/`set[...]`/`poly1[...]`/`oo` 回传 `CopyR` 与变量重载语义完整。
- **默认行内 2D 自然数学排版 + 全屏 2D 查看器**：历史卡片默认以自适应 2D 数学公式呈现并按条目缓存卡片布局与复用解析 arena（可在 `SHIFT+HOME` 切换 2D/1D 并写入配置；高 2D 矩阵自动收紧行距并扩展历史结果区至 `63 px`），支持积分 `∫`（含上下限与 `dx`）、求和 `∑`、连乘 `∏`、极限 `lim`、微分 `d/dx`、n 次根号、分式、矩阵（含无前缀 `matrix[...]`）、列表/求解元组（无前缀 `list[...]`）、集合（`set[...]`/`set[ ]` → `{}`）、极坐标复数 `∠`、`oo`/`-oo`（`∞`/`−∞`，小号与常规字号均保留闭合的双圈）、下标/索引（`poly1[...]`/`a[0]`）、绝对值、`e^u`、二项式、希腊符号、顶层逗号序列 `,`、隐式乘法与自适应括号；长公式可开全屏 2D 查看器上下左右平移，并在 `Both`/`Res`/`In` 与上一条/下一条历史间切换。
- **自然输入与方程直解（`SHIFT + HOME → F2 输入`）**：在 `Calc` 中将「输入排版」（`Layout`）切为「自然」（`Natural`），`a b/c` 直接建立堆叠分式、`SHIFT + x²` 插入根式、积分/求和/导数按屏上 `↑/↓` 跳槽，顶层等式（如 `2x+3=7`）顶栏自动提示 `求解 x` 并可直接回车求解；按 `F5 菜单 → F4 方程 → 加第二个方程` 可输入双行二元方程组（含定义域风险检查提示）。**`VIEWS`** 在 `Calc`/`SYMB` 跳到下一个参数，**`SHIFT + VIEWS`** 在 `Calc` 切换内存 **A/B 双草稿**。[自然输入详单与按键练习](docs/NATURAL_INPUT.zh.md)
- **339 条可搜索 `MATH` 目录与连续拼音检索**：首页精选 `fsolve` / `linsolve` / `inv` / `gcd` / `mean`，较 `v3.7`（312 项）新增 **27 项**（含 `nInt`、`piecewise`、`complex`、`sortd`、`choice`、`shuffle`、`left`、`right`、`find`、`select`、`zip`、`mRowAdd`、`rectangular_coordinates`、`realroot`、`linspace`、`range`、`prepend`、`rotate`、`shift`、`mRow`、`rowspace`、`pivot`、`classes`、`randNorm`、`randbinomial`、`evalb`、`romberg` 及 `convert` 列表去重帮助）。无需切 `ALPHA`，直接输英文命令名或中文名称连续拼音首字母（≥2 字母，支持中段匹配）；`fourier_an/bn/cn` 改为 `(,x,,)` 避免手动退格 `T`/`n`。
- **全目录统一模板补全 (`SHIFT + F6`)、学习工作台 (`SHIFT + F5`) 与 CAS 五层加速**：输入前缀（如 `nin`、`normal_c`、`tr`）后按 **`SHIFT + F6`** 直接查询全部 **339 条 `MATH` 命令名**（忽略大小写并在确认时修正拼写，**与 `MATH` 共用完全相同的参数模板、默认实参、括号层级、首光标与撤销标记**，如 `normal_cdf(0,1,)` 光标直落第三参数；已有括号和参数会保留；`zip([],[])` 填完首列表后按 `VIEWS` 直入第二空列表；空前缀仍保留 43 条精选示例，按 `F3` 切变量补全）；内置 `Study Lab`（单位与 CODATA 2022 常数、91 个 Giac 原生单位标签、Base-N 进制位运算、方程求解器、概率分布与阴影图、复数运算），以及双工具链验证的 CAS 加速与数学精度修复。
- **64 条扩容历史、变量持久化与进制/显示控制 (`VARS`)**：Calc 历史升级为 8,960 B 紧凑字符环，日常短记录由 20 条扩至**最多 64 条**（超 20 条时自动双代 CRC 写入 `/history5.txt`/`.bak`，不覆盖旧 `/calc_history.txt`）；`M1..M9` 和 `L1..L9` 为 Giac 持久化槽位，目录保存或清除时立即提交变量快照；支持实时临时 **`F3 F<>D`** 分数/小数预览（覆盖标量与刚求值的实数矩阵（至 8×8）与一维列表（至 24 项），不改 `ans` 与默认求值模式）、可配置有效位数与 `Auto`/`SCI` 显示、`0b`/`0o`/`0x` 进制输出、`([{}])` 即时配对与 `SHIFT + F2` 对跳、`ON/C` 异步中断与当前会话 `ans` 续算。

默认精确 `rref` 对至多 5×6 的整数、分数和带有理系数的简单平方根矩阵尝试专用消元，遇到不支持的项或中间值超界自动回退至 Giac。隐式曲线在后台重绘，可按 `ON/C` 取消。更多架构边界与验证基准见 [重构与加固指南](docs/HARDENING_GUIDE.md) 与 [发布校验台账](docs/DEVICE_VALIDATION.md)。

<a id="calc-views"></a>

### 2.2 四曲线灰阶 2D 绘图器 (`SYMB` / `PLOT` / `NUM`) 与矩阵/列表编辑器

- **4 条曲线实线 16 级灰阶同图绘制**：充分利用 16 级灰阶 LCD，以四阶纯实线 2 px 灰度（`f1` 纯黑 `0`、`f2` 深灰 `68`、`f3` 中灰 `119`、`f4` 浅中灰 `153`，取代虚线）同图绘制显式 `y=f(x)` 与一般隐式方程 `F(x,y)=G(x,y)`（如 `x^2+y^2=1`、`sin(x)+cos(y)=0.5`、`y=x+sin(y)`），并配淡化网格/坐标轴与底部灰阶色块图例。
- **显式采样与 ARM `-O2` 通用方程光栅化**：显式表达式编译为紧凑双变量 RPN 字节码并按 `256` 列采样；一般方程由 **ARM `-O2` 二级自适应 Marching Squares（`64×24 → 2×2 px`）**配合粗格边中点缓存与极点跳变过滤流式光栅化（按需分配 `3,136 B` 位图），不支持指令自动回退 Giac 1D/2D 精确求值（内置 `PlotVarGuard` 防止用户变量 `x`/`y` 遮蔽，可随时 `ON/C` 中断）。
- **全图重绘**：显函数沿用原采样，普通窗口只加速已能确定显示行的点，临界值回到双精度。四曲线切换 Trace/Pan 的模拟基本块约为上版的 46%–48%，含重采样的连续缩放约 77%–78%；不是整机加速倍数。
- **HP 39gII `SYMB`/`PLOT`/`NUM` 三位一体与 9 项图形分析**：`SYMB` 全屏管理 `f1..f4`（勾选开关、灰阶色块、行内编辑）；`PLOT` 默认 `1:1` 等比例坐标系，支持 `Trace`（`UP/DOWN` 切换隐式分支与启用的 `f1..f4`，`1`–`4` 键直跳对应曲线）、`Pan`、缩放、`Auto Y`、**精确定位（`0` / `6`）**、**沿曲线实时双精度链式斜率（`5`）**与**有符号定积分（`9`）**；按 `MATH`/`SHIFT+F4` 打开 9 项 **Plot Analysis**（求根、极小值、极大值、交点（含显式+隐式）、斜率 `dy/dx`、跳转 `x=...`、视窗设置、函数表格、有符号定积分）；`NUM` 支持大坐标 `Base` 偏移与再按 `NUM` 查看单行完整读数（至多 17 位有效数字）；`SHIFT+PLOT` / `SHIFT+NUM` 直达视窗/表格设置（支持 `pi`、`e` 等表达式）。
- **自动调节纵轴**：`PLOT` 中按 `F4`，合并有效显式曲线的范围。某条曲线无实数值不会挡住其余曲线；若只有隐式曲线，原视窗保留。等待时再按 `F4` 只取消拟合，已完成后再按则恢复 `1:1`。手动设置和重置优先。
- **隐式曲线**：`SYMB → ENTER`，用 `F3` 输入 y、`F4` 输入等号，例如 `x^2+y^2=1`。`ENTER → PLOT` 后左右追踪、上下切分支，`F2/F3` 放大/缩小，`ON/C` 中断重绘。有限网格无法保证检出每条细小分支，`NUM` 对隐式槽显示 `eq`。
- **求根与数值边界**：`PLOT → MATH → 1` 找离 Trace 最近的根，等距取左。像 `(x-0.123)^2` 这样的切点，或 `(x-0.123)*(x-0.124)` 这样的近根对，能直接反解并回代；再按 `NUM` 可在该 x 查看原函数。`MATH → 4` 也能处理与水平常数线相切的情况。其他形式仍按采样或变号搜索，可能漏掉网格间的根；“未找到”不是无解证明。平移溢出或表格步长过小时保留原设置。
- **2D 绘图三态模式环（`Func ↔ Param ↔ Polar`）与交互框选/阴影**：在 `SYMB` 按 `SYMB` 或在 `PLOT` 按 `PLOT` 即可在显式/隐式 `Func`、参数 `X(t),Y(t)`、极坐标 `R(t)` 间顺次轮换（切回 `Func` 直接复用内存采样零重编译）；参数/极坐标界面与原生 `SYMB`/`PLOT` 逐像素对齐，采用满幅 `256×98` 画布与单次 ARM `-O2` `RasterBatch` 渲染，并支持切线、弧长与闭合有向面积。2D `PLOT` 另支持 **`7` 框选放大（Box Zoom）**、**`8` 阴影/夹域/积分选界**与长按预览平移/缩放。
- **激活 HP 39gII 实体键位、列表统计与统一矩阵/向量工具**：`SHIFT+4` 打开 5×5 **Matrix 编辑器**（`M1..M9`，目录按 **`MATH`** 打开矩阵工具：`det/inv/rref/tran/rank/trace/eigen/lu/qr/四则`），`SHIFT+7` 打开 24 项 **List 统计编辑器**（`L1..L9`，目录按 **`MATH`** 打开向量工具：`dot/cross/l2norm/sum/abs/加减`，按 `NUM` 进入单/双列统计、五数摘要与箱线图、最小二乘拟合 + Pearson `r` 与散点/残差追踪），`SHIFT+Vars` 打开双页快捷网格（`F1 Sym` 24 项特殊符号与希腊字母 / `F2 Unit` 24 项高频 Giac 单位 + `F3 SI` `mksa()` + `F4 Conv` `convert(,_)`），`SHIFT+(`/`)` 全局剪贴板复制/粘贴，`SHIFT+HOME` 模式与实时对比度，`SHIFT+VIEWS`/`SHIFT+0` 2 页快捷键帮助。

### 2.3 独立 3D 曲面绘图器 (`3D Plot`) 与 MicroPython 1.28.0

- **独立 3D 曲面绘图器 (`3D Plot`，`HOME → 3`)**：内置 `25×25` 数值 RPN 曲面采样器（支持 `z=f(x,y)`，零 CAS 依赖，按需堆 `< 6 KiB`）与 Q16 倒数乘法光栅化器；提供长按 `13×13` 实时 `Orbit` 预览（松手恢复完整 `25×25` 网格）、方向键微调、`4/6` 90° 快转、`2/8` 低/高仰角、缩放、填色/线框切换、6 个内置示例、局部重绘 `Trace` 读点，以及按 `PLOT` / `SHIFT+F5` 切入的 **`X-Z` / `Y-Z` 二维截面**（共用全图 Z 尺度与缺口保护）。
- **MicroPython 1.28.0 embed (`Python`，`HOME → 2`，MIT)**：内置双精度浮点、`math`、大整数与 GC，默认启用已审计 `HP39_SCRIPT_CORE`（FIRST 集解析快路 + ARM `-O2` VM 快捷路径 + 专用 `python-core` 代码布局），与 `CalcEval` 互斥共用 28 KiB `g_cas_stack`（按需 24 KiB GC 堆）；支持 **1,024 B 内存草稿**（`SYMB` 新建/复制，配 `NUM` 行号、`SHIFT+NUM` 跳行、`PLOT` 括号对跳 Code Lens、`SHIFT+F4` 启动模板）、经 `F2` USB 数据盘拷入至多 **8 KiB** `.py` 脚本、交互式 `input()`、**`show_data()`** 散点/拟合/箱线/残差视图，以及 30 秒 / 100 万次检查点协作式停止（`ON/C` 随时中止）。

### 2.4 现代灰阶桌面与低延迟输入/显示管线

- **简体中文 / 英文双语灰阶界面**：保留 16 级灰阶、16,256 B 的 4bpp 帧缓冲与脏矩形更新，内置核心中文点阵字库（**默认英文**）。桌面 **`F5 Set → Language / 语言`** 或 `Calc` 内 **`SHIFT + HOME → F3 系统 → 界面语言`** 可零重启随时切换（忘记中文菜单路径可按 `HOME → F5 → SHIFT → 0` 一键切回英文）；`Files` 预览 UTF-8 中文 TXT 时可按需读取根目录可选的 **`/DATUM12.FNT`** 扩展字形包（缺失或损坏时安全回退内置字库，不改变文件名编码或程序输出）。
- **Datum 桌面与 `Files` 文件管理**：左侧两格是 Calc（`1`）和 3D Plot（`3`），右侧四格是 Files、Term、Python（`2`）与 Set；底部单行 6 胶囊直达 Study Lab（`4`–`9`），按 `0` 查看 Keys，按 **`SHIFT + 7 / 4 / 1 / 0`** 快捷直达 **List / Matrix / Python / Files**。`Files` 内置 `VARS → 1–6`（改名/复制/剪切/粘贴/新建目录/新建文件）、`SHIFT + (` / `SHIFT + )` 路径剪贴板、128 B 书签索引高速文本预览（支持 `→` 翻页）及 Python 子目录原路返回。[桌面与 Files 操作](USER_GUIDE.md#launcher)
- **低功耗空闲、RTC 时钟修复与防误触**：顶栏仅在分钟或电池 `0.1V` 变化时局部重绘；`v3.7` 在 Apps、Calc 顶栏及 Study Lab 工作台遇到失效 RTC 秒数（`UINT32_MAX`）时统一显示 `--:--`（消除 `06:28` 误导），`F5 Clock` 以统一样本刷新防止局部 `--` 撕裂；`Calc` 和 `SYMB` 打字仅更新变化字符与光标，OSLoader 空闲修复双重 WFI 功耗 Bug。

### 2.5 OSLoader 内核内存压榨与安全加固

- **内存空间释放与 `pager-next` 读页加速**：
  - `OSLoader` 采用 **4 MB 1 KB Fine L2 VROM + 10 KB `.cached_bss` 独占 LRU L2 Victim/预取缓存**，搭配 **`68 KB` 物理 VRAM + `112 KB` ZRAM = `336 KB` 片上逻辑 RAM**；默认启用已实机验证的 **`d-wide`** 管线（`HP39_VROM_ARM_COPY=ON`、`HP39_VROM_BORROW_KIB=64`、`HP39_VROM_PTE=SHADOW`、`HP39_ZRAM_BURST=ALL`、`HP39_LCD_STRIPS=WIDE`、`HP39_MMU_LINES=ON`、`HP39_FTL_META=ON`），并合入 `v3.7` **`pager-next` 加速**（`HP39_IDLE_PTE_KIB=32` 闲置 VRAM 零拷贝 PTE 影子池、`HP39_ABT_SOFT=ON` 用户态 L2 常驻页 ABT 异常直命中、`HP39_MTD_READCOPY132=ON` 132 字节字对齐 MTD 读端拷贝，PIX 时钟保持原值，详见 [docs/HARDENING_GUIDE.md](./docs/HARDENING_GUIDE.md#loader-pipeline)）。
  - `System` 启用重训 `tail` VROM 布局（`Script/vrom-gcc{10,14}.ld`）、`HP39_SCRIPT_CORE=ON`、`-z noexecstack` 与 `v3.6.1` CAS 行列式/大整数转十进制/2D/3D/Files 排序加速，配合 `v3.7` RTC UI 修复严格保持极低静态占用（GCC 10.3.1 `.data = 1,840 B / .bss = 63,968 B / __HEAP_START = 0x02016fc0`）。
- **全链路存储与刷写保护**：
  - 修复 NAND/GPMI/ECC/Dhara 三层错误屏蔽与 DMA 同步问题；固件写入逐页回读比对，引导元数据先写备份再写主副本，并传播刷盘失败至 FatFs / USB MSC；
  - 默认 Bootloader 将 EDB 卷锁定为只读 `RO=1`，只有开机持续按住 `F3` 进入 `USB EDB Maintenance` 才解锁 `RO=0`；
  - 配置使用 `/existos_config.json` 与 `/existos_config.bak` 双槽交替保存，开机任一槽暂读失败时不覆写有效较新槽，恢复后自动合并本次编辑字段写入另一槽；支持 OOM 安全降级与无堆 `UI_CrashScreen()`。
- **低电自适应 DVFS、欠压保护与无复位 `LATE_COPY` RTC 恢复**：开机引导全程运行在安全中频（`DIV_CPU >= 2`），按实测电池电压分三档平滑调节频压（`432 MHz / 1475 mV`、`288 MHz / 1375 mV`、`144 MHz / 1300 mV`）；欠压中断触发 `<2 µs` 即时降频与深度低电安全 `FTL_Sync()` 关机；`v3.7` `OSLoader` 移除会清零毫秒计数的 `SFTRST` 复位，改用无复位 `LATE_COPY` 启动延续恢复、`rtc_seconds_available()` 按寄存器秒读可用性、`SUPPRESS_COPY2ANALOG` 的 `RTC:BUSY` 一致诊断及手动关机 `300 ms` 回读屏障（详见 [docs/RTC_RECOVERY.md](./docs/RTC_RECOVERY.md)）。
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
├── RELEASE_NOTES.md                   # v4.1（及 v4.0/v3.7 累计）中/英文更新说明与升级指引
├── USER_GUIDE.md / USER_GUIDE_en.md   # 中/英文完整按键与操作手册（同步附于 GitHub Release）
├── docs/                              # 整合文档目录
│   ├── NATURAL_INPUT.zh.md / .en.md   # v4.0 自然输入与方程直解实体按键指南
│   ├── UI_DESIGN.md                   # Datum 16 级灰阶界面设计规范（1.0 / Paper / Datum 整合）
│   ├── HARDENING_GUIDE.md             # 深度重构、安全加固、内存 ABI 与 Loader 管线指南
│   ├── DEVICE_VALIDATION.md           # 发布校验台账（SHA-256）、历史基线与真机验收清单
│   ├── RTC_RECOVERY.md                # 无复位 LATE_COPY RTC 恢复、QuickOff 与 CDC 诊断详单
│   ├── MATH_RELEASE.md / .tsv         # v3.6 R3 312 条概率与搜索核对（v4.0 已扩至 339 条）
│   └── HISTORY_AND_STORAGE_RECOVERY.md # 64 条 /history5 分流与 VARS! 歧义恢复说明
├── examples/python/                   # MicroPython 示例脚本（hello.py / scale.py / fit.py）
├── tests/                             # 宿主机 ASan/UBSan 回归与 ARM926 模拟测试套件
├── OSLoader/                     # 引导加载器与微内核（运行于 512 KB 物理 SRAM，支持 d-wide 可选加速）
│   ├── boot/core/                # 纯汇编启动/向量 (boot_asm.S) 与启动管理
│   ├── boot/services/            # 异步 LLAPI/MTD/FTL/显示/按键/USB/VM 服务
│   ├── drivers/                  # STMP3770 LCDIF、GPIO 矩阵键盘、GPMI NAND、电源/时钟/RTC/USB
│   ├── HAL/                      # 硬件抽象层、Dhara FTL、MTD 回读校验
│   ├── VmMgr/                    # ARM926EJ-S MMU、VIVT Cache 一致性、MiniLZO ZRAM、TLSF
│   └── LowLevelAPI/              # SWI / Fast-SWI 分发与用户空间指针合法性校验
├── System/                       # 操作系统与用户应用（运行于 0x02000000 虚拟空间）
│   ├── core/                     # 纯汇编中断入口 (sys_startup.S)、main、VROMLoader、双槽配置
│   ├── applications/user/calc/   # 原生现代灰阶 Calc / Plotter / Pretty-Print / Catalog / CasStubs
│   ├── applications/user/workbench/ # Study Lab（Units/Constants/Base-N/Solver/Prob/Complex/Param&Polar/Guide/Region）
│   ├── applications/user/surface/ # 3D Plot（含 13×13 长按 Orbit 预览与 2D 截面）
│   ├── applications/user/python/  # MicroPython UI 与 Code Lens（PythonLens.h）
│   ├── third_party/micropython/   # v1.28.0 embed + HP39_SCRIPT_CORE（MIT）
│   ├── graphics/                  # 4bpp Datum UI、UILang、内置中英点阵 UIFont、HomeDeck、FileSpot
│   ├── filesystem/               # FatFs R0.14b + POSIX 包装（littlefs 保留参考未启用）
│   ├── crush/                    # 崩溃捕获与零堆蓝屏诊断 (CrashLog)
│   └── emu48/, gb/, applications/system/clockman.c  # 上游未启用实验模块（保持禁用）
├── Script/                       # 链接脚本、tail VROM/Python 布局（vrom-gcc{10,14}.ld, python-core-gcc{10,14}.ld）与 build_fw.bd
├── Libs/                         # 裁剪 Giac/LibTomMath 源码（含 hp39_*.h 加速头）与 GMP 头文件
├── tools/                        # 宿主机刷写、布局训练（study_order.py）与静态校验工具（check_vrom_profile.py / check_loader_pipeline.py）
│   ├── edb-unix/                 # 已加固版 Linux EDB 源码（GPL-3.0）
│   ├── sbtools/                  # elftosb / sbloader / sbtoelf（支持现代 Crypto++ 与多设备防误刷）
│   ├── sys_signer/               # ExistOS.sys 符号表签名器
│   └── edb.exe, sysigner.exe, sbtools_win/  # 上游保留的 Windows 二进制工具
└── Image/                        # 安装/USB/硬件实验参考截图
```

---

## 4. 下载、首次安装与升级刷机

### 4.1 刷机安全须知

1. **先确认安装方式**：`v4.1 Datum` 为 **`System + OSLoader R3` 成对里程碑**（均已通过实机验证）。首次从原厂固件安装或要同步更新横向 USB-A 维护插头界面时，请先刷入同链 `OSLoader.sb`（`1408 b`），再刷入 `ExistOS.sys`（`1984`）；已刷有同工具链 GCC 10.3.1 `v3.5`–`v4.0` Loader 且无需更换图标时，也可按 [4.3 节](#43-已有-existos-升级刷写) 仅升级 **`ExistOS.sys`**。
2. **仅使用推荐刷机工具**：Linux 下请使用本仓库编译出的 `tools/edb` 与 `tools/sbtools/sbloader`（已修复擦写越界、未校验返回值直接重启等致命 Bug）。
3. **默认只读保护**：新版 `OSLoader` 正常开机时 EDB 卷为只读（`RO=1`），必须开机按住 **`F3`** 进入 `USB EDB Maintenance`（`RO=0`）后才允许写 Flash。

---

### 4.2 从 HP 原厂固件首次安装（Linux / Windows）

1. 从 [Releases](../../releases) 下载对应版本的配套 `OSLoader.sb`、`ExistOS.sys` 以及随附的 `RELEASE_NOTES.md` / `USER_GUIDE.md`（Windows 用户可使用仓库内 `tools/sbtools_win/sb_loader.exe` 与 `tools/edb.exe`）。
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

- **已有同工具链（GCC 10.3.1）`v3.5`–`v4.0` Loader，仅更新 `ExistOS.sys`**：
  1. 通过开机按住 `F2` 进入 USB 数据盘备份用户文件（`/calc_vars.txt`、`/calc_history.txt`、`/history5.txt`、`/existos_config.json` 及 `.bak`）并安全卸载，保留升级前的 `ExistOS.sys` 以便回退。
  2. 核对下载或构建的 `ExistOS.sys` 校验值（[发布校验与历史回退表](docs/DEVICE_VALIDATION.md)）。
  3. 按住 `F3` 并按 `ON + F6` 重启，待屏幕显示 `USB EDB Maintenance` 且 128 KiB 维护卷为 `RO=0` 后，执行：
     ```bash
     ./tools/edb -r -s -f ExistOS.sys 1984
     ```
     等待逐页回读校验完成后自动重启进入新系统。
- **需要 `v3.7.1` `OSLoader`（`QuickOff` / `panel_retry`）或不确定机内 Loader 版本**：请按 [4.2 节第 4 步](#42-从-hp-原厂固件首次安装linux--windows) 先刷入同链 `OSLoader.sb`（保持按住 `F3` 等待重枚举），再刷入配套 `ExistOS.sys`。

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

主菜单 **`F1: Apps`** 主区 6 格（**Calc / Files / Term**、**3D Plot / Python / Set**）+ 底部单行 6 浅灰胶囊（**`4 Lab` / `5 Unit` / `6 Base` / `7 Solv` / `8 Prob` / `9 Cpx`**）。

| 快捷键 / 路径 | 用途 |
| :--- | :--- |
| `HOME` / `APPS` | 回主菜单 / 直达 Calc（Calc 内 `VIEWS` 切 6 大视图不导入草稿） |
| `HOME → 2` / `3` / `4`–`9` / `0` | 直达 **MicroPython** / **3D Plot** / **Study Lab**（单位、进制、方程、概率、复数） / **`0 Keys` 快捷键总览** |
| `SHIFT + 7 / 4 / 1 / 0`（桌面） | 桌面键帽直达 **List / Matrix / Python / Files** |
| `F1`–`F6`（桌面） | 顶层切换 `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info`（`Files` 内按 `VARS → 1–6` 管理文件，`SHIFT+(`/`)` 复制/粘贴路径） |
| `SHIFT`（任意界面） | 底部统一 `UI_SoftBar`（6 格居中）即时翻转对应 Shift 功能（Calc：`Wrap / Pair / Find / 2D / Lab / Guide`；`NUM`：`Cp X / Cp f1 / Cp XY / X[6] / f1[6]`；列表统计：`均值/标准差/五数/t检验`） |
| `SHIFT + (` / `SHIFT + )` | 全局键帽复制 / 粘贴（覆盖 Calc 草稿/选区/历史结果、Study Lab、NUM 数表、List 统计与 Files） |
| `F5 Set → Language` / `HOME → F5 → SHIFT → 0` | 随时切换**简体中文 / English**（默认英文；后者一键切回英文） |
| `SHIFT + HOME → F2`（Calc 内） | 切换**自然输入（`Natural`） / 线性输入**、`自动求解`与`单次/锁定字母` |
| `VIEWS` / `SHIFT + VIEWS`（Calc 内） | 跳至下一个参数槽（自然模式优先找空位）/ 切换内存 **A/B 双草稿** |
| `MATH` / `SHIFT + F6` | 339 项目录（支持连续拼音首字母检索）/ 全目录**统一参数模板**前缀补全（空前缀为 43 条示例） |
| `NUM → VARS`（插 X） | 在数表当前行把 `x` 值插入 `Calc` 原光标位置 |
| `F3`（Calc `F<>D`） / `SHIFT + F2` | 临时切换最新结果分数/小数（含实数矩阵与列表，不改 `ans`）/ Calc 与 SYMB 括号配对跳转 |
| `SHIFT + 4` / `SHIFT + 7` | 5×5 矩阵目录（`M1..M9`，`MATH` 进矩阵工具）/ 24 项列表目录（`L1..L9`，`MATH` 进向量工具、`NUM` 进统计与箱线图） |
| `SYMB` / `PLOT` / `NUM` | 2D 绘图三位一体（`SYMB`/`PLOT` 内再按同键轮换 **`Func ↔ Param ↔ Polar`**；`PLOT` 内 `0`/`6` 定点、`5` 斜率、`7` 框选、`8` 阴影、`9` 定积分、`MATH`/`SH+F4` 9 项分析） |
| `SHIFT + ON` / `ON + [+]/[-]` | 保存配置/历史/变量并安全关机（含 `QuickOff`）/ 实时调节 LCD 对比度 |
| 开机按住 `F2` / `F3` | `USB MSC` 数据盘（拷 `.py`、`/DATUM12.FNT` 或备份）/ `USB EDB` 可写刷机模式（`RO=0`） |

完整按键表、示例与限制请见 **[`v4.1` 使用手册 (`USER_GUIDE.md`)](USER_GUIDE.md)**：
[五分钟上手](USER_GUIDE.md#quick-start) · [自然输入与方程直解](docs/NATURAL_INPUT.zh.md) · [全局 49 键约定](USER_GUIDE.md#keys) · [主菜单、3D Plot 与 Files](USER_GUIDE.md#launcher) · [Study Lab](USER_GUIDE.md#study-lab) · [Calc / 补全 / 数据互通 / 2D 绘图](USER_GUIDE.md#calc) · [MicroPython](USER_GUIDE.md#python) · [数学边界与存档恢复](USER_GUIDE.md#limits)

[文件管理](USER_GUIDE.md#files-workflows) · [复制粘贴](USER_GUIDE.md#clipboard) · [USB 备份与恢复](USER_GUIDE.md#usb-archive)

---

## 6. 从源码编译（Linux / Windows）

### 6.1 安装交叉工具链与宿主机依赖

- **推荐发布基线交叉编译器**：`gcc-arm-none-eabi` **10.3-2021.10**（默认发布基线，Giac 与 LibTomMath 自 Phase 6 起均从源码编译；[ARM 官方 Linux 下载](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-x86_64-linux.tar.bz2) · [Windows 下载](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-win32.exe?rev=29bb46cfa0434fbda93abb33c1d480e6&hash=B2C5AAE07841929A0D0BF460896D6E52)）。
  - 本分支亦已完成 **GCC 14.2.1** 四组构建及镜像校验兼容验证（详见 [docs/HARDENING_GUIDE.md](./docs/HARDENING_GUIDE.md)）。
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

在仓库根目录执行。以下示例使用 GCC 10.3.1（发布基线）；切换至 GCC 14.2.1 时请另用构建目录，并设置 `HP39_TEXT6=OFF`。

```bash
make -C tools/sbtools -j"$(nproc)"
cmake -S tools/sys_signer -B build/host-signer
cmake --build build/host-signer -j"$(nproc)"
cp build/host-signer/sysigner tools/sysigner
cmake -S tools/edb-unix -B build/host-edb
cmake --build build/host-edb -j"$(nproc)"
cp build/host-edb/edb tools/edb

export PATH="/path/to/gcc-arm-none-eabi-10.3-2021.10/bin:$PATH"
cmake -S . -B build -DEXISTOS_ENABLE_USB_CHARGING=OFF \
  -DHP39_ENABLE_AUDITED_SQRT_STREAM=ON -DHP39_TEXT6=ON \
  -DHP39_VROM_ARM_COPY=ON -DHP39_VROM_BORROW_KIB=64 -DHP39_ZRAM_CLEAN_RETRY=ON \
  -DHP39_PAGER_DIAGNOSTICS=ON -DHP39_VROM_INDEXED=OFF \
  -DHP39_VROM_PTE=SHADOW -DHP39_ZRAM_BURST=ALL -DHP39_LCD_STRIPS=WIDE \
  -DHP39_MMU_LINES=ON -DHP39_FTL_META=ON \
  -DHP39_IDLE_PTE_KIB=32 -DHP39_ABT_SOFT=ON -DHP39_ABT_ENABLE_BYTE=1 \
  -DHP39_MTD_READCOPY132=ON -DHP39_MTD_COPY_BYTE=1
cmake --build build -j"$(nproc)"
```

> 若使用独立目录存放 `libcrypto++`/`libusb`（不污染系统路径），可通过 `PKG_CONFIG_PATH` 或向 `make -C tools/sbtools` 传入 `CRYPTOPP_*` / `LIBUSB_*` 变量完成编译。

Windows 下构建固件示例：
```powershell
cmake -S . -B build -G Ninja -DEXISTOS_ENABLE_USB_CHARGING=OFF -DHP39_ENABLE_AUDITED_SQRT_STREAM=ON -DHP39_TEXT6=ON
cmake --build build --target ExistOS.sys
```

### 6.4 构建校验与遥测调试

`v4.3 Datum` 实机验证参考产物大小：GCC 10.3.1 `ExistOS.sys` **`3,933,608 B`**、`OSLoader.sb` **`101,552 B`**；GCC 14.2.1 `ExistOS.sys` **`3,984,892 B`**、`OSLoader.sb` **`99,776 B`**。本地重编时版本戳（本仓库已设为 `GPT+Gemini v4.3 Datum`）、编译选项与时间戳会影响哈希，刷写前请核对完整 SHA-256。[v4.3 更新说明](RELEASE_NOTES.md) · [RTC 恢复详单](docs/RTC_RECOVERY.md) · [发布校验台账](docs/DEVICE_VALIDATION.md)

```bash
ASAN_OPTIONS=detect_leaks=0 bash tests/run.sh
PYTHONPATH=build/arm-sim python3 tests/arm/rtc.py build/OSLoader/rom.elf --system build/System/sys.elf
./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
arm-none-eabi-size build/OSLoader/rom.elf build/System/sys.elf
arm-none-eabi-nm -n build/System/sys.elf | grep -E ' (_sys_entry|__HEAP_START|mp_div)$'
sha256sum build/OSLoader/OSLoader.sb build/System/ExistOS.sys
```

CDC 遥测使用 `/dev/ttyACM0`，波特率 14400，Linux 下设置 `TCSETS2`、`BOTHER`、`DTR=1` 和 `RTS=0`。

---

## 7. 实验性功能与范围说明

- **USB NiMH 电池充电（默认编译关闭）**：通过 SoC 内部升降压电路输出约 1.4V 充电；**严禁在装有不可充碱性电池时启用**，否则存在漏液、过热与危险。本版本已内置 VBUS、故障检测与 `STOP_ILIMIT` 保护代码并默认通过 `-DEXISTOS_ENABLE_USB_CHARGING=OFF` 关闭及隐藏开关；仅当确认只使用 1.2V NiMH 充电电池并愿自行承担硬件测试风险时，方可通过 `-DEXISTOS_ENABLE_USB_CHARGING=ON` 重新编译启用（历史测试图表见 `Image/41.png`）。

  ![Charging Test](Image/41.png)

- **Windows 模拟器**：可使用上游 [ExistOS Emulator](https://github.com/ExistOS-Team/ExistOS-Emulator/releases/tag/Latest)（`Image/46.png`）体验，但注意底层硬件特性与新版 `OSLoader` 行为以真机为准。
- **未启用模块**：`System/emu48`、`System/gb`、`System/applications/system/clockman.c`、`System/filesystem/littlefs` 保持原样禁用未编译，未纳入本次重构范围。

---

## 8. 开源协议与致谢

本项目严格遵循 **[GNU General Public License v3.0](./LICENSE)** 开源发布。

### 致谢
- **上游社区**：[ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) 全体贡献者
- **核心开源组件**：[Giac / Xcas](http://www-fourier.ujf-grenoble.fr/~parisse/giac.html)（感谢 [parisseb](https://github.com/parisseb)）、[MicroPython 1.28.0](https://micropython.org/)（[MIT License](System/third_party/micropython/vendor/LICENSE)）、[FreeRTOS](https://github.com/FreeRTOS/FreeRTOS)、[TinyUSB](https://github.com/hathach/tinyusb)、[FatFs](http://elm-chan.org/fsw/ff/00index_e.html)、[dhara](https://github.com/dlbeer/dhara)、[MiniLZO](https://www.oberhumer.com/opensource/lzo/)、[TLSF](http://www.gii.upv.es/tlsf/)、[GMP](https://gmplib.org/)、[LibTomMath](https://github.com/libtom/libtommath)、[edb-unix](https://github.com/ExistOS-Team/edb-unix)（[yuuki410](https://github.com/yuuki410)）
- **AI 协同重构声明**：本社区加固与现代 CAS 重构版本由 **GPT + Gemini** 协同完成深度代码审计、架构改造、单元测试与真机验收记录整理。
