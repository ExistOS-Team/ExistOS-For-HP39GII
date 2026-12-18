# ExistOS for HP 39gII `v3.7.1`（Gemini + GPT 重构版）更新与操作说明

> **版本状态**：`v3.7.1 EN Datum`（2026-12-18）· 精简英文界面 · **USB 充电默认关闭（防误充碱性电池）** · 基于真机核验的 `v3.7`（`rtc-field-11/followup-gcc10`）基线，叠加 **`rtc-clockless-quickoff-candidate`**（孤立秒失效一键无时钟安全关机 `QuickOff` + 启动条合并）、**`rtc-b21-field-candidate`**（LCD 初始化后一次性 `panel_retry` 补救 + 断电前 `SUPPRESS_COPY2ANALOG` 复核），以及 **`v3.7` 输入/CAS/字形/Files 全面修订**（`Alpha Once` 单次字母、空逗号词法检查、发散定积分/`betad_cdf` 修正、7 列 `∞` 整符号编辑、`Files` `F2` 就地刷新与目录排序加速）。双工具链（GCC 10.3.1 / 14.2.1）洁净构建、全量宿主机 ASan/UBSan 及 ARM926 离线回归均已通过。
>
> 📎 本次 Release 附件已随固件附带中/英文完整操作手册：**`USER_GUIDE.md`**（简体中文）与 **`USER_GUIDE_en.md`**（English）。
>
> ℹ️ **关于官方仓库对照说明**：上游官方仓库 [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) 当前公开发布停留在 `v3.7-build.142`（此前停留在 `v3.0-build.141`）；个人仓库先发布 **`v3.7.1`** 候选更新供测试与日常使用，本文档同时包含自 `v3.0` 起的完整累计升级指南。

---

## 一、`v3.7.1` 新增更新（相对 `v3.7` / `v3.7-build.21`）

### 1. `OSLoader` + `System`：`QuickOff` 无时钟安全关机、`panel_retry` 启动补救与写回抑制复核
- **孤立秒失效手动无时钟快速关机（`QuickOff`，`LL_SWI_PWR_CLOCKLESS` `0xee36`）**：在桌面按下 `SHIFT + ON` 正常关机时，若常规 RTC 同步失败、且 `OSLoader` 严密确认“仅 `SECONDS` 影子 `STALE`（`NEW == 0`）、无复位/门控/写回抑制、`PERSISTENT0` 影子有效且低功耗唤醒策略安全（无 `WAKE`/`X24`/闹钟唤醒）、无 USB VBUS 供电或活动 USB 服务、FTL 刷盘成功且 `ON` 键稳定松开”，不再二次阻塞等待按键确认，而是短显 **`Clock unavailable. / Turning off...`** 约 `600 ms` 后自动调用安全降级断电（不触发 `SFTRST`、不写入推算时间；条件变化或 FTL 失败时短显 **`RTC check failed. / Still on`** `900 ms` 或按任意键安全返回桌面，绝不强行断电）。自动关机、重启与紧急欠压保护保持严格常规策略。
- **LCD 面板初始化后一次性 `panel_retry` 补救（`stmp_rtc.c`）**：若启动早期因已有待写、门控或写回抑制超过引导预算而退出，在 LCD 初始化完成、`DISP_READY` 发布前额外无阻塞复查一次；仅当总线完全干净时发起一次主域→影子刷新，恢复已有低功耗时钟校验（持续异常时仍保持只读 `BUSY`，不反复重试）。
- **断电/重启前最终 `SUPPRESS_COPY2ANALOG` 防护**：`rtc_cut_ready()` 在关中断的最终断电/重启检查中补入 `BM_RTC_CTRL_SUPPRESS_COPY2ANALOG` 检查，防止等待松键间隙出现的写回抑制绕过屏障；合并 `vmMgr_init` 启动进度条 37 次重叠绘制为单次填充（39→3），并精简冗长串口日志，严格守住 `OSLoader` `__HEAP_START = 0x00076000` 边界。

