# ExistOS for HP 39gII · v5.0

[English](README_en.md) · **v5.0（Datum Sheet v8 · R9 RC4）** · [安装与回退](docs/INSTALL.zh.md) · [发布说明](RELEASE_NOTES.md)

基于 [ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) 重构（GPT+Gemini），面向 **HP 39gII** 的中英文科学计算与工程系统。开机就能用实体键盘做自然式符号计算、二维/三维绘图、实验拟合、控制系统分析、MicroPython 脚本、**118 元素周期表**查询和可复用的「活页」工作页；连上电脑后，也能用离线 [DatumSheet Studio](tools/DatumSheet-Studio.html) 继续编辑和打印。

[![十应用桌面与自然式计算](Image/v5-overview-zh.png)](Image/v5-overview-zh.png)

## 主要特性

- **十应用桌面与统一 2×5 菜单**：按 `APPS` 回到桌面，数字 `0–9` 直达全部 10 个应用；核心菜单统一为 2×5 编号直选配底部说明，找功能快很多。
- **自然式 CAS 与二维/三维绘图**：内置 Giac 引擎，支持上下分式、定积分、求导、解方程与精确分数；二维绘图支持多曲线追踪和单页 10 项分析菜单，三维支持曲面旋转、阴影与 X-Z / Y-Z 截线。
- **理工科工作台**：方程求解器（多项式、线性/非线性方程组、公式反解、ODE）、20 项矩阵运算、波特图/奈奎斯特/裕度控制分析、9 种概率分布与假设检验。
- **活页（Datum Sheet）与 118 元素周期表**：把参数、公式、测量表、散点图和目标反求放在同一份 `.dnb.md` 纯文本文件里，改一个值整页联动；内置「元素周期表与化学」模板，覆盖 118 个元素的完整 18 列网格、CIAAW 2024 原子量、电子层与化学计量计算。
- **MicroPython、速查与文件管理**：机内预览、编辑并运行脚本，可与数据表和矩阵槽互通；内置 20 类物理单位双向换算、物理常数、进制位工具及 U 盘文件管理。

[![二维与三维绘图](Image/v5-math-plot-zh.png)](Image/v5-math-plot-zh.png)

[![求解、矩阵、系统与概率](Image/v5-workbench-zh.png)](Image/v5-workbench-zh.png)

[![Python、速查、文件与设置](Image/v5-python-tools-zh.png)](Image/v5-python-tools-zh.png)

[![活页与 118 元素周期表](Image/v5-sheet-chem-zh.png)](Image/v5-sheet-chem-zh.png)

## 快速上手

- **算式与自然输入**：按 `HOME` 进入计算，输入 `1 ÷ 2` 按 `ENTER`；`F1` 打开 CAS 模板，`F4` 打开主菜单，`F5` 搜索历史。自然输入在 `SHIFT + HOME → VIEWS（输入）` 中开启，详见[用户手册 · 计算](USER_GUIDE.md#calc)。
- **活页与元素周期表**：桌面按 `0` 进入活页，`VIEWS` 在「页 / 表 / 案 / 库」间切换；库里选第 2 项「元素周期表与化学」再按 `ENTER`，即可浏览 118 个元素并查详情或带入原子量。步骤见[活页教程](docs/SHEET_GUIDE.zh.md)。
- **U 盘传文件**：关机后按住 `F2` 开机进入 USB 数据盘模式；传完在电脑安全弹出，再按计算器上的 `VIEWS` 退出。

## 与 v4.x 的主要变化

| 项目 | v4.3 / v4.5 Datum | **v5.0（R9 RC4）** |
| :--- | :--- | :--- |
| 应用桌面与菜单 | 9 工具 / 旧式列表 | **10 应用桌面（新增活页）+ 统一 2×5 编号菜单** |
| 文档与化学工具 | 无活页 / 无周期表 | **Datum Sheet `.dnb.md` + 离线 Studio + 118 元素周期表** |
| 界面细节 | 顶栏偶有 1 px 偏差、部分中文拼接异常 | **顶栏中文基线统一到 `y = 0`、单位/频谱字符串与历史搜索裁剪修复** |
| 供电与关机 | 基础 RTC 探测 | **R9 RC3 假 5V 误报保护、低电强制关机与模态自动关机（已实机验证）** |
| 编译与余量 | GCC 10 `3,933,608 B` (v4.3) / `3,429,460 B` (v4.5) | **GCC 10 `3,672,596 B`（余 `521.7 KB`），GCC 14 `3,690,404 B`（余 `503.9 KB`）** |

## 安装与文档

`v5.0` 对应工程封存构建 `v8-refine-r9-rc4`（计算器「关于」屏显示 `Datum Sheet v8` 与 `+R9`）。其中的供电与 RTC 故障防护（RC3）已在 HP 39gII 实机验证；RC4 在此基础上补齐界面对齐、字符串与大栈帧修复，并通过双工具链无缓存逐字节复建与 31 项 QA 门禁。刷机请先备份用户盘，并成对刷入同一工具链目录下的 `OSLoader.sb` 与 `ExistOS.sys`（默认关闭 USB 充电）。

- [安装、刷写与回退](docs/INSTALL.zh.md)
- [用户手册（10 个应用与键位）](USER_GUIDE.md)
- [活页与离线 Studio 教程](docs/SHEET_GUIDE.zh.md)
- [发布说明与 SHA-256 校验](RELEASE_NOTES.md)
- [构建复现与测试](docs/BUILD.zh.md) · [验收状态](docs/DEVICE_VALIDATION.md) · [界面规范](docs/UI_DESIGN.md)

## 许可与致谢

项目源自 [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)，遵循 [GPL-3.0](LICENSE) 协议；内置 MicroPython 与相关字库遵循各自许可（见 `System/third_party/micropython` 与 `tools/ui-font`）。
