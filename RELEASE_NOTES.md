# ExistOS for HP 39gII `v4.0 Datum`（GPT + Gemini 重构版）更新与操作说明

> **版本状态**：`v4.0 Datum`（2026-12-19，System-only 更新 · 沿用同工具链 `v3.7.1` `OSLoader.sb`）· **简体中文 / English 双语界面（默认英文）** · **USB 充电默认关闭（防误充碱性电池）** · **GCC 10.3.1 候选包（`existos-v40-templates-candidate`）已通过 HP 39gII 实机验证**（GCC 14.2.1 通过双工具链离线全门禁对照）。
>
> 📎 配套文档：[**`USER_GUIDE.md`**（中文使用手册）](USER_GUIDE.md) · [**`USER_GUIDE_en.md`**（English Guide）](USER_GUIDE_en.md) · [**`docs/NATURAL_INPUT.zh.md`**（自然输入按键练习）](docs/NATURAL_INPUT.zh.md) · [**`docs/NATURAL_INPUT.en.md`**（Natural Input Guide）](docs/NATURAL_INPUT.en.md) · [**`docs/DEVICE_VALIDATION.md`**（校验台账）](docs/DEVICE_VALIDATION.md)

---

## 一、`v4.0 Datum` 对比 `v3.7` / `v3.7.1` 总览

| 维度 | `v3.7` / `v3.7.1 EN Datum` | **`v4.0 Datum`（当前版本）** |
| :--- | :--- | :--- |
| **界面语言** | 仅英文精简界面 | **英文 / 简体中文**零重启切换（默认英文，内置核心 12px 点阵 + 可选 `/DATUM12.FNT` 扩展 TXT 预览） |
| **输入方式与方程** | 仅线性输入 | 新增 **`Natural` 自然输入**（堆叠分式 `a b/c`、根式、槽导航）、顶层方程直解（`求解 x`）、`F5 → F4 → 4` 双行方程组与定义域风险提示 |
| **`MATH` 目录与搜索** | 312 项，英文名与前缀 | **339 项（+27 项）**，全量双语参数说明，支持中文名称**连续中段拼音首字母**检索（如 `ls`→`det`、`lmc`→`lname`、`ljgl`→14 分布） |
| **`SHIFT + F6` 补全与模板** | 仅查 43 条独立示例 | 直接检索全部 **339 个命令**，与 `MATH` **共用完全相同的参数模板、逗号、默认实参、括号层级、首光标与撤销标记**；空前缀保留 43 条示例 |
| **编辑与跨视图细节** | `fourier` 预填 `T,n`、无双草稿与 `NUM` 插 X | **`fourier_an/bn/cn` 改为 `(,x,,)`**、**`zip([],[])` `VIEWS` 直跳第二空列表**、**`SHIFT + VIEWS` 内存 A/B 双草稿**、**`NUM → VARS` 插 X**、**`Files` 删除对象类型/名称确认** |
| **`OSLoader` 与保护** | `v3.7`: `LATE_COPY` + `pager-next`；`v3.7.1`: 新增 `QuickOff` / `panel_retry` | **完全沿用 `v3.7.1` `OSLoader.sb`**（源码零改动，保留只读 `RO=1` EDB 与默认关闭 USB 充电） |
| **镜像体积（GCC 10.3.1）** | `v3.7`: `3,785,004 B`；`v3.7.1`: `3,795,396 B`（`OSLoader.sb`: `101,456 B`） | `ExistOS.sys`: **`3,909,008 B`**（较 `v3.7.1` 约 `+111 KiB`）；`OSLoader.sb`: `101,456 B`（不变） |

---

## 二、`v4.0 Datum` 核心新功能详述

### 1. 简体中文 / English 双语界面（零重启切换）
- 内置核心 12px 中文点阵字库（**默认英文**），桌面 **`F5 Set → Language / 语言`** 或 `Calc` 内 **`SHIFT + HOME → F3 系统 → 界面语言`** 可立即切换，无需重启或清空草稿。
- 若在中文界面下迷路，在任意桌面按 **`HOME → F5 → SHIFT → 0`** 一键切回英文。
- `Files` 预览 UTF-8 中文 TXT 时可按需读取根目录可选的 **`/DATUM12.FNT`** 扩展字形包（缺失或损坏自动回退内置字库，不改变文件名编码或程序输出）。

