# HP 39gII · 当前实机基线与发布记录 / Current Hardware Baseline & Releases

> **当前发布：`v3.6.1 EN Datum`（2026-12-17，离线全门禁通过，待真机复验）** —— 在已通过实机验证的 `v3.6`（`hw-test-v36-r8/system-gcc10`）之上，整合 **`OSLoader` RTC BUSY 恢复修复**（[docs/RTC_RECOVERY.md](docs/RTC_RECOVERY.md)）与 **全系统性能优化**（`hw-test-v37-perf` 合入，零静态 RAM 增长）。USB 充电默认关闭（`EXISTOS_ENABLE_USB_CHARGING=OFF`）。[v3.6.1 更新说明](RELEASE_NOTES.md) · [使用手册](USER_GUIDE.md) · [User Guide](USER_GUIDE_en.md) · [实机验收记录](DEVICE_VALIDATION.md#r8-device)

---

## 2026-12-17 · `v3.6.1 EN Datum`（性能优化 + OSLoader RTC 修复）

- **OSLoader 变更**（对应独立参考包 `hw-test-v36-rtc-recovery`）：健康路径 `FORCE_UPDATE` 与外设初始化并行回读；启动超时且 `STALE` 持续/零待写时允许调度前单次受保护 RTC 数字侧复位（保模拟域秒数与原始 `PRE`）；运行时不复位，关机/重启允许一次额外回读重试；CDC `getstatus` 新增 `CTRL`/`EARLY`。参考 `OSLoader.sb`：GCC 10.3.1 `101,344 B`（`f861e291...`）、GCC 14.2.1 `99,392 B`（`d2e5f63c...`）。
- **System 变更**（对应独立参考包 `hw-test-v37-perf`）：整数±最简分数快路、2–4 阶整数/分数/混合行列式优化（−12.85% / −24.83% / −28.90%）、大整数 `bn_mp_toradix` 分块加速（−11.39%）、四曲线 2D Auto-Y 排序键复用、3D 点按/长按旋转优化、Files 近有序排序快路、双工具链 VROM 重排（GCC10 主模型总指令 −3.25%、读页 −1.83%）、`-z noexecstack` 与默认关闭的 `HP39_TIMING_CARD`。静态 RAM 零增长（GCC 10 `.data = 1,832 B / .bss = 63,960 B / __HEAP_START = 0x02016fb0`；GCC 14 `.data = 1,552 B / .bss = 64,152 B / __HEAP_START = 0x02017050`）。

---

## 2026-12-17 · `v3.6 EN Datum`（R8，实机已验证基线）

- **实机验证对象**：`hw-test-v36-r8/system-gcc10/ExistOS.sys`（搭配同工具链 GCC 10.3.1 配套 `OSLoader.sb`）
- **核心变更**：修复 Files 剪贴板在目录复制被拒及改名冲突后的残留状态；双槽配置（`/existos_config.json` / `.bak`）单槽暂读失败不覆写较新有效槽，故障恢复后自动合并本次编辑字段写入另一槽；Calc/SYMB `Wrap` 选区去除四角短横线；完整保留 v3.6 Datum 灰阶界面、312 项 MATH 目录与 91 个原生 Giac 单位、64 条扩容历史、Files `VARS → 1–6` 管理、128 B 书签文本预览、Apps `SHIFT + 7/4/1/0` 直达及全系统 `SHIFT + (` / `SHIFT + )` 键帽复制粘贴。
- **门禁**：GCC 10.3.1 / 14.2.1 双工具链零警告洁净编译，USB 充电关闭；全量宿主机 ASan/UBSan 回归及 ARM926 **366/366** 通过；静态 RAM 零增长（GCC 10 `.data = 1,832 B / .bss = 63,960 B / __HEAP_START = 0x02016fb0`；GCC 14 `.data = 1,552 B / .bss = 64,152 B / __HEAP_START = 0x02017050`）。

| 镜像（`v3.6` R8） | 字节 | SHA-256 | 状态 |
| --- | ---: | --- | --- |
| **`system-gcc10/ExistOS.sys`** | 3,783,172 | `9713e30999240c9a0faa253d98ce6a3fed264e7d89975f9cc6d2a38070d3a79c` | **HP 39gII 真机已实测** |
| `system-gcc14/ExistOS.sys` | 3,835,688 | `31dd0eac46d5a7c04a108cb598f7e430bb192671e40866addfd27beb159fee24` | 双工具链离线全门禁对照 |

> **说明**：`F6 Info` 的版本字样由同代多个构建共用，区分镜像请以完整 SHA-256 为准。仅升级 System 时必须与机内已刷入的 Loader 工具链一致；不确定机内 Loader 版本或首次安装时，请从 [GitHub Releases](../../releases) 成对刷写本版 `OSLoader.sb` 与 `ExistOS.sys`。

---

## 历史实机验证基线摘要

| 日期 | 版本 / 里程碑 | 实机验证镜像（GCC 10.3.1） | SHA-256（前 16 位） | 详细记录 |
| --- | --- | --- | --- | --- |
| **2026-12-17** | **`v3.6` R8 EN Datum** | `ExistOS.sys`（3,783,172 B） | `9713e30999240c9a` | [docs/RELEASE36_R8.md](docs/RELEASE36_R8.md) · [实机记录](DEVICE_VALIDATION.md#r8-device) |
| 2026-12-17 | `v3.6` R7 EN Datum | `ExistOS.sys`（3,782,148 B） | `9ecaad14a566d711` | [docs/RELEASE36_R7.md](docs/RELEASE36_R7.md) · [实机记录](DEVICE_VALIDATION.md#r7-device) |
| 2026-12-17 | `v3.6` R2 EN Datum | `ExistOS.sys`（3,765,964 B） | `9d91ee028014c4ca` | [docs/RELEASE36_R2.md](docs/RELEASE36_R2.md) · [实机记录](DEVICE_VALIDATION.md#r2-device) |
| 2026-12-16 | `v3.5`（Phase 1A–5 + `d-wide-1a`） | `OSLoader.sb`（100,864 B）+ `ExistOS.sys`（3,745,812 B） | `ce807f809983b2c0` / `59ac71f33136ce3c` | [实机记录](DEVICE_VALIDATION.md#v35-candidate-20261216) |
| 2026-12-16 | `v3.5` 早期合集（`d-wide`） | `OSLoader.sb`（100,144 B）+ `ExistOS.sys`（3,730,668 B） | `c491218f5c369be3` / `ed2d0a00c88972d0` | [实机记录](DEVICE_VALIDATION.md#hw-merged-20261216) |
| 2026-12-15 | `v3.0+` 均衡 VROM + `full64` Loader | `OSLoader.sb`（100,544 B）+ `ExistOS.sys`（3,599,556 B） | `31587509cfbaf91f` / `2b6d838b398be316` | [实机记录](DEVICE_VALIDATION.md#hw-merged-20261215) |
| 2026-12-13 | `v3.0`（MicroPython + 3D Plot） | `OSLoader.sb`（101,008 B）+ `ExistOS.sys`（3,619,644 B） | `b6b63a62968a3d7c` / `da6fac3c4648863c` | 已归档 |

- v3.6 各次迭代的详细核对与回退表（R1–R8）归档于 [`docs/RELEASE36*.md`](docs/)；硬件验证与性能测量详见 [DEVICE_VALIDATION.md](DEVICE_VALIDATION.md) 与 [PERFORMANCE_RESULTS.md](PERFORMANCE_RESULTS.md)。
