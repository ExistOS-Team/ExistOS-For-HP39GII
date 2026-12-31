# 验收状态 / Validation Status

## ExistOS v5.1（Architecture R3 · `+A3` · `delivery/gcc14`）

| 检查项 / Check | 状态 / Status |
| --- | --- |
| 验证交付 / Verified delivery | `ExistOS-v5.0-Architecture-R3/delivery/gcc14` 已通过验证（`OSLoader.sb` `93,616 B`、`ExistOS.sys` `3,722,116 B`）；`gcc10/` 同步通过对照校验 / Verified `delivery/gcc14` pair; `gcc10/` verified in parallel |
| A3 双链自动核验 / A3 dual-chain audit | `verify_a3.py` 40 / 40 项通过（GCC 10 & GCC 14 各 20 项，`failures: []`）：覆盖启动/降频、死电池 5V 脱困、高 ESR/BO 锁恢复、临界低电跳过 FTL 同步、1-bit ECC 保护元数据、噪声 GPIO ON、`LCDIF` BO、非阻塞 UART、零 `DIGCTL` MMU 读、`TIMROT` 32,000 Hz、13 处冗余剔除、GPMI 冻结让出、`A2/A3/A11` 与 `Calc/Sheet` 关机路径 |
| A2 基线核验 / A2 baseline audit | `verify_a2.py` 双链 18 / 18 项通过（`failures: []`），含 `idle_5v_exempt`、`930 mV / 910 mV` 分界、`idle_save_fail_2nd_force` |
| 架构与效率模型 / Architecture R1 model | 同频 GCC 14.2.1：日常 / 留出 System+Pager −5.90% / −6.43%、RAM 缺页 −10.8% / −23.5%；Sheet 256 行统计 9.4×、Bode 切换 −68.0%、冷 Data 直达 5.39M → 76K、未改保存 −49.1%（模型计数不等同于实体机墙钟） |
| 宿主机回归测试 / Host regression | `sh tests/run.sh`（ASan / UBSan，含 `file_read_window`、`file_places`、`fit_selection`）全数通过 |
| 校验和 / Checksums | 详见 [V5.1-BUILDS.sha256](V5.1-BUILDS.sha256) 与 [发布说明](../RELEASE_NOTES.md)（USB 充电默认 `OFF`） |

相关文档：[发布说明](../RELEASE_NOTES.md) · [构建复现](BUILD.zh.md) · [安装与回退](INSTALL.zh.md) · [校验和](V5.1-BUILDS.sha256)

## 历史基线 / Historical Baselines

### ExistOS v5.0（Datum Sheet v8 · Refine R9 RC4）

- 双链 `ExistOS.sys` / `OSLoader.sb` 无缓存复建逐字节一致，`__vm_pool_start = 0x1c000`、`__HEAP_START = 0x76000`。
- 31 / 31 QA 门禁与电源/RTC 回归通过；22 张双语截图双链逐字节一致；R9 RC3 已通过实机验证。参考校验和见 [V5-BUILDS.sha256](V5-BUILDS.sha256)。

### 更早版本 / Earlier Releases

v3.x–v4.5 的校验表和实机记录保存在 Git 历史标签与对应提交中（如 `f91e55e` `v4.5 Datum`、`c4a463c` `v4.3 Datum`、`fe2c4cc` `v3.7.1`）。
