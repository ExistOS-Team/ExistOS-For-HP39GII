# ExistOS for HP 39gII `v4.1 Datum`（GPT + Gemini 重构版）更新说明

> **版本状态**：`v4.1 Datum`（2026-12-20，**System + OSLoader 成对里程碑**）· **简体中文 / English 双语界面（默认英文）** · **USB 充电默认关闭** · **System（`existos-v40-natural-r3-candidate`）与 OSLoader（`existos-daily-loader-r3`）GCC 10.3.1 构建均已通过 HP 39gII 实机验证**（GCC 14.2.1 完成离线双工具链对照）。
>
> 📎 配套文档：[**`USER_GUIDE.md`**（全新重构中文手册）](USER_GUIDE.md) · [**`USER_GUIDE_en.md`**](USER_GUIDE_en.md) · [**`docs/NATURAL_INPUT.zh.md`**](docs/NATURAL_INPUT.zh.md) · [**`docs/DEVICE_VALIDATION.md`**](docs/DEVICE_VALIDATION.md)

---

## 一、`v4.1 Datum` 新增修复与优化（对比 `v4.0`）

### 1. 自然输入编辑区自动增高与滚动（不增加帧缓冲或堆）
- 普通算式保持 **36 px** 紧凑栏（保留上方历史）；当实际排版高度放不下时自动扩至 **82 px**，嵌套极深时让出提示条至 **97 px**，保留顶栏与底部软键，不缩小公式字号。
- 超过屏幕高度时随光标上下滚动；删短、撤销或提交后自动恢复紧凑高度；`SHIFT + F4` 改为手动展开 / 切回自适应（不会把依然过高的算式强压回去）。

### 2. 历史 `F2` 精确分数回贴原生分式
- 自然输入模式下，使用历史 `F2` 复制 `1/2`、负分数、`sqrt(2)/2` 等含单个清晰外层除号的精确值时，直接插入**原生可编辑上下分式**（可移进分母将 `2` 改成 `3` 再得 `1/3`）。
- 普通文本剪贴板仍保持纯 ASCII，不含 UI 符号；键盘 `/` 仍是普通除法；复杂顶层运算或空间不足时安全回退原文字插入规则。

### 3. 富算式光标批绘与底层显示微优化
- 布局不变的富算式移动光标时改为单次 `RasterBatch` 擦除旧光标列，并仅扫描当前光标所在方程行（模型指令数：紧凑分式长按移动 `-4.84%` / `-5.61%`，根式 `-6.72%` / `-7.75%`，GCC 10 / 14；非整机耗时）。
- `UIFont` 为 `(x&7)<=4` 的 12 px 中文完整字形增加两字直写快路径；`Files` 文本阅读器 UTF-8 探测按 4 字节对齐跳过 ASCII。
- `UI_SoftBar` 底栏分隔线改为按物理列最近取整（`0/43/85/128/171/213/256`，宽 `43/42/43/43/42/43`），并在按键按下时隐藏相邻分隔线。

### 4. 参数 / 极坐标绘图本地化与修复
- 中文模式下，参数和极坐标的预设、追踪、框选、统计和提示均随系统语言变化（`X(t)`、`Y(t)`、`R(t)` 与语法不翻译）。
- 框选第二点时 `F3` 与 `F5` 均执行放大；新增 13 B 十字像素底缓存避免整屏重绘；从参数图直切极坐标后按 `SYMB` 焦点回到 `R(t)`。
- 修复 `DEG` 模式下 `±45°` 负半径符号（如 `R(t)=-2, t=45°` 正确得到 `(-√2, -√2)`）。

### 5. `OSLoader R3` 维护界面重绘
- 全屏清除背景后显示 `ExistOS` / `USB EDB Maintenance` / `Use PC EDB tool` / `Progress on PC`（缺系统时 `No System Installed` / `Hold F3 for EDB`）。
- 将旧竖向插头改为**横向 USB-A 插头图标**（电缆、深色握柄、灰色金属头与两个浅孔），保留六帧入场动画与全部正常启动 / `F2` / `F3` / RTC / USB 行为。

### 6. 手册重写与仓库瘦身
- 全面重写 [USER_GUIDE.md](USER_GUIDE.md)，按任务路径重组为 `0`–`8` 章（五分钟上手 → 全局按键 → 桌面与 `Files` → `Calc` → 数据与绘图 → `Study Lab` → `MicroPython` → 示例/边界 → 备份/排查），消除旧版堆叠感。
- 清理仓库未引用的 `Image/42.png`（65 KB；连同 `v4.0` 已删旧库共瘦身约 14.7 MiB）。

---

## 二、累计里程碑对比（`v4.1` vs `v4.0` vs `v3.7.1`）

| 维度 | `v3.7.1` | `v4.0 Datum` | **`v4.1 Datum`** |
| :--- | :--- | :--- | :--- |
| **界面语言** | 仅英文 | 中/英零重启切换 + `/DATUM12.FNT` | 同 `v4.0` + 字库/阅读器快路径 |
| **自然输入** | 线性输入 | 堆叠分式、根式、方程直解 | **+ 自动增高/滚动、`F2` 分数回贴、光标优化** |
| **2D 绘图** | 英文界面 | 同 `v3.7.1` | **+ 参数/极坐标中文、框选/`R(t)`/`DEG` 负半径修复** |
| **`MATH` / 补全** | 312 项 / 43 示例 | 339 项 + 拼音 + 统一模板 | 同 `v4.0` |
| **`OSLoader`** | 旧竖向插头 + `QuickOff` | 沿用 `v3.7.1` | **`R3` 全屏清屏 + 横向 USB-A 插头**（保留 `QuickOff`） |
| **参考体积（GCC 10.3.1）** | `Sys`: `3,795,396 B` / `Ldr`: `101,456 B` | `Sys`: `3,909,008 B` / `Ldr`: `101,456 B` | **`Sys`: `3,915,392 B`** / **`Ldr`: `101,552 B`** |