### 2. `System`：输入习惯、Giac 词法/数学修正、7 列 `∞` 字形与 `Files` 提速
- **`Alpha Once` 单次字母与 19 项 F1/F2 模板**：`Modes` 与 `F5 Menu` 新增 `F4 Alpha: Lock / Once` 开关（记入配置偏好，绝不持久化输入锁），支持 `ALPHA` 一次小写、连按两次一次大写；F1/F2 扩展至 19 项对齐 `MATH` 目录；`SHIFT + +`（`sum(,x,,)`）与 `solve`/`csolve`/`fsolve` 不再预填哑上下限或 `=0`，漏填时触发 `Fill the empty field` 引导光标就地补齐。
- **Giac 空逗号词法检测、发散实积分 `undef` 与 `betad_cdf` 修正**：`input_lexer` 不再吞并连续双逗号 `,,`（拦住 `int(x,x,,4)`、`[1,,2]` 等静默缺参）；`DEC` 下证明跨越未消极点的仿射幂分母积分（如 `int(1/(2*x-1)^2,x,0,1)`）返回 `undef`；修复 `betad_cdf` 在区间端点趋近 `1` 时的右尾相消零值误差。
- **7 列 `∞` / 6 列 `π` 共源字形与整符号编辑**：`Calc`/`SYMB` 编辑、历史与自然排版共享 [UIMathGlyph.h](System/graphics/UIMathGlyph.h) 点阵，支持按整枚跨越/退格/选区（底层 ASCII、剪贴板与保存格式不变）；`Files` 内按 `F2` 就地重读当前目录、源路径失效自动作废剪贴板并优化大目录排序/搜索遍历；Python 运行草稿切出先确认 Keep / Drop。

---

## 二、`v3.7` 核心更新（相对 `v3.6` / `v3.6.1`）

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

# English Release Notes (`v3.7.1 EN Datum` — Clockless QuickOff, `panel_retry` RTC & Input/CAS/Glyph Refinement)

> **Release Status**: `v3.7.1 EN Datum` (2026-12-18) · English-only lean UI · **USB charging OFF by default** · Builds onto the hardware-verified `v3.7` (`rtc-field-11/followup-gcc10`) baseline with **`rtc-clockless-quickoff-candidate`** (desktop `SHIFT + ON` clockless `QuickOff` shutdown when only `SECONDS` is stale + coalesced boot splash progress), **`rtc-b21-field-candidate`** (post-panel one-shot `panel_retry` RTC recovery + final `SUPPRESS_COPY2ANALOG` cut guard), and **`v3.7` System refinements** (`Alpha Once` one-shot letters, omitted-comma parser checks, `DEC` divergent integral & `betad_cdf` fixes, 7-column `∞` atomic symbol editing, and `Files` in-place `F2` reload / sort speedups). Clean dual-GCC (10.3.1 & 14.2.1) builds, full host ASan/UBSan tests, and ARM926 regressions all pass.
>
> 📎 Complete manuals are attached directly to this Release: **`USER_GUIDE_en.md`** (English) and **`USER_GUIDE.md`** (简体中文).
>
> ℹ️ **Note for Upstream (`ExistOS-Team`) Readers**: Upstream releases currently stand at `v3.7-build.142` (previously `v3.0-build.141`). `v3.7.1` is published to the personal fork for testing and daily use; Section II preserves the `v3.7` notes and Section III summarizes cumulative improvements since `v3.0-build.141`.

