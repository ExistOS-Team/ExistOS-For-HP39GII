# ExistOS for HP 39gII `v3.7`（Gemini + GPT 重构版）更新与操作说明

> **版本状态**：`v3.7 EN Datum`（2026-12-18）· 精简英文界面 · **USB 充电默认关闭（防误充碱性电池）** · 基于已通过 HP 39gII 真机核验的 `rtc-field-11/followup-gcc10` 交付包合并主线，统一提供 **System 时钟显示 / `F5 Clock` 同样本防撕裂修复**、`v3.6.1` **全系统性能优化**、**OSLoader 无复位 `LATE_COPY` RTC 恢复** 与 **`pager-next` 内存/读页加速**。双工具链（GCC 10.3.1 / 14.2.1）洁净构建、全量宿主机 ASan/UBSan 回归及 ARM926 离线回归均已通过。
>
> 📎 本次 Release 附件已随固件附带中/英文完整操作手册：**`USER_GUIDE.md`**（简体中文）与 **`USER_GUIDE_en.md`**（English）。
>
> ℹ️ **关于官方仓库对照与 `v3.5` / `v3.6` / `v3.6.1` 可见性说明**：上游官方仓库 [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) 当前公开发布（GitHub Releases）停留在 `v3.0-build.141`，未包含后续个人仓库发布的 `v3.5`、`v3.6` 与 `v3.6.1` 独立 Release 记录。因此**本文档第二节完整汇总结算自 `v3.0` → `v3.5` → `v3.6` → `v3.6.1` → `v3.7` 的全部累计更新**，确保无论从哪一版本迁移都可一目了然。

---

## 一、`v3.7` 核心更新（相对 `v3.6` / `v3.6.1`）

### 1. `System`：RTC 无效时间全界面 `--:--` 统一与 `F5 Clock` 防撕裂修复
- **消除失效时间误显示 `06:28`**：此前当 `ll_rtc_get_sec()` 因硬件 `BUSY` 返回 `UINT32_MAX`（`0xFFFFFFFF`）时，`Calc` 顶栏与 `Study Lab` 工作台（`DeskPaint.h`）直接对其进行 `3600`/`60` 取模而误显示为 `06:28`，让人误以为时钟已恢复；`v3.7` 在桌面、`Calc`（含 `Guide`/`Desk`/`Paths` 弹窗刷新同步）与 `Study Lab` 统一将 `UINT32_MAX` 渲染为 **`--:--`**，仅在有效读秒时显示时间。
- **`F5 Set → Clock` 同样本刷新**：`drawSetClock()` 改为直接复用外层秒轮询取得的同一个 `cur_sec` 样本来判定局部刷新掩码（秒位或整行）及绘制 `HH:MM:SS` / `--:--:--`，彻底消除轮询读秒正常而绘制重采遇瞬态忙读导致的仅秒位变 `--` 撕裂问题；无效秒数下禁止误提交设置写入。

### 2. `OSLoader.sb`：无复位 `LATE_COPY` RTC 恢复与 `pager-next` 加速管线（[技术详单](docs/RTC_RECOVERY.md)）
- **无复位 `LATE_COPY` 恢复（取代启动期 `SFTRST` 复位）**：启动回读若未能在 10 ms 内就绪，不再触发会清零硬件 `MILLISECONDS` 计数器的 `BM_RTC_CTRL_SFTRST` 数字侧复位，改为进入只读 `LATE_COPY` 状态，在 `rtc_after_panel()` 与周期 `rtc_check_seconds()` 中自然衔接慢速主/影传输并校验保留低功耗时钟源（`SRC | X32`）与秒数递进，不写入任何推算时间。
- **按寄存器 `SECONDS` 可用性与诊断一致性**：
  - 新增 `rtc_seconds_available()` 检查 `HW_RTC_STAT` 中 `SECONDS` 对应的 bit 7（`NEW`/`STALE`）与 `OFF | SUPPRESS_COPY2ANALOG`，使无关 `PERSISTENT0..5` 写等待不阻塞只读快 SWI `0xef2e` 与界面每秒读秒；**写秒数及手动关机/重启屏障仍坚持全寄存器空闲验证**。
  - 当检测到 `BM_RTC_CTRL_SUPPRESS_COPY2ANALOG` 时，`F6 Info`（`LL_RTC_DIAG`）与秒读、关机屏障一致报告 **`RTC:BUSY`**。
  - 手动 `SHIFT + ON` / `ON + F6` 关机同步预算延展至 `RTC_WRITE_US`（300 ms）以容忍慢速回读，紧急低电路径维持短超时 `RTC_COPY_US`。