---

## 三、升级与刷写指引

1. **先备份用户数据**：关机后按住 **`F2`** 开机进入 `USB MSC Mode`，备份 `/calc_vars.txt`、`/calc_history.txt`、`/history5.txt`、`/existos_config.json`（及 `.bak`），电脑安全弹出后按 `VIEWS` 退出。
2. **仅升级 `ExistOS.sys`（已有同工具链 `v3.5`–`v4.0` Loader）**：按住 **`F3`** 并重启进入 **`USB EDB Maintenance`**（`RO=0`），执行：
   ```bash
   ./edb -r -s -f ExistOS.sys 1984
   ```
3. **成对升级 `OSLoader R3` 或首次安装**：按 [README.md](README.md#42-从-hp-原厂固件首次安装linux--windows) **先刷 `OSLoader.sb`（`1408 b`，保持按住 `F3` 等重枚举），再刷 `ExistOS.sys`（`1984`）**。

---

# English Release Notes (`v4.1 Datum` — GPT + Gemini Refactored Edition)

> **Status**: `v4.1 Datum` (2026-12-20, **System + OSLoader milestone**) · **English / Simplified Chinese bilingual UI (English default)** · **USB charging OFF by default** · **Both System (`existos-v40-natural-r3-candidate`) and OSLoader (`existos-daily-loader-r3`) GCC 10.3.1 builds hardware-verified on HP 39gII** (GCC 14.2.1 verified offline).
>
> 📎 Docs: [**`USER_GUIDE.md`**](USER_GUIDE.md) · [**`USER_GUIDE_en.md`**](USER_GUIDE_en.md) · [**`docs/NATURAL_INPUT.en.md`**](docs/NATURAL_INPUT.en.md) · [**`docs/DEVICE_VALIDATION.md`**](docs/DEVICE_VALIDATION.md)

### What Changed from `v4.0` to `v4.1 Datum`
1. **Auto-growing Natural Input editor (`36→82→97 px`) & vertical scrolling**: Normal expressions remain compact (`36 px`, history visible above). Taller nested expressions grow automatically to `82 px` and up to `97 px` without shrinking math glyphs, scrolling with the cursor and collapsing back when shortened/undone/submitted (`SHIFT + F4` toggles pin vs. auto-fit).
2. **History `F2` exact-fraction recall**: Pasting simple exact fractions (`1/2`, negative fractions, `sqrt(2)/2`) from history in Natural mode inserts a native editable stacked fraction. Plain clipboard remains ASCII; `/` key stays division.
3. **Cursor & UI/font optimizations**: `RasterBatch` single-clip caret erasure and single-row scan in split equations (model instructions: `-4.84%`/`-5.61%` compact fraction, `-6.72%`/`-7.75%` radical, GCC 10/14). Added 2-word fast path for aligned 12 px CJK glyphs, word-aligned ASCII skip in UTF-8 TXT probing, and rounded `UI_SoftBar` dividers hidden next to pressed keys.
4. **Localized Parametric/Polar plots & fixes**: Presets, trace, box zoom, stats, and notices follow system language (`X(t)`, `Y(t)`, `R(t)` and syntax remain ASCII). Both `F3` and `F5` zoom at box corner 2; 13 B crosshair pixel cache; Param→Polar `SYMB` focuses `R(t)`; fixed `DEG` mode negative radius at `±45°`.
5. **`OSLoader R3` maintenance UI**: Full-screen clear with horizontal USB-A plug silhouette (cable, grip, gray head, two white holes) while keeping boot, `F2`/`F3`, RTC, LCD PIX, and USB behavior intact.
6. **Rewritten `USER_GUIDE.md` & cleanup**: Restructured the Chinese user guide into a crisp task-oriented manual (`0`–`8`) and removed unreferenced `Image/42.png` (~14.7 MiB total freed since `v3.7`).

### Reference Sizes (GCC 10.3.1)
- `ExistOS.sys`: **`3,915,392 B`** (`v4.0`: `3,909,008 B`; `v3.7.1`: `3,795,396 B`)
- `OSLoader.sb`: **`101,552 B`** (`v4.0`/`v3.7.1`: `101,456 B`)

### Upgrading
1. Back up `/calc_vars.txt`, `/calc_history.txt`, `/history5.txt`, `/existos_config.json` (and `.bak`) in `F2` USB MSC mode.
2. System-only upgrade (matching GCC 10.3.1 `v3.5`–`v4.0` Loader): hold **`F3`** to enter **`USB EDB Maintenance`** (`RO=0`), then run `./edb -r -s -f ExistOS.sys 1984`.
3. Paired `OSLoader R3` upgrade or first-time install: flash `OSLoader.sb` first (`1408 b`, keep `F3` held through re-enumeration), then `ExistOS.sys` (`1984`).
