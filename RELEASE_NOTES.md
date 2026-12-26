# ExistOS for HP 39gII `v4.5 Datum`（GPT + Gemini 重构版）更新说明

> **版本状态**：`v4.5 Datum`（2026-12-26，对应 **`existos-datum-r11`** 重大架构升级里程碑）· **简体中文 / English 双语界面（默认英文）** · **USB 充电默认关闭** · **已先发布至个人仓库**（离线双工具链全门禁通过，**尚待 HP 39gII 实机刷写验收**）。
>
> 📎 配套文档：[**`USER_GUIDE.md`**（中文使用手册）](USER_GUIDE.md) · [**`USER_GUIDE_en.md`**](USER_GUIDE_en.md) · [**`docs/NATURAL_INPUT.zh.md`**](docs/NATURAL_INPUT.zh.md) · [**`docs/RTC_RECOVERY.md`**](docs/RTC_RECOVERY.md) · [**`docs/DEVICE_VALIDATION.md`**](docs/DEVICE_VALIDATION.md)

---

## 一、`v4.5 Datum` 重大突破（基于 `existos-datum-r11`）

### 1. 系统级 ROM 瘦身（净省 > 530 KiB，4 MiB 余量提升 3.3×–3.6×）
- **Giac 分区 LTO 与死根裁剪**：保留全部核心符号代数/微积分/ODE/矩阵/复数/数论/级数/求解能力及 106 题 CAS / 71 项 GiacPlot 回归的前提下，启用 `HP39_GIAC_COLD_PROFILE=SECTIONS`、`HP39_NATIVE_SERVICE_LTO=ON`、Thumb-1 nano 运行库（`HP39_NANO_THUMB_RUNTIME=ON`）并精简词法/语法表（`tools/giac-prune`、`compact_flex*.py`）。
- **目录数据与引擎去膨胀**：`CalcCatalog` 450 项中英文释义与拼音索引紧凑打包（隔离实测净省 **25.43 KiB**，零删词条）；归并 `rasterizeImplicitField` 重复实例，并将原 12 个 `workspace/*.inc` 全部拆分为独立编译单元。
- **双工具链签名镜像实账（对比 R10 `3,960,228 / 3,984,712 B`）**：
  - **GCC 10.3.1 `ExistOS.sys`**：`3,429,460 B`（净减 **530,768 B**，4 MiB 内余量 **`764,844 B`**，**3.27×**；较 `v4.3` `3,933,608 B` 净减 **504,148 B**）
  - **GCC 14.2.1 `ExistOS.sys`**：`3,447,800 B`（净减 **536,912 B**，4 MiB 内余量 **`746,504 B`**，**3.56×**）
  - **静态 `.data + .bss`**：GCC 10.3.1 `56,552 → 54,988 B`；GCC 14.2.1 `56,772 → 55,224 B`
  - **UI 静态栈帧检查**：全部已链接帧 GCC 10.3.1（2,164 个）最大 `624 B`、GCC 14.2.1（2,131 个）最大 `640 B`（均 ≤ `640 B`）

### 2. 极限提速、热区重排与堆内存大幅收敛
- **256 行数据首次 `F2` 七模型拟合横评（软浮点单趟充分统计 + 预变换缓存 + Horner）**：
  - GCC 10.3.1：`43,497,033 → 5,083,102` 条 ARM 指令（**8.56×**；7 类测试表全部 ≤ `12M`，**4.06×–9.60×**）
  - GCC 14.2.1：`44,632,902 → 5,082,832` 条 ARM 指令（**8.78×**；7 类测试表全部 ≤ `12M`，**4.08×–9.93×**）
  - 数值病态边界（近常数、跨数量级、精确直线）自动退回稳定 QR，原 1,512 拟合 / 1,104 残差 / 11,648 诊断流与基准逐位一致。