### 2. `Calc` 自然输入与方程直解（[详单与逐键练习](docs/NATURAL_INPUT.zh.md)）
- **`SHIFT + HOME → F2 输入`**：将「输入排版」（`Layout`）切为「自然」（`Natural`），`a b/c` 建立堆叠分式、`SHIFT + x²` 插入根式、积分/求和/导数按屏上 `↑/↓` 跳槽，与「二维结果」（`2D results`）相互独立。
- **方程直解**：顶层等式（如 `2x+3=7`）顶栏提示 `求解 x` 并可直接回车求解；按 **`F5 菜单 → F4 方程 → 加第二个方程`**（双未知数时为第 `4` 项）输入二元方程组（`F6` 保持为绘图）。遇变量分母、非正整数幂或三角/根式/对数等函数提示 `Check domain`。
- **稳妥退格**：结构外缘第一次 `BS` 仅标灰整项，再次单独按 `BS` 才删除；长按不触发整项删除；`SHIFT + F4` 可临时展开/收回高式编辑区。

### 3. `MATH` 339 项目录与连续拼音首字母检索
- 较 `v3.7`（312 项）新增 **27 项** 常用函数（全部复用既有 Giac 引擎并附中英双语参数说明）：
  - 基础与分析：`nInt`、`piecewise`、`complex`、`sortd`、`choice`、`shuffle`、`left`、`right`、`find`、`select`、`zip`、`mRowAdd`、`rectangular_coordinates`、`realroot`（及 `convert` 列表去重帮助）
  - 模板扩充：`linspace`、`range`、`prepend`、`rotate`、`shift`、`mRow`、`rowspace`、`pivot`、`classes`、`randNorm`、`randbinomial`、`evalb`、`romberg`
- 无需切 `ALPHA`，直接输命令名或连续中文拼音首字母（≥2 字母，支持名称中段匹配，补充结果排在原命中之后）：例如 `ls` 在原 4 项后新增 `det`、`lmc` 命中 `lname`、`ljgl` 列出 14 个累积概率分布、`fdhs` 找 `piecewise`。

### 4. `SHIFT + F6` 全目录统一参数模板补全
- **`MATH` 与 `SHIFT + F6` 现在插入完全相同的模板、默认参数、括号层级、首光标与撤销标记**：
  - `normal_cdf`：两边均插入 `normal_cdf(0,1,)`，光标直落第三参数；
  - `nInt`、`piecewise`、`complex`：保留各自全部空槽，不再降为一对空圆括号；
  - `zip([],[])`：第一列表填完 `1,2` 后按 `VIEWS`，直入第二个空列表 `[]`；
  - `fourier_an/bn/cn`：周期与序号改为空槽 `(,x,,)`，无需退格预填 `T`/`n`；
  - 光标停在已有同名调用左括号前补全时，仅修正拼写、保留原括号和参数；紧接着按退格可恢复原前缀。
- 空前缀仍保留 43 条精选示例（仅自带示例项显示 `SH F5`）；`F3` 切换变量补全（保留大小写规则）。

### 5. `VIEWS` 跳格、A/B 双草稿、`NUM → VARS` 与 `Files` 删除确认
- **`VIEWS`** 在 `Calc`/`SYMB` 行内编辑时跳至下一个参数（自然模式优先找空位）。
- **`SHIFT + VIEWS`** 在 `Calc` 切换仅存内存的 **A/B 双草稿**（独立光标、内容和选区，共享 `Ans`/历史/剪贴板）。
- **`NUM → VARS`（插 X）**：在数表当前行直接将 `x` 值插入 `Calc` 原光标位置，保留剪贴板。
- **`Files` 删除确认**：选中对象按退格后明确展示对象类型与文件名，`ENTER` 删除、`F6`/`ON` 取消。

