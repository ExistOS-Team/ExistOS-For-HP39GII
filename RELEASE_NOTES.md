# 发布说明 · ExistOS v5.1（Architecture R3 · +A3）

[English](RELEASE_NOTES_en.md) · [首页](README.md) · [安装与回退](docs/INSTALL.zh.md) · [校验和](docs/V5.1-BUILDS.sha256)

`v5.1` 整合了 **Workflow R1 / R2**、**Power R2** 与 **Architecture R1 / R2 / R3（`+A3`）**。已验证交付包为 **`ExistOS-v5.0-Architecture-R3/delivery/gcc14`**（`F6 关于` 显示 `Datum Sheet v8 +A3`，底层 `v5.0 RC4/P2`；GitHub Actions 自动构建的 Release 显示 `ExistOS v5.1 +A3`）。默认关闭 USB 充电（`EXISTOS_ENABLE_USB_CHARGING=OFF`）。

## 相比 v5.0（R9 RC4）的主要更新

### 1. 工作流新功能（Workflow R1 / R2）

- **波特双图与裕度直读**：控制系统新增 **F5 模式 → 9 波特双图**，可在同一频率下用独立纵轴（dB / 度）同步查看幅值、相位及可靠唯一交越的 PM/GM，从幅值/相位单图按 `PLOT` 原频率切换，`SHIFT + F4` 指定频率后 `F5` 将 `[dB, 度]` 送回计算。
- **CSV/TSV 只读极值范围**：在 `Files` 打开 CSV/TSV 按 `F5 数据 → F4 范围`，无需替换已有 Data 表或未提交单格即可查看列名、有效/缺测数及最小/最大值与**源文件行号**（最多 4,096 行 × 4 列）。
- **文件收藏与长文读点**：`Files` 按 `F3 → 7 收藏`，最多记录 5 项常用目录、文件或文本读点（`F5 → F2` 记录当前阅读页）；约 1 MiB 长文按 `F4` 直达真实末页，不再停在前 4 KiB。
- **Python RAM 草稿另存**：草稿编辑器按 `SHIFT + F5` 原子新建根目录 `.py` 文件（默认 `/draft.py`），不覆盖既有文件且保存后不自动运行。
- **Data 筛选拟合持久化**：残差页排除异常观测后，返回表格按 `F4 → 1` 显式保存，重开数据档仍保留排除标记（原始观测和普通 CSV 不变）。
- **其他细节与示例**：图形数表复制原值而非短文本；关联电路明确选中的视窗预设可跨返回与冷开保留；新增 [LAB01](examples/projects/LAB01) 与 [LAB02](examples/projects/LAB02) 示例项目。

### 2. 架构与效率优化（Architecture R1–R3）

- **跳过未用 CAS 任务**：直达 Data、Solver、Systems、概率或工程速查不再等待 Calc 历史与 CAS worker，首个实际数学请求仍完整恢复变量并使用原邮箱。
- **Sheet 与 Data 去重**：Sheet 同次更新复用已有统计结果槽，未确认草稿不重算整表；Data 双代保存单次读合并旧代格式、CRC 与逐字节比对，写入后仍独立校验新代。
- **Bode 采样复用与 Python 行滚动**：Systems 同模型/范围的波特单双图切换复用既有 552 B 缓存；Python 长行仅在完整受损行时复用 4bpp 平移像素。
- **Loader 与 System A3 精简**：开启常量页 ZRAM 无损压缩（`HP39_ZRAM_CONSTANT_PAGE=ON`）、固定 21 个共享 UI 函数布局重排（`HP39_PROFILE_WORKFLOW_UI=ON`）、非阻塞调试 UART、MMU PTE 路径零 `DIGCTL` 读、`TIMROT` 校准为 `24 MHz / 750 = 32,000 Hz`、移除 13 处死代码与空 `main` 线程，并清理 `CalcApp` / `SheetApp` 模态关机与 `vTaskDelay(1)` 路径。

> **模型统计说明**（详见 Architecture R1 报告，同频 GCC 14.2.1 模型指令，不等同于物理机墙钟或电池续航）：Sheet 256 行统计更新 `19.05M → 2.02M`（9.4×，确认 13.1×）；Systems 波特双/单图切换 `11.04M → 3.53M`（−68.0%）；Data 冷盘直达可操作 `5.39M → 76K`（NAND 读 25 → 1）；Data 256×4 未改保存 `1.19M → 0.60M`（−49.1%，零写入）；日常 / 留出混合工作流 System+Pager −5.90% / −6.43%，RAM 缺页 −10.8% / −23.5%。