### I. What's New in `v3.7.1` (since `v3.7` / `v3.7-build.21`)
- **`OSLoader` + `System`: Clockless `QuickOff` Shutdown, `panel_retry` Recovery & Cut-Guard Hardening** ([details](docs/RTC_RECOVERY.md)):
  - **Quick clockless manual power-off (`QuickOff`, `LL_SWI_PWR_CLOCKLESS` `0xee36`)**: On desktop `SHIFT + ON`, when normal RTC sync fails but `OSLoader` proves an isolated `SECONDS`-only `STALE` fault (`NEW == 0`, no reset/gate/`SUPPRESS_COPY2ANALOG`, valid `PERSISTENT0` with safe wake bits `WAKE | X24 | ALARM`, no VBUS/active USB, `FTL_Sync()` succeeded, and `ON` released), Calc displays **`Clock unavailable. / Turning off...`** for ~`600 ms` and invokes the safe degraded power-off SWI without an extra `ENTER` prompt or touching RTC time (`RTC check failed. / Still on` for ~`900 ms` if conditions change). Emergency brownout, auto-off, and reboot remain strict.
  - **One-shot post-panel RTC rescue (`panel_retry`)**: If an early boot transfer is blocked by pre-existing `NEW`/gate/suppress past the bootstrap budget, `rtc_after_panel()` checks once after LCD setup and before `DISP_READY`; if clean, it triggers one read-only master→shadow refresh while keeping persistent `BUSY` fail-closed.
  - **Pre-cut `SUPPRESS_COPY2ANALOG` guard & boot splash union**: `rtc_cut_ready()` checks `BM_RTC_CTRL_SUPPRESS_COPY2ANALOG` in the final IRQ-off barrier before power cut/reset; `vmMgr_init()` collapses 37 overlapping boot progress fills into one rectangle (`39→3`), keeping `__HEAP_START = 0x00076000`.
- **`System`: `Alpha Once`, Giac Empty-Field/Integral/Beta Fixes, 7-Col `∞` Glyphs & `Files` Refinements**:
  - Added `Alpha: Lock / Once` mode (`Modes` / `F5 Menu → F4`) for one-shot lowercase/uppercase letters, expanded F1/F2 to 19 templates, and updated `sum(,x,,)` / `solve` / `csolve` / `fsolve` to avoid prefilling dummy limits or `=0` (`Fill the empty field` caret guidance).
  - Kept consecutive commas distinct in Giac lexer (`input_lexer.ll`) instead of silently dropping arguments; returned `undef` in `DEC` for proven divergent definite integrals across affine-power poles; fixed right-tail `betad_cdf` underflow near `1`.
  - Unified 7-col `∞` and 6-col `π` via `UIMathGlyph.h` with whole-symbol caret navigation/editing; `Files` `F2` refreshes in place while staying in the current subdirectory and drops stale clipboards when targets vanish/become directories.

### II. Prior `v3.7` Core Highlights (since `v3.6` / `v3.6.1`)
- **`System`: Consistent `--:--` Invalid Clock & Torn-Free `F5 Clock`**:
  - Fixes `UINT32_MAX` (`0xFFFFFFFF`) clock formatting across `Calc` (`CalcApp.cpp`, incl. Guide/Desk/Paths popup invalidation) and `Study Lab` (`DeskPaint.h`) alongside `Apps` (`UICore.cpp`), displaying **`--:--`** cleanly instead of bogus `06:28` whenever RTC seconds are temporarily unavailable.
  - Fixes `F5 Set → Clock` (`drawSetClock()`) by reusing the exact outer sampled `cur_sec` for both dirty-field mask selection and rendering, preventing split-read tearing where seconds briefly turn into `--` while minutes stay stale; blocks accidental `SECONDS` writes while RTC is invalid.
