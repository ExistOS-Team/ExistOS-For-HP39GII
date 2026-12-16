# ExistOS for HP 39gII `v3.5`（Gemini + GPT 重构版）更新与操作说明

> **版本状态**：`v3.5`（2026-12-16）· 精简英文界面 · **USB 充电默认关闭（防误充碱性电池）** · 基于 2026-12-16 实机验收通过的主线构建，主推 `gcc10` 配对（`d-wide-1a` Loader + `system-gcc10`）已通过 HP 39gII 真机烧录与实测验证，并已通过 GCC 10.3.1 / 14.2.1 双工具链编译、全量宿主机 ASan/UBSan 回归及 425 项 ARM926 离线门禁（PIX 时钟保持原值未超频）。
>
> 📎 本次 Release 附件已直接随固件附带完整中/英文操作手册：**`USER_GUIDE.md`**（简体中文）与 **`USER_GUIDE_en.md`**（English）。

---

## 一、`v3.5` 重大新功能与改进（相对 `v3.0`）

### 1. 全新清爽桌面与学习工作台 (`Study Lab`, `HOME → 4`–`9` / `0`)
- **桌面视觉升级**：主区 6 格（`1 Calc`、`3 3D`，以及右侧 4 枚加大图标磁贴 `Files` / `Term` / `2 Python` / `Set`，配 `15×15` 双色灰度 Python 双蛇徽标与统一 `font=8` 标签）+ 底部单行 6 浅灰胶囊（`4 Lab / 5 Unit / 6 Base / 7 Solv / 8 Prob / 9 Cpx`），按 **`0`** 直达 2 页桌面快捷键总览。
- **内置 Study Lab（也可在 Calc 内按 `SHIFT + F5` 打开）**：
  - **单位与物理常数 (`5 Unit`)**：常用工程单位换算 + CODATA 2022 物理常数。
  - **进制位运算 (`6 Base`)**：Bin / Oct / Dec / Hex 实时互转与位运算寄存器。
  - **方程求解器 (`7 Solv`)**：2–6 次多项式（含二次复根）、2–4 元线性方程组、区间多根搜索与二元数值求解。
  - **概率分布 (`8 Prob`)**：正态 / t / χ² / F / 二项 / 泊松分布，支持左尾、右尾、区间、分位数、密度计算与 16 级灰度阴影曲线图。
  - **复数工具 (`9 Cpx`)**：直角 `a+bi` 与极坐标 `r∠θ` 一键切换及 9 项复数运算。

### 2. 2D 绘图三态模式环 (`Func ↔ Param ↔ Polar`) 与交互分析
- **三种绘图模式无缝切换**：在 `SYMB` 按 `SYMB` 或在 `PLOT` 按 `PLOT` 顺次切换显式/隐式函数 **`Func`**、参数方程 **`Param`**（`X(t), Y(t)`）与极坐标 **`Polar`**（`R(t)`），满幅 `256×98` 渲染并支持切线、弧长与闭合有向面积。
- **交互框选、阴影与切线导出**：`PLOT` 新增 **`7` 框选放大（Box Zoom）**、**`8` 阴影/夹域/积分选界**与长按平移/缩放预览；追踪时按 **`5`** 查看实时斜率，可经 `MATH → F2/F3` 直接把斜率或点斜式切线复制到 Calc 剪贴板。

### 3. 全系统动态 `SHIFT` 软键层、统一 49 键与数据互通
- **统一 `UI_SoftBar` 与动态 `SHIFT` 提示**：全系统共用 6 格居中软键栏（主确认统一 `F5`、返回统一 `F6`/`ON`），按下 `SHIFT` 时顶栏保持简洁 `SH`，底部 `F1–F6` 即时翻转对应功能并以深色顶线提示；桌面非终端页 `SHIFT` 改为单发防误关机。
- **无限制选区复制与命令向导**：在 Calc/SYMB 编辑中按 **`SHIFT + F1`** 进入选区模式，按 **`SHIFT + (`** 或 **`SHIFT + F3`** 可复制任意选中子串（套括号仍保留语法保护）；按 **`SHIFT + F6`** 打开 43 条常用命令上下文向导 `Guide`；按 **`SHIFT + F3`** 按光标前文本查找历史。
- **全链路数据互通与单样本 t 检验**：
  - `NUM` 表格 `SHIFT + F1..F5` 一键复制 `x`、`f(x)`、`[x,y]`、6 行 `X` 或 6 行函数列；
  - 列表/矩阵空槽 `SHIFT + F1` / `SHIFT + )` 直接粘贴剪贴板，`SHIFT + F2` 取 `Last`；目录内按 `MATH` 打开统一矩阵/向量工具；
  - 列表统计支持 `SHIFT + F1..F5` 导出均值/标准差/五数/拟合参数/直线/原始点、散点残差图（`F4 Resid`），并新增 **`SHIFT + F5` 单样本 t 检验**（双侧/左/右尾 p 值与 95% 置信区间）；
  - Study Lab 全线打通 `SHIFT + F3/F4/F5` 剪贴板与 `Last` 互通；彻底修复休眠唤醒（`UI_Resume`）后 Calc 17 种状态的空屏与残影。

