# ExistOS for HP 39gII `v4.3 Datum`（GPT + Gemini 重构版）更新说明

> **版本状态**：`v4.3 Datum`（2026-12-21，**System + OSLoader 成对维护里程碑** `existos-rtc-availability-r9`）· **简体中文 / English 双语界面（默认英文）** · **USB 充电默认关闭** · **GCC 10.3.1 成对镜像已通过 HP 39gII 实机验证**（GCC 14.2.1 完成离线双工具链全门禁对照）。
>
> 📎 配套文档：[**`USER_GUIDE.md`**（中文使用手册）](USER_GUIDE.md) · [**`USER_GUIDE_en.md`**](USER_GUIDE_en.md) · [**`docs/NATURAL_INPUT.zh.md`**](docs/NATURAL_INPUT.zh.md) · [**`docs/RTC_RECOVERY.md`**](docs/RTC_RECOVERY.md) · [**`docs/DEVICE_VALIDATION.md`**](docs/DEVICE_VALIDATION.md)

---

## 一、`v4.3 Datum` 核心修复（对比 `v4.2`，合入 R8 + R9）

### 1. OSLoader RTC 关机加固与防误重启（`stmp_rtc.c` / `stmp_power.c` / `ftl_service.c` / `start.c`）
- **关机前主域刷新与双重清理验证**：当 RTC 已判故障或寄存器忙（无待写 `NEW_REGS`）时，用户关机/重启前主动从模拟主域刷新一次影子（避免过期影子隐藏 `AUTO_RESTART`），并在清除 `OFFPOL` 后回读验证、最多重试两次；健康时钟仍保持 **0 µs / 0 写入**快速路径，紧急断电不增加回读。
- **全面覆盖唤醒与看门狗残留位**：`OFFPOL` 纳入 `BM_RTC_PERSISTENT0_ALARM_WAKE`（bit 7，`0x30016 → 0x30096`），开机清理与关机准备一并清除挂起的闹钟唤醒标志；若 `HW_RTC_CTRL.WATCHDOGEN` 已置位，关机前自动清除（正常机零额外写入）。
- **移除慢复制 `READ_LATE` 绕过 & `STALE_REGS` 兜底清理**：慢速模拟域复制（>10 ms）保持 `WAIT_COPY` 直到完成后照常清理 `OFFPOL`；`rtc_prepare_poweroff(true)` 若刷新超时但 `NEW_REGS == 0`，仍执行一次尽力而为的 `OFFPOL` 清理与有界 `NEW_REGS` 等待（`NEW_REGS != 0` 时绝不强写）。
- **ON 松键防抖加严至 ~25 ms**：用户关机确认松键由连续 3 次采样（~10 ms）提升至 6 次（~25 ms）并保留最终复查，减少关机松键抖动触发立即重启；同步紧凑 `.rtc_boot_bss` 与少量 CDC/FTL 日志，严格保持 GCC 10/14 OSLoader SRAM 边界（`__HEAP_START = 0x76000`）。

### 2. 自然书写模式退格与左右导航统一修复（`CalcNaturalEdit.h/.cpp` / `CalcApp.cpp`）
- **仅保护 2D 投影隐藏语法**：将 `naturalKey()` 对 `strchr("(),[]{}", left)` 的一刀切拦截替换为 `CalcNaturalEdit::protectedBackspace()`（与 `CalcNaturalView::Panel::shape()` 及 `MaxDepth = 5` 一一对应），**仅保护被 2D 投影实际隐藏的结构语法**（14 类投影调用的名称/括号/分隔逗号、分式包装括号与 `/`、分组幂 `^(...)`/`**(...)` 的隐藏符号）。
- **普通结构全面恢复可编辑**：矩阵 `[[1,2],[3,4]]`、列表 `[1,2,3]`、集合 `{1,2}`、普通括号、未匹配括号、普通多参函数（如 `gcd`、`round`、`solve`）、非投影重载（如 `abs([1,2])`、`binomial(n,p)`、`diff(x,x,y)`、`int("ff",16)`、`root(-8,3)`）、嵌套深度 ≥ 5 回退为原文本的内容、字符串与双行方程中的可见符号均可正常退格删除。
- **方向键不再误跳过可见 `(`**：移除 `linkedBoundary()` 对 `sqrt`/`abs` 的重复硬编码，修复左右方向键在 `abs([1,2])`、`abs(list[1,2])`、`abs(matrix[[1,2]])`、`abs(1,2)`、`sqrt(1,2)` 等非投影重载中错误跳过可见 `(` 的问题。

