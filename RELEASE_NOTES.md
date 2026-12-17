# ExistOS for HP 39gII `v3.6.1`（Gemini + GPT 重构版）更新与操作说明

> **版本状态**：`v3.6.1 EN Datum`（2026-12-17）· 精简英文界面 · **USB 充电默认关闭（防误充碱性电池）** · 在已通过真机实测的 `v3.6`（R8 GCC10）基础上，整合 **`OSLoader` RTC BUSY 恢复修复**与**全系统性能优化**（零静态 RAM 增长）。双工具链（GCC 10.3.1 / 14.2.1）零警告构建、全量宿主机 ASan/UBSan 回归及 ARM926 离线回归均已通过；**本版新增改动等待 HP 39gII 真机上机复验**。
>
> 📎 本次 Release 附件已随固件附带中/英文完整操作手册：**`USER_GUIDE.md`**（简体中文）与 **`USER_GUIDE_en.md`**（English）。
>
> ⚠️ **升级建议**：本次同时更新了 **`OSLoader.sb`**（修复 `RTC:BUSY` / `--:--` 与关机受阻）与 **`ExistOS.sys`**（全系统性能优化），建议从 `v3.6` 或更早版本升级时**成对先刷 `OSLoader.sb`，再刷 `ExistOS.sys`**。

---

## 一、`v3.6.1` 核心更新（相对 `v3.6`）

### 1. `OSLoader.sb`：RTC BUSY 恢复与启动并行回读修复（[技术详单](docs/RTC_RECOVERY.md)）
针对实机偶发顶栏显示 `--:--`、`F6 Info` 报 `RTC:BUSY` / `PRE:?????` 且 `SHIFT + ON` 无法关机的症状，依据 STMP3770 数据手册实现受保护恢复机制：
- **健康路径并行回读**：电源与 PLL 初始化后立即发出 `FORCE_UPDATE`，让 RTC 影子寄存器回读与 DMA/串口等外设初始化并行，不缩短安全等待且不改电压/频率/面板时序。
- **启动期受保护数字侧复位**：若启动回读超时，且满足 **STALE 持续、所有待写 `NEW` 位为零、未门控、无看门狗/RTC 中断/写回抑制** 的严格前提，允许在调度器启动前执行一次 RTC 数字侧复位，强制重新同步模拟域秒数到影子寄存器（保留模拟域时间与原始 `PRE` 快照，绝不写入推算秒数；失败则保持异常态并停止每次 10 ms 忙等）。
- **运行时与关机安全重试**：系统运行后永不复位 RTC；手动 `SHIFT + ON` 或 `ON + F6` 遇过期且无待写时允许额外回读一次，若仍有待写或回读失败仍安全拒绝断电。
- **CDC 遥测增强**：`getstatus` 的 RTC 行新增 `CTRL` 与 `EARLY` 原始寄存器字段，便于真机现场排查。

### 2. 全系统性能优化（零静态 RAM 增长，基于 R8 实机基线）
保持 `v3.6` 全部按键、画面、数学语义、存档格式及静态 RAM 上限完全不变（GCC10 `.data = 1,832 B / .bss = 63,960 B / __HEAP_START = 0x02016fb0`），在 ARM926 离线回归中（以下均为同编译器同工作量的 ARM 指令/模型统计，非实机毫秒计时）：
- **CAS 精确算术与小行列式加速**：
  - 整数 ± 最简分数快速路径：320 组随机有理数加减指令 **−3.36%**（GCC10）/ **−3.43%**（GCC14）；
  - 2–4 阶矩阵行列式快路优化：小整数行列式 **−12.85%**、分数行列式 **−24.83%**、混合行列式 **−28.90%**（独立有理数 oracle 全量核对，保留通用回退）；
  - `gen` 复制/克隆热路径精简，保持 `size=8 / align=4` 与原有堆生命周期。
- **大整数十进制转换提速 (`bn_mp_toradix`)**：
  - 30 组十进制作业首算/复算指令 **−11.39%**（GCC10）/ **−11.53%**（GCC14），其中 `70!` **−6.1%**、`2^800` **−16.2%**、`10^400` **−23.2%**。