### 4. CAS 数学内核大幅提速与精确度/奇点修复
- **核心算法提速**：
  - **正切倍角展开与求解**：`solve(tan(x)*tan(5*x)=1, x)` 与 `texpand(tan(n*x))` 改走精确倍角快路径（仿真指令降 141×，严格剔除分母极点）；
  - **小中型矩阵与高频运算**：2–8 阶整数/分数矩阵 `det`/`inv`/`charpoly`、一元与 `Q(i)` 因式分解、`laplace`、`partfrac`、振荡符号积分与普通四则/整数矩阵输入路径显著提速；
  - **极小尺度 `fsolve` 与反向数值积分**：修复 `fsolve(1e-180*(x^2-2),x,0..2)` 等极小振幅漏根/超时，以及反向区间数值定积分早停误差。
- **严谨奇点与边界保护**：
  - **对称区间不可积奇点定积分拒算**：`int(1/x,x,-1,1)`、`int(x/(1+x^2),x,-oo,oo)`、`int(sin(x)/(x^2-1/4),x,-1,1)` 正确返回 `undef`，同时保持 `int(sin(x)^2/x,x,-1,1)` 与 `int(sin(x)/(1+x^4),x,-1,1)` 精确返回 `0`；
  - 修复 `DEG` 下圆弧定积分与 `Beta`/`atan` 特殊角误差、一元方程组/不等式排除条件与端点、可去型极限、大整数开方/幂运算（32,768 位保护）/`hamdist`/`gcd` 安全与 `ON/C` 中断赋值防污染，以及 `VARS` 中超长内存变量 `*` 标记提示；
  - `F3: F<>D` 切换分数/小数时保持输入行 2D 自然排版稳定不再跳回线性文本，并支持求解器嵌套列表预览。

### 5. 3D 曲面、MicroPython 1.28.0 与底层 OSLoader / VROM 加速
- **3D 曲面绘图 (`HOME → 3`)**：长按方向键自动切换 `13×13` 实时旋转预览，松手恢复完整 `25×25` 网格，旋转重绘指令再降 ~35%。
- **MicroPython 1.28.0 (`HOME → 2`, MIT)**：内置解析与 VM 快路、草稿编辑器新增 `NUM` 行号、`SHIFT + NUM` 跳行、`PLOT` Code Lens 括号跳转与 `SHIFT + F4` 5 套启动模板；`show_data()` 支持散点/拟合/箱线/残差视图；`Files` 新增实时前缀过滤。
- **OSLoader 与 System 底层加速（静态 RAM 零增长）**：
  - 本版 CI 构建的 **`OSLoader.sb`** 启用 `d-wide-1a` 加速管线（64 KiB 可回收借页 + 影子 PTE 帧交换 + ARM 突发 ZRAM/MiniLZO 清零 + 宽条带批量 LCD DMA + `MMU_LINES` 4 路缓存维护展开 + `FTL_META` 只读元数据缓存），全屏 LCD DMA 启动由 127 次降至 64 次；
  - **`ExistOS.sys`** 启用 78 场景重训的纯 `.text` `tail` VROM 布局、GCC 10 `TEXT6` 透明文本行加速、ARM926 `fast_memcpy`/`fast_memset` 及无 5V 动态 USB PHY 门控。

---

## 二、安装与升级必读