- **VROM FIFO 模型页读与日常指令（128 页 × 1 KiB 模拟模型，非 NAND 秒表）**：
  - 基础算式 `1+2` 页读：G10 英/中 `64→18` / `59→17`；G14 英/中 `65→25` / `80→21`（全部 ≤ `28`）
  - 历史回看页读：G10 英/中 `103→26` / `107→26`；G14 英/中 `108→30` / `227→29`（全部 ≤ `45`）
  - 四条日常约定键路总指令降幅：G10 英 `-17.4%` / 中 `-16.0%`；G14 英 `-21.7%` / 中 `-17.5%`
- **按需 8,960 B 历史环与运行时堆高水位下降**（短历史驻留 448 B 内联缓冲，最多仍保留 64 条）：
  - 基础算式 / 历史：`31,188 → 22,236 B`
  - 256 行分析与拟合：`48,492 → 36,184 B`
  - Calc → 3D → Python → Calc：`67,932 → 58,980 B`

### 3. 2D 绘图图层革命：独显优先 + 显式叠加 + 真实数据快照
- **消除出厂 `sin(x)` 示例污染**：空白工程 `SYMB` 仅提示 `F1` 新建，任何绘图入口（Calc / 历史 `F3` / Data / `SYMB` 全部 7 类对象）统一落槽 `G1`。
- **直觉化按键契约**：
  - **Calc → 短按 `PLOT`（独显 Solo）**：临时隐藏其他图层（不删除）并**重置/适配当前曲线视窗**，彻底解决从 Data 拟合返回后画 `cos(x)` 视窗卡死的问题，顶栏以 `1/N` 显示可见/总数。
  - **Calc → `SHIFT + PLOT`（叠加 Overlay）**：保留可见图层，把当前公式追加叠放。
  - **Data → `PLOT`**：独显有效 XY 散点与活动拟合曲线并适配数据视窗。
  - **`SYMB` 对象管理器**：所见即所得（上限 16 个混合对象，tag `07` 持久化并兼容迁移 tag `02`），**`SHIFT + F2`** 独显所选，**`SHIFT + F4`** 冻结最多 24 对有效数据的独立快照（含模型与系数）。

### 4. 三大工程/科研闭环功能
- **FFT 实序列幅度谱（`Apps 4 数据 → F3 → 5`）**：支持 8/16/32/64/128/256 点等间隔采样（矩形窗，不补零不猜缺测），`F1` 回交流主峰、`F2` 切换 DC、`F3` 送频率至 Calc、`F5` 送幅值至 Calc、`F4` 非覆盖导出 CSV。
- **控制响应导出（`Apps 7 系统 → 1 → F5` 波特/Nyquist/阶跃）**：**`SHIFT + F1`** 一键写入空数据表，**`SHIFT + F2`** 非覆盖导出 `/BODE*.CSV`、`/NYQ*.CSV`、`/STEP*.CSV`（含 61 行物理量、单位与模型系数）。
- **动态参数滑块 & Python 原生科学计算桥**：参数滑块支持 `0.1x / 1x / 10x` 步长切换与极值/零点实时追踪锁定；Python 支持原生 `fit`、`fft`、`roots`、`croot` 与 `send_calc` / `matrix_get` / `matrix_set` 互操作。

### 5. 界面规范统一与中文渲染修复
- 桌面顶栏品牌统一为 **`ExistOS | 应用`**（去除内部代号），恢复桌面非焦点图标统一灰色圆角数字徽标。
- **`MATH` 目录按键契约修正**：`abc` 搜索态撤掉左侧假数字徽标（腾出 16 px 给长签名）；**`SHIFT + 1..5`** 直接移动光标，**`ALPHA`** 切换至 `123` 数字选行态后才显示真实灰底 `1–5`。
- **`SHIFT + VARS`** 15 个希腊字母升级为真 `6×12` 原生字形；补齐 `SYMB`/3D 顶栏与底栏中文角度标签；修复 `BUSY.` 时顶栏 `A B [VIEWS]` 消失闪烁；统一 `POPUP_MODES` 数字直选；合入 `UILang.h`（保留 `UI_UTF8_MARK`）、`CalcPlotCanvas.cpp`（参数极值中文状态）与 `WorkbenchRef.cpp`（程序员计算器中文状态）渲染修复。
- **合入异步 RTC 开机与 USB 电源复核加固（`OSLoader`）**：继承 `53399be`（健康板保留硬件时钟、探测失败改用 uptime；关机前联动检查 PMU 开关与真实 USB 主机活动，有界 LRADC 复核争议 VBUS）。

