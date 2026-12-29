# 验收状态 / Validation Status

## ExistOS v5.0（Datum Sheet v8 · Refine R9 RC4）

| 检查项 / Check | 状态 / Status |
| --- | --- |
| GCC 10.3.1 / 14.2.1 无缓存复建 / Clean rebuild | 双链 `ExistOS.sys`、`sys.elf`、`rom.bin`、`rom.elf` 逐字节一致 / Byte-identical on both chains |
| OSLoader SRAM 物理布局 / SRAM parity | `__vm_pool_start = 0x1c000`、`__HEAP_START = 0x76000`，与 R8 一致 / Identical to R8 |
| 全量 QA 门禁 / QA gates | 31 / 31 通过 / Passed |
| 电源与 RTC 回归 / Power & RTC | `power_availability.py`、`power_modes.py`、`rtc.py`、`shutdown_hardening.py` 双链通过 / Passed on GCC 10 & 14 |
| 原生屏帧一致性 / Screen frames | 22 张双语截图（含 118 元素周期表及详情）GCC 10 与 GCC 14 逐字节一致 / All 22 frames match across GCC 10 & 14 |
| 实机验证 / Hardware validation | R9 RC3（供电与 RTC 故障防护）已通过 HP 39gII 实机验证；RC4 在此基础上仅含 UI 对齐、字符串与栈告警修复 / RC3 verified on real hardware; RC4 adds UI polish and local fixes |

相关文档：[发布说明](../RELEASE_NOTES.md) · [构建复现](BUILD.zh.md) · [安装与回退](INSTALL.zh.md) · [校验和](V5-BUILDS.sha256)

## 历史版本 / Earlier Releases

v3.x–v4.5 的校验表和实机记录保存在 Git 历史标签与对应提交中（如 `f91e55e` `v4.5 Datum`、`c4a463c` `v4.3 Datum`、`fe2c4cc` `v3.7.1`）。
