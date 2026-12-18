# HP 39gII · RTC BUSY 恢复与时钟显示修复（`v3.7` / `followup-gcc10`）

> **当前状态（`v3.7 EN Datum` · 2026-12-18）**：`/home/zzy/Documents/HP39gII/rtc-field-11/followup-gcc10`（`01-System-only/ExistOS.sys` 与 `02-Loader-optional/OSLoader.sb`）已通过真机核验，并在主线 `v3.7` 中合入 **System 时钟显示 / `F5 Clock` 同样本刷新修复** 与 **OSLoader 无复位 `LATE_COPY` RTC 恢复及诊断改进**。升级完整 `v3.7` 时建议成对刷写 `OSLoader.sb` 与 `ExistOS.sys`（USB 充电保持 `OFF`）。

---

## 一、现场症状与根因定位

早期版本中，部分设备偶发出现三个并存现象：
1. 桌面顶栏时间显示 `--:--`、`F6 Info` 显示 `RTC:BUSY S27/28:0/0 P0:-----`、`PRE:?????`，且 `SHIFT + ON` 拒绝断电；
2. `Calc` 顶栏与 `Study Lab` 工作台却在同样失效的 `UINT32_MAX`（`0xFFFFFFFF`）读数上直接格式化取模，误显示为 **`06:28`**，造成"时间似乎已恢复"的假象；
3. `F5 Set → Clock` 在轮询与重绘之间若恰好跨过一次瞬态 `BUSY`，可能出现只把秒数重绘为 `--` 的局部撕裂。

依据 [STMP3770 数据手册第 19 章](https://www.rockbox.org/wiki/pub/Main/DataSheets/STMP3770-ds-1-04.pdf#page=618) 与 [§34.4.10](https://www.rockbox.org/wiki/pub/Main/DataSheets/STMP3770-ds-1-04.pdf#page=1013)，模拟域保存秒数与持久配置，数字影子寄存器通过 `FORCE_UPDATE` / 硬件同步周期更新。

---

## 二、`v3.7` 实现方案与安全边界

### 1. System 侧修复（`UICore.cpp` / `CalcApp.cpp` / `DeskPaint.h`）
- **统一 `--:--` 占位**：在 `CalcApp.cpp`（`Calc` 顶栏及 `Guide` / `Desk` / `Paths` 弹窗刷新触发）、`DeskPaint.h`（Study Lab 顶栏）与 `UICore.cpp`（桌面及 `F5 Clock`）统一识别 `sec == UINT32_MAX`，显示 `--:--`（`Clock` 整行 `--:--:--`），彻底消除假时间 `06:28`。
- **`F5 Clock` 同样本防撕裂**：`drawSetClock()` 接收外层轮询取得的同一个 `cur_sec` 样本来同步决定刷新位掩码和绘制文本，避免判别为正常走秒后绘制时才重采样到 `BUSY` 导致局部变横线；无效秒数期间禁止误写入 `SECONDS`。

### 2. OSLoader 侧无复位恢复与诊断一致性（`stmp_rtc.c` / `rtc_up.h` / `vectors.c` / `start.c`）
- **取消启动期 `SFTRST` 复位，改用无复位 `LATE_COPY` 状态**（相对早期 `v3.6.1` `boot_reload()` 方案）：
  - 启动期（`boardInit()` 中 `rtc_begin_refresh()` 与 `portRTC_init()`）若主/影回读在 10 ms 内尚未完成且未门控/无待写，不触发 `BM_RTC_CTRL_SFTRST`（避免重启硬件毫秒计数器 `MILLISECONDS` 或干扰缓慢中的正常硬件传输），而是进入只读 `LATE_COPY` 等待状态；
  - 在 `rtc_after_panel()` 及后续 `rtc_check_seconds()` 中非阻塞检查复制完成，确认已有合法 `SRC | X32` 保留源后平滑过渡至秒数进度校验（3 s 内递增正常则恢复 `RUNNING`，否则保持 `ERR` / `BUSY`）；既保留真实模拟域秒数，也不写入推算值。
- **按寄存器 `SECONDS` 可用性（`rtc_seconds_available()`）**：
  - 仅检查 `HW_RTC_STAT` 中 `SECONDS` 对应的 bit 7（`0x80 << BP_RTC_STAT_NEW_REGS` 与 `0x80 << BP_RTC_STAT_STALE_REGS`）以及 `OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG`；
  - 当无关的 `PERSISTENT0..5` 等字段存在待写 `NEW` 时，只读快速 SWI `LL_FAST_SWI_RTC_GET_SEC` 与 `rtc_get_seconds()` 仍可立即无阻塞返回秒数；**写秒数及手动关机/重启屏障仍保留全寄存器同步检查**，不跳过未完成事务。
- **`SUPPRESS_COPY2ANALOG` 诊断一致**：`F6 Info`（`LL_RTC_DIAG`）在检测到 `BM_RTC_CTRL_SUPPRESS_COPY2ANALOG` 时与秒读、关机屏障一致报告 `LL_RTC_BUSY`。
- **手动关机 300 ms 同步预算**：`SHIFT + ON` / `ON + F6` 的 `rtc_sync_before_poweroff(true)` 允许最高 `RTC_WRITE_US`（300 ms）完成慢速回读与独立二次校验，紧急低电掉电路径保持短超时 `RTC_COPY_US`。

---

## 三、CDC 现场排查参考

在已有 Loader CDC 文本模式（14400 bps、DTR=1、RTS=0）发送单独 `getstatus`（不附换行）可读取 `STAT` / `CTRL` / `EARLY` 与 `PRE`：

| 字段 | 判读要点 |
| --- | --- |
| `EARLY` | 启动采样循环最后一次读取的 `RTC_STAT`；若时钟门未开未进循环则为 `0` |
| `STAT` | 位 `23–16` 为 `STALE`，位 `15–8` 为 `NEW`；各字节低至高为 `P0–P5`、`Alarm`、`Seconds`（如 `0x00800000` 为秒影子过期，`0x00000100` 为 `P0` 待写） |
| `CTRL` | 位 `31` 复位（`SFTRST`）、位 `30` 时钟门（`CLKGATE`）、位 `6` 写回抑制（`SUPPRESS_COPY2ANALOG`） |
| `PRE` | 记录调压前启动快照；有效恢复后即使早期 `PRE` 为问号，也可恢复正常读秒 |

---

## 四、验证与构建记录

- **`rtc-field-11/followup-gcc10`**：用户已于 2026-12-18 完成 HP 39gII 真机核验；附带的 `clock_ui_full_replay`、`f5_clock_replay`、`field` 与 192 组 `mode_rtc_matrix` ARM 模拟套全通过。
- **主线 `v3.7` 离线门禁**：已通过 GCC 10.3.1 与 GCC 14.2.1 双工具链洁净编译、`sh tests/run.sh`（Host ASan/UBSan + `x86-64-v3`）及 `tests/arm/rtc.py`（含 `LATE_COPY` 零复位恢复、24 组按寄存器 `NEW`/`STALE` 屏蔽、`SUPPRESS_COPY2ANALOG` BUSY、300 ms 关机同步预算及桌面交互测试）。
- **历史对照存档**：早期 `boot_reload` `v3.6.1` 参考包尺寸为 GCC 10.3.1 `OSLoader.sb` `101,344 B`（`f861e291...`）/ GCC 14.2.1 `99,392 B`（`d2e5f63c...`）；`v3.7` 统一发布版最新校验值见 [DEVICE_VALIDATION.md](DEVICE_VALIDATION.md#v37-device)。