- **`pager-next` 内存与读页优化**（已合入默认 Release 构建，PIX 时钟保持原值）：
  - **`HP39_IDLE_PTE_KIB=32`**：复用最多 32 个空闲物理 VRAM 帧作为零拷贝只读 VROM L2 页表影子槽，按需动态归还（`vrom_shrink()`）；
  - **`HP39_ABT_SOFT=ON`**：来自正常 System 用户态指令的 L2 常驻页缺页在 ABT 异常模式内有界直接重映射命中，减少往返调度任务上下文切换开销；
  - **`HP39_MTD_READCOPY132=ON`**：对非重叠、字对齐的 132 字节 FTL 元数据读取路径采用紧致字拷贝；
  - `start.c` 命令行十进制解析辅助函数采用 Thumb 编译，严格守住 `OSLoader` `0x76000` 堆边界。

---

## 二、自 `v3.0-build.141`（上游最新节点）以来的累计里程碑

> 无论你正从官方 `v3.0` 直接升级，还是从 `v3.5` / `v3.6` 迁移，`v3.7` 已完整包含以下全部阶段成果：

- **`v3.6.1` 全系统性能优化（零静态数据区膨胀）**：
  - **CAS 精确算术与行列式加速**：整数 ± 最简分数快速路径；2–4 阶整数 / 分数 / 混合矩阵行列式快路（`−12.85%` / `−24.83%` / `−28.90%` ARM 指令）；`bn_mp_toradix` 大整数十进制格式化提速（30 组作业 `−11.39%`）；
  - **2D / 3D 与 Files 加速**：四曲线 2D Auto-Y 排序键复用（完整操作流指令 `−6.66%`）；3D 曲面旋转快路（GCC10 `−4.25%`，GCC14 `−8.29%`）；`Files` 近有序目录排序快路；重训 `tail` VROM 布局与 `-z noexecstack` 段保护。
- **`v3.6`（`Datum` 16 级灰阶设计 · R1–R8）**：
  - **`Datum` 现代灰阶视觉体系**：浅色无框顶栏、右侧短线焦点条、纯灰底 `Wrap` 选区；`Apps` 桌面新增 **`SHIFT + 7 / 4 / 1 / 0`** 直达 List / Matrix / Python / Files；
  - **全系统键帽复制粘贴 (`SHIFT + (` / `SHIFT + )`)**：打通 Calc 草稿/选区/历史结果、Study Lab、NUM 数表、List 统计与 `Files` 路径剪贴板；
  - **64 条扩容历史与双槽配置容错**：8,960 B 紧凑历史环（超 20 条自动双代 CRC 写入 `/history5.txt/.bak`）；双槽配置（`/existos_config.json/.bak`）单槽暂读错保护与合并恢复；
  - **`Files` 内置文件管理 (`VARS → 1–6`) 与 312 项 `MATH` + 91 原生单位**：支持改名/复制/剪切/粘贴/新建目录/新建文件与 128 B 书签阅读器；扩展 `MATH` 目录与 Study Lab 9 项学习工具，修复均匀/指数/负二项/Weibull 概率分布边界与高偏移线性拟合截距。
