# HP 39gII · RTC 可用性、会话时钟与安全关机加固（`v3.7` → `v4.3`）

## 当前主线

- 启动只在 RTC 已就绪时读取可选快照，保留调压前的欠压采样。RTC 刷新和走秒验证与启动并行。首次无法确认走时或时钟停摆时，系统使用独立节拍计时。每次启动都重新尝试硬件时钟，不写入永久故障标志。
- 主动关机仍检查存储同步、键盘 ON 和芯片 PSWITCH。检测到 USB 主机、磁盘导出或两路一致的供电信号时仍拦截关机。只有信号含糊时才用 LRADC 通道 5 复核 VDD5V，连续三次转换成功且读数低于 512 才可忽略持续的孤立信号。测量超时、锁超时和新增 USB 信号都不能放行。临界电量应急路径不增加 ADC 等待。
- F6 只提示会话时钟，保留旧版 System 的诊断调用兼容性。主线不使用试验固件的 PERSISTENT5 请求标记、上电自动补关、强制会话时钟或 D/U 码。不能由此保证发生硬件异常唤醒的机器能保持关机。
- `tests/arm/power_availability.py` 用模拟寄存器验证链接后的 ARM 固件。实机待测项目包括 USB 插拔和磁盘导出、关机电流、低电唤醒和 RTC 跨关机计时。

## 历史版本记录

> **历史基线（`v4.3 Datum` · `existos-rtc-availability-r9` · 2026-12-21，GCC 10.3.1 已实机验证）**：在 `v4.2`（R1–R7）异步 RTC、`~HH:MM` 会话时钟与低电/高内阻全链路保护基础上，`v4.3`（合入 R8 + R9）进一步强化了 **OSLoader 关机前 RTC 策略清理与防松键抖动误重启**：`OFFPOL` 纳入 `ALARM_WAKE`（bit 7，`0x30096`）、关机前自动清除置位的 `WATCHDOGEN`、移除慢速复制 `READ_LATE` 绕过、对故障/忙 RTC 先刷新主域并最多两次回读清除、`STALE` 超时且 `NEW_REGS == 0` 时执行尽力而为兜底清理，以及将 `ON` 松键确认由 ~10 ms 提高至 ~25 ms（健康机保持 0 µs / 0 写入快速路径）。升级 `v4.3` 须**成对**刷写 `OSLoader.sb` 与 `ExistOS.sys`（USB 充电保持 `OFF`）。

---

## 零、`v4.2` → `v4.3 Datum`（R1–R9）新增演进摘要

0. **RTC 关机策略彻底清理与防误重启加固（`v4.3` · R8–R9）**：
   - `OFFPOL` 纳入 `BM_RTC_PERSISTENT0_ALARM_WAKE`（bit 7，`0x30016 → 0x30096`），开机清理与关机准备一并清除挂起的闹钟唤醒标志；若 `HW_RTC_CTRL.WATCHDOGEN` 已置位，关机前自动清除（正常机零额外写入）。
   - 移除慢复制 `READ_LATE` 绕过分支，慢速模拟域复制（>10 ms）保持 `WAIT_COPY` 直到完成后照常清理 `OFFPOL`。
   - 用户关机/重启（`rtc_prepare_poweroff(true)`）遇到已判故障或寄存器忙（无待写 `NEW_REGS`）的 RTC 时，主动刷新主域影子并回读验证清理结果（最多重试两次）；若刷新超时但 `NEW_REGS == 0`，仍执行一次尽力而为的 `OFFPOL` 清理与有界 `NEW_REGS` 等待（`NEW_REGS != 0` 时绝不强写，健康机维持 0 µs / 0 写入快速路径）。
   - `portBoardPowerOffUser()` 的 `ON` 松键去抖由连续 3 次（~10 ms）增至 6 次（~25 ms）并保留最后复查；紧凑化 `.rtc_boot_bss` 与少量调试日志，保持双工具链 SRAM 边界（`__HEAP_START = 0x76000`）。

