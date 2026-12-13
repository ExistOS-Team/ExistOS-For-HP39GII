# HP 39gII · 当前发布版 / Current Release (`v3.0` / `opt37`)

**`v3.0`（内部候选 `opt37`）· 2026-12-13 · 英文界面 · USB 充电关闭。** 本版汇总 MicroPython 1.28.0、独立 3D 曲面绘图、四曲线 2D 绘图与 9 项分析、列表统计/箱线图、复合根式/矩阵/列表 `F<>D` 预览、`SHIFT + F2` 括号配对跳转、∞ 与小号上下标修复及低电自适应 DVFS；**已通过双工具链 ARM926 模拟、宿主机回归与 HP 39gII 实机检测，运行效果良好。**

| 本机目录（被 Git 忽略） | OSLoader.sb | ExistOS.sys | 系统符号 |
|---|---:|---:|---|
| `build/dot-opt37/gcc10/`（10.3.1，首选对照） | 101,008 B | 3,619,644 B | `6c81a0b7` |
| `build/dot-opt37/gcc14/`（14.2.1） | 99,216 B | 3,668,552 B | `7e39e86d` |

旧版 `build/dot-opt34..36/` 已清理，当前实机验收配对固件位于 `build/dot-opt37/`，同一目录内成对刷写、不混搭工具链。[v3.0 更新说明](RELEASE_NOTES.md) · [使用手册](USER_GUIDE.md) · [User Guide](USER_GUIDE_en.md) · [安装与编译](README.md) · [English README](README_en.md) · [交接与架构](HANDOFF.md)

```text
da6fac3c4648863c3fe6352329fecf75eb9bc186ee05b536057eec3f095dea5a  gcc10/ExistOS.sys
b6b63a62968a3d7ccd343107597f1ad5af7c90ebe3b6b3110ab688a276901eb6  gcc10/OSLoader.sb
1ee3759778c46cc779844059b1892871e3846cf97ed2bfbe04e787f2a958ec38  gcc14/ExistOS.sys
151fa6ca52c9a8676ec4e177a6bd28669e6b2d80cea5d3986b8ea5a00b0f2310  gcc14/OSLoader.sb
```

**本轮复测**：宿主 `ASAN_OPTIONS=detect_leaks=1 ./tests/run.sh` 9 组；每套 ARM 47 项，含 93 个同结果 CAS 样本。[数学符号](tests/arm/symbols.py) 各 213 帧同摘要，42 处 ∞ 恢复闭合，非目标 43 帧与 opt36 一致。六次平移含 ∞ 的长列表，模拟执行块减少约 46–49%，不是整机计时。[复合根式](tests/arm/radicals.py)、[括号跳转](tests/arm/jump_pair.py) 仍分别通过 424、355 帧核对。

**实机状态与刷机提示**：`opt37` 已在 HP 39gII 实机检测运行效果良好。升级刷写前仍建议通过 USB MSC 备份历史与变量快照，并按需参考[硬件验收表](HARDENING_GUIDE.md#55-步骤-4首次开机与核心功能验收清单)复核。

**当前基线**：本轮工作区已清理完毕，以 `build/dot-opt37/gcc10/` 作为默认实机刷写基线（`gcc14/` 作兼容对照）。