### 6. 历史累计更新（`v3.7.1` / `v3.7` / `v3.0 → v3.6.1`）
- **`v3.7.1`（当前配套 `OSLoader`）**：桌面 `SHIFT + ON` 孤立秒失效无时钟快速安全关机 `QuickOff`（`0xee36`）、LCD 初始化后一次性 `panel_retry` RTC 补救、断电前 `SUPPRESS_COPY2ANALOG` 复核、`Alpha Once` 单次字母、空逗号词法检查、`DEC` 发散积分 `undef` 与 `betad_cdf` 修复、7 列 `∞` 整符号编辑及 `Files` `F2` 就地重读/排序提速。
- **`v3.7`**：统一失效 RTC 时钟为 `--:--`、`F5 Set → Clock` 同样本防撕裂、`OSLoader` 无复位 `LATE_COPY` 恢复与 `pager-next`。
- **`v3.5`–`v3.6.1`**：原生 2D CAS `Calc`、`Datum` 16 级灰阶设计、全系统键帽复制粘贴、64 条 CRC `/history5.txt/.bak`、`Files` 文件管理（`VARS → 1–6`）、双槽容错配置、4 曲线 2D 绘图器（`Func ↔ Param ↔ Polar` + 隐式方程）、独立 `3D Plot`、MicroPython 1.28.0 (MIT) 与默认关闭 USB 充电。

---

## 三、升级与刷写指引

1. **先备份用户数据**：关机后按住 **`F2`** 开机进入 `USB MSC Mode`，备份 `/calc_vars.txt`、`/calc_history.txt`、`/history5.txt`、`/existos_config.json`（及各自 `.bak`），在电脑安全弹出后按 `VIEWS` 退出。
2. **仅升级 `ExistOS.sys`（已有同工具链 GCC 10.3.1 `v3.5`–`v3.7.1` Loader）**：按住 **`F3`** 并按 **`ON + F6`** 重启，出现 **`USB EDB Maintenance`**（`RO=0`）后执行：
   ```bash
   ./edb -r -s -f ExistOS.sys 1984
   ```
