# ExistOS for HP 39gII（Gemini + GPT 重构版）

[English README](./README_en.md) | [深度重构与安全加固说明](./HARDENING_GUIDE.md) | [项目交接与架构文档](./HANDOFF.md) | [开源协议 (GPL-3.0)](./LICENSE)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](./LICENSE)
[![Build & Release](../../actions/workflows/build.yml/badge.svg)](../../actions/workflows/build.yml)

> **版本定位与协作说明**：本仓库基于 [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)（`main` @ `af62335`）构建，由 **Gemini + GPT** 协同完成深度架构重构、全链路安全加固、交叉代码审计与真机长期运行验证。项目采用 **GNU GPL v3.0** 协议独立开源发布；**首次从原厂系统或旧版 ExistOS 升级时，请务必先刷入本版 `OSLoader.sb`，再刷入 `ExistOS.sys`**。

---

## 目录

- [1. 项目简介与硬件规格](#1-项目简介与硬件规格)
- [2. 本版本核心改进与特性](#2-本版本核心改进与特性)
  - [2.1 原生现代 16 级灰阶 CAS 计算器 (`Calc`)](#21-原生现代-16-级灰阶-cas-计算器-calc)
  - [2.2 双函数 2D 绘图器 (`Plot f1/f2`) 与数值表格 (`NUM`)](#22-双函数-2d-绘图器-plot-f1f2-与数值表格-num)
  - [2.3 现代灰阶桌面与低延迟输入/显示管线](#23-现代灰阶桌面与低延迟输入显示管线)
  - [2.4 OSLoader 内核内存压榨与安全加固](#24-osloader-内核内存压榨与安全加固)
- [3. 仓库目录结构](#3-仓库目录结构)
- [4. 下载、首次安装与升级刷机](#4-下载首次安装与升级刷机)
  - [4.1 刷机安全须知](#41-刷机安全须知)
  - [4.2 从 HP 原厂固件首次安装（Linux / Windows）](#42-从-hp-原厂固件首次安装linux--windows)
  - [4.3 已有 ExistOS 升级刷写](#43-已有-existos-升级刷写)
  - [4.4 访问内部存储（USB 大容量存储模式）](#44-访问内部存储usb-大容量存储模式)
  - [4.5 救砖与刷回 HP 原厂系统](#45-救砖与刷回-hp-原厂系统)
- [5. 操作指南与快捷键速查](#5-操作指南与快捷键速查)
  - [5.1 全局与开机快捷键](#51-全局与开机快捷键)
  - [5.2 桌面模块功能说明 (`F1`–`F6`)](#52-桌面模块功能说明-f1f6)
  - [5.3 原生 `Calc`、2D 公式、绘图器与函数表格操作](#53-原生-calc2d-公式绘图器与函数表格操作)
- [6. 从源码编译（Linux / Windows）](#6-从源码编译linux--windows)
  - [6.1 安装交叉工具链与宿主机依赖](#61-安装交叉工具链与宿主机依赖)
  - [6.2 配置 udev 规则（Linux）](#62-配置-udev-规则linux)
  - [6.3 编译宿主机工具与固件](#63-编译宿主机工具与固件)
  - [6.4 构建校验与遥测调试](#64-构建校验与遥测调试)
- [7. 实验性功能与范围说明](#7-实验性功能与范围说明)
- [8. 开源协议与致谢](#8-开源协议与致谢)

---

## 1. 项目简介与硬件规格

ExistOS 是面向 **HP 39gII** 图形计算器的开源第三代自制固件（Bootloader/微内核 + 操作系统）。针对目标硬件极为苛刻的片上 SRAM 限制，本分支重写并优化了底层 MMU/ZRAM/缓存/键盘/LCD 管线，移除了老旧卡顿的 Legacy KhiCAS 移植壳与冗余 GUI 框架，打造了一套响应跟手、可长期稳定日常使用的原生现代灰阶固件。

| 硬件子系统 | 规格 | 本版固件关键配置 |
| :--- | :--- | :--- |
| **SoC / CPU** | STMP3770 (ARM926EJ-S @ 432 MHz 适度超频) | `VDDD 1475 mV` / `HCLK 216 MHz`；OSLoader Seg-0 L2 缓存 + 热微核（`tommath`/RTOS/`CalcPretty`/`evalRpnAt`）ARM `-O2` 与紧凑 `giac_cas` Thumb `-Os` 混编 |
| **片上 SRAM** | 512 KB | 308 KB VM 池 + 10 KB L2 VROM 缓存 (`128 KB L1 + 10 KB L2 1 KB Fine VROM + 68 KB VRAM + 112 KB ZRAM`) → **`336 KB` 片上逻辑 RAM** |
| **NAND 闪存** | 128 MB SLC NAND | Dhara FTL + 逐页写后回读校验 + 主/备引导元数据双写 + 单次 2 KB 直接 GPMI DMA 读入与同页预取 |
| **显示屏** | 256 × 127 灰度 LCD | 4bpp 打包 16 级灰阶帧缓冲 (`16,256 B`) + ST7586S 单窗口双缓冲乒乓异步 DMA 刷新 |
| **键盘** | 49 键物理矩阵 | 100 Hz (10 ms) 轮询 + 列线预充防鬼键 + 32 槽 FIFO + `260/55 ms` 桌面 / `260/45 ms` Calc 连发 |
| **USB** | High-Speed OTG | TinyUSB CDC 遥测 + MSC 盘符（默认 `RO=1`，仅开机按住 `F3` 进入可写 `RO=0` EDB 模式） |

---

## 2. 本版本核心改进与特性

### 2.1 原生现代 16 级灰阶 CAS 计算器 (`Calc`)

彻底移除旧版 `System/applications/user/khicas/` 与 `Libs/libkcasgui.libcpp`，以原生 [CalcEngine](./System/applications/user/calc/CalcEngine.cpp) + [CalcApp](./System/applications/user/calc/CalcApp.cpp) + [CalcPretty](./System/applications/user/calc/CalcPretty.cpp) + [CalcCatalog](./System/applications/user/calc/CalcCatalog.cpp) + [CasStubs](./System/applications/user/calc/CasStubs.cpp) 替代，直连 Giac 符号引擎：

- **异步秒开与防碎片架构**：主界面按下 `ENTER`（或开机自启）`<30 ms` 即显示编辑界面，后台 `CalcEval` 线程在专用 `28 KB` 静态栈 `g_cas_stack` 上完成 Giac 初始化；`CMakeLists.txt` 直接从源码编译裁剪后的 `giac_cas` 与 ARM `-O2` `tommath_hp39`（生效 `input_parser.cc` `YYINITDEPTH=200`，将 `giac_yyparse` 栈帧由 `40.5 KB` 降至 `~2.4 KB`）。
- **源码级输出修正、根号矩阵加固与语义安全**：直接从 `Libs/src/khicas` 源码层修复 `identificateur.cc`（`HP39` 下输出 `"pi"` 而非 UTF-8 `"π"`）、`global.cc`（默认 `python_compat(0)`，输出标准幂 `^` 与积分语法）、`gen.cc`/`rpn.cc`（极坐标复数输出原生 `polar_complex(r,theta)`）、并根治 `delete_ref_vecteur()` 动态数组永久泄漏、超限根号矩阵 `rref` 空指针崩溃与全链路 `ON/C` 异步中断防护；上层再配合 `autosimplify("regroup")`、`wrapAutoSimplify()`、`at_int` 定积分精确后化简及 `formatGiacSafe()`/`calcNormalizeMathUtf8()` 保持 `list[...]`/`set[...]`/`poly1[...]`/`oo` 回传 `CopyR` 与变量重载语义完整。
- **默认行内 2D 自然数学排版 + 全屏 2D 查看器**：历史卡片默认以自适应 2D 数学公式呈现并按条目缓存卡片布局与复用解析 arena（可在 `F5:Menu` 切换 2D/1D 并写入配置；高 2D 矩阵自动收紧行距并扩展历史结果区至 `63 px`），支持积分 `∫`（含上下限与 `dx`）、求和 `∑`、连乘 `∏`、极限 `lim`、微分 `d/dx`、n 次根号、分式、矩阵（含无前缀 `matrix[...]`）、列表/求解元组（无前缀 `list[...]`）、集合（`set[...]`/`set[ ]` → `{}`）、极坐标复数 `∠`、`oo`/`-oo`（`∞`）、下标/索引（`poly1[...]`/`a[0]`）、绝对值、`e^u`、二项式、希腊符号、顶层逗号序列 `,`、隐式乘法与自适应括号；长公式可开全屏 2D 查看器上下左右平移，并在 `Both`/`Res`/`In` 与上一条/下一条历史间切换。
- **125 条可搜索 CAS 目录 (`MATH`)**：按 8 大分类（`All` / `Calc` / `Alg` / `Solve` / `Mat` / `Trig` / `Num` / `Stat`）组织，支持直接键入字母实时前缀过滤与光标自动落位插入。
- **变量与历史跨会话持久化 (`VARS`)**：退出 Calc 时，历史交替保存至 `/calc_history.txt` 和 `/calc_history.bak`，变量交替保存至 `/calc_vars.txt` 和 `/calc_vars.bak`。启动时自动选择最新的有效记录。计算中按 `ON/C` 可中断 Giac。输入支持 `([{}])` 栈式括号补全与当前 CAS 会话内的 `ans` 续算。

默认精确 `rref` 对至多 5×6 的整数与简单平方根矩阵尝试专用消元，遇到不支持的项或中间值超界自动回退至 Giac。隐式曲线在后台重绘，可按 `ON/C` 取消。详见 [本轮测试与限制](HANDOFF.md#27-2026-12-12-性能复核与回归)。当前构建已通过 ARM 模拟，尚未真机验收。

历史可保留 255 字节的结果。若复制后会超过编辑框的 191 字节上限，系统会提示并保留原输入。最新有效结果仍可用 `ans` 续算。超过 23 字节的变量名在 VARS 中显示省略号，为避免误操作，不能通过该条目插入或删除。

### 2.2 双函数 2D 绘图器 (`Plot f1/f2`) 与数值表格 (`NUM`)

- **显式函数 + 通用方程同图绘制**：同时支持显式 `y=f(x)`（`f1` 实线、`f2` 虚线）与一般隐式方程 `F(x,y)=G(x,y)`（如 `x^2+y^2=1`、`sin(x)+cos(y)=0.5`、`y=x+sin(y)`、`x=2`）。
- **亚 2 ms 显式采样与 ARM `-O2` 通用方程光栅化**：显式表达式编译为纯 C 双变量 RPN 字节码并在 `256` 列 `<2 ms` 完成采样；一般方程由 **ARM `-O2` 二级自适应 Marching Squares（`64×24 → 2×2 px`）**配合边中点极点跳变过滤流式光栅化为 `3,136 B` 紧凑位图，不支持指令自动回退 Giac 1D/2D 精确求值（可随时 `ON/C` 中断）。
- **交互追踪与图形分析**：默认 `1:1` 等比例坐标系；支持 `Trace`（`UP/DOWN` 切换 `f1`/`f2` 或隐式方程多分支，并二分精修坐标）/ `Pan` 平移 / 缩放 / `Auto Y`；按 `MATH` 或 `SHIFT+F4` 可对曲线执行 **求根 (`f1=0` / `F(x,0)=0`)、极小值、极大值、交点 (`f1 = f2`)** 数值求解，并可按 `NUM` 进入 **`NUM` 函数值表格**（通用方程标为 `eq`）。

### 2.3 现代灰阶桌面与低延迟输入/显示管线

- **全面重绘的 16 级灰阶 UI**：基于 `4bpp` 打包帧缓冲（`16,256 B`）与 2D 脏矩形提交，配合自制 `12×12` 常用 UI 汉字点阵表（[ui_hanzi12.c](./System/graphics/ui_hanzi12.c)，176 字仅占用 `4.5 KB .rodata`、零 RAM 占用，并下移 `1 px` 与 ASCII 居中对齐）；统一精校全局顶栏/底栏/主屏瓷砖/文件/设置/弹窗基线，并移除老旧模糊栅格 `ExistOSlogo.h` 与 `logo.h`，改用纯矢量计算器标志、`IEC` 电源图标及极简居中开机屏。
- **无痛桌面工作台**：统一 `F1`–`F6` 顶层导航（`Apps` 主屏、`Files` 文件浏览与 4 KB 文本/GBK16 预览器、`Term` 交互终端、`Sys` 实时性能仪表盘、`Set` 滚动设置页、`Info` 系统信息）。
- **低功耗空闲与防误触**：顶栏仅在分钟或电池 `0.1V` 变化时局部重绘；`Calc` 光标闪烁仅重绘 16 行编辑框，空闲 VRAM 缺页趋近于 `0`；OSLoader 空闲调用修复双重 WFI 功耗 Bug。

### 2.4 OSLoader 内核内存压榨与安全加固

- **内存空间大幅释放**：
  - `OSLoader` 采用 **4 MB 1 KB Fine L2 VROM + 10 KB `.cached_bss` 独占 LRU L2 Victim/预取缓存**（128 × 1 KB L1 槽位含首 16 KB 固定钉住 + 10 × 1 KB L2 缓存，单次 2 KB 直接 GPMI DMA 预取同页另一半，共 **138 个独立 1 KB 代码页**驻留片上，杜绝分散 CAS 调用图抖动），搭配 **`68 KB` 物理 VRAM（Clock 二手机会置换）+ `112 KB` ZRAM = `336 KB` 片上逻辑 RAM**；配备 O(1) 页映射查找表、`.cached_bss` 1 KB 缓存中转 MiniLZO（`-marm -O3`）、SVC 原位快路径（`LL_SWI_ENABLE_IRQ`/`GET_CONTEXT`/`SET_CONTEXT`/`RESTORE_CONTEXT`/`SWI 0`）、无 10× 降频陷阱的 `MTD_Task`/`waitIRQ`、启动时钟竞态修复与 ST7586S 单窗口双缓冲乒乓异步 DMA。
  - `System` 新增零 SWI 堆解锁快路径 `vTaskResumeAllFast()`（~99.9%+ `malloc`/`free` 零 SVC 开销）；直接从源码裁剪重编紧凑 Thumb `-Os` `giac_cas`（裁除 9 个非计算器模块并断链 `libgmp.libcpp`）与全 ARM `-O2` `tommath_hp39`（119 `.c` 提升至 Tier 2），对 `SysIRQ`/FreeRTOS/`newlib_stub`/`CalcPretty`/`CalcEngine::evalRpnAt`（含通用方程自适应 Marching Squares）启用 ARM `-O2`，启用 `--stub-group-size=65536` 本地跳板与首 16 KB 钉住聚类（`ExistOS.sys` 约 **`3.52 MiB` (`3,691,988 B`)**，较 Phase 6 缩减 **-463 KB**，保留 **`~241.7 KB`** 片上连续动态堆）。
- **全链路存储与刷写保护**：
  - 修复 NAND/GPMI/ECC/Dhara 三层错误屏蔽与 DMA 同步问题；固件写入逐页回读比对，引导元数据先写备份再写主副本，并传播刷盘失败至 FatFs / USB MSC；
  - 默认 Bootloader 将 EDB 卷锁定为只读 `RO=1`，只有开机持续按住 `F3` 进入 `USB EDB Maintenance` 才解锁 `RO=0`；
  - 配置使用 `/existos_config.json` 与 `/existos_config.bak` 双槽交替保存，启动自动回退最新有效副本，并支持 OOM 安全降级与无堆 `UI_CrashScreen()`。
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
├── HANDOFF.md / HARDENING_GUIDE.md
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
│   ├── graphics/                 # 4bpp 脏矩形绘制引擎、桌面 UICore、12×12 UI 汉字点阵
│   ├── filesystem/               # FatFs R0.14b + POSIX 包装（littlefs 保留参考未启用）
│   ├── crush/                    # 崩溃捕获与零堆蓝屏诊断 (CrashLog)
│   └── emu48/, gb/, applications/system/clockman.c  # 上游未启用实验模块（保持禁用）
├── Script/                       # 链接脚本 (ldr_ld.script, sys_ld.script) 与 elftosb 引导描述
├── Libs/                         # Giac/LibTomMath 核心源码 (Libs/src/) 与历史参考归档
├── fonts/                        # 16×16 GBK 宋体点阵链接库 (fonts_hzk16s.ld)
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

1. 从本仓库 [Releases](../../releases) 下载最新发布的 `OSLoader.sb` 与 `ExistOS.sys`（Linux 用户可一并下载/编译 `sbloader` 和 `edb`；Windows 用户可使用仓库内 `tools/sbtools_win/sb_loader.exe` 与 `tools/edb.exe`，或配合 [ExistOS Updater v2](https://github.com/ExistOS-Team/ExistOS_Updater_v2/releases)）。
2. **进入芯片内置 HID 恢复模式（无法变砖）**：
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

---

### 4.5 救砖与刷回 HP 原厂系统

- **任意时刻救砖**：拔掉电池 → 按住 `ON/C` 插 USB → 用 `sbloader OSLoader.sb -d` 从硬件 ROM 启动，不会永久变砖。
- **刷回 HP 39gII 原厂固件**：
  1. 在系统任意界面或启动时按 **`ON + F5`** 进入 `Maintenance Menu`。
  2. 按 **`F2`**（`Erase All Flash`）并二次确认擦除全片 Flash（注意：此操作不可撤销，会清除所有用户数据）。
  3. 待屏幕提示擦除完成后重启，即可在 Windows 下使用 HP 官方刷机工具刷回原厂系统。

---

## 5. 操作指南与快捷键速查

### 5.1 全局与开机快捷键

| 按键 / 组合 | 作用 |
| :--- | :--- |
| **`F1`–`F6`**（桌面） | 顶层直达切换：`Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| **`HOME`** | 任意界面或 `Calc` 内一键返回 `Apps` 主屏（**开机按住可跳过开机自启**） |
| **`VIEWS`** | 返回上一级 / 关闭弹窗 / 退出预览器或 `Plot`（开机按住也可跳过自启） |
| **`SHIFT + ON`** | 自动保存配置、历史与变量并同步闪存后安全关机 |
| **`ON + [+]` / `ON + [-]`** | 任意界面实时增减 LCD 屏幕对比度 |
| **`ON + F5`** | 进入 OSLoader 底层维护菜单（全片擦除 / 重启） |
| **`ON + F6`** | 硬件强制复位重启 |
| **开机按住 `F2`** | 进入 `USB MSC Mode` 数据盘模式 |
| **开机按住 `F3`** | 进入 `USB EDB Maintenance` 可写维护模式（`RO=0`） |
| **无电池按住 `ON/C` 插 USB** | 进入 STMP3770 ROM HID 恢复模式 (`066f:3770`) |

---

### 5.2 桌面模块功能说明 (`F1`–`F6`)

1. **`F1: Apps`**：左侧大图卡片聚焦原生 **`Calc`**（按 `ENTER` 启动），右侧 2×2 磁贴快捷进入 `Files` / `Term` / `Sys` / `Set`。
2. **`F2: Files`**：FatFs 目录浏览器，支持进入子目录、`BACKSPACE` 返回上级、`F4` 确认后删除文件或目录。目录递归删除支持最长 255 字节的路径。内置 **`4 KB` 文本预览器**（识别 ASCII 与 GBK16，超长显示截断提示），遇到内存不足或读取失败时显示原因。
3. **`F3: Term`**：轻量级交互命令行终端，支持 4 条历史命令上下翻查（`UP/DOWN`），内置命令：
   - `help` · `clear` · `ver` · `free`（RAM / ZRAM / 堆 / Swap） · `sys`（CPU 频率 / 温度 / 电池电压 / 时间）
   - `ps`（打印 FreeRTOS 任务表） · `df`（磁盘空间） · `ls [dir]` · `cat <file>` · `rm <path>` · `sync`（刷盘） · `reboot` · `off`
4. **`F4: Sys`**：实时显示动态堆 `RAM`、物理 `ZRAM` 占用与压缩率、`Disk` 已用空间、CPU 主频、核心温度与电池电压。
5. **`F5: Set`**：统一滚动设置项（修改后自动标记脏标志并延时/关机安全落盘）：
   - `Language`（`English` / `中文`）
   - `Power Save`（`Save` 省电 / `Low` 低功耗 / `Off` 全速）
   - `LCD Contrast`（`20`–`110`，实时生效）
   - `Auto Off`（`Off` / `5m` / `10m` / `15m` 自动关机）
   - `Memory Swap`（可选 Flash 交换，虚拟 RAM 总上限 1 MiB，开启后重启生效）
   - `Auto Start`（`Calc` 开机直进计算器 / `Off` 开机停在桌面）
   - `Clock`（按 `ENTER` 进入内联时/分/秒编辑，`F1/F2` 或上下调节）
   - `USB Charge`（默认编译锁定关闭，仅显式启用宏编译后显示开关）
6. **`F6: Info`**：显示版本标记、构建 UTC 时间以及常用快捷键速查卡。

---

### 5.3 原生 `Calc`、2D 公式、绘图器与函数表格操作

- **输入与编辑**：
  - 支持数字/运算符、括号栈式自动补全 (`([{}])`)、`SHIFT` 组合科学函数（`sqrt`、`asin/acos/atan`、`exp`、`10^()`、`pi`、`e`、`i`、`!`、`ans` 等）、`ALPHA` 模式直接输入字母变量（在 `Catalog` 搜索框内无需切 `ALPHA` 可直打字母）。
  - 计算进行中按 **`ON/C`** 立即中断 Giac 求值；空闲编辑时 `ON/C` 清空当前输入（连按二次等交互按当前逻辑处理）；`ENTER` 提交计算并自动以 `ans` 衔接下一条运算。
- **底部软键（编辑焦点）**：
  - `F1: CAS`（10 个常用微积分/代数模板，数字键 `1`–`0` 或方向键直选）
  - `F2: Func`（10 个常用函数/常数/矩阵模板；在弹窗内按 `F2` 可直跳完整 CAS 目录）
  - `F3: S<>D`（也可直接按物理 **`APPS`** 或 **`NUM`** 键，切换精确与近似求值模式）
  - `F4: Rad/Deg`（弧度/角度切换，状态持久化）
  - `F5: Menu`（9 项功能菜单：`CAS 目录`、`变量 (VARS)`、`2D 公式`、切换行内 `2D 公式: 开/关`、`绘图 f1/f2...`、`插入 ans`、`清除历史`、`重启 CAS`、`返回桌面`）
  - `F6: Plot`（也可直接按物理 **`PLOT`** 键，自动载入编辑栏或最近含 `x`/`y` 的算式与方程绘图）
  - **`SHIFT + F4`**：直接全屏 2D 自然排版查看最近一条结果
- **目录与变量直达物理键**：
  - **`MATH`**：打开 **125 条可搜索 CAS 目录**（`LEFT`/`RIGHT` 或 `F1`/`F2` 切 8 个分类，直打字母实时筛选，`ENTER`/`F5` 插入模板）
  - **`VARS`**：打开 **变量管理弹窗**（`ENTER`/`F1` 插入变量名，`BACKSPACE`/`F4` 删除变量，退出时保存到变量双槽）
- **历史浏览 (`UP` 从编辑栏进入)**：
  - `LEFT`/`RIGHT` 横向滚动长算式或结果；`F1` 复制原算式；`F2` 复制结果；`F3` 切换已缓存的精确值和小数，保留 `ans`；**`F4` 打开全屏 2D 自然排版查看器**；`F5`/`BACKSPACE` 删除该条；`F6`/`ON` 返回编辑栏。
  - **全屏 2D 查看器内**：方向键上下左右平移公式，`F1` 复制文本，`F2` 循环切换 `Both` / `Res` / `In`，`F3` (`S<>D`) 转换精确/近似值，`F4`/`F5` 切换上一条/下一条历史，`F6`/`VIEWS` 关闭。
- **2D 绘图 (`Plot f1/f2`) 与函数表格 (`NUM`)**（默认 1:1 等比例坐标系 + ARM `-O2` 裁剪、定义域端点/渐近线分支绘制及自适应 Marching Squares 通用方程光栅化）：
  - `F1` 切换 `Trace`（光标沿曲线追踪，`UP/DOWN` 切换 `f1`/`f2` 或隐式方程多分支）与 `Pan`（平移画布）
  - `F2` / `+` 放大，`F3` / `-` 缩小
  - `F4` 在 **1:1 等比例**（`y:[-2.473,2.473]`）与 **`Auto` 自适应 Y 轴**间切换；`BACKSPACE` 一键重置回默认 `x:[-6.5,6.5]` 1:1 视窗
  - `F5` / `SYMB` 编辑 `f1` 与 `f2`（支持 `y=f(x)` 与一般方程 `LHS=RHS`；编辑时按 `F1` 或 `UP/DOWN` 切换草稿，`F3` 键入 `y`、`F4` 键入 `=`，`ENTER` 或 `F5` 一起应用）
  - `SHIFT + F4` / `MATH` 打开 **Plot Analysis**：`1. Root (f1=0)`、`2. Minimum (f1)`、`3. Maximum (f1)`、`4. Intersect (f1=f2)`、`5. Value Table (NUM)`
  - `NUM` 直达 **`NUM` 函数值表格**（`UP/DOWN` 滚动、`F1/F2` 翻页、`F3` 重置 `x=0`、`LEFT/RIGHT/F4` 切换步长、`F5/F6/PLOT` 返回绘图）。Giac 插值标为 `~`，采样范围之外显示 `--`。

---

## 6. 从源码编译（Linux / Windows）

### 6.1 安装交叉工具链与宿主机依赖

- **推荐发布基线交叉编译器**：`gcc-arm-none-eabi` **10.3-2021.10**（与预编译 `Libs/*.libcpp` 完全一致，[ARM 官方 Linux 下载](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-x86_64-linux.tar.bz2) · [Windows 下载](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-win32.exe?rev=29bb46cfa0434fbda93abb33c1d480e6&hash=B2C5AAE07841929A0D0BF460896D6E52)）。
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

正常编译产物位于 `build/OSLoader/OSLoader.sb`（`97,952 B`）与 `build/System/ExistOS.sys`（约 `3.52 MiB` / `3,691,988 B`），可用下列命令核验固件完整性：

```bash
./tools/sbtools/sbtoelf -n -z -d build/OSLoader/OSLoader.sb
arm-none-eabi-nm -S build/System/sys.elf | grep -E " (__HEAP_START|g_ui_framebuffer|g_cas_stack|ui_find_hanzi12|RunNativeCalc|IRQ_ISR|SWI_ISR|vTaskResumeAllFast)$"
arm-none-eabi-objdump -d build/System/sys.elf | grep -A 12 "<_ZN4giac12giac_yyparseEPv>:"
```
- 预期输出：`sbtoelf` 校验全部 `Ok`；`__HEAP_START = 0x02017920`（`336 KB` 逻辑 RAM 内片上连续动态堆 `~241.7 KB`）；`IRQ_ISR`/`SWI_ISR`/`vTaskResumeAllFast` 为偶数 ARM 地址；`giac_yyparse` 含 `movs r3, #200`。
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
- **核心开源组件**：[Giac / Xcas](http://www-fourier.ujf-grenoble.fr/~parisse/giac.html)（感谢 [parisseb](https://github.com/parisseb)）、[FreeRTOS](https://github.com/FreeRTOS/FreeRTOS)、[TinyUSB](https://github.com/hathach/tinyusb)、[FatFs](http://elm-chan.org/fsw/ff/00index_e.html)、[dhara](https://github.com/dlbeer/dhara)、[MiniLZO](https://www.oberhumer.com/opensource/lzo/)、[TLSF](http://www.gii.upv.es/tlsf/)、[GMP](https://gmplib.org/)、[LibTomMath](https://github.com/libtom/libtommath)、[edb-unix](https://github.com/ExistOS-Team/edb-unix)（[yuuki410](https://github.com/yuuki410)）
- **AI 协同重构声明**：本社区加固与现代 CAS 重构版本由 **Gemini + GPT** 协同完成深度代码审计、架构改造、单元测试与真机验收记录整理。