> **重要提醒**：
> 1. **成对刷写 `OSLoader.sb` 与 `ExistOS.sys`**：请先刷入本版 `OSLoader.sb`，再刷入本版 `ExistOS.sys`，切勿跨工具链或混用旧版 `OSLoader`。
> 2. **先备份个人数据**：已有 ExistOS 用户请先开机按住 **`F2`** 进入 `USB MSC Mode`，备份 `/calc_vars.txt`、`/calc_history.txt`（及 `.bak`）与 `/existos_config.json`。
> 3. **默认只读保护**：正常开机时 EDB 卷为只读（`RO=1`），必须开机持续按住 **`F3`** 直至屏幕出现 **`USB EDB Maintenance`**（`RO=0`）后才允许写入 Flash。

### 快速刷机步骤（Linux 示例；Windows 可使用仓库内 `tools/sbtools_win/sb_loader.exe` 与 `tools/edb.exe`）
1. **首次从原厂系统安装**：取出电池 → 按住 `ON/C` 插入 USB 进入 `066f:3770` 恢复模式 → **按住 `F3`** 执行 `./sbloader OSLoader.sb -d` 直至显示 `USB EDB Maintenance`。
2. **已有 ExistOS 升级**：按住 **`F3`** 同时按 **`ON + F6`** 重启，保持按住 `F3` 直至出现 `USB EDB Maintenance`（`RO=0`）。
3. **第一步刷入 `OSLoader.sb`**（保持按住 `F3`，重启后再次出现 `USB EDB Maintenance` 再松开）：
   ```bash
   ./edb -r -s -f OSLoader.sb 1408 b
   ```
4. **第二步刷入 `ExistOS.sys`**（自动逐页回读校验并重启进入新系统）：
   ```bash
   ./edb -r -s -f ExistOS.sys 1984
   ```

---

## 三、常用按键速查（完整说明见附件 `USER_GUIDE.md`）

