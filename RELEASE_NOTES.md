# ExistOS for HP 39gII `v4.2 Datum`（GPT + Gemini 重构版）更新说明

> **版本状态**：`v4.2 Datum`（2026-12-20，**System + OSLoader 成对里程碑** `existos-rtc-availability-r7`）· **简体中文 / English 双语界面（默认英文）** · **USB 充电默认关闭** · **GCC 10.3.1 成对镜像已通过 HP 39gII 实机验证**（GCC 14.2.1 完成离线双工具链全门禁对照）。
>
> 📎 配套文档：[**`USER_GUIDE.md`**（重点精修中文手册）](USER_GUIDE.md) · [**`USER_GUIDE_en.md`**](USER_GUIDE_en.md) · [**`docs/NATURAL_INPUT.zh.md`**](docs/NATURAL_INPUT.zh.md) · [**`docs/RTC_RECOVERY.md`**](docs/RTC_RECOVERY.md) · [**`docs/DEVICE_VALIDATION.md`**](docs/DEVICE_VALIDATION.md)

---

## 一、`v4.2 Datum` 核心修复与增强（对比 `v4.1`）

### 1. 低电 / 高内阻电池冷启与关机防卡死全链路护航（需成对升级 Loader + System）
- **关机先降频、仅刷居中弹窗**（`UICore.cpp`）：`performShutdown()` 入口立即执行 `ll_cpu_slowdown_enable(2)`，去掉不必要的全屏清白 DMA 刷新，改为仅重绘居中 `224×72` 关机卡，大幅降低单节/低电电池关机瞬间的峰值电流；退出或取消时安全恢复原省电档位。
- **冷启 `VDDD` 封顶 1375 mV 与压降 ΔV 识别**（`stmp_power.c` / `stmp_lcdif.c` / `start.c`）：电池冷启将初始 `VDDD` 封顶 1375 mV（USB 5V 仍直上 1475 mV），通过带载压降 `ΔV ≥ 64 mV` 识别静置虚高/高内阻电池并自动转保守 LCD 时序与降档锁定（`<1180 mV` 锁入 `LOW` 且阻止反弹，接入 USB 5V 自动解除）；全速解锁推迟到首帧同步刷屏（`EVT_UI_READY`）之后，健康电池零固定等待。
- **弱电大面积 LCDIF 刷屏降频与实时欠压退避**（`stmp_clkctrl.c` / `stmp_lcdif.c`）：非 USB 弱电/高内阻/`<1260 mV` 条件下，`>=16` 行刷新自动将 `DIV_CPU` 限至 `3`（刷完恢复；健康电池与 USB 5V 零额外寄存器写入、零开销）；条带发送遇实时 BO 自动退避至 `DIV=4` 并短暂让出总线；`LCDIF_WaitIdleFast()` 增加百万次轮询上限兜底。
- **消除底层寄存器竞态与有界超时**（`start.c` / `stmp_clkctrl.c` / `stmp_gpmi.c` / `mtd_up.c` / `FTL_up.c` / `board_up.c`）：
  - `waitIRQ()` 改为原子 `HW_CLKCTRL_CPU_SET/CLR`；`HW_CLKCTRL_FRAC` 严格按字节读写（避免触发无关 PFD / GPMI 毛刺）；
  - 欠压中断 ISR 无条件屏蔽直至冷却期恢复，首次欠压直拉 `DIV=3`、二次拉 `DIV=4`；冷启双采样 `<860 mV`（无 USB）直接保护断电，运行中 10 Hz 监测连续 300 ms `<900 mV` 主动安全断电；
  - `driverWaitTrueF/FalseF` 改用 `DIGCTL` 微秒计数与 RTC 解耦；MTD 失败重试收敛为有界短等待；LLAPI 单页读写与 FTL 同步增加有界队列/等待上限（250 ms / 5000 ms）；
  - 硬件 `POWER_RESET.PWD` 断电最多重试 4 次（首次成功零新增延时），失败时恢复中断与频率并返回桌面给出明确提示（区分 USB、松开 ON、存储同步、最终同步与断电失败）；极端卡屏仍可按 **`ON + F3`** 走 Loader 直接关机。