1. **异步 RTC 启动与 `~HH:MM` 会话时钟（R1–R3）**：
   - 启动期 RTC 事务改为分步非阻塞，慢时钟或停振不再阻塞 LCD 与桌面就绪；保留无复位 `LATE_COPY` 与 `F6 Info` 原始诊断。
   - 读秒不可用或有效读数停止推进约 3.5 s 后，`UIClock.h` / `UICore.cpp` 为桌面、`Calc`、补全和 `Study Lab` 提供带 `~` 前缀的会话时钟（`F5 Set → Clock` 可调临时时间，不写故障 RTC、不冒充文件日期）。
   - 桌面、`Calc`、Python 与 3D 改用独立系统节拍检测低电与空闲自动关机；时钟故障、忙或停走不再否决 `SHIFT + ON` 正常关机或重启（前提仍是存储同步成功、无 USB/VBUS 且松开 `ON`）。
2. **消除关机竞态、有界超时与 4 次断电重试（R4–R5）**：
   - `waitIRQ()` 改为原子 `HW_CLKCTRL_CPU_SET/CLR`；`HW_CLKCTRL_FRAC` 严格按字节访问避免 GPMI/IOFRAC 毛刺；欠压中断无条件屏蔽至冷却期恢复；`driverWaitTrueF/FalseF` 改用 `DIGCTL` 微秒计数与 RTC 解耦。
   - MTD 失败重试收敛至 `retry_cnt=2`（500 ms）；LLAPI 单页读写与 FTL 同步增加有界队列/等待上限（入队 250 ms、执行 5000 ms），主动关机同步失败绝不强断电；`POWER_RESET.PWD` 最多重试 4 次（首次成功零新增延时），失败时恢复中断掩码、频率与互斥状态并给出明确桌面提示。
3. **低电 / 高内阻冷启与关机刷屏护航（R6–R7）**：
   - 电池冷启将 `VDDD` 封顶 1375 mV，通过带载压降 `ΔV ≥ 64 mV` 识别静置虚高/高内阻电池并锁定保守 LCD 时序与降档（`<1180 mV` 锁 `LOW` 且阻止反弹，接入 USB 5V 解除），全速解锁推迟至首帧同步刷屏（`EVT_UI_READY`）之后，健康电池零固定等待。
   - `performShutdown()` 先 `ll_cpu_slowdown_enable(2)` 再仅刷居中 `224×72` 弹窗（去掉全屏刷白电流尖峰）；弱电/高内阻/`<1260 mV` 下 `>=16` 行 LCDIF 刷屏自动降频至 `DIV=3`（遇实时 BO 退避 `DIV=4` + `vTaskDelay(1)`；健康电池与 USB 5V 零开销）；`LCDIF_WaitIdleFast()` 增加 100 万次轮询兜底；冷启 `<860 mV` 双采样与运行期连续 300 ms `<900 mV` 主动安全断电；屏幕无响应时保留 **`ON + F3`** Loader 直接关机通道。

---

## 一、`v3.7` / `v3.7.1` 历史背景与根因定位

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

