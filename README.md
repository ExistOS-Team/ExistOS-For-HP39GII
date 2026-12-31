# ExistOS for HP 39gII · v5.1

[English](README_en.md) · **v5.1 · Architecture R3 (`+A3`, GCC 14.2.1 已验证)** · [安装与回退](docs/INSTALL.zh.md) · [发布说明](RELEASE_NOTES.md)

基于 [ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII) 重构（GPT+Gemini），面向 **HP 39gII** 的中英文科学计算与工程系统。开机即可用实体键盘完成自然式符号计算、二维/三维绘图、实验拟合、控制系统双轴分析、MicroPython 脚本、**118 元素周期表**查询和可复用的「活页」工作页；连上电脑后，也可用离线 [DatumSheet Studio](tools/DatumSheet-Studio.html) 双向编辑与打印。

[![ExistOS v5.1 核心新功能与工作流](Image/v5.1-workflow-zh.png)](Image/v5.1-workflow-zh.png)

[![ExistOS v5.1 架构效率、供电加固与双链体积](Image/v5.1-architecture-zh.png)](Image/v5.1-architecture-zh.png)

## v5.1 主要新变化（相比 v5.0）

| 项目 | v5.0（R9 RC4） | **v5.1（Architecture R3 · `+A3`）** |
| :--- | :--- | :--- |
| 控制系统 Bode | 幅值 / 相位分页切换 | **波特双图（`F5 → 9`）同频双纵轴 + PM/GM 直读 + 复用 552 B 缓存** |
| 文件与数据查验 | 仅普通文本浏览、导入需先清空 Data | **收藏与长文读点（`F3 → 7`，1 MiB `F4` 到真末页）+ CSV/TSV 只读极值范围（含源文件行号）** |
| Python 与拟合 | 仅会话 RAM 草稿、未保存拟合排除点 | **RAM 草稿原子另存（`SH+F5`，不覆盖/不自运行）+ Data 排除点持久化** |
| 架构效率 | 启动直达页仍拉起 CAS、重复读算 | **跳过未用 CAS 任务、Sheet 统计复用（9.4×）、Data 单读去重（−49%）、常量页 ZRAM 压缩** |
| 供电与 Loader | R9 RC3 假 5V 基础防护 | **Power R2 + Loader A3（死电池 USB 5V 脱困、BO 锁恢复、1–4 bit ECC 保缓存、32 kHz 校准、去冗余）** |
| 固件体积（GCC 14） | `OSLoader.sb` `96,672 B` · `ExistOS.sys` `3,690,404 B` | **`OSLoader.sb` `93,616 B`（−3.0 KB）· `ExistOS.sys` `3,722,116 B`（余 `461.1 KiB`）** |

> 效率百分比与倍率来自同频 GCC 14.2.1 ARM 模型计数，不等同于物理机墙钟或电池续航；已验证交付为 `delivery/gcc14`，刷写须成对使用同工具链的 `OSLoader.sb` 与 `ExistOS.sys`，USB 充电默认关闭。

## 全景功能一览（延续自 v5.0）

- **十应用桌面与统一 2×5 菜单**：按 `APPS` 回到桌面，数字 `0–9` 直达全部 10 个应用；核心菜单统一为 2×5 编号直选配底部说明。
- **自然式 CAS 与二维/三维绘图**：内置 Giac 引擎，支持上下分式、定积分、求导、解方程与精确分数；二维支持多曲线追踪与单页 10 项分析，三维支持曲面旋转、阴影与 X-Z / Y-Z 截线。
- **理工科工作台**：方程求解器、20 项矩阵运算、波特双图/奈奎斯特/裕度控制分析、9 种概率分布与假设检验。
- **活页（Datum Sheet）与 118 元素周期表**：`.dnb.md` 纯文本联动参数、公式、数据表、散点图和反求；内置「元素周期表与化学」模板，覆盖 118 元素 18 列网格、CIAAW 2024 原子量与化学计量计算。
- **MicroPython、速查与文件管理**：机内编辑/运行/另存脚本并与 Data/矩阵互通；20 类物理单位双向换算、物理常数、进制位工具及 U 盘项目管理（附 [LAB01](examples/projects/LAB01) / [LAB02](examples/projects/LAB02) 示例）。

[![十应用桌面与自然式计算](Image/v5-overview-zh.png)](Image/v5-overview-zh.png)

[![二维与三维绘图](Image/v5-math-plot-zh.png)](Image/v5-math-plot-zh.png)

[![求解、矩阵、系统与概率](Image/v5-workbench-zh.png)](Image/v5-workbench-zh.png)

[![Python、速查、文件与设置](Image/v5-python-tools-zh.png)](Image/v5-python-tools-zh.png)

[![活页与 118 元素周期表](Image/v5-sheet-chem-zh.png)](Image/v5-sheet-chem-zh.png)

## 快速上手

- **波特双图**：桌面 `7` 进入系统电路，输入模型后按 `F5 → 9` 同频查看幅值与相位，按 `PLOT` 切换单/双图。
- **只读查 CSV**：`Files` 打开 [LAB02/field.csv](examples/projects/LAB02/field.csv)，按 `F5 → F4` 查看有效/缺测数及极值源文件行号，不改动当前 Data。
- **活页与周期表**：桌面按 `0` 进入活页，`VIEWS` 切换「页 / 表 / 案 / 库」；库里选第 2 项「元素周期表与化学」浏览 118 元素。详见[活页教程](docs/SHEET_GUIDE.zh.md)。
- **U 盘传文件**：关机后按住 `F2` 开机进入 USB 数据盘模式；安全弹出后按 `VIEWS` 退出。

## 安装与文档

- [安装、刷写与回退](docs/INSTALL.zh.md) · [v5.1 校验和](docs/V5.1-BUILDS.sha256)
- [用户手册（10 个应用与键位）](USER_GUIDE.md)
- [活页与离线 Studio 教程](docs/SHEET_GUIDE.zh.md)
- [发布说明（中）](RELEASE_NOTES.md) · [构建复现与测试](docs/BUILD.zh.md) · [验收状态](docs/DEVICE_VALIDATION.md) · [界面规范](docs/UI_DESIGN.md)

## 许可与致谢

项目源自 [ExistOS-Team/ExistOS-For-HP39GII](https://github.com/ExistOS-Team/ExistOS-For-HP39GII)，遵循 [GPL-3.0](LICENSE) 协议；内置 MicroPython 与相关字库遵循各自许可（见 `System/third_party/micropython` 与 `tools/ui-font`）。
