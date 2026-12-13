# ExistOS for HP 39gII `v3.0`（Gemini + GPT 重构版）更新与操作说明

> **版本状态**：`v3.0`（当前实机已测基线 `opt38`）· 英文精简界面 · **USB 充电默认关闭（防误充碱性电池）** · 已通过 GCC 10.3.1 / 14.2.1 双工具链构建、9 组宿主机 ASan/UBSan/LSan 回归、每套 48 项 ARM926 模拟及 HP 39gII 实机检测，运行效果良好。
>
> 📎 本次 Release 附件已直接包含中/英文完整操作手册：**`USER_GUIDE.md`**（中文）与 **`USER_GUIDE_en.md`**（English）。

---

## 一、`v3.0` 重大新功能与改进

### 1. 内置 MicroPython 1.28.0 (`Python`, `HOME → 2`, MIT)
- 内置双精度浮点、`math`、大整数与垃圾回收，与 `CalcEval` 互斥共用 28 KiB 静态栈（24 KiB 按需 GC 堆）。
- 支持 **`SYMB` 1,024 B 内存草稿编辑**与通过 USB 数据盘拷入至多 **8 KiB `.py` 脚本**（仓库内置 `examples/python/{hello,scale,fit}.py`）。
- 支持交互式 **`input()`**（等待期间不耗 30 秒预算）、**`show_data()`** 散点/线性拟合/箱线图可视化，以及 30 秒 / 100 万次检查点协作式中止（`ON/C` 随时中断）。

### 2. 独立 3D 曲面绘图器 (`3D Plot`, `HOME → 3`)
- 零 CAS 依赖的 `25×25` 数值 RPN 曲面采样器（支持 `z = f(x, y)`，按需堆 `< 6 KiB`）与 Q16 倒数乘法光栅化器。
- 支持自由旋转（方向键、`4`/`6` 90° 快转、`2`/`8` 低/高仰角）、缩放、填色/线框切换、6 个内置示例、局部重绘 `Trace` 读点，以及 **`PLOT` / `SHIFT + F5` 二维 `X-Z` / `Y-Z` 截面分析**。

### 3. 四曲线灰阶 2D 绘图器 (`SYMB` / `PLOT` / `NUM`) 与 9 项图形分析
- 4 条纯实线 2 px 16 级灰阶曲线（`f1..f4`）同图绘制显式函数 `y = f(x)` 与一般隐式方程 `F(x, y) = G(x, y)`，默认 `1:1` 等比例视窗。
- `PLOT` 新增 **`0`/`6` 精确定点 `x`**、**`5` 沿曲线实时双精度链式斜率**、**`9` 有符号定积分**、切点/近根对直接反解求根、`F4` 合并多曲线自动纵轴（`Auto Y` / `1:1` 切换），以及 `MATH` 9 项分析菜单。
- `NUM` 支持大坐标 `Base` 偏移与再按 `NUM` 查看单行至多 17 位完整读数。

### 4. 矩阵 (`M1..M9`)、列表 (`L1..L9`) 与统计/箱线图
- `SHIFT + 4` 打开 5×5 矩阵目录与编辑器（`rref`/`det`/`inv`/`tran`/`eig`）。
- `SHIFT + 7` 打开 24 项列表目录与统计模块：按 `NUM` 进入单/双列统计、**五数摘要与箱线图**、**最小二乘直线拟合 + Pearson `r`** 与散点追踪。

### 5. `Calc` 数学排版与编辑体验全面升级
- **实时 `F3: F<>D` 临时预览与原式稳定排版 (`opt38`)**：覆盖标量、刚求值的实数矩阵（最大 `8×8`）、一维实数列表（最多 24 项）及复合根式，不重算、不改 `ans` 与默认 `EXACT`/`DEC` 模式；切换分数/小数时原式 2D 自然排版保持固定不再跳回线性文本，并复用最多 4 棵小树公式缓存与增量结果带重绘，修复 `Both` 全屏查看器分隔线边缘与长输入滚动边界，同时净省 692 B 内存。
- **括号实时配对与跳转**：在 Calc / SYMB 公式栏自动成对补全 `([{}])`、高亮匹配对与错配反白，按 **`SHIFT + F2`** 直接跳至配对括号另一端。
- **显示与进制增强**：修复无穷号 `∞` 右侧缺笔与小号符号/混合下标裁剪；新增 `integer_format(2/8/10/16)` 与 `0b`/`0o`/`0x` 进制输入输出、可配置有效位数与 `Auto`/`SCI` 格式；支持计算中按 `HOME` 切回桌面。