### 2. RTC 故障可用性与 `~HH:MM` 会话时钟
- **异步非阻塞 RTC 启动**：启动期 RTC 刷新改为分步非阻塞，坏时钟不再拖慢开机显示就绪；保留无复位 `LATE_COPY` 与原始 `F6 Info` 诊断。
- **坏 RTC 绝不否决关机与重启**：保留存储同步与 USB/ON 屏障，时钟停走/过期不再阻塞 `SHIFT + ON` 关机或重启。
- **`~HH:MM` 会话时钟与独立节拍**：硬件秒不可读或停走约 3.5 秒后，桌面、`Calc`、补全和 `Study Lab` 自动提供带 `~` 前缀的本次开机时间（可在 `F5 Set → Clock` 临时校准，不写坏 RTC）；低电监控与空闲自动关机改用独立系统节拍，不再受 RTC 停走影响。

### 3. Datum 弹窗统一与全应用双语本地化
- **共享弹窗行密度契约**（[DATUM_DIALOGS.zh.md](docs/DATUM_DIALOGS.zh.md)）：`MATH` 与 `SHIFT + F6` 补全共用“5 条结果 + 独立释义行”工作卡；`SHIFT + VARS`（符号/单位）每页扩至 **6×5 = 30 项**；`CAS`/`常用`/设置/`VARS`/键位帮助统一行轨与局部重绘。
- **全链路双语本地化**（[DATUM_LOCALE.zh.md](docs/DATUM_LOCALE.zh.md)）：补齐 Python（列表、范例说明、异常标题、输入/超量提示）、统计/检验、Files、3D 曲面与关机提示的双语一致，同时严格保持用户源码、文件名、表达式输出与原始 traceback 原样不变。
- **配置加载加速**：启动期为配置键建立临时偏移索引，减少双槽配置解析指令数（保留多代选择与损坏回退语义）。

### 4. 使用手册精修与仓库进一步瘦身
- 精修 [USER_GUIDE.md](USER_GUIDE.md)（新增“30 秒抓重点”速查与 `v4.2` 关机提示对照表），并同步 [USER_GUIDE_en.md](USER_GUIDE_en.md)。
- 移除未引用的 `Image/43.png` 以及 `Libs/src/{khicas,libtommath-0.39}` 中无用的上游历史文档、CVS 目录、测试日志与旧位图（再释放约 **2.1 MiB**，自 `v3.7` 累计清理约 **16.8 MiB**）。

---

## 二、累计里程碑对比（`v4.2` vs `v4.1` vs `v4.0` vs `v3.7.1`）

| 维度 | `v3.7.1` | `v4.0 Datum` | `v4.1 Datum` | **`v4.2 Datum`（R7）** |
| :--- | :--- | :--- | :--- | :--- |
| **界面与本地化** | 仅英文 | 中/英切换 + `/DATUM12.FNT` | + 参数/极坐标中文 | **+ Datum 弹窗统一、Python/统计/3D 全双语、`SH+VARS` 30 项** |
| **自然输入** | 线性输入 | 堆叠分式/根式/方程直解 | + 自动增高、`F2` 分数回贴 | 同 `v4.1` |
| **RTC 与时钟** | 孤立秒 `QuickOff` | 沿用 `v3.7.1` | 沿用 `v3.7.1` | **异步 RTC、`~HH:MM` 会话时钟、故障不否决关机** |
| **电源与关机** | 固定策略 | 沿用 `v3.7.1` | `OSLoader R3` USB-A 图标 | **冷启 1375 mV 封顶、`ΔV≥64 mV` 高内阻、先降频居中关机、弱电 LCDIF 降频、有界超时与 4 次重试** |
| **参考体积（GCC 10.3.1）** | `Sys`: `3.80 MB` / `Ldr`: `101.5 KB` | `Sys`: `3,909,008 B` / `Ldr`: `101,456 B` | `Sys`: `3,915,392 B` / `Ldr`: `101,552 B` | **`Sys`: `3,932,592 B`** / **`Ldr`: `101,616 B`** |

---

## 三、升级与刷写指引（务必成对刷写）

> **重要**：`v4.2 Datum` 的低电冷启保护、LCDIF 弱电降频、有界 FTL/MTD 超时、异步 RTC 与防卡死断电修复均依赖新版 `OSLoader.sb`，**请务必先刷 `OSLoader.sb` 再刷 `ExistOS.sys`**。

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

# English Release Notes (`v4.2 Datum` — GPT + Gemini Refactored Edition)