- **2D / 3D 绘图与 `Files` 排序优化**：
  - 四曲线 2D 绘图 Auto-Y 排序键复用优化：完整平移/缩放按键流指令 **−6.66% / −7.57%**（102 帧逐帧一致）；
  - 3D 曲面点按/长按旋转优化：指令 **−4.25% / −4.93%**（GCC10）、**−8.29% / −8.73%**（GCC14，10,080 帧逐帧一致）；
  - `Files` 近有序目录排序快路：256 项追加一项隔离排序 **−41.4%**、两批有序 **−27.0%**。
- **VROM 重训布局与链接加固**：
  - 重训双工具链 VROM 布局：GCC10 主模型总指令 **−3.25%**、模型读页 **−1.83%**（93 题读页 **−2.15%**、指令 **−4.53%**），144 题独立盲测指令 **−4.38%**；
  - 显式添加 `-z noexecstack` 链接段保护，并新增默认关闭的 `HP39_TIMING_CARD` 可选诊断开关（供实机 A/B 测时使用）。

### 3. 完整继承 `v3.6` 与 `v3.5` 核心功能
- **`Datum` 16 级灰阶界面与桌面直达**：浅色无框顶栏、清爽灰底 `Wrap` 选区；`Apps` 桌面 `1–9` / `0 Keys` 与 **`SHIFT + 7 / 4 / 1 / 0`**（List / Matrix / Python / Files）。
- **全系统键帽复制粘贴 (`SHIFT + (` / `SHIFT + )`) 与 `Files` 管理 (`VARS → 1–6`)**：覆盖 Calc 草稿/选区/历史结果、Study Lab、NUM 数表、List 统计及 `Files` 路径剪贴板；`Files` 内置改名/复制/剪切/粘贴/新建目录/新建文件与 128 B 书签高速文本预览。
- **64 条 Calc 历史与双槽配置恢复**：8,960 B 紧凑字符环最多存 64 条短历史（超 20 条双代 CRC 写入 `/history5.txt/.bak`）；双槽配置开机单槽暂读失败不覆写较新有效槽。
- **312 条 `MATH` CAS 目录、91 个原生 Giac 单位、Study Lab、2D 三态绘图 (`Func ↔ Param ↔ Polar`)、3D 曲面与 MicroPython 1.28.0 (MIT)**。

---

## 二、安装与升级指引

> **刷写前必读**：
> 1. **先备份用户数据**：已有 ExistOS 用户请先开机按住 **`F2`** 进入 `USB MSC Mode`，备份 `/calc_vars.txt`、`/calc_history.txt`、`/history5.txt`（及 `.bak`）与 `/existos_config.json` / `.bak`，在电脑安全弹出后再按 `VIEWS` 退出。
> 2. **默认只读保护**：正常开机 EDB 维护卷为只读（`RO=1`），必须开机持续按住 **`F3`** 直至屏幕出现 **`USB EDB Maintenance`**（`RO=0`）才允许写 Flash。
> 3. **成对刷写（推荐）**：本 Release 由 **GCC 10.3.1** 构建，为同时获得 `OSLoader` RTC BUSY 恢复修复与 `System` 性能优化，请**先刷 `OSLoader.sb`，再刷 `ExistOS.sys`**。

### 快速刷机步骤（Linux 示例；Windows 可用仓库内 `tools/sbtools_win/sb_loader.exe` 与 `tools/edb.exe`）
1. **首次从原厂系统安装**：拔电池 → 按住 `ON/C` 插 USB 进入 `066f:3770` 恢复模式 → **按住 `F3`** 运行 `./sbloader OSLoader.sb -d` 直至出现 `USB EDB Maintenance`。
2. **已有 ExistOS 升级**：按住 **`F3`** 同时按 **`ON + F6`** 重启，保持按住 `F3` 直至出现 `USB EDB Maintenance`（`RO=0`）。（若当前旧固件因 `RTC:BUSY` 无法软重启，请待设备安全进入恢复模式后再刷，切勿在低电下写 Flash。）
3. **第一步刷入 `OSLoader.sb`**（保持按住 `F3`，重启后再次出现 `USB EDB Maintenance` 再松开）：
   ```bash
   ./edb -r -s -f OSLoader.sb 1408 b
   ```
4. **第二步刷入 `ExistOS.sys`**（逐页回读校验完成后自动重启进入新系统）：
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

# English Release Notes (`v3.6.1 EN Datum` — Performance + RTC Loader Fix)