### 6. OSLoader 低电自适应 DVFS、欠压保护、RTC 与精简架构
- **三档电池电压自适应 DVFS**（`432/288/144 MHz`, `1475/1375/1300 mV`）+ 开机安全中频护航 + 欠压中断 `<2 µs` 即时降频与安全 `FTL_Sync()` 关机，优化纯电池供电与 USB 热拔出稳定性。
- **RTC 复位保护**：启动不再清零 RTC 秒数，读写采用 50 ms 上限同步等待（注：完全断电仍可能丢失时间）。
- **英文精简界面**：移除中文界面及双套中文字库以释放宝贵的片上 RAM 与 Flash 空间（旧版配置文件会自动以英文加载并保留其他偏好设置）。

---

## 二、从原厂系统或 `v2.0` 升级必读

> **重要提醒**：
> 1. **必须成对刷写 `OSLoader.sb` 与 `ExistOS.sys`**：请先刷入本版 `OSLoader.sb`，再刷入本版 `ExistOS.sys`，切勿混用旧版 `OSLoader`。
> 2. **先备份用户数据**：已有 ExistOS 用户建议先开机按住 `F2` 进入 USB 数据盘，备份 `/calc_vars.txt`、`/calc_history.txt` 及其 `.bak` 与 `/existos_config.json`。
> 3. **默认只读保护**：新版 `OSLoader` 正常开机时 EDB 卷锁定为只读（`RO=1`），必须开机按住 **`F3`** 直到屏幕出现 **`USB EDB Maintenance`**（`RO=0`）后才允许刷写。

### 快速刷机步骤（Linux 示例；Windows 可用 `sb_loader.exe` / `edb.exe`）
1. **首次从原厂安装**：拔电池 → 按住 `ON/C` 插 USB 进入 `066f:3770` 恢复模式 → **按住 `F3`** 运行 `./sbloader OSLoader.sb -d` 直至出现 `USB EDB Maintenance`。
2. **已有 ExistOS 升级**：按住 **`F3`** 同时按 **`ON + F6`** 重启，保持按住 `F3` 直至出现 `USB EDB Maintenance`（`RO=0`）。
3. **第一步刷入 `OSLoader.sb`**（保持按住 `F3`，重启后再次出现 `USB EDB Maintenance` 再松开）：
   ```bash
   ./edb -r -s -f OSLoader.sb 1408 b
   ```
4. **第二步刷入 `ExistOS.sys`**（自动逐页回读校验并重启进入系统）：
   ```bash
   ./edb -r -s -f ExistOS.sys 1984
   ```

---

## 三、常用按键速查（完整说明见附件 `USER_GUIDE.md`）