---

## 二、版本演进对比（`v4.5` vs `v4.3` vs `v4.0` vs `v3.7.1`）

| 维度 | `v3.7.1` | `v4.0 Datum` | `v4.3 Datum`（R9） | **`v4.5 Datum`（R11）** |
| :--- | :--- | :--- | :--- | :--- |
| **GCC 10.3.1 `ExistOS.sys`** | `3,795,396 B` | `3,909,008 B` | `3,933,608 B` | **`3,429,460 B`**（余 `764.8 KB`） |
| **GCC 14.2.1 `ExistOS.sys`** | `3,849,952 B` | `3,961,364 B` | `3,984,892 B` | **`3,447,800 B`**（余 `746.5 KB`） |
| **256 行首开 `F2` 七模型** | — | — | `43.50M`（R10） | **`5.08M`（8.56×–8.78×）** |
| **2D 绘图模型** | 4 槽固定 | 4 槽 + 示例正弦 | 4 槽 + 示例正弦 | **空册 + 独显/叠加 + 16 混合对象 + 冻结快照** |
| **工程与科研闭环** | 基础统计/绘图 | 339 项拼音目录 | 矩阵/CSV/方程 | **+ FFT 幅度谱、波特/阶跃导出、参数极值追踪、Python 科学桥** |
| **`MATH` 按键与字形** | 英文数字混用 | 339 项 + 统一模板 | 同左 | **`abc` / `SHIFT+1–5` / `ALPHA 123` + 真 12 px 希腊字形** |
| **验证状态** | 实机验证 | 实机验证 | 实机验证 | **离线双链全门禁通过，待实机刷写验证** |

---

## 三、已知权衡与未达/未测边界（诚实披露）
- **ROM 冲刺目标未达**：`≤ 3,200,000 B`（1 MiB 余量）未达成；实际 GCC 10.3.1 为 `3,429,460 B`（余 `764,844 B`），GCC 14.2.1 为 `3,447,800 B`（余 `746,504 B`）。
- **局部页读权衡**：`four`、`reference`、`six_math`、`explicit_num` 等少量路径的模型页读较 R10 有回退；满表（256×4）存档直读降低堆峰值 `8,244 B`，但 FatFs 读调用由 `6` 增至 `23`；长历史保留最大容量并增加少量元数据字节。
- **尚未实机验证**：本版所有验证均在离线 Ubuntu 双工具链、ARM926 仿真器与内存 FatFs 模型中完成；物理反射屏对比度/余影、实体按键手感、真实 NAND 墙钟耗时、电池续航及掉电行为仍待 HP 39gII 真机刷写确认。

---

## 四、升级与刷写指引（建议成对刷写，先备份）
1. 关机后按住 **`F2`** 开机进入 `USB MSC Mode`，备份 `/calc_vars.*`、`/calc_history.*`、`/history5.*`、`/existos_config.*`、`/DATA*.CSV`，安全弹出后按 `VIEWS` 退出。
2. 关机后按住 **`F3`** 开机进入 **`USB EDB Maintenance`**（`RO=0`）：
   ```bash
   ./edb -r -s -f OSLoader.sb 1408 b
   ./edb -r -s -f ExistOS.sys 1984
   ```

---

# English Release Notes (`v4.5 Datum` — GPT + Gemini Refactored Edition)

> **Status**: `v4.5 Datum` (2026-12-26, **`existos-datum-r11`** major architecture milestone) · **English / Simplified Chinese bilingual UI (English default)** · **USB charging OFF by default** · **Published to personal fork first** (offline dual-toolchain gates passed; **physical HP 39gII hardware verification pending**).