- **`OSLoader.sb`: Non-Resetting `LATE_COPY` RTC Recovery & `pager-next` Acceleration** ([details](docs/RTC_RECOVERY.md)):
  - Replaces boot-time `SFTRST` digital RTC reset with non-resetting **`LATE_COPY`** recovery so ongoing slow master→shadow transfers complete across panel/post-boot checks while preserving hardware `MILLISECONDS` and analog-domain seconds without writing guessed timestamps.
  - Adds bit-7 per-register **`rtc_seconds_available()`** checking (`0x80 << BP_RTC_STAT_NEW/STALE`), keeping fast SWI `0xef2e` and `rtc_get_seconds()` lock-free when unrelated `P0..P5` writes settle while keeping full-group barriers on writes and shutdown/reset.
  - Reports `BM_RTC_CTRL_SUPPRESS_COPY2ANALOG` consistently as **`RTC:BUSY`** (`LL_RTC_BUSY`) in `F6 Info`, and widens manual shutdown sync (`SHIFT + ON` / `ON + F6`) to `300 ms` (`RTC_WRITE_US`) while keeping emergency brownout short.
  - Enables **`pager-next`** (`HP39_IDLE_PTE_KIB=32` zero-copy L2 VROM shadows in idle VRAM with dynamic `vrom_shrink()`, `HP39_ABT_SOFT=ON` bounded user-mode L2 ABT hit, `HP39_MTD_READCOPY132=ON` word-aligned 132 B MTD metadata/page copies; PIX clock unchanged).

### III. Cumulative Highlights Since Upstream `v3.0-build.141` (`d5ba5f4`)
- **`v3.6.1` Performance Suite (Zero Static Footprint Creep)**: Integer±fraction fast path, 2×2–4×4 integer/rational/mixed determinants (**−12.85% / −24.83% / −28.90%**), faster `bn_mp_toradix` decimal formatting (**−11.39%** across 30 jobs), Auto-Y sort-key reuse in 2D Plotter, faster 3D surface rotation & near-sorted `Files` listing, retrained VROM layouts, and explicit `-z noexecstack`.
- **`v3.6` (`Datum` 16-Grayscale Redesign, R1–R8)**: Crisp `Datum` paper/light UI + `Apps` `SHIFT + 7/4/1/0` shortcuts; universal keycap **`SHIFT + (` / `SHIFT + )`** Copy/Paste across Calc/Lab/NUM/List/Files; **64-entry CRC `/history5.txt/.bak`** history; **in-app `Files` manager (`VARS → 1–6`)** & 128 B bookmark reader; **dual-slot fault-tolerant JSON config**; **312-entry `MATH` catalog + 91 native Giac units**; Study Lab (9 tools) + uniform/exponential/negbinomial/Weibull boundary fixes.
- **`v3.5` (Native 2D Calc, MicroPython 1.28, 3D Plotter & `OSLoader` `d-wide-1a`)**: Async instant-on native 2D CAS `Calc` replacing legacy KhiCAS (inline/full-screen 2D math, live `F3 F<>D`, Matrix/List catalogs, regression, residuals & one-sample t-test); 4-curve solid grayscale 2D Plotter (`Func ↔ Param ↔ Polar`, implicit equations, `PLOT 7/8/9`, live slope `5`, 9-action Plot Analysis, `NUM`); standalone `3D Plot` (hold-to-orbit & X-Z/Y-Z slices); **MicroPython 1.28.0 (MIT)** + Code Lens + `show_data()`; hardened `OSLoader` with `64 KiB` revocable VROM borrow, zero-copy PTE shadow, `WIDE` batched LCD DMA, `F3` `RO=0` EDB guard, and `USB charging OFF` by default.

### IV. Installing / Upgrading to `v3.7.1`
1. Back up `/calc_vars.txt`, `/calc_history.txt`, `/history5.txt` (and `.bak` copies), and `/existos_config.json`/`.bak` via USB MSC (hold **`F2`** at boot).
2. Hold **`F3`** at boot until **`USB EDB Maintenance`** (`RO=0`) appears → flash **`OSLoader.sb` first** (`./edb -r -s -f OSLoader.sb 1408 b`) while keeping `F3` held through reboot → then flash **`ExistOS.sys`** (`./edb -r -s -f ExistOS.sys 1984`). **(Paired `OSLoader.sb` + `ExistOS.sys` required to unlock `v3.7.1` `QuickOff` & `panel_retry`.)**
3. See the attached **`USER_GUIDE_en.md`** for the 5-minute quick start, complete keybindings, examples, and limits.