### 3. 供电、存储与显示加固（Power R2 + Loader A2/A3）

- **假 5V 与死电池脱困**：弱/死电池接入 USB 5V 时不再误切电；老化 ADC 单通道偏移自动容错，高 ESR 瞬态跌落后自动释放分频，BO 锁 30 s 恢复并还原频率档。
- **临界低电与强关护盘**：临界低电、强制关机与失联 MSC 跳过 FTL 同步并保护在途读写；正常退盘与常规关机仍保留完整同步。
- **ECC 与外设稳健性**：1–4 bit 可纠错 ECC 读不再清空 FTL 元数据缓存（仅不可纠错/擦除读触发失效）；修复 `LCDIF` 卡死 BO 延时、冻结 `DIGCTL` 下的 GPMI 擦除让出与 RTC 读取节流（250 ms 缓存）；噪声 GPIO `ON` 下仍能可靠切电/复位。

## 已验证固件体积与校验和

**刷写时务必成对使用同一工具链目录的 `OSLoader.sb` 与 `ExistOS.sys`**：

| 版本 / 工具链 | 文件 | 大小 | SHA-256 |
| --- | --- | ---: | --- |
| **v5.1 · GCC 14.2.1（已验证）** | `ExistOS.sys` | `3,722,116 B` | `358b2690979c84aa4ef58f498db1ca488cb979df9d139338473dd994320f10a1` |
| **v5.1 · GCC 14.2.1（已验证）** | `OSLoader.sb` | `93,616 B` | `783e6db15dfb56e8fe654d92b12dd6f3350ae01e6b27d87c368d6c2b9a79dbd8` |
| v5.1 · GCC 14.2.1（已验证） | `rom.bin` | `93,392 B` | `e7e1ecea074ba6b640b2e770f7bd3db43d09abf3a93e88b94e7af0fb75ed2cc0` |
| v5.1 · GCC 10.3.1（对照构建） | `ExistOS.sys` | `3,702,732 B` | `c784f0207410b8b3a012bb5e5462937b6f5dc899b162a07f9fe606af2c71f511` |
| v5.1 · GCC 10.3.1（对照构建） | `OSLoader.sb` | `94,448 B` | `266cfaf2db45833e5be5dcf162c4458a8b3dc346e77a3c376180523bcd76c1fe` |
| v5.1 · GCC 10.3.1（对照构建） | `rom.bin` | `94,216 B` | `ab0ab7fb2f578339596c5259c4b8f43eb42d8771907fb03c48e18d8c77d46ecb` |

相比 `v5.0`（`OSLoader.sb` `96,672 B` / `97,600 B`），`v5.1` 的 `OSLoader.sb` 分别缩减 `3,056 B` / `3,152 B`；`ExistOS.sys` 在 4 MiB 上限内仍留余 `461.1 KiB`（GCC 14）/ `480.1 KiB`（GCC 10）。

> GitHub Actions 自动构建的 Release 附件使用 `ExistOS v5.1` 构建标识，因此其 `ExistOS.sys` SHA-256 会与上表略有差异；如需逐字节复现上表，请按 [构建复现](docs/BUILD.zh.md) 在本地构建。

## 升级与回退

刷写前先按住 `F2` 开机进入 USB 数据盘模式备份整个用户盘（含 `DBMARK*.DAT`、`labdata*.dat`、`labfit*.dat`、`.dnb.md` 与 `.py`），再按住 `F3` 开机进入 `USB EDB Maintenance` 成对写入新版 `OSLoader.sb` 与 `ExistOS.sys`。如需回退，按[安装与回退指南](docs/INSTALL.zh.md)成对刷回旧版即可。

---

## v5.0 基线摘要（R9 RC4）

- **十应用桌面与统一 2×5 菜单**：`0–9` 直达计算、Python、三维绘图、数据、求解、矩阵、系统电路、概率、速查与活页。
- **活页工作区（Datum Sheet）与离线 Studio**：纯文本 `.dnb.md` 联动参数、公式、数据表、散点图和反求，支持 CSV / Markdown / LaTeX 与 PC 端 [DatumSheet Studio](tools/DatumSheet-Studio.html)。
- **内置 118 元素周期表**：完整 18 列主表 + Ln/An 分行、CIAAW 2024 原子量、电子层与化学计量带入。
- **基础加固与优化**：顶栏中文基线统一、R9 RC3 假 5V/低电关机保护与 Giac 分区 LTO 瘦身成果完整保留。