| 场景 / 组合键 | 功能 |
| :--- | :--- |
| **`HOME`** / **`APPS`** | 回桌面主菜单 / 直达 `Calc`（`HOME → 2` 进 `Python`，`3` 进 `3D Plot`，`4`–`9` 进 `Study Lab`，`0` 看快捷键总览） |
| **`F1`–`F6`（桌面）** | 顶层切换 `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| **`SHIFT`（任意界面）** | 底部软键栏即时翻转对应 Shift 功能（Calc：`Wrap / Pair / Find / 2D / Lab / Guide`） |
| **`SHIFT + F1` → `SHIFT + (`/`F3`** | 框选任意片段并无限制复制子串；`SHIFT + )` 粘贴 |
| **`F3` (`F<>D`)** / **`SHIFT + F2`** | 临时切换最新结果分数/小数（含矩阵与列表，不改 `ans`）/ 括号配对跳转 |
| **`SHIFT + 4`** / **`SHIFT + 7`** | 5×5 矩阵目录（`M1..M9`，`MATH` 进矩阵工具）/ 24 项列表目录（`L1..L9`，`MATH` 进向量工具，`NUM` 进统计、箱线图、残差图与 `SHIFT + F5` t 检验） |
| **`SYMB`** / **`PLOT`** / **`NUM`** | 2D 绘图三位一体（再按 `SYMB`/`PLOT` 轮换 `Func ↔ Param ↔ Polar`；`PLOT` 内 `0`/`6` 定点、`5` 斜率、`7` 框选、`8` 阴影、`9` 定积分；`NUM` 内 `SHIFT + F1..F5` 复制行列） |
| **`SHIFT + ON`** / **`ON + [+]/[-]`** | 保存数据并安全关机 / 实时调节 LCD 对比度 |
| **开机按住 `F2` / `F3`** | `USB MSC` 80 MB 数据盘（拷 `.py` 与备份）/ `USB EDB` 可写刷机模式（`RO=0`） |
| **`ON + F6`** / **`ON + F5`** | 硬重启 / 维护菜单（清数据或擦除全片 Flash 以刷回原厂系统） |

---

# English Release Notes (`v3.5` — Gemini + GPT Refactored Edition)

> **Build Status**: `v3.5` (2026-12-16) · English-only lean UI · **USB charging OFF by default** · Built on the 2026-12-16 hardware-verified mainline; the `v3.5` increment passed dual-GCC (10.3.1 & 14.2.1) builds, full host ASan/UBSan tests, and 425 ARM926 offline gates with stock PIX clock, and awaits final on-device check.
>
> 📎 Complete manuals are attached directly to this Release: **`USER_GUIDE_en.md`** (English) and **`USER_GUIDE.md`** (简体中文).

### What's New in `v3.5` (since `v3.0`)
- **Restrained Desktop & Study Lab (`HOME → 4`–`9`, `0 Keys`, or Calc `SHIFT + F5`)**: 6 primary tiles (with enlarged right-hand `Files`/`Term`/`2 Python`/`Set` icons, a `15×15` dual-grayscale Python emblem, and unified `font=8` labels) + a single-row 6-pill bottom rail (`4 Lab / 5 Unit / 6 Base / 7 Solv / 8 Prob / 9 Cpx`) for Units & CODATA 2022 Constants, Base-N, Equation Solver, Probability with 16-gray shaded charts, and Complex arithmetic.
- **2D 3-Mode Ring (`Func ↔ Param ↔ Polar`) & Interactive Box/Shade**: Press `SYMB` in SYMB or `PLOT` in Plot to cycle Explicit/Implicit, Parametric `X(t),Y(t)`, and Polar `R(t)` on a full-bleed `256×98` canvas with tangent/arc-length/area tools; `PLOT` adds `7` Box Zoom, `8` Shade/Region/Integral Bounds, and `MATH → F2/F3` slope & tangent-line copy.
- **Unified `UI_SoftBar`, Dynamic `SHIFT` Layer & End-to-End Data Pipeline**: Shared 6-cell softkey bar (`F5` primary confirm, `F6`/`ON` back) that flips dynamically on `SHIFT`; unrestricted substring copy via `SHIFT + F1` → `SHIFT + (` / `SHIFT + F3`; context-aware `SHIFT + F6` Command Guide; `SHIFT + F3` history search; full data transfers across `NUM` (`SHIFT + F1..F5`) → empty List/Matrix slots (`SHIFT + F1`/`F2`) → Stats/Regression export & **one-sample t-test** (`SHIFT + F5`) → Study Lab (`SHIFT + F3/F4/F5`); unified `M1–M9`/`L1–L9` `MATH` Matrix/Vector tools; 17/17 `UI_Resume` blank-screen fixes.
- **Major CAS Acceleration & Mathematical Safety**: 141× faster pole-filtered multiple-angle `tan` solve & exact binomial `texpand(tan(n*x))`; 2× faster 2–8×8 integer/rational matrix `det`/`inv`/`charpoly`; faster univariate/`Q(i)` factoring, Laplace, partial fractions, and oscillatory integration; fixed tiny-scale interval `fsolve` (`1e-180*(x^2-2)`) and reversed-bound numerical integration; non-integrable symmetric definite-integral poles (`1/x`, `x/(1+x^2)` on `(-oo,oo)`, `sin(x)/(x^2-1/4)` on `[-1,1]`) now reject as `undef` while `sin(x)^2/x` and `sin(x)/(1+x^4)` return exact `0`; stable 2D input layout across `F3: F<>D` toggles; `VARS` `*` RAM-only indicators and safe big-integer power/root/bitwise/cancel guards.
- **3D Plot, MicroPython & Low-Level Performance (Zero Static RAM Growth)**: 3D hold-to-orbit `13×13` preview; MicroPython `HP39_SCRIPT_CORE` fast VM/parser, line numbers, go-to-line, Code Lens bracket jump, 5 starter templates, and `show_data()` residual view; `Files` prefix filter; `OSLoader.sb` built with the `d-wide-1a` pipeline (64 KiB revocable borrow, shadow PTE frame swap, ARM burst ZRAM/MiniLZO zeroing, wide-strip LCD DMA, `MMU_LINES`, `FTL_META`) and `ExistOS.sys` built with retrained pure-`.text` `tail` VROM + GCC 10 `TEXT6`.

### Upgrading to `v3.5`
1. Back up `/calc_vars.txt`, `/calc_history.txt`, and `/existos_config.json` via USB MSC (hold **`F2`** at boot).
2. Hold **`F3`** at boot until **`USB EDB Maintenance`** (`RO=0`) appears, flash **`OSLoader.sb` first** (`./edb -r -s -f OSLoader.sb 1408 b`), keep holding **`F3`** through reboot until `USB EDB Maintenance` returns, then flash **`ExistOS.sys`** (`./edb -r -s -f ExistOS.sys 1984`).
3. See the attached **`USER_GUIDE_en.md`** for the 5-minute quick start, complete keybindings, examples, and limits.