- **`v3.5`（原生 Calc 2D CAS + MicroPython 1.28 + 3D + `d-wide-1a`）**：
  - 彻底移除 Legacy KhiCAS 移植层，推出异步秒开原生 `Calc`（2D 自然数学排版 + 全屏 2D 查看器、`F3 F<>D` 实时分数/小数切换、矩阵/列表目录与单样本 t 检验 / 残差图）；
  - 4 条纯实线 16 级灰阶 2D 绘图器（`Func ↔ Param ↔ Polar` 三态切换、通用隐式方程、`PLOT 7` 框选放大、`PLOT 8` 阴影夹域、`PLOT 9` 有符号积分、`5` 实时斜率与 9 项 Plot Analysis）；
  - 独立 `3D Plot`（`13×13` 长按 `Orbit` 预览 + `X-Z`/`Y-Z` 截面）；
  - 嵌入式 **MicroPython 1.28.0 (MIT)**（1,024 B 内存草稿 + Code Lens 括号跳转 + `show_data()` 绘图 + 8 KiB `.py` 运行）；
  - `OSLoader` 全套可靠性加固与 **`d-wide-1a`**（64 KiB 可回收 VROM 借页、zero-copy PTE、`WIDE` 双条带 LCD DMA、`MMU_LINES`、`FTL_META`），开机按住 **`F3`** 才解锁可读写的 `RO=0` EDB 保护，**`USB` 充电默认编译关闭**。

---

## 三、安装与升级指引

> **刷写前必读**：
> 1. **先备份用户数据**：已有 ExistOS 用户请先开机按住 **`F2`** 进入 `USB MSC Mode`，备份 `/calc_vars.txt`、`/calc_history.txt`、`/history5.txt`（及 `.bak`）与 `/existos_config.json` / `.bak`，在电脑安全弹出后再按 `VIEWS` 退出。
> 2. **默认只读保护**：正常开机 EDB 维护卷为只读（`RO=1`），必须开机持续按住 **`F3`** 直至屏幕出现 **`USB EDB Maintenance`**（`RO=0`）才允许写 Flash。
> 3. **成对刷写（推荐）**：本 Release 由 **GCC 10.3.1** 构建，为同时获得 `OSLoader` 无复位 `LATE_COPY` RTC 恢复 / `pager-next` 与 `System` `v3.7` 全部特性，请**先刷 `OSLoader.sb`，再刷 `ExistOS.sys`**。

### 快速刷机步骤（Linux 示例；Windows 可用仓库内 `tools/sbtools_win/sb_loader.exe` 与 `tools/edb.exe`）
1. **首次从原厂系统安装**：拔电池 → 按住 `ON/C` 插 USB 进入 `066f:3770` 恢复模式 → **按住 `F3`** 运行 `./sbloader OSLoader.sb -d` 直至出现 `USB EDB Maintenance`。
2. **已有 ExistOS 升级**：按住 **`F3`** 同时按 **`ON + F6`** 重启，保持按住 `F3` 直至出现 `USB EDB Maintenance`（`RO=0`）。（切勿在临界低电下写 Flash。）
3. **第一步刷入 `OSLoader.sb`**（保持按住 `F3`，重启后再次出现 `USB EDB Maintenance` 再松开）：
   ```bash
   ./edb -r -s -f OSLoader.sb 1408 b
   ```
4. **第二步刷入 `ExistOS.sys`**（逐页回读校验完成后自动重启进入新系统）：
   ```bash
   ./edb -r -s -f ExistOS.sys 1984
   ```

---

## 四、常用按键速查（完整说明见附件 `USER_GUIDE.md`）