### 3. `v3.7.1` 新增安全增强（`panel_retry` + 断电抑制复核 + `QuickOff`）
- **面板初始化后一次性 `panel_retry` 补救（`stmp_rtc.c`）**：若启动期 `portRTC_init()` 因前置写操作、门控或 `SUPPRESS_COPY2ANALOG` 超出预算未能发起 `issue_refresh()`，仅标记 `panel_retry = true`；在 LCD 初始化后、`DISP_READY` 前由 `rtc_after_panel()` 关中断复查一次 `rtc_cut_ready()`，仅当完全干净时补发一次 `FORCE_UPDATE` 进入 `LATE_COPY`（无周期重试、不猜写时间）。
- **断电/重启最终 `SUPPRESS_COPY2ANALOG` 复核**：`rtc_cut_ready()` 统一要求 `!(HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) && !(HW_RTC_STAT_RD() & BUSY)`，阻止松键间隙出现的写回抑制绕过最终关中断屏障。
- **桌面 `SHIFT + ON` 无时钟快速关机（`QuickOff`，`LL_SWI_PWR_CLOCKLESS` `0xee36`）**：
  - 仅在桌面显式按 `SHIFT + ON` 且常规 `ll_power_off()` 判定 `LL_PWR_CLOCKLESS_AVAILABLE`（`-4`）时，屏幕短显 **`Clock unavailable. / Turning off...`** 约 `600 ms` 后调用 `portBoardPowerOffClockless()`（无需再按 `ENTER`）；
  - `rtc_clockless_ready()` 与 `clockless_ok()` 仅在满足以下全部条件时放行：① 无 `OFF` / `SUPPRESS_COPY2ANALOG`；② `HW_RTC_STAT & BUSY == (0x80 << BP_RTC_STAT_STALE_REGS)`（`NEW` 全零，仅 `SECONDS` 影子 `STALE`，`P0` 影子有效）；③ `P0` 不含 `WAKE | X24 | ALARM_EN | ALARM_WAKE_EN`；④ `usb_service_is_active()` 为假且 `HW_POWER_STS` 无 VBUS/5V；⑤ `board_safe_ftl_sync()` 成功且 `ON` 已稳定松开；⑥ 关中断后再次复核。不触碰 RTC 影子，不保证下次开机保时；若条件变化则返回并短显 **`RTC check failed. / Still on`**（`900 ms`），`FTL` 失败返回 `LL_PWR_CLOCKLESS_FTL_ERROR`（`-5`）。自动关机、重启与欠压路径均保持常规严格策略。

---

## 三、旧版 CDC 现场排查参考

当前主线已移除下述原始 RTC 状态输出。旧版在 Loader CDC 文本模式（14400 bps、DTR=1、RTS=0）发送单独 `getstatus`（不附换行）可读取 `STAT` / `CTRL` / `EARLY` 与 `PRE`：

| 字段 | 判读要点 |
| --- | --- |
| `EARLY` | 启动采样循环最后一次读取的 `RTC_STAT`；若时钟门未开未进循环则为 `0` |
| `STAT` | 位 `23–16` 为 `STALE`，位 `15–8` 为 `NEW`；各字节低至高为 `P0–P5`、`Alarm`、`Seconds`（如 `0x00800000` 为秒影子过期，`0x00000100` 为 `P0` 待写） |
| `CTRL` | 位 `31` 复位（`SFTRST`）、位 `30` 时钟门（`CLKGATE`）、位 `6` 写回抑制（`SUPPRESS_COPY2ANALOG`） |
| `PRE` | 记录调压前启动快照；有效恢复后即使早期 `PRE` 为问号，也可恢复正常读秒 |

---

## 四、验证与构建记录

- **`rtc-field-11/followup-gcc10`**：用户已于 2026-12-18 完成 HP 39gII 真机核验；附带的 `clock_ui_full_replay`、`f5_clock_replay`、`field` 与 192 组 `mode_rtc_matrix` ARM 模拟套全通过。
- **`v3.7.1` 主线离线全门禁**：已通过 GCC 10.3.1 与 GCC 14.2.1 双工具链洁净编译、`sh tests/run.sh`（Host ASan/UBSan + `x86-64-v3`）、`tests/arm/rtc.py`、192 组功耗/RTC 矩阵（`matrix-b21.py`）、`replay-b21.py`、`replay-boot.py`、`replay-clockless.py`、`replay-swi.py` 与 `replay-quickoff.py`（600 ms / 900 ms 真实按键回放）。
- **历史对照存档**：早期 `boot_reload` `v3.6.1` 参考包尺寸为 GCC 10.3.1 `OSLoader.sb` `101,344 B`（`f861e291...`）/ GCC 14.2.1 `99,392 B`（`d2e5f63c...`）；`v3.7.1` 与 `v3.7` 统一发布校验值见 [DEVICE_VALIDATION.md](DEVICE_VALIDATION.md#v371-device)。