### Highlights
- **Major ROM slimming (> 530 KiB saved vs R10)**: Giac partition LTO + `HP39_GIAC_COLD_PROFILE=SECTIONS` + pruned lexer/parser tables (`tools/giac-prune`, `compact_flex*.py`), `HP39_NANO_THUMB_RUNTIME=ON`, `HP39_NATIVE_SERVICE_LTO=ON`, packed `CalcCatalog` descriptions/pinyin (`−25.43 KiB` standalone, all 450 entries retained), merged `rasterizeImplicitField`, and removal of all 12 `workspace/*.inc` aggregates.
  - **GCC 10.3.1 `ExistOS.sys`**: `3,429,460 B` (`764,844 B` free in 4 MiB, `3.27×` R10 headroom; `−530,768 B` vs R10, `−504,148 B` vs `v4.3`).
  - **GCC 14.2.1 `ExistOS.sys`**: `3,447,800 B` (`746,504 B` free in 4 MiB, `3.56×` R10 headroom; `−536,912 B` vs R10).
  - **Static `.data + .bss`**: `54,988 B` (G10) / `55,224 B` (G14); max linked UI static stack frame `624 B` (G10) / `640 B` (G14).
- **Speed, VROM & heap gains**:
  - 256-row first `F2` 7-model comparison: **`43.50M → 5.08M`** ARM instructions (**8.56×** G10, **8.78×** G14; all 7 inputs `≤ 12M`, with QR fallback on ill-conditioned cases).
  - Everyday VROM FIFO model reads (128 × 1 KiB): arithmetic `1+2` `64→18` / `59→17` (G10 EN/ZH), `65→25` / `80→21` (G14 EN/ZH); history `103→26` / `107→26` (G10), `108→30` / `227→29` (G14); 4-route combined instruction reduction `−17.4% / −16.0%` (G10), `−21.7% / −17.5%` (G14).
  - Peak heap: arithmetic/history `31,188 → 22,236 B` (on-demand 8,960 B history ring, 448 B inline buffer), 256-row fit `48,492 → 36,184 B`, Calc→3D→Python→Calc `67,932 → 58,980 B`.
- **2D layer revolution**: Empty factory `SYMB` (no `sin(x)` pollution); Calc **`PLOT` = Solo** (hides others non-destructively and resets/fits the window); **`SHIFT + PLOT` = Overlay**; Data **`PLOT`** fits XY + active fit; **`SYMB`** supports up to 16 mixed objects (tag `07` persistence migrating tag `02`), **`SHIFT + F2`** Solo, and **`SHIFT + F4`** data snapshots (up to 24 valid pairs).
- **Engineering & scientific loops**: **FFT amplitude spectrum** (`Apps 4 → F3 → 5`, 8–256 uniform real samples, DC toggle, send freq/amp to Calc, non-overwriting CSV); **Control response export** (`Apps 7 → 1 → F5` Bode/Nyquist/Step → `SHIFT+F1` Data / `SHIFT+F2` CSV with 61 rows, units & coefficients); **Dynamic parameter slider** (`0.1x/1x/10x` + extremum/root tracking); **Python native scientific bridge** (`fit`, `fft`, `roots`, `croot`, `send_calc`, `matrix_get`/`matrix_set`).
- **UI & Chinese fixes**: `"ExistOS"` header branding, unified gray app badges, `MATH` `abc` search (`SHIFT+1..5` jump, `ALPHA` toggles true `123` row-number mode), 15 native 6×12 Greek glyphs in `SHIFT+VARS`, localized `弧度`/`角度` & 3D labels, persistent `A B [VIEWS]` during `BUSY.`, unified `POPUP_MODES` digits, and `UILang.h`/`CalcPlotCanvas.cpp`/`WorkbenchRef.cpp` UTF-8 marker fixes. Includes `53399be` async RTC boot & LRADC USB-power verification in `OSLoader`.
- **Honest boundaries**: ROM stretch goal (`≤ 3.2 MB`) was not reached; some paths (`four`, `reference`, `six_math`, `explicit_num`, archive direct reads `6→23` FatFs calls, direct 6-expr engine reads) trade off model page reads or I/O calls; physical HP 39gII hardware validation has not been performed yet.
