# ExistOS for HP 39gII `v3.6`（Gemini + GPT 重构版）更新与操作说明

> **版本状态**：`v3.6 EN Datum`（2026-12-17）· 精简英文界面 · **USB 充电默认关闭（防误充碱性电池）** · **`hw-test-v36-r8/system-gcc10`**（`3,783,172 B`，SHA-256 `9713e30999240c9a0faa253d98ce6a3fed264e7d89975f9cc6d2a38070d3a79c`）已通过 HP 39gII 真机实测验证，并完成 GCC 10.3.1 / 14.2.1 双工具链零警告编译、全量宿主机 ASan/UBSan 回归及 ARM926 366/366 离线回归。
>
> 📎 本次 Release 附件已随固件直接附带中/英文完整操作手册：**`USER_GUIDE.md`**（简体中文）与 **`USER_GUIDE_en.md`**（English）。

---

## 一、`v3.6` 重大新功能与改进（相对 `v3.5`）

### 1. 全新 `Datum` 16 级灰阶界面与桌面直达快捷键
- **清晰纸感视觉**：主要顶栏改为浅色无框高对比显示，持续模式以短下划线标识；列表以浅灰底 + 左侧短线标出焦点行，网格与时钟编辑仅框选当前格/当前两位数；`Calc` 与 `SYMB` 的 `Wrap` 选区与括号配对加深两级灰阶并去除四角多余短横线，观感更利落。
- **Apps 桌面 4 组 `SHIFT` 键帽直达**：在 `Apps` 桌面保留 `1–9` 与 `0 Keys` 的同时，新增 **`SHIFT + 7`（List）**、**`SHIFT + 4`（Matrix）**、**`SHIFT + 1`（Python）** 与 **`SHIFT + 0`（Files）**，并保持桌面 `SHIFT` 单发防误关机。

### 2. 全系统 `SHIFT + (` / `SHIFT + )` 键帽复制粘贴与 `Files` 文件管理器
- **Files 内置文件管理 (`VARS → 1–6`)**：在 `Files` 按 **`VARS`** 可执行 `1 Rename`、`2 Copy`、`3 Cut`、`4 Paste here`、`5 New folder`、`6 New file`，也可用 **`SHIFT + (`** / **`SHIFT + )`** 直接复制与粘贴文件路径（与 Calc 文本剪贴板相互独立，退出 Files 自动清空）。
  - 同名或大小写同名文件绝不覆盖；剪切仅在粘贴成功后移走源文件；新复制/剪切动作（即使目标被拒绝）都会先清旧剪贴板，杜绝误移动旧文件。
  - 从 Files 子目录打开 `.py` 脚本后按 `F2` 可原路返回并定位原文件；目录近有序排序与 128 B 书签索引文本预览显著降低 4 KiB 笔记的内存占用与打开开销，阅读器支持 `→` 向后翻页。
- **全系统键帽复制粘贴互通**：在 Calc 编辑栏、`Wrap` 选区、**Calc 历史选中结果**、Study Lab（Units / Constants / Solver / Probability / Algebra）、`NUM` 数表（复制当前 `[x,y]`）及 List 统计/单元格中均支持 `SHIFT + (` 复制与 `SHIFT + )` 粘贴（出错卡与只读报告不会破坏剪贴板）。

### 3. `Calc` 历史扩容（20 → 最多 64 条）与双槽配置容错恢复
- **紧凑字符环 64 条历史**：Calc 历史改为 8,960 B 紧凑字符环，日常短记录容量由 20 条扩充至**最多 64 条**（全部满长时仍保底 20 条）。超过 20 条时自动启用双代 CRC 保护的 `/history5.txt` / `.bak`，不覆盖旧版 `/calc_history.txt`（升级或备份时建议两组文件一并保存）。
- **双槽配置容错合并**：`/existos_config.json` 与 `.bak` 开机时若任一槽暂时读取失败，固件禁止盲目覆写有效较新配置；故障恢复后自动按代号定位最新档，仅合并本次实际修改的字段写入另一槽。

