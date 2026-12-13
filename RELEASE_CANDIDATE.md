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

<a id="opt38"></a>
## opt38 · 当前实机已测更新 / Hardware-Verified Update · 2026-12-13

**已通过 HP 39gII 实机测试，纳入当前 `v3.0` 发布。** 两套均关闭 USB 充电，各自目录中的 SYS/SB 配对使用。改动、取舍和[验收数据](HANDOFF.md#opt38)：原式与答案排版解耦，`F3` 不再让输入跳动，并新增多树公式缓存与 `Both` 查看器滚动修复（净省 692 B RAM）。宿主 9 组、每套 ARM 48 项通过；[按键回放](tests/arm/stable_card.py)各 392 帧。以下命令在仓库根目录校验。

```text
b1a1bde1cf9d11afcc79d6a8d6d189b3fb4d2bc8099ccb386ef3b964023e60c4  build/dot-opt38/gcc10/ExistOS.sys
3c35bb8596ac4d037ebe1aba71d9a5fe1e3765df078c43cb69f1ad25726433bf  build/dot-opt38/gcc10/OSLoader.sb
0bbf47f8531a91db41dfa0e7ce26544a1b3422a8c21ea72b25f085ea3fe65306  build/dot-opt38/gcc14/ExistOS.sys
a76d31af6f07a34e482e03c3a51f8ead1c057f99117681808197aebd1168cbe5  build/dot-opt38/gcc14/OSLoader.sb
```

```sh
sed -nE '/^[[:xdigit:]]{64}  build\/dot-opt38\/gcc/p' RELEASE_CANDIDATE.md | sha256sum -c -
(cd build/dot-opt38/evidence && sha256sum -c SHA256SUMS)
```

### 来源核对：不能仅靠版本号判断

- 本页上方的 **v3.0 实机记录只适用于原 opt37 归档**，不适用于提交 `965bc9c7fbfb11aa8233e9a92f94c35d72f37448` 的重建或 opt38。原归档两份 SYS 内嵌的标识仍为 `Gemini+GPT v2.0`。该提交把标识改为 v3.0，且已包含 `CalcApp.cpp` 排版修正的一部分和 `tests/ui/ui.cpp` 的相应测试变化。测试文件不进入固件。
- 以该提交的独立源码副本、相同工具链、路径映射及 opt37 时间戳重建，原提交的 SYS 校验为 GCC10 `4e3149b72e42f6cfead7166a0a97253e0d4bde5938ba47468007ff67ee0d7a5c`、GCC14 `864fffba77efe5f1331b96fa017fad22812b801c70f11285914339ef854e8388`。只在隔离副本还原两份冻结的 C++ 文件后，两版都仅差版本字符串的一个字节。再采用父提交的 `System/graphics/UI_build_stamp.h`，**两份重建 SYS 均逐字节匹配上方原归档**。同法以 opt38 源码及其时间戳重建，两份 SYS 也逐字节匹配候选。SB 只校验归档哈希及候选解包，未主张重编可逐字节复现。
- 本地 `build/dot-opt38/evidence/` 留存测试时的 opt37、opt38 系统 ELF、隔离重建补丁与校验清单。补丁只用于从该提交的空白隔离副本复核，不要套用到工作树、刷写或混入已发布文件。原归档、标签和提交未改。