| 场景 / 组合键 | 功能 |
| :--- | :--- |
| **`HOME`** / **`APPS`** | 回 6 格主菜单 / 直达 `Calc`（`HOME → 2` 进 `Python`，`HOME → 3` 进 `3D Plot`） |
| **`F1`–`F6`（桌面）** | 顶层切换 `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| **`F3` (`F<>D`)** / **`SHIFT + F2`** | 临时切换最新结果分数/小数（含矩阵与列表，不改 `ans`）/ 括号配对跳转 |
| **`SHIFT + 4`** / **`SHIFT + 7`** | 5×5 矩阵编辑器 (`M1..M9`) / 24 项列表编辑器 (`L1..L9`，目录内按 `NUM` 进统计与箱线图) |
| **`SYMB`** / **`PLOT`** / **`NUM`** | 4 曲线绘图三位一体（`PLOT` 内 `0`/`6` 定点、`5` 斜率、`9` 定积分、`MATH` 9 项分析） |
| **`SHIFT + ON`** / **`ON + [+]/[-]`** | 保存数据并安全关机 / 实时调节 LCD 对比度 |
| **开机按住 `F2` / `F3`** | `USB MSC` 80 MB 数据盘（拷贝 `.py` 与备份） / `USB EDB` 可写刷机模式（`RO=0`） |
| **`ON + F6`** / **`ON + F5`** | 硬重启 / 维护菜单（清数据或擦除全片 Flash 以刷回原厂系统） |

---

# English Summary (`v3.0` — Gemini + GPT Refactored Edition)

> **Build Status**: `v3.0` (hardware-verified baseline `opt38`) · English-only lean UI · **USB charging OFF by default** · Verified across GCC 10.3.1 & 14.2.1 builds, 9 host ASan/UBSan/LSan suites, 48 ARM926 simulation tests per toolchain, and physical HP 39gII hardware.
>
> 📎 Full manuals are attached directly to this Release: **`USER_GUIDE_en.md`** (English) and **`USER_GUIDE.md`** (简体中文).

### Highlights in `v3.0`
- **MicroPython 1.28.0 (`Python`, `HOME → 2`, MIT)**: Double precision, `math`, big integers, GC (24 KiB arena, mutually exclusive 28 KiB stack with `CalcEval`), 1,024 B RAM scratchpad (`SYMB`), 8 KiB `.py` scripts via USB MSC, interactive `input()`, `show_data()` scatter/fit/boxplot viewer, and cooperative 30 s / 1M checkpoint `ON/C` cancellation.
- **Standalone 3D Surface Plotter (`3D Plot`, `HOME → 3`)**: Zero-CAS `25×25` numerical RPN `z = f(x, y)` sampler (`< 6 KiB` heap), Q16 painter, orbit/zoom/shaded-wireframe/6 presets, partial-redraw Trace, and `X-Z` / `Y-Z` cross-sections (`PLOT` / `SHIFT + F5`).
- **4-Curve Grayscale 2D Plotter (`SYMB`/`PLOT`/`NUM`) & 9-Action Analysis**: 4 solid 16-level grayscale curves (explicit + implicit Marching Squares), `0`/`6` Pin `x`, `5` live chain-rule slope, `9` signed definite integral, contact/close-root solver, merged `Auto Y` / `1:1` (`F4`), and `NUM` large-x `Base` offset + 17-digit readout.
- **Matrix (`M1..M9`) & List Statistics (`L1..L9`)**: 5×5 matrix catalog (`SHIFT + 4`), 24-item list catalog (`SHIFT + 7`), 1-var/2-var summary, 5-number boxplot, least-squares linear fit + Pearson `r`, and scatter trace.
- **Calc UX & Math Display (`opt38`)**: Live `F3 F<>D` previews for scalars, real matrices (up to `8×8`), flat lists (up to 24 items), and radicals without altering `ans`, keeping input 2D typesetting stable across `F3` toggles with a 4-tree formula cache, band-only redraws, `Both` viewer scroll fixes, and `-692 B` net RAM savings; live bracket pairing/highlighting + `SHIFT + F2` partner jumps; closed `∞` glyph & subscript clipping fixes; `0b`/`0o`/`0x` base formatting (`integer_format(2/8/10/16)`); `HOME` during background evaluation.
- **OSLoader Adaptive DVFS, RTC & Lean UI**: 3-tier battery-adaptive DVFS (`432/288/144 MHz`, `1475/1375/1300 mV`) with `<2 µs` brownout ISR throttling & safe shutdown; RTC reset preservation with 50 ms sync wait; English-only UI (Chinese font tables removed to free RAM/Flash; legacy settings migrate cleanly).

### Upgrading to `v3.0`
1. Back up `/calc_vars.txt`, `/calc_history.txt`, and `/existos_config.json` via USB MSC (hold `F2` at boot).
2. Always flash **`OSLoader.sb` first** (`./edb -r -s -f OSLoader.sb 1408 b`), keep holding **`F3`** through reboot until `USB EDB Maintenance` (`RO=0`) returns, then flash **`ExistOS.sys`** (`./edb -r -s -f ExistOS.sys 1984`).
3. See attached **`USER_GUIDE_en.md`** for the 5-minute quick start, full keybindings, examples, and limits.