### 3. 仓库瘦身清理
- 清理 `Libs/src/{khicas,libtommath-0.39}` 中 92 个不参与 CMake 编译、未被任何源码 `#include` 的遗留 Casio/NumWorks 移植文件及旧平台构建脚本（保留 `LICENSE`、`README`、`stdstream`、`input_lexer.ll`、`input_parser.yy` 及全部头文件），再释放约 **5.72 MiB**（自 `v3.7` 累计瘦身约 **22.5 MiB**）。

---

## 二、累计里程碑对比（`v4.3` vs `v4.2` vs `v4.1` vs `v4.0` vs `v3.7.1`）

| 维度 | `v3.7.1` | `v4.0` / `v4.1 Datum` | `v4.2 Datum`（R7） | **`v4.3 Datum`（R9）** |
| :--- | :--- | :--- | :--- | :--- |
| **界面与本地化** | 仅英文 | 中/英 + 参数/极坐标中文 | Datum 弹窗统一、全双语、`SH+VARS` 30 项 | 保持 `v4.2` 全双语与弹窗契约 |
| **自然输入编辑** | 线性输入 | 堆叠分式/根式、自动增高、`F2` 回贴 | 同 `v4.1` | **精准 `protectedBackspace`（矩阵/列表/普通函数可自由退格）+ 修正非投影重载方向键** |
| **RTC 与防误重启** | 孤立秒 `QuickOff` | 沿用 `v3.7.1` | 异步 RTC、`~HH:MM` 会话时钟、故障不否决关机 | **+ 主域刷新与二次清位验证、`ALARM_WAKE`/`WATCHDOGEN` 清理、`STALE` 兜底、ON 松键 25 ms 防抖** |
| **低电冷启与关机** | 固定策略 | `OSLoader R3` USB-A 图标 | 冷启 1375 mV、`ΔV≥64 mV`、先降频居中关机、弱电 LCDIF 降频、4 次断电重试 | 保持 `v4.2` 全部低电/防卡死保护（Loader 体积更紧凑） |
| **参考体积（GCC 10.3.1）** | `Sys`: `3.80 MB` / `Ldr`: `101.5 KB` | `v4.1`: `3,915,392 B` / `101,552 B` | `3,932,592 B` / `101,616 B` | **`Sys`: `3,933,608 B`** / **`Ldr`: `101,552 B`** |

---

## 三、升级与刷写指引（务必成对刷写）

> **重要**：`v4.3 Datum` 同时包含 **OSLoader RTC 关机加固** 与 **System 自然输入编辑修复**，**请务必先刷 `OSLoader.sb` 再刷 `ExistOS.sys`**。

1. **备份用户数据**：关机后按住 **`F2`** 开机进入 `USB MSC Mode`，备份 `/calc_vars.*`、`/calc_history.*`、`/history5.*`、`/existos_config.*`，电脑安全弹出后按 `VIEWS` 退出。
2. **成对升级固件**：关机后按住 **`F3`** 开机进入 **`USB EDB Maintenance`**（`RO=0`）：
   ```bash
   # 1. 先刷 OSLoader.sb（命令期间请继续按住 F3，等待设备自动重枚举回 EDB）
   ./edb -r -s -f OSLoader.sb 1408 b
   # 2. 再刷配套 ExistOS.sys
   ./edb -r -s -f ExistOS.sys 1984
   ```