> **Status**: `v4.2 Datum` (2026-12-20, **paired System + OSLoader milestone** `existos-rtc-availability-r7`) · **English / Simplified Chinese bilingual UI (English default)** · **USB charging OFF by default** · **GCC 10.3.1 paired build hardware-verified on HP 39gII** (GCC 14.2.1 verified offline).
>
> 📎 Docs: [**`USER_GUIDE_en.md`**](USER_GUIDE_en.md) · [**`USER_GUIDE.md`**](USER_GUIDE.md) · [**`docs/NATURAL_INPUT.en.md`**](docs/NATURAL_INPUT.en.md) · [**`docs/RTC_RECOVERY.md`**](docs/RTC_RECOVERY.md) · [**`docs/DEVICE_VALIDATION.md`**](docs/DEVICE_VALIDATION.md)

### What Changed from `v4.1` to `v4.2 Datum`
1. **End-to-end low-battery / high-ESR cold-boot & anti-hang shutdown protection (paired Loader + System)**:
   - **Throttle-first centered shutdown modal**: `performShutdown()` drops CPU frequency (`ll_cpu_slowdown_enable(2)`) *before* painting only the centered `224×72` shutdown card (no full-screen white DMA surge).
   - **Cold-boot `VDDD` cap & high-ESR sag detection**: Caps battery cold-boot `VDDD` at `1375 mV` (USB 5V stays `1475 mV`), detects rested/high-ESR sag (`ΔV >= 64 mV`) to engage conservative LCD timing and `MID`/`LOW` lock (`<1180 mV` locks `LOW` until USB 5V), and defers full-speed unlock until after the first UI frame (`EVT_UI_READY`; zero fixed delay on healthy batteries).
   - **Weak-battery LCDIF flush throttling & real-time BO backoff**: Large `>=16`-row flushes throttle `DIV_CPU` to `3` on weak/high-ESR/`<1260 mV` batteries (zero `CLKCTRL` writes / zero overhead on healthy cells or USB 5V), back off to `DIV=4` + `vTaskDelay(1)` on live BO, and guard `LCDIF_WaitIdleFast()` with a 1M-poll cap.
   - **Race fixes & bounded timeouts**: Atomic `waitIRQ` (`HW_CLKCTRL_CPU_SET/CLR`), byte-only `HW_CLKCTRL_FRAC` access, unconditional brownout IRQ masking (`DIV=3/4` escalation), cold-boot `<860 mV` & active 300 ms `<900 mV` undervoltage cutoffs, `DIGCTL`-based driver waits, bounded MTD/LLAPI/FTL timeouts (250 ms / 5000 ms), and up to 4 hardware `POWER_RESET.PWD` retries with clean rollback notices (`ON + F3` direct Loader shutdown fallback).
2. **RTC fault availability & `~HH:MM` session clock**: Non-blocking async RTC boot; failing/stopped RTC never vetoes `SHIFT + ON` power-off or reboot; after ~3.5 s without advancing seconds, top bars provide an editable `~HH:MM` session clock without writing to a broken RTC; Auto Off and low-battery monitoring run on the monotonic system tick.
3. **Datum dialog unification, full localization & config indexing**: Unified 5-row + footer cards for `MATH` and `SHIFT + F6`; `SHIFT + VARS` expanded to **6×5 = 30 items/page**; end-to-end Chinese/English localization across Python, Stats, Files, and 3D (preserving user code, filenames, and raw tracebacks); temporary boot-time config key index.
4. **Refined User Guide & repo cleanup**: Refined `USER_GUIDE.md` (with a 30-second quick-reference table and `v4.2` shutdown notice table), synced `USER_GUIDE_en.md`, and removed unreferenced `Image/43.png` plus obsolete upstream `Libs/src/{khicas,libtommath-0.39}` docs/CVS/bitmaps (~2.1 MiB freed; ~16.8 MiB total freed since `v3.7`).

### Reference Sizes (GCC 10.3.1)
- `ExistOS.sys`: **`3,932,592 B`** (`v4.1`: `3,915,392 B`; `v4.0`: `3,909,008 B`; `v3.7.1`: `3,795,396 B`)
- `OSLoader.sb`: **`101,616 B`** (`v4.1`: `101,552 B`; `v4.0`/`v3.7.1`: `101,456 B`)

### Upgrading (Flash as a Matched Pair)
1. Back up `/calc_vars.*`, `/calc_history.*`, `/history5.*`, `/existos_config.*` in `F2` USB MSC mode.
2. Hold **`F3`** to enter **`USB EDB Maintenance`** (`RO=0`), then flash **`OSLoader.sb` first** (`./edb -r -s -f OSLoader.sb 1408 b`, keep `F3` held through re-enumeration), followed by **`ExistOS.sys`** (`./edb -r -s -f ExistOS.sys 1984`).
