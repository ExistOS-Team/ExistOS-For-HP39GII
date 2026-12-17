# ExistOS / Datum 准线

[离线交互样张](ExistOS-Datum.html) · [中文规范](UI_DESIGN_V3.md) · [只读 PDF](ExistOS-Datum-Guide.pdf) · [原生帧压缩包](native-frames.zip)

用浏览器打开 HTML 即可操作样张。这里展示的是设计阶段的界面。R2 发布帧位于 `hw-test-v36-r2/frames/gcc10/`，版本核验见 [R2 发布记录](../../RELEASE36_R2.md)。

- 方向键、ENTER、F1–F6、数字键、Home、Esc（ON）、Backspace 可用。F 键被系统或浏览器占用时，用屏下按键。M/S/P/N 分别打开 MATH（Plot 中）、SYMB、PLOT、NUM。A/B/C/D 换设计，焦点和样例数据不重置。手机上可横滑场景栏。
- 首先试 Apps → ↓，A/B/C/D 整组比较；4 进入 Lab，F2 连续跳格；2 进 Python 后 SYMB → F3；Set → ENTER → 右 → 上 → F6；Plot → MATH → 连续下六次 → 上一次。
- 本地设计模型，不执行计算、脚本、删除、上传或改时。上方交互区有 15 个演示场景和若干快捷入口；额外的 ARM 原帧入口明确标为静态，部分 F 键只展示标签，不模拟业务。Plot、NUM、SYMB 等页面采用独立算例，不能用样张验证数学正确性。历史区的 20 组为固定样本，不随演示数据变化。
- 图板：Datum-Desk-directions 比较概念，Datum-Desk-evolution 比较前后，Datum-Desk-motion 看点位连续性，Datum-Atlas 看跨页，Datum-Components 并排比较关键组件，Datum-Contrast 看灰阶退化。`native-frames.zip` 保存 4 方向 × 15 张 256 × 127 的原生 PNG，均来自点阵模型。plates/ 供 Markdown 引用。
- UI_DESIGN_V3.md 与 PDF 共用同一份中文规范。第 14 页三列数字口径不同：变化像素、回调面积、对齐后的显示数据载荷。verification.json 的 ink 顺序是 Apps、Lab、键盘、Set、Calc、Symb；每行依次为 EN、Gray、Paper、A、B、C、D。deep = 0–7 阶的像素数，sum = ∑(15−灰阶)，非 LCD 电量。
- 原始设计实验 round1 / round2 是评审草图，非最终输出。

## 在原仓库复现

离线文件独立可开。只有**重新生成**时才需要开发环境：把设计文件置于项目根的 docs/ui/folio/。准备 Python 3、Pillow、Playwright 与本机 Chromium；ARM 对照另用项目现有 Unicorn、ELF 及原始实验图。原版归档与固件未打包。目录中的可执行脚本只用于重建图稿、核对参考帧，均不写入设备。

从仓库根目录运行：

```sh
PYTHONPATH=build/arm-sim:tests/arm:tools python3 -B docs/ui/folio/arm-reference.py
cd docs/ui/folio
python3 -B studio.py
python3 -B audit.py
python3 -B boards.py
python3 -B book.py
```

## 参考帧与版本识别

`arm-reference.py` 读取 `build/catalog-v36/final10/System/sys.elf`。这个路径先后存放过两份 ELF，复测时应先核对 SHA-256。

| 记录 | ELF SHA-256 | 与 Paper 右列的对比 |
| --- | --- | --- |
| 设计阶段，`build/ui-datum/protected.sha256` | `15b4395d3725b527fec083af8290e592810c20e6095624c28f6aa52bafa3d82a` | 当时记录的 20 帧一致 |
| R2 复核，`build/release36r2/archives.sha` | `03a486a8907cb6d9e4234abac32af35a6d1f32f7c5f06908517015ab16b99449` | 20 帧均有差异 |

本次复测中，Native 和 Paper 的前两列共 32 帧一致，Apps 的 14 个相邻方向切换均通过局部刷新与全屏重绘对照。脚本打印与 Paper 右列的差异字节数，退出码为零仍需检查这些数值。

固定图组与附加静态入口来自 `build/ui-v36-polish/figures`、`after10`。字体与该目录的 `start.tgz` 中预览页的 3 × 95 个 ASCII 字形核对。额外入口使用演示或 ARM 模拟数据。原代码和点阵字体的权利归属沿用原项目。本套材料用于内部设计评审。