| 场景 / 组合键 | 功能 |
| :--- | :--- |
| **`HOME`** / **`APPS`** | 回 `Datum` 桌面 / 直达 `Calc`（桌面 `1–9` 进各应用，`0` 看快捷键总览） |
| **`SHIFT + 7 / 4 / 1 / 0`（桌面）** | 快捷直达 **List / Matrix / Python / Files** |
| **`F1`–`F6`（桌面）** | 顶层切换 `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| **`Files` 内 `VARS → 1–6`** | 改名 / 复制 / 剪切 / 粘贴 / 新建文件夹 / 新建文件（`SHIFT + (` / `SHIFT + )` 复制/粘贴路径） |
| **`SHIFT + (` / `SHIFT + )`** | 全局键帽复制 / 粘贴（覆盖 Calc 草稿/选区/历史、Study Lab、NUM 数表、List 统计与 Files） |
| **`F3` (`F<>D`)** / **`SHIFT + F2`** | 临时切换最新结果分数/小数（含矩阵与列表，不改 `ans`）/ 括号配对跳转 |
| **`SHIFT + F1`** / **`SHIFT + F6`** | 选区模式（可自由复制任意子串或包裹函数）/ 上下文命令向导 `Guide` |
| **`MATH`** / **`SHIFT + VARS`** | 312 条可搜索 CAS 目录 / 双页快捷网格（`F1 Sym` 符号 + `F2 Unit` 91 单位与 `mksa`/`convert`） |
| **`SYMB`** / **`PLOT`** / **`NUM`** | 2D 绘图三位一体（再按 `SYMB`/`PLOT` 轮换 `Func ↔ Param ↔ Polar`；`PLOT` 内 `0`/`6` 定点、`5` 斜率、`7` 框选、`8` 阴影、`9` 定积分） |
| **`SHIFT + ON`** / **`ON + [+]/[-]`** | 保存配置/历史/变量并安全关机（含 `300 ms` RTC 同步等待）/ 实时调节 LCD 对比度 |
| **开机按住 `F2` / `F3`** | `USB MSC` 数据盘（拷 `.py` 与备份）/ `USB EDB` 可写刷机模式（`RO=0`） |
| **`ON + F6`** / **`ON + F5`** | 硬重启 / 维护菜单（清数据或擦除全片 Flash 以刷回原厂系统） |

---

# English Release Notes (`v3.7 EN Datum` — Clock UI, Non-Resetting RTC Recovery & Pager-Next)

> **Release Status**: `v3.7 EN Datum` (2026-12-18) · English-only lean UI · **USB charging OFF by default** · Integrates the hardware-verified `rtc-field-11/followup-gcc10` delivery onto mainline: **`System` invalid-RTC `--:--` rendering & `F5 Clock` same-sample redraw**, **`OSLoader` non-resetting `LATE_COPY` RTC recovery**, **`pager-next` VRAM/ABT/MTD acceleration**, and the complete `v3.6.1` CAS/2D/3D/Files/VROM performance suite. Passes clean dual-GCC (10.3.1 & 14.2.1) builds, full host ASan/UBSan tests, and ARM926 offline regressions.
>
> 📎 Complete manuals are attached directly to this Release: **`USER_GUIDE_en.md`** (English) and **`USER_GUIDE.md`** (简体中文).
>
> ℹ️ **Note for Upstream (`ExistOS-Team`) Readers**: Official releases on `ExistOS-Team/ExistOS-For-HP39GII` stop at `v3.0-build.141` and do not include intermediate `v3.5`, `v3.6`, or `v3.6.1` releases published on the personal fork. Section II below therefore summarizes all cumulative improvements from `v3.0` through `v3.7`.

### I. What's New in `v3.7` (since `v3.6` / `v3.6.1`)
- **`System`: Consistent `--:--` Invalid Clock & Torn-Free `F5 Clock`**:
  - Fixes `UINT32_MAX` (`0xFFFFFFFF`) clock formatting across `Calc` (`CalcApp.cpp`, incl. Guide/Desk/Paths popup invalidation) and `Study Lab` (`DeskPaint.h`) alongside `Apps` (`UICore.cpp`), displaying **`--:--`** cleanly instead of bogus `06:28` whenever RTC seconds are temporarily unavailable.
  - Fixes `F5 Set → Clock` (`drawSetClock()`) by reusing the exact outer sampled `cur_sec` for both dirty-field mask selection and rendering, preventing split-read tearing where seconds briefly turn into `--` while minutes stay stale; blocks accidental `SECONDS` writes while RTC is invalid.
- **`OSLoader.sb`: Non-Resetting `LATE_COPY` RTC Recovery & `pager-next` Acceleration** ([details](docs/RTC_RECOVERY.md)):
  - Replaces boot-time `SFTRST` digital RTC reset with non-resetting **`LATE_COPY`** recovery so ongoing slow master→shadow transfers complete across panel/post-boot checks while preserving hardware `MILLISECONDS` and analog-domain seconds without writing guessed timestamps.
  - Adds bit-7 per-register **`rtc_seconds_available()`** checking (`0x80 << BP_RTC_STAT_NEW/STALE`), keeping fast SWI `0xef2e` and `rtc_get_seconds()` lock-free when unrelated `P0..P5` writes settle while keeping full-group barriers on writes and shutdown/reset.
  - Reports `BM_RTC_CTRL_SUPPRESS_COPY2ANALOG` consistently as **`RTC:BUSY`** (`LL_RTC_BUSY`) in `F6 Info`, and widens manual shutdown sync (`SHIFT + ON` / `ON + F6`) to `300 ms` (`RTC_WRITE_US`) while keeping emergency brownout short.
  - Enables **`pager-next`** (`HP39_IDLE_PTE_KIB=32` zero-copy L2 VROM shadows in idle VRAM with dynamic `vrom_shrink()`, `HP39_ABT_SOFT=ON` bounded user-mode L2 ABT hit, `HP39_MTD_READCOPY132=ON` word-aligned 132 B MTD metadata/page copies; PIX clock unchanged).

### II. Cumulative Highlights Since Upstream `v3.0-build.141` (`d5ba5f4`)
- **`v3.6.1` Performance Suite (Zero Static Footprint Creep)**: Integer±fraction fast path, 2×2–4×4 integer/rational/mixed determinants (**−12.85% / −24.83% / −28.90%**), faster `bn_mp_toradix` decimal formatting (**−11.39%** across 30 jobs), Auto-Y sort-key reuse in 2D Plotter, faster 3D surface rotation & near-sorted `Files` listing, retrained VROM layouts, and explicit `-z noexecstack`.
- **`v3.6` (`Datum` 16-Grayscale Redesign, R1–R8)**: Crisp `Datum` paper/light UI + `Apps` `SHIFT + 7/4/1/0` shortcuts; universal keycap **`SHIFT + (` / `SHIFT + )`** Copy/Paste across Calc/Lab/NUM/List/Files; **64-entry CRC `/history5.txt/.bak`** history; **in-app `Files` manager (`VARS → 1–6`)** & 128 B bookmark reader; **dual-slot fault-tolerant JSON config**; **312-entry `MATH` catalog + 91 native Giac units**; Study Lab (9 tools) + uniform/exponential/negbinomial/Weibull boundary fixes.
- **`v3.5` (Native 2D Calc, MicroPython 1.28, 3D Plotter & `OSLoader` `d-wide-1a`)**: Async instant-on native 2D CAS `Calc` replacing legacy KhiCAS (inline/full-screen 2D math, live `F3 F<>D`, Matrix/List catalogs, regression, residuals & one-sample t-test); 4-curve solid grayscale 2D Plotter (`Func ↔ Param ↔ Polar`, implicit equations, `PLOT 7/8/9`, live slope `5`, 9-action Plot Analysis, `NUM`); standalone `3D Plot` (hold-to-orbit & X-Z/Y-Z slices); **MicroPython 1.28.0 (MIT)** + Code Lens + `show_data()`; hardened `OSLoader` with `64 KiB` revocable VROM borrow, zero-copy PTE shadow, `WIDE` batched LCD DMA, `F3` `RO=0` EDB guard, and `USB charging OFF` by default.

### III. Installing / Upgrading to `v3.7`
1. Back up `/calc_vars.txt`, `/calc_history.txt`, `/history5.txt` (and `.bak` copies), and `/existos_config.json`/`.bak` via USB MSC (hold **`F2`** at boot).
2. Hold **`F3`** at boot until **`USB EDB Maintenance`** (`RO=0`) appears → flash **`OSLoader.sb` first** (`./edb -r -s -f OSLoader.sb 1408 b`) while keeping `F3` held through reboot → then flash **`ExistOS.sys`** (`./edb -r -s -f ExistOS.sys 1984`).
3. See the attached **`USER_GUIDE_en.md`** for the 5-minute quick start, complete keybindings, examples, and limits.