### 4. `MATH` 312 条实测 CAS 目录、原生 Giac 单位与数学精度修复
- **`MATH` 目录扩充至 312 项**：首页精选 `fsolve`、`linsolve`、`inv`、`gcd`、`mean`（`←/→` 切分类，直打字母前缀优先实时检索，`F4`/`SHIFT + F4` 翻 5 项），新增多项式、子矩阵、`map`、回归、负二项与 Weibull 分布模板；`taylor(exp(x),x=0,5)` 明确指定展开中心。
- **Giac 原生单位深度集成**：`Study Lab → Units` 与 `SHIFT + VARS → F2 Unit` 集成 91 个经 `mksa()` 实测的 Giac 单位标签（支持 `SHIFT + F1 Tag` 插入单位、`SHIFT + F2 Val+U` 带值插入，以及 `F3 SI` `mksa()` / `F4 Conv` `convert(,)`）；修正短吨 `_ton`（2,000 lb）与英长吨 `_tonUK`（2,240 lb）及英制磅力换算。
- **数学与统计精度修复**：
  - 修正均匀/指数累积分布（`uniform_cdf` / `exponential_cdf`）支持域与极宽/极窄区间数值稳定性；
  - 修正负二项分布精确分位数与 PMF/CDF 边界，补齐 Weibull 右极限；
  - 修正高偏移大坐标下列表线性拟合截距精度，加速单样本 t 检验 95% 区间计算与 3D 建网；
  - 优化 Python 源码预览（保留 CR/LF/CRLF 换行、24 脚本提示准确）与 EOF/尾行报错时的 `F1 Locate` 行首定位。

### 5. 完整继承 `v3.5` 核心平台能力
- **Study Lab (`HOME → 4`–`9` / Calc `SHIFT + F5`)**：单位与 CODATA 2022 常数、Base-N 进制位运算、多项式/线性/数值方程求解器、概率分布与 16 级灰度阴影图、复数工具，以及列表单样本 t 检验与残差图。
- **2D 绘图三态环 (`Func ↔ Param ↔ Polar`)**：显式/隐式四曲线、参数方程 `X(t),Y(t)` 与极坐标 `R(t)` 无缝轮换，内置 `7` 框选放大、`8` 阴影/夹域、`9` 有符号定积分、`5` 实时斜率与切线复制、`MATH` 9 项图形分析。
- **3D 曲面绘图 (`HOME → 3`) 与 MicroPython 1.28.0 (`HOME → 2`, MIT)**：3D 支持长按 `13×13` 实时旋转预览与 `X-Z`/`Y-Z` 二维截面；Python 内置 1,024 B 内存草稿、`NUM` 行号、`PLOT` Code Lens、`input()` 与 `show_data()` 可视化。
- **OSLoader 加速管线与低电保护**：保留零静态 RAM 增长的 VROM 热布局、64 KiB 可回收借页 + 宽条带批量 LCD DMA、三档电池电压自适应 DVFS、欠压中断降频与 RTC 保护。

---

## 二、安装与升级指引

> **刷写前必读**：
> 1. **先备份用户数据**：已有 ExistOS 用户请先开机按住 **`F2`** 进入 `USB MSC Mode`，备份 `/calc_vars.txt`、`/calc_history.txt`、`/history5.txt`（及各自 `.bak`）与 `/existos_config.json` / `.bak`，并在电脑安全弹出后再按 `VIEWS` 退出。
> 2. **默认只读保护**：正常开机时 EDB 维护卷为只读（`RO=1`），必须开机持续按住 **`F3`** 直至屏幕出现 **`USB EDB Maintenance`**（`RO=0`）才允许写 Flash。
> 3. **禁止跨工具链混搭**：本 Release 由 **GCC 10.3.1** 构建，若机内 Loader 为同工具链 `v3.5`/`v3.6` 可仅刷 `ExistOS.sys`；**不确定机内 Loader 版本或从原厂/旧版升级时，请务必先刷本版 `OSLoader.sb`，再刷 `ExistOS.sys`**。

### 方式 A：首次安装或完整成对升级（推荐，适用原厂系统与不确定 Loader 版本的设备）
1. **首次从原厂安装**：拔电池 → 按住 `ON/C` 插 USB 进入 `066f:3770` 恢复模式 → **按住 `F3`** 运行 `./sbloader OSLoader.sb -d` 直至显示 `USB EDB Maintenance`（Windows 用 `sb_loader.exe -f OSLoader.sb`）。
2. **已有 ExistOS 升级**：按住 **`F3`** 同时按 **`ON + F6`** 重启，保持按住 `F3` 直至出现 `USB EDB Maintenance`（`RO=0`）。
3. **第一步刷入 `OSLoader.sb`**（保持按住 `F3`，重启后再次出现 `USB EDB Maintenance` 再松开）：
   ```bash
   ./edb -r -s -f OSLoader.sb 1408 b
   ```