3. **首次安装或需要 `v3.7.1` `OSLoader`（`QuickOff` / `panel_retry`）**：按 [README.md](README.md#42-从-hp-原厂固件首次安装linux--windows) **先刷 `OSLoader.sb`（page `1408 b`，保持按住 `F3` 等重枚举），再刷 `ExistOS.sys`（page `1984`）**。

---

# English Release Notes (`v4.0 Datum` — GPT + Gemini Refactored Edition)

> **Status**: `v4.0 Datum` (2026-12-19, System-only update · retains matching `v3.7.1` `OSLoader.sb`) · **English / Simplified Chinese bilingual UI (English default)** · **USB charging OFF by default** · **GCC 10.3.1 build (`existos-v40-templates-candidate`) hardware-verified on HP 39gII** (GCC 14.2.1 passes offline dual-toolchain checks).
>
> 📎 Docs: [**`USER_GUIDE_en.md`**](USER_GUIDE_en.md) · [**`USER_GUIDE.md`**](USER_GUIDE.md) · [**`docs/NATURAL_INPUT.en.md`**](docs/NATURAL_INPUT.en.md) · [**`docs/NATURAL_INPUT.zh.md`**](docs/NATURAL_INPUT.zh.md) · [**`docs/DEVICE_VALIDATION.md`**](docs/DEVICE_VALIDATION.md)

### `v4.0 Datum` vs. `v3.7` / `v3.7.1`

| Area | `v3.7` / `v3.7.1 EN Datum` | **`v4.0 Datum` (Current)** |
| :--- | :--- | :--- |
| **UI Language** | English only | **English / Simplified Chinese** live toggle (English default; built-in 12px core glyphs + optional `/DATUM12.FNT`) |
| **Input & Equations** | Linear input only | Adds **`Natural` input** (stacked fractions, roots, slot navigation), direct top-level equation solving, `F5 → F4 → 4` 2-row systems & domain guards |
| **`MATH` Catalog & Search** | 312 entries, English/prefix | **339 entries (+27)**, bilingual parameter notes, and contiguous mid-name **Chinese pinyin-initial** search (`ls`→`det`, `lmc`→`lname`, `ljgl`→14 CDFs) |
| **`SHIFT + F6` Completion & Templates** | 43 standalone examples | Searches all **339 commands**, sharing **exact templates, default args, bracket layers, caret & undo** with `MATH` (43 examples when blank) |
| **Editing & Cross-View** | `fourier` prefilled `T,n`; single draft; no `NUM` Insert X | **`fourier_an/bn/cn` `(,x,,)`**, **`zip([],[])` `VIEWS` jump to 2nd `[]`**, **`SHIFT + VIEWS` A/B RAM drafts**, **`NUM → VARS` Insert X**, **`Files` delete type/name confirm** |
| **`OSLoader` & Safety** | `v3.7`: `LATE_COPY` + `pager-next`; `v3.7.1`: `QuickOff` / `panel_retry` | **Unchanged `v3.7.1` `OSLoader.sb`** (zero Loader diff; `RO=1` EDB & USB charging OFF by default) |
| **Size (GCC 10.3.1)** | `v3.7`: `3,785,004 B`; `v3.7.1`: `3,795,396 B` (`OSLoader.sb`: `101,456 B`) | `ExistOS.sys`: **`3,909,008 B`** (`~+111 KiB` vs `v3.7.1`); `OSLoader.sb`: `101,456 B` (unchanged) |

### Key Highlights in `v4.0 Datum`
- **Bilingual English / Simplified Chinese UI**: Toggle live in **`F5 Set → Language / 语言`** or inside `Calc` via **`SHIFT + HOME → F3 System → Language`**; press **`HOME → F5 → SHIFT → 0`** anytime to jump back to English. Optional `/DATUM12.FNT` extends UTF-8 TXT previews in `Files`.
- **Natural Input & Auto Solve** ([guide](docs/NATURAL_INPUT.en.md)): Enable **Layout: Natural** under **`SHIFT + HOME → F2 Input`** for stacked fractions (`a b/c`), roots (`SHIFT + x²`), slot-based editing, direct equation solving, and 2-row systems via **`F5 Menu → F4 Eq opts → Add second equation`** (`F6` stays `Plot`).
- **339-entry `MATH` catalog (+27 vs `v3.7`) & contiguous pinyin-initial search**: Adds `nInt`, `piecewise`, `complex`, `sortd`, `choice`, `shuffle`, `left`, `right`, `find`, `select`, `zip`, `mRowAdd`, `rectangular_coordinates`, `realroot`, `linspace`, `range`, `prepend`, `rotate`, `shift`, `mRow`, `rowspace`, `pivot`, `classes`, `randNorm`, `randbinomial`, `evalb`, and `romberg` (plus `convert` set-dedup help).
- **Unified `MATH` / `SHIFT + F6` parameter templates**: Both pickers insert identical templates, commas, defaults, bracket layers, carets, and undo marks (`normal_cdf(0,1,)` lands in arg 3; `zip([],[])` lets `VIEWS` exit a filled generated list into the second empty `[]`; `fourier_an/bn/cn` use `(,x,,)`). Existing call arguments stay untouched when normalizing a command prefix.
- **Cross-view helpers**: `VIEWS` jumps to next field; `SHIFT + VIEWS` swaps RAM-only A/B drafts; `NUM → VARS` inserts `x` at the Calc caret; `Files` delete confirms object type and name.

### Upgrading
1. Back up `/calc_vars.txt`, `/calc_history.txt`, `/history5.txt`, `/existos_config.json` (and `.bak` copies) in `F2` USB MSC mode.
2. Already on a matching GCC 10.3.1 `v3.5`–`v3.7.1` Loader: hold **`F3`** during reboot until **`USB EDB Maintenance`** (`RO=0`), then run `./edb -r -s -f ExistOS.sys 1984`.
3. First-time install or need `v3.7.1` `OSLoader`: flash `OSLoader.sb` first (`1408 b`, keep `F3` held through reboot), then `ExistOS.sys` (`1984`).