3. 首次从 HP 原厂固件安装详见 [README.md](README.md#42-从-hp-原厂固件首次安装linux--windows)。

---

# English Release Notes (`v4.3 Datum` — GPT + Gemini Refactored Edition)

> **Status**: `v4.3 Datum` (2026-12-21, **paired System + OSLoader maintenance milestone** `existos-rtc-availability-r9`) · **English / Simplified Chinese bilingual UI (English default)** · **USB charging OFF by default** · **GCC 10.3.1 paired build hardware-verified on HP 39gII** (GCC 14.2.1 verified offline).
>
> 📎 Docs: [**`USER_GUIDE_en.md`**](USER_GUIDE_en.md) · [**`USER_GUIDE.md`**](USER_GUIDE.md) · [**`docs/NATURAL_INPUT.en.md`**](docs/NATURAL_INPUT.en.md) · [**`docs/RTC_RECOVERY.md`**](docs/RTC_RECOVERY.md) · [**`docs/DEVICE_VALIDATION.md`**](docs/DEVICE_VALIDATION.md)

### What Changed from `v4.2` to `v4.3 Datum` (R8 + R9)
1. **OSLoader RTC shutdown hardening & anti-spurious-restart fixes (`stmp_rtc.c`, `stmp_power.c`, `ftl_service.c`, `start.c`)**:
   - **Master-domain refresh & verified double clear**: Before user power-off/reboot when RTC is marked failed or busy (with `NEW_REGS == 0`), refreshes the shadow from the analog master so stale shadows cannot hide `AUTO_RESTART`, clears `OFFPOL`, and verifies via readback up to twice; healthy clocks keep the **0 µs / 0 write** fast path.
   - **Complete wake & watchdog cleanup**: Adds `BM_RTC_PERSISTENT0_ALARM_WAKE` (bit 7, `0x30016 → 0x30096`) to `OFFPOL` for both boot and shutdown cleanup, and clears `HW_RTC_CTRL.WATCHDOGEN` if set (0 extra writes on healthy units).
   - **No `READ_LATE` bypass & `STALE_REGS` fallback**: Slow analog-domain copies (>10 ms) remain in `WAIT_COPY` and run normal `OFFPOL` cleanup once finished; if refresh times out while `NEW_REGS == 0`, `rtc_prepare_poweroff(true)` still performs a best-effort `OFFPOL` clear with bounded `NEW_REGS` wait (never writes when `NEW_REGS != 0`).
   - **Longer `ON` release debounce (~25 ms)**: Raises power-off key-release confirmation from 3 samples (~10 ms) to 6 samples (~25 ms) with final recheck, keeping all OSLoader SRAM bounds intact (`__HEAP_START = 0x76000`).
2. **Natural Input backspace & navigation unification (`CalcNaturalEdit.h/.cpp`, `CalcApp.cpp`)**:
   - **Protect only invisible 2D scaffolding**: Replaces blanket `strchr("(),[]{}", left)` blocking in `naturalKey()` with `CalcNaturalEdit::protectedBackspace()` mirroring `CalcNaturalView::Panel::shape()` and `MaxDepth = 5`. Visible commas, empty/ordinary/unmatched brackets in matrices (`[[1,2],[3,4]]`), lists (`[1,2,3]`), sets (`{1,2}`), ordinary functions (`gcd`, `round`, `solve`), literal overloads (`abs([1,2])`, `binomial(n,p)`, `diff(x,x,y)`, `int("ff",16)`, `root(-8,3)`), depth ≥ 5 raw fallbacks, strings, and 2-row equations now delete cleanly.
   - **Fixed arrow navigation on literal overloads**: Removes duplicated `sqrt`/`abs` fallbacks in `linkedBoundary()`, so Left/Right no longer skips the visible `(` in `abs([1,2])`, `abs(list[1,2])`, `abs(matrix[[1,2]])`, `abs(1,2)`, or `sqrt(1,2)`.
3. **Repository cleanup**:
   - Removed 92 uncompiled, unreferenced legacy Casio/NumWorks KhiCAS port sources and obsolete platform Makefiles/Perl scripts under `Libs/src/{khicas,libtommath-0.39}` (retaining `LICENSE`, `README`, `stdstream`, `input_lexer.ll`, `input_parser.yy`, and all headers), freeing **~5.72 MiB** more (**~22.5 MiB** total freed since `v3.7`).

### Reference Sizes (GCC 10.3.1)
- `ExistOS.sys`: **`3,933,608 B`** (`v4.2`: `3,932,592 B`; `v4.1`: `3,915,392 B`; `v4.0`: `3,909,008 B`; `v3.7.1`: `3,795,396 B`)
- `OSLoader.sb`: **`101,552 B`** (`v4.2`: `101,616 B`; `v4.1`: `101,552 B`; `v4.0`/`v3.7.1`: `101,456 B`)

### Upgrading (Flash as a Matched Pair)
1. Back up `/calc_vars.*`, `/calc_history.*`, `/history5.*`, `/existos_config.*` in `F2` USB MSC mode.
2. Hold **`F3`** to enter **`USB EDB Maintenance`** (`RO=0`), then flash **`OSLoader.sb` first** (`./edb -r -s -f OSLoader.sb 1408 b`, keep `F3` held through re-enumeration), followed by **`ExistOS.sys`** (`./edb -r -s -f ExistOS.sys 1984`).