> **Release Status**: `v3.6.1 EN Datum` (2026-12-17) · English-only lean UI · **USB charging OFF by default** · Built on the hardware-verified `v3.6` (R8 GCC10) baseline, integrating the **`OSLoader` RTC BUSY recovery fix** and **system-wide performance optimizations** (zero static RAM growth). Verified across GCC 10.3.1 & 14.2.1 clean builds, full host ASan/UBSan tests, and ARM926 offline regressions; **the new `v3.6.1` delta awaits on-device HP 39gII confirmation**.
>
> 📎 Complete manuals are attached directly to this Release: **`USER_GUIDE_en.md`** (English) and **`USER_GUIDE.md`** (简体中文).
>
> ⚠️ **Recommended Upgrade**: Flash **both `OSLoader.sb` first and then `ExistOS.sys`** to receive both the RTC BUSY Loader fix and the System performance gains.

### What's New in `v3.6.1` (since `v3.6`)
- **`OSLoader.sb` RTC BUSY Recovery & Diagnostics** ([details](docs/RTC_RECOVERY.md)):
  - Overlaps healthy-boot `FORCE_UPDATE` shadow readback with peripheral initialization (`boardInit`) without altering voltage/frequency/panel timings.
  - On boot readback timeout with persistent `STALE` and zero pending `NEW` bits (un-gated, no watchdog/interrupt/write-inhibit), executes a single protected pre-scheduler RTC digital reset to resync shadow registers from the analog domain while preserving seconds and the original `PRE` snapshot (never writing guessed time).
  - Never resets RTC at runtime; manual `SHIFT + ON` / `ON + F6` allows one extra readback retry when stale with zero pending writes, still refusing power-off if writes remain pending.
  - Extends CDC `getstatus` RTC line with `CTRL` and `EARLY` fields for field diagnostics.
- **System-Wide Performance Optimizations (Zero Static RAM Growth; Offline ARM926 Metrics)**:
  - **CAS Arithmetic, Small Determinants & Big-Int Radix Conversion**: Integer ± fraction fast path (−3.36% / −3.43% instructions); 2×2–4×4 integer/rational/mixed determinants (**−12.85% / −24.83% / −28.90%**); faster `bn_mp_toradix` decimal formatting (**−11.39%** across 30 jobs; `70!` −6.1%, `2^800` −16.2%, `10^400` −23.2%); leaner `gen` copy/clone hot paths preserving `size=8 / align=4`.
  - **2D/3D Plotting & `Files` Sorting**: Reused Auto-Y sort keys in 4-curve 2D pan/zoom (**−6.66% / −7.57%**, bit-identical 102-key frames); faster 3D surface tap/hold rotation (**−4.25% / −4.93%** GCC10, **−8.29% / −8.73%** GCC14, 10,080 bit-identical frames); faster near-sorted `Files` directory merge.
  - **Retrained VROM Layout & Hardening**: GCC10 main-suite instructions **−3.25%**, modeled page reads **−1.83%** (93-case suite −2.15% reads / −4.53% instructions), 144-item blind suite **−4.38%** instructions; explicit `-z noexecstack` linker flag; optional off-by-default `HP39_TIMING_CARD` diagnostic build flag.
- **Full `v3.6` Feature Set Included**: `Datum` 16-level grayscale UI, 312-entry `MATH` catalog + 91 native Giac units, 64-entry expanded Calc history, in-app `Files` manager (`VARS → 1–6`) & 128 B bookmark viewer, `Apps` `SHIFT + 7/4/1/0` shortcuts, universal `SHIFT + (` / `SHIFT + )` keycap Copy/Paste, dual-slot config recovery, Study Lab, 2D `Func ↔ Param ↔ Polar`, 3D Plot, and MicroPython 1.28.0 (MIT).

### Installing / Upgrading to `v3.6.1`
1. Back up `/calc_vars.txt`, `/calc_history.txt`, `/history5.txt` (and `.bak` copies), and `/existos_config.json`/`.bak` via USB MSC (hold **`F2`** at boot).
2. Hold **`F3`** at boot until **`USB EDB Maintenance`** (`RO=0`) appears → flash **`OSLoader.sb` first** (`./edb -r -s -f OSLoader.sb 1408 b`) while keeping `F3` held through reboot → then flash **`ExistOS.sys`** (`./edb -r -s -f ExistOS.sys 1984`).
3. See the attached **`USER_GUIDE_en.md`** for the 5-minute quick start, complete keybindings, examples, and limits.