4. **第二步刷入 `ExistOS.sys`**（逐页回读校验完成后自动重启进入系统）：
   ```bash
   ./edb -r -s -f ExistOS.sys 1984
   ```

### 方式 B：已有配套 GCC 10.3.1 `v3.5`/`v3.6` Loader，仅更新 System
1. 按住 **`F3`** 同时按 **`ON + F6`** 重启，待出现 `USB EDB Maintenance` 并确认 `RO=0`。
2. 仅执行：
   ```bash
   ./edb -r -s -f ExistOS.sys 1984
   ```

---

## 三、常用按键速查（完整说明见附件 `USER_GUIDE.md`）

| 场景 / 组合键 | 功能 |
| :--- | :--- |
| **`HOME`** / **`APPS`** | 回 `Datum` 桌面 / 直达 `Calc`（桌面 `1–9` 进各应用，`0` 看快捷键总览） |
| **`SHIFT + 7 / 4 / 1 / 0`（桌面）** | 快捷直达 **List / Matrix / Python / Files** |
| **`F1`–`F6`（桌面）** | 顶层切换 `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| **`Files` 内 `VARS → 1–6`** | 改名 / 复制 / 剪切 / 粘贴 / 新建文件夹 / 新建文件（`SHIFT + (` / `SHIFT + )` 复制/粘贴路径） |
| **`SHIFT + (` / `SHIFT + )`** | 全局键帽复制 / 粘贴（覆盖 Calc 草稿/选区/历史、Study Lab、NUM 数表、List 统计与 Files） |
| **`F3` (`F<>D`)** / **`SHIFT + F2`** | 临时切换最新结果分数/小数（含矩阵与列表，不改 `ans`）/ 括号配对跳转 |
| **`SHIFT + F1`** / **`SHIFT + F6`** | 选区模式（可自由复制任意子串或包裹函数）/ 43 条常用命令上下文向导 `Guide` |
| **`MATH`** / **`SHIFT + VARS`** | 312 条可搜索 CAS 目录 / 双页快捷网格（`F1 Sym` 符号 + `F2 Unit` 91 单位与 `mksa`/`convert`） |
| **`SYMB`** / **`PLOT`** / **`NUM`** | 2D 绘图三位一体（再按 `SYMB`/`PLOT` 轮换 `Func ↔ Param ↔ Polar`；`PLOT` 内 `0`/`6` 定点、`5` 斜率、`7` 框选、`8` 阴影、`9` 定积分） |
| **`SHIFT + ON`** / **`ON + [+]/[-]`** | 保存配置/历史/变量并安全关机 / 实时调节 LCD 对比度 |
| **开机按住 `F2` / `F3`** | `USB MSC` 数据盘（拷 `.py` 与备份）/ `USB EDB` 可写刷机模式（`RO=0`） |
| **`ON + F6`** / **`ON + F5`** | 硬重启 / 维护菜单（清数据或擦除全片 Flash 以刷回原厂系统） |

---

# English Release Notes (`v3.6 EN Datum` — Gemini + GPT Refactored Edition)

> **Release Status**: `v3.6 EN Datum` (2026-12-17) · English-only lean UI · **USB charging OFF by default** · **`hw-test-v36-r8/system-gcc10`** (`3,783,172 B`, SHA-256 `9713e30999240c9a0faa253d98ce6a3fed264e7d89975f9cc6d2a38070d3a79c`) verified on physical HP 39gII hardware, alongside clean GCC 10.3.1 & 14.2.1 builds, full host ASan/UBSan tests, and 366/366 ARM926 offline regressions.
>
> 📎 Complete manuals are attached directly to this Release: **`USER_GUIDE_en.md`** (English) and **`USER_GUIDE.md`** (简体中文).

### What's New in `v3.6` (since `v3.5`)
- **`Datum` Grayscale UI & Launcher Shortcuts**: Clean light header with unboxed status labels, light-gray active rows with left accent bar, single-cell/two-digit outlines, and cleaner `Wrap` highlights (corner ticks removed). On the `Apps` launcher, **`SHIFT + 7 / 4 / 1 / 0`** jump directly to **List / Matrix / Python / Files** alongside `1–9` and `0 Keys`.
- **Full-System Keycap Copy/Paste (`SHIFT + (` / `SHIFT + )`) & `Files` Manager (`VARS → 1–6`)**:
  - `Files` adds in-app **Rename, Copy, Cut, Paste here, New folder, New file** (`VARS → 1–6`) plus `SHIFT + (` / `SHIFT + )` path clipboard (separate from Calc's text clipboard, cleared on exit, safe collision protection, and R8 clipboard reset on rejected copy/cut). Also adds Python→Files original-folder return and a 128 B bookmark index for fast 4 KiB text previews (`→` advances a page).
  - Universal `SHIFT + (` / `SHIFT + )` copy/paste now works across Calc editor, Wrap selection, **selected Calc history results**, Study Lab (Units, Constants, Solver, Probability, Algebra), `NUM` tables (`[x,y]`), and List statistics/cells.
- **Expanded Calc History (20 → up to 64 Entries) & Dual-Slot Config Recovery**:
  - Compact 8,960 B circular history pool stores up to **64 short entries** (or 20 maximum-length entries), automatically migrating to dual-slot CRC `/history5.txt/.bak` once entry 21 is saved without touching legacy `/calc_history.txt`.
  - Dual-slot settings (`/existos_config.json` & `.bak`) refuse to overwrite a newer unreadable slot during transient read faults and safely merge only edited fields into the alternate slot upon recovery.
- **312-Entry Searchable `MATH` Catalog, Native Units & Math Accuracy Fixes**:
  - Expanded `MATH` catalog to **312 tested entries** (`fsolve`, `linsolve`, `inv`, `gcd`, `mean` on page 1; prefix-first typing), adding polynomials, submatrices, `map`, regressions, negative binomial, and Weibull distributions, plus explicit-center `taylor(exp(x),x=0,5)`.
  - Integrated **91 verified Giac unit tags** in `Study Lab → Units` (`SHIFT + F1 Tag` / `SHIFT + F2 Val+U`) and `SHIFT + VARS → F2 Unit` (`mksa()` / `convert(,)`), fixing short ton (`_ton`), UK long ton (`_tonUK`), and `lbf` conversions.
  - Fixed `uniform_cdf` / `exponential_cdf` domain & extreme-range stability, negative binomial exact quantiles & PMF/CDF boundaries, Weibull right-limit, high-offset list linear-fit intercept precision, faster one-sample t-test 95% intervals, and Python CRLF/EOF `F1 Locate`.
- **Full `v3.5` Foundation Included**: Study Lab (`4–9`), 2D `Func ↔ Param ↔ Polar` plotter with Box Zoom (`7`), Shade (`8`) & Signed Integral (`9`), 3D Surface Plotter (`3`) with live `13×13` orbit preview & cross-sections, MicroPython 1.28.0 (`2`, MIT) with Code Lens & `show_data()`, and `OSLoader` acceleration + low-battery adaptive DVFS & RTC protection.

### Installing / Upgrading to `v3.6`
1. Back up `/calc_vars.txt`, `/calc_history.txt`, `/history5.txt` (and `.bak` copies), and `/existos_config.json`/`.bak` via USB MSC (hold **`F2`** at boot).
2. **Fresh install or matching-Loader upgrade (recommended)**: Hold **`F3`** at boot until **`USB EDB Maintenance`** (`RO=0`) appears → flash **`OSLoader.sb` first** (`./edb -r -s -f OSLoader.sb 1408 b`) while keeping `F3` held through reboot → then flash **`ExistOS.sys`** (`./edb -r -s -f ExistOS.sys 1984`).
3. **System-only update** (only if your device already runs the matching GCC 10.3.1 `v3.5`/`v3.6` Loader): Enter `USB EDB Maintenance` (`RO=0`) and run `./edb -r -s -f ExistOS.sys 1984`.
4. See the attached **`USER_GUIDE_en.md`** for the 5-minute quick start, complete keybindings, examples, and limits.
