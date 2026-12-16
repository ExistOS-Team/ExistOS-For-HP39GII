# HP 39gII · 当前实机基线与发布记录 / Current Hardware Baseline & Releases

<a id="v35-candidate-20261216"></a>
## 2026-12-16 · 实机已验收：`v3.5` `hw-test-20261216-final`（Phase 1A–5 + 桌面 Python 新徽标）

**主推 `gcc10` 配对（`d-wide-1a` + `system-gcc10`）已通过 HP 39gII 真机烧录与验证**（`gcc14` 为离线全门禁对照；[Phase 5 终验台账](tests/arm/PHASE5.md) · [刷机指南](README.md#4-下载首次安装与升级刷机) · [实机验收记录](DEVICE_VALIDATION.md#v35-candidate-20261216) · [性能台账](PERFORMANCE_RESULTS.md#v35-candidate-20261216) · [交接同步](HANDOFF.md#v35-candidate-20261216)）。本地交付包 `hw-test-20261216-final/`，全系严格保持 USB 充电关闭（`EXISTOS_ENABLE_USB_CHARGING=OFF` / `CONFIG_ENABLE_USB_CHARGING=0`），PIX 时钟未超频。

- **System 增量**：在 `hw-test-20261216` 基础上合入 Phase 1A（GCC 10 `HP39_TEXT6=ON`，GCC 14 保持 `OFF`）、Phase 1B（正切倍角精确展开/求解、2–8 阶矩阵、极小尺度 `fsolve` 修复、窄版无用日志消除）、Phase 2（`NUM` 取数、列表/矩阵空槽导入、统计与回归导出、单样本 t 检验、Study Lab 剪贴板/`Last` 互通）、Phase 3（统一 `UI_SoftBar`、全系统 49 键约定、17 场景 `UI_Resume` 恢复修复、Lab 局刷、桌面右侧 4 磁贴加大图标 + `font=8` 统一字号与 `15×15` 双色灰度 Python 徽标/`2 Python`）、Phase 4–5（有限/整轴对称奇点定积分拒算与 `sin(x)/(1+x^4)` 精确 0 修复、重训纯 `.text` `tail` VROM 布局）。
- **Loader 增量**：`d-wide-1a`（在已实机验证的 `d-wide` 上新增 `HP39_MMU_LINES=ON` + `HP39_FTL_META=ON`；`d-wide-base` 与 `rollback-full64` / `rollback-arm-copy` 同步保留）。

| 交付构件（`hw-test-20261216-final/`） | 字节 | 符号校验值 | SHA-256 |
|---|---:|---|---|
| **`system-gcc10/ExistOS.sys`**（主推 · 实机已测 · `TEXT6=ON`） | 3,745,812 | `b8c080b4` | `59ac71f33136ce3c0a6fb7deccf11718f024c1ae87dde6af9511639500aebb7a` |
| `system-gcc14/ExistOS.sys`（对照 · `TEXT6=OFF`） | 3,798,312 | `9022c14e` | `93b2d3b195ea75d563021ea4b53d1854a4c5b41d497f3b487204e2bfdc476efc` |
| **`loaders/d-wide-1a/gcc10/OSLoader.sb`**（主推 · 实机已测 · `MMU_LINES+FTL_META`） | 100,864 | — | `ce807f809983b2c05a3375ee3b5a29dd723ef6257e71f561b4e6f6ff4c0aabbb` |
| `loaders/d-wide-1a/gcc14/OSLoader.sb` | 98,880 | — | `f56be9d0c95e92fcd660c7f5541f2363ff50e1e6b9a577344fe0e61170b4496b` |
| `loaders/d-wide-base/gcc10/OSLoader.sb`（仅关 1A 两项） | 100,144 | — | `1ff197a768c1b1a060538597e782a3138a1d7e088158004bc3f5f93dc3da4e3a` |
| `loaders/d-wide-base/gcc14/OSLoader.sb` | 98,144 | — | `5781d5f632a471c2aa272e28d46aee56039314cfff873ffd9a7653bff2a47878` |
| `loaders/rollback-full64/gcc10/OSLoader.sb`（逐字节回退） | 100,544 | — | `31587509cfbaf91f18507e0cab94ca5b2e517974338929a00ac945de8c178954` |
| `loaders/rollback-full64/gcc14/OSLoader.sb` | 98,576 | — | `ce14265518746afce3df2942b91eb237750d31247158e273bde0c742a6266f68` |
| `loaders/rollback-arm-copy/gcc10/OSLoader.sb`（逐字节回退） | 100,656 | — | `c5742a98864737a11b0b19ad979033cdf53101e45a5f8e41e22b62ab691a9007` |
| `loaders/rollback-arm-copy/gcc14/OSLoader.sb` | 98,768 | — | `fd4abe861df534d0cd9bd7c8ac12920721668888e66324b066acbac94a6e5d7f` |

- **零静态 RAM 增长与全门禁**：GCC 10 严格维持 `.data = 1,832 B / .bss = 63,960 B / __HEAP_START = 0x02016fb0`、`mp_div = 0x1de000`（1 KiB 对齐）；GCC 14 严格维持 `.data = 1,552 B / .bss = 64,152 B / __HEAP_START = 0x02017050`、`mp_div = 0x1dac00`（1 KiB 对齐）；主机 ASan/UBSan、16 份配置零警告、425 项 Phase 5 ARM926 门禁及桌面 Python 新图标二次重编 13 项专项回归全部 PASS。

<a id="hw-merged-20261216"></a>
## 2026-12-16 · 实机已验收并合入主线：`hw-test-20261216`（`d-wide` Loader + 全量 System/UX + CAS 五层激进合集 + `tail` VROM）

**已通过 HP 39gII 实机测试无误并合入 `refactor/hardening` 主线**（[实机验收记录](DEVICE_VALIDATION.md#hw-merged-20261216) · [性能台账](PERFORMANCE_RESULTS.md#hw-merged-20261216) · [交接同步](HANDOFF.md#hw-merged-20261216)）。本地交付包 `hw-test-20261216/`，全系严格保持 USB 充电关闭（`EXISTOS_ENABLE_USB_CHARGING=OFF`），PIX 时钟保持原值未超频。

- **System 增量**：清爽 6 格 + 底部 6 胶囊桌面（`4 Lab`..`9 Cpx`）、2D PLOT 三态模式环（`Func ↔ Param ↔ Polar`，原生 `SYMB`/`PLOT` 像素对齐 + 满幅 `256×98` `RasterBatch`）、`PLOT 7` 框选 & `PLOT 8` 阴影/夹域、统一 `M1–M9`/`L1–L9` `MATH` 矩阵/向量工具、全系统动态 `SHIFT` 软键层（顶栏净化为 `SH` + 底部深色顶线提示）、解除 `Shift+F1` 选区复制限制（`Shift+(` / `Shift+F3` 可复制任意子串）、`Shift+F6` 命令向导、3D `Orbit` 13×13 长按预览、MicroPython `HP39_SCRIPT_CORE` + Code Lens、`Files` 前缀过滤、CAS 五层双 GCC 激进合集（`T78P13[T78R6+B13] + C3R + A4 + B15 + D2[含D1]`）与 78 场景新训 `tail` VROM 布局（`HP39_PROFILE_VROM=ON`、`HP39_ENABLE_AUDITED_SQRT_STREAM=ON`）。
- **Loader 增量**：`d-wide`（基于 `full64` 64 KiB 可回收借页 + `PTE=SHADOW` + `ZRAM_BURST=ALL` + `LCD_STRIPS=WIDE`）。

| 交付构件（`hw-test-20261216/`） | 字节 | 符号校验值 | SHA-256 |
|---|---:|---|---|
| **`aggressive-full-gcc10/ExistOS.sys`**（主推 · 实机已测） | 3,730,668 | `9aee8baf` | `ed2d0a00c88972d05d49e98c5b3a6e3e51fa5ac21177487a2a31f41b123ae2d8` |
| `aggressive-full-gcc14/ExistOS.sys` | 3,785,208 | `fa49366f` | `0e689c13ba57a1e157340c77d6de524c8cd60f2f0a9f3355a98171508298634a` |
| `stable-ready-gcc10/ExistOS.sys`（仅 `T78R6+C3R` 对照） | 3,720,468 | `8029ab52` | `e45f210e399ed02f296599e320b988cfaf6375218a6b12cdd969c36c4dfcf968` |
| `stable-ready-gcc14/ExistOS.sys`（仅 `T78R6+C3R` 对照） | 3,774,992 | `11ed6905` | `c0350675791d7402b34845522170e4ae521db4ec4835a5e72a1c2a232b45fd0a` |
| **`loaders/d-wide/gcc10/OSLoader.sb`**（主推 · 实机已测） | 100,144 | — | `c491218f5c369be3cfd538abd88cfaea38341fbcfedac55f637e147f0afdf63c` |
| `loaders/d-wide/gcc14/OSLoader.sb` | 100,112 | — | `41d7a0dbb1903f1f3e02079fcdc72952a99f080973250536c73737c65d8a5dec` |
| `loaders/rollback-full64/gcc10/OSLoader.sb`（逐字节回退） | 100,544 | — | `31587509cfbaf91f18507e0cab94ca5b2e517974338929a00ac945de8c178954` |
| `loaders/rollback-arm-copy/gcc10/OSLoader.sb`（逐字节回退） | 100,656 | — | `c5742a98864737a11b0b19ad979033cdf53101e45a5f8e41e22b62ab691a9007` |

- **零静态 RAM 增长与门禁**：GCC 10 严格维持 `.data = 1,832 B / .bss = 63,960 B / __HEAP_START = 0x02016fb0`，GCC 14 严格维持 `.data = 1,552 B / .bss = 64,152 B / __HEAP_START = 0x02017050`；`CalcState = 27,160 B`，`mp_div` 严格 1 KiB 对齐；主机 ASan/UBSan、4 路 `check_vrom_profile.py`、`check_loader_pipeline.py`、4 路 `vrom --check` 及 76 项 ARM926 回归 100% 通过。
- 历史实机基线 [`hw-test-20261215`](#hw-merged-20261215) 与 [`dot-plot-point-verify`](#dot-plot-point-verify) 继续原样保留供随时回退。

<a id="hw-merged-20261215"></a>
## 2026-12-15 · 实机已验收包：`hw-test-20261215`（`WS+E+S6+H2` + 均衡 VROM + `LP full64`）

**已通过 HP 39gII 实机测试无误**（[实机验收记录](DEVICE_VALIDATION.md#hw-merged-20261215) · [交接同步](HANDOFF.md#hw-merged-20261215)）。本地交付包 `hw-test-20261215/`，全系保持 USB 充电关闭（`CONFIG_ENABLE_USB_CHARGING=0`）。在 `WS + LP` 受控基线上隔离合入 CAS 终验补丁 `genh_hsix`（`E` 二元方程组 + `S6` 有理/三角化简 + `H2` `imvector<gen>` 内联整型回收）与 `vrom-pair-recount` 66 场景均衡 VROM 布局（`HP39_PROFILE_VROM=ON`、`HP39_ENABLE_AUDITED_SQRT_STREAM=ON`），排除在研的 `IX-B` / `genh_four` / `proj6`。

| 实机已测构件（`hw-test-20261215/`） | 字节 | 符号校验值 | SHA-256 |
|---|---:|---|---|
| `recommended-gcc10/ExistOS.sys` | 3,599,556 | `6466a077` | `2b6d838b398be3169051077d77a45bcf48a9070cc59a8430b10d9f7bf37b01a4` |
| `loaders/arm-copy/gcc10/OSLoader.sb`（阶段 1） | 100,656 | — | `c5742a98864737a11b0b19ad979033cdf53101e45a5f8e41e22b62ab691a9007` |
| `loaders/full64/gcc10/OSLoader.sb`（满血日常版，64 KiB 借页无诊断） | 100,544 | — | `31587509cfbaf91f18507e0cab94ca5b2e517974338929a00ac945de8c178954` |

- `recommended-gcc10/ExistOS.sys` 静态 data/BSS/堆起点（`1,832 / 63,960 B` / `0x2016fb0`）相对 `normal-gcc10` 零增长；ARM926 93 题 2 KiB 模型读页 `20,779 → 13,394`（−35.5%），`check_vrom_profile.py`、宿主机 ASan/UBSan、`local_contract`、`simp_contract` 及核心子系统回归全过。
- 同包内 `recommended-gcc14/ExistOS.sys`（`3,651,760 B`，`b7e9413c...`）与 `normal-gcc{10,14}/ExistOS.sys` 亦已通过双工具链模拟验算（本次实机仅测 `gcc10`）。历史实机回退基线 [`dot-plot-point-verify`](#dot-plot-point-verify) 继续原样保留，勿跨工具链混配。

<a id="loader-lease"></a>
## 2026-12-15 · LP：独立 Loader 分级试件，默认全关

[WS](#word-radical-candidate) 仍是本轮 System 对照；[实机确认基线](#dot-plot-point-verify) 不变。没有刷机，也没有把实验 Loader 捆入任何 System 更新。[机制](HANDOFF.md#loader-lease) · [性能与容量边界](PERFORMANCE_RESULTS.md#loader-lease) · [上板检查](DEVICE_VALIDATION.md#loader-lease)。

- 最小单项：`build/loader-armcopy-candidate/release/arm-copy/gcc{10,14}/OSLoader.sb`。同级 `rollback/` 是相同工具链的 opt55 原 SB。清单 SHA-256 `017b11da63276b2129d689c21fac53a17e0124e626a4f26dd4ff7dbc53604179`。
- 其余对照在 `build/loader-lease-candidate/release/<组>/gcc{10,14}/OSLoader.sb`。其中 `rollback`、`arm-copy` 与上项逐字相同。先看目录内双语说明，**不要直接用 full64 代替逐项对照**。26 份 SB 内容均反解匹配对应单一载荷和入口，`release/SHA256SUMS` 的 SHA-256 是 `3971a39f1c20117b8977197b28c2ebc271393216d2d9e1f949b084bc2cab6432`。核对摘要不等于实机通过。
- 64 份 Loader 逐项重链、32 份诊断版自检失败回退、832 条压力边界、24 组复合压力和 108 组 × 6 份 Loader 联合回放见 `build/loader-lease-candidate/REPRODUCE.md`。完整证据清单 SHA-256 `3ee17c1f0b6e56afc138137d59b6a97116e4c3d15babbeb6374eeacfa2dfcdd9`。
- 需要逐字节回退 SB 时只能取同工具链的保存原件，不能重打包代替。关闭选项只能保证同编译环境下 ELF/BIN 一致。五个 Loader 文件、离线检查工具和本文档的联合增量及反向校验见 `build/loader-profile-integration/`。

<a id="word-radical-candidate"></a>
## 2026-12-15 · WS：机内整数根式与有符号低位

基于 [DT](#desktop-scroll-candidate)。[实际用法](USER_GUIDE.md#word-radical) · [性能与负例](PERFORMANCE_RESULTS.md#word-radical) · [真机检查](DEVICE_VALIDATION.md#word-radical)。这是 ARM 模拟候选，不替换 [实机确认版](#dot-plot-point-verify)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,589,316 | `3f8226ba` | `0dc24b6f311289cbc7b6488382fd5cd6fa2e28db81837362751e9d160e764f18` |
| `normal/gcc14` | 3,643,568 | `322bcb45` | `041ebe0b8d7f16cf3075a81f896d7cac673fe8cf85966781caa3f057de0c4f2b` |
| `gcc10` | 3,590,340 | `d505ddbe` | `75f1decfe856fc52717cce6a95b5d6f6a8de1dbca482b1682a92d16d6c8c382b` |
| `gcc14` | 3,643,568 | `ced50433` | `36283dbf6c7364ffc813c6e448e5a23a8d7e6a51bb0d3ac99a1284189b534085` |

- 构件在 `build/word-radical-candidate/`。每个 SYS 相对 DT 增 1,040 B；静态 data、BSS、堆起点不变。沿用各自原 Loader 与默认开关。目录根为组合布局，`normal/` 为普通布局；分别核对 `SHA256SUMS`，不混配。
- 增量为四个 Giac 源文件、两个 ARM 回归脚本与八份说明。普通、组合各 232 项 ARM 调用，共 464。四路逐对象对照并匹配独立 ELF 与 SYS；另见同目录 `REPRODUCE.md`、`evidence/sealed-source.sha256`、`EVIDENCE.sha256`。不包含大整数非整根提取、任意次有理数开方或 Units 试验。

<a id="desktop-scroll-candidate"></a>
## 2026-12-15 · DT：桌面、文件列表与扫描行复用

基于 [R15](#ratio-round-candidate)。[按键与容量](USER_GUIDE.md#desktop-scroll) · [实机检查](DEVICE_VALIDATION.md#desktop-scroll) · [测量和取舍](PERFORMANCE_RESULTS.md#desktop-scroll)。这是独立模拟候选，不替换 [实机确认版](#dot-plot-point-verify)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,588,276 | `05b0a7c0` | `a6a85ae9519114db35faea0a7b52522020f79c7a2c1c7b5955333393f0908845` |
| `normal/gcc14` | 3,642,528 | `59235c79` | `2a951d9e259ec207d121d2138831509f90318689f6e26beb80767e5f8ae8740e` |
| `gcc10` | 3,589,300 | `9d78e1ce` | `f2a368c1fe391bbff2fd358597dc2483f141a85f635aea5f4f038c8d0f2e8049` |
| `gcc14` | 3,642,528 | `c6a1e6d7` | `afce67bf1d49ce7f42dfdded3509b7812e924573e307d51f1ecf52dec9357dab` |

- 本机目录 `build/desktop-scroll-candidate/`。`normal/` 为普通布局，根目录两套为可选组合布局。沿用原有默认开关；对应四套 `OSLoader.sb` 与 R15 逐字相同。每套 SYS 比 R15 多 984 B，静态 data、BSS 和堆起点不变。不要混配各目录的构件。
- `SHA256SUMS` 和 `normal/SHA256SUMS` 逐组校验；`EVIDENCE.sha256`、`REPRODUCE.md`、`evidence/sealed-source.sha256` 记录源码、测试、重建及回退。组合与普通布局各 228 个 ARM 脚本调用，共 456；不把相同题目的四次运行当成独立题，也不把探索版 DX 的记录叠到正式验收。
- 对照选用 `build/ratio-round-candidate/`，不使用停机前未写完的 `build/desktop-transfer-candidate/`。R15 和 DT 均非新增真机记录。

<a id="ratio-round-candidate"></a>
## 2026-12-15 · R15：分数转小数与临界舍入

基于 [VS](#vars-status-candidate)。[用法](USER_GUIDE.md#ratio-round) · [板上检查](DEVICE_VALIDATION.md#ratio-round) · [测量与退化](PERFORMANCE_RESULTS.md#ratio-round)。这是模拟验收候选，**不替代** [已确认的实机基线](#dot-plot-point-verify)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,587,292 | `f155adb3` | `8496cd9e1235e95789d1d0a86a84853b7975f079e0880b173ea4558931ac0a98` |
| `normal/gcc14` | 3,641,544 | `88cc0711` | `bff748f44f7a29201200c8224b0af9688f43eb44f032a4316a11d6addc21a725` |
| `gcc10` | 3,588,316 | `b7166a51` | `6921be6b91cbe3317d49249c7acc35d6d77b488d7cf3ed06ce03cfb496d8b2e9` |
| `gcc14` | 3,641,544 | `6fd62867` | `c4faf9c5d0141fbbf09900d2d1a8b4a851ce9bfdd3f699c88457a5b11d8bc5a9` |

- 位置 `build/ratio-round-candidate/`。普通配置在 `normal/`，组合配置在顶层；各取同目录配套文件。前代回退点 `build/vars-status-candidate/`，不混配版本或工具链。Loader 未变。
- 四路独立的 CMake ELF 与 CAS 侧相应结果逐字节相同，重新核对 SYS 符号校验和与完整文件。默认 GCC10/14 相对 VS 增 4,152 / 6,200 B，组合两路各增 4,152 B；静态 data、BSS 不变。3 个生产文件、3 个 ARM 测试、8 份文档。两种布局合计 440/440 个模拟验证命令通过。

<a id="vars-status-candidate"></a>
## 2026-12-15 · VS：让超长变量在退出前看得见

从 [HE](#cas-series-candidate) 继续。`VARS` 中的星号表示单个普通变量的值存不下，不是写盘失败。[操作说明](USER_GUIDE.md#vars-status) · [实机检查](DEVICE_VALIDATION.md#vars-status) · [性能记录](PERFORMANCE_RESULTS.md#vars-status)。本次在 ARM 模拟器验证，**未刷机**；[实机基线](#dot-plot-point-verify) 不变。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,583,140 | `3a70d775` | `e293c72b384a8efb4c26eee993774d8805fe0ba1fc4cffafb91857314b8a4d6f` |
| `normal/gcc14` | 3,635,344 | `b94ee029` | `5168617322b48098add7eb552d42ff7b04947fc5d73e6922c437bcd2d1f7d6fd` |
| `gcc10` | 3,584,164 | `48a3afe1` | `1e528c30b184a59169e6837b3a3b561ee4b63f036979509e4194dc87193f46b2` |
| `gcc14` | 3,637,392 | `330c6eb3` | `0f9e954692553426e9df42ab34953892202ed10ced196e91b63b1fcd1db70dac` |

- 位置 `build/vars-status-candidate/`。普通配置在 `normal/`，组合配置在顶层。各自使用同一目录下的完整配套文件；不跨编译器或版本混配。回退点为 `build/cas-series-candidate/` 的同配置整套，Loader 没有改动。
- 四个 CMake ELF 与独立对象重链逐字相符；按符号表重算并复核四个 SYS 头。相对 HE，普通 GCC10/GCC14 增 2,200 / 2,208 B，组合增 2,200 / 3,232 B；静态 data、BSS 不变。3 个生产文件，3 个新增测试，8 份文档。两种布局合计 436/436 个独立 ARM 验证命令通过。

<a id="cas-series-candidate"></a>
## 2026-12-15 · HE：调和数、倒数和及超长分数 F3

从 [UIF](#ui-find-candidate) 继续。当前是**模拟验收候选**，不替换此前的实机确认记录。用法见[调和数和超长分数](USER_GUIDE.md#harmonic-division)，板上验证见[新检查单](DEVICE_VALIDATION.md#harmonic-division)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,580,940 | `e5deb1bf` | `87629ecfc0604a225a4348f94d46060fc5ecc4c6eafb45f8c1112b0e5fc2392c` |
| `normal/gcc14` | 3,633,136 | `7120a7d9` | `860c51a5e8bedafb072fe58086eb85d7796096843b1a2646220e80d09ef0cc31` |
| `gcc10` | 3,581,964 | `d7dbb2ed` | `2bc6c5faa0f3962b695974befcc40f9caeace78e1a995a64b3cf347d7ff4911e` |
| `gcc14` | 3,634,160 | `05d2461b` | `9e78bf8f46d672a4f8631a0463c54d7a57d3b1fcf433aea70eb0857895b90bb2` |

- 目录 `build/cas-series-candidate/`。普通布局在 `normal/`，两种布局与两套 GCC 均为独立备选；不要跨目录拼配 SYS 和符号文件。Loader 未改。整套回退使用 `build/ui-find-candidate/` 的同配置配套文件，不混刷。
- 四套 CMake 的 ELF/SYS 与独立重链逐字相同；静态 data、BSS 不变。相对 UIF，SYS 组合 GCC10/GCC14 各增 11,664 B，普通布局增 12,688 / 10,640 B。冷热和最差回退见[测试账本](PERFORMANCE_RESULTS.md#harmonic-division)，不能当成实机倍数。
- 合入范围：7 份旧源码、3 个新头文件；6 份新增 ARM 测试及 1 份调度回归更新；8 份文档。复现与证据在 `REPRODUCE.md` 与 `EVIDENCE.sha256`，独立 CAS 补丁不能重复叠加。

<a id="ui-find-candidate"></a>
## 2026-12-15 · UIF：Calc 历史查找与共享屏幕填充

基线 [MX](#cas-root-candidate)。新候选位于 `build/ui-find-candidate/`；下表均为该目录内的 `ExistOS.sys`。`normal/` 是普通布局，根目录下的 `gcc10/14` 是可选的热布局。编译、ARM926 模拟和主机测试通过，不是刷机或实机验收。保留原有已实测版本与 MX，不替换加载器。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,568,252 | `e4958987` | `99c3ab02a508833f00f18f2175e7e2e2f27f98afcd586244d5faa02ec6350217` |
| `normal/gcc14` | 3,622,496 | `c721eff1` | `260fcdb3c4a54e03d9a83032d4b486adbdd2d33b38b0c1182744c8353b97c98a` |
| `gcc10` | 3,570,300 | `dc0a1c21` | `46eadbb82e096564f2b1172dc5f2797516f63ff707a63e184c27e78015517032` |
| `gcc14` | 3,622,496 | `4e752893` | `a997cc951caf51c5f402c984ffe99dd806b1c2e571e72f4baaab4dccc15fe9cc` |

- Calc 在光标前有内容时按 `SHIFT+F3`，也可按 `F5 → F3 Find`。只定位算式，`F1` 才调入，`F6` 退回原草稿。单按 `F3` 的结果操作不变。见[用法](USER_GUIDE.md#history-find)和[验机](DEVICE_VALIDATION.md#ui-find)。
- 共用的 4bpp 绘制层不再在空裁剪区悄悄写入半个字节；十组追加交互中的文件、显示结果、逐帧传输像素数、栈触及及堆峰值与 MX 一致。不同布局读数有涨有跌，[数据](PERFORMANCE_RESULTS.md#ui-find)不能换算为真机毫秒数。

<a id="cas-root-candidate"></a>
## 2026-12-15 · MX：整数开方与 ON 赋值保护（仅模拟）

[上一候选 PB](#cas-power-bit-candidate) 的普通赋值在右侧求值途中按 ON 可能更新变量，甚至写入关机快照；现增加提交前检查。整数开方不再为了返回同一个根重复计算；分配失败明确拒绝。[使用与边界](USER_GUIDE.md#integer-roots) · [实机检查](DEVICE_VALIDATION.md#integer-roots) · [性能与代价](PERFORMANCE_RESULTS.md#integer-roots)

目录 `build/cas-root-candidate/`。默认布局在 `normal/`，可选热布局在上一级。各构建保持配套，勿跨目录拼包。对 PB，静态 data、BSS 和堆起点均不变，SYS 两个默认布局各 +1,024 B，热布局 GCC10 不变、GCC14 +2,048 B。没有修改 OSLoader；[实机已测版不动](#dot-plot-point-verify)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,565,076 | `0815b1b7` | `d2ef31e6e9fabc6050ddabef4ce52a36725f4b9e35d02b0457c91c3b7edffd8f` |
| `normal/gcc14` | 3,618,296 | `a05828cd` | `2a96dc6af54fea24e96796be4775695d718a1c6a7ce246b104535855be746c0b` |
| `gcc10` | 3,567,124 | `7dbb9851` | `e4ed4553ed5e3f85ac219f7fbac047b35ac1e094370e4fdf668087ad67ad6338` |
| `gcc14` | 3,619,320 | `e3bb34ff` | `918233abc948208b101c8c9c092c0e4ab92bd5bcebdfac4f3df934340fb847f9` |

<a id="cas-power-bit-candidate"></a>
## 2026-12-15 · PB：整数幂与位运算保护（仅模拟）

[上一候选 MG](#cas-integer-candidate) 对极大整数幂仍可能用尽计算堆。PB 先判断能否精确容纳，常用幂走整数内核；位运算分配失败不再把零写入变量。[用户说明](USER_GUIDE.md#integer-powers) · [实机清单](DEVICE_VALIDATION.md#integer-powers) · [测量与代价](PERFORMANCE_RESULTS.md#integer-powers)

目录 `build/cas-power-bit-candidate/`。`normal/` 是默认布局，上一级是可选的热布局；勿跨目录拼包。System 静态 data 和 BSS 不变，SYS 增加 1,080 B（热布局 GCC10 为 3,128 B）。没有更换 OSLoader；[实机已测基线](#dot-plot-point-verify)不动。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,564,052 | `7d23e27d` | `04556799cbe253844368e62b731f3c8cddd16e750f13a1b3d53898d5a4a6fedf` |
| `normal/gcc14` | 3,617,272 | `45dd2cd9` | `5e7b5bcdf16ed06c26649689660b688dbe0e1adc126b399243828926e1da3d25` |
| `gcc10` | 3,567,124 | `cc57ec1f` | `a300b833fdbf01d44d792da9287ed9f9ec156351f1dafb63f21c591a9d2bbfb3` |
| `gcc14` | 3,617,272 | `7634b681` | `666178380a375e8ff7462e8e311f9a7440a9f24ad0360bce00574f3e4d96d744` |

<a id="cas-integer-candidate"></a>
## 2026-12-15 · 大整数计算 MG（仅模拟，未刷机）

[上一候选 MC](#cas-binding-candidate) 中，汉明距离可改写共享的大整数；最大公约数在特定内存分配失败时可返回假零。MG 修复两项，旧存档中已保存的错值不会自动恢复。[实机核查](DEVICE_VALIDATION.md#integer-safety) · [成本与边界](PERFORMANCE_RESULTS.md#integer-safety)

目录 `build/cas-integer-candidate/`。默认布局在 `normal/`，热布局在上一级，选一套且不要跨目录混用配套文件。OSLoader 未改。四套 System 静态 data / BSS 不增。下表是 System 镜像；已过实机核查的[旧基线](#dot-plot-point-verify)单独保留。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,562,972 | `3fa45487` | `0a710811301dea4f83e6f0021c019b654b39b4838bbd910e250b4e1f55166d81` |
| `normal/gcc14` | 3,616,192 | `4469d2dd` | `d48ec3dcdaacbba58fd85bbbccbfbf43edfae53f00f5ad481c18dbe60666970e` |
| `gcc10` | 3,563,996 | `e78a5eeb` | `fe106efc843a9c7a0a4f29f7ea908bbcb2b4f4844844d316fb2129ea3595c5bc` |
| `gcc14` | 3,616,192 | `1ae6ae0f` | `340c02ba4d98517eaa57ff22c3178ad8a92fbaaef0cfd691a2e1ec19b12585b8` |

<a id="cas-binding-candidate"></a>
## cas-binding-candidate · 退出再进，变量不再退回旧值（2026-12-15，未刷机）

从[精确短输入版](#cas-input-candidate)修复已有变量的复合更新和索引写入。支持的复合操作成功后走现有保存流程；本次右侧算式报错不会把原值改成 undef。详见[操作与边界](USER_GUIDE.md#saved-bindings)、[验证记录](PERFORMANCE_RESULTS.md#saved-bindings)。

GCC10/14 ARM 模拟默认和组合各 172 项。默认在 `build/cas-binding-candidate/normal/`，组合在上一级，静态 RAM 均不变。按各目录 `SHA256SUMS` 使用对应 System 和既有 opt55 配套加载器；USB 充电仍关闭。[实机回退](#dot-plot-point-verify)。尚未包含大整数幂内存保护、高位汉明距离或极窄 Beta 区间改动；部分旧函数仍可能误改引用的数据，重要值请额外备份。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,560,900 | `ceca3a0f` | `f70b5e67c64125d7b9de1e14dac8a07e5dcc4b86fb19a98fc197d02534d36072` |
| `normal/gcc14` | 3,614,128 | `f649ce81` | `6786f916035f9c943f480a71f30f195a8159986b00e4226b4ce5d176c5e5b95b` |
| `gcc10` | 3,562,948 | `c35ef983` | `5f8416bd19a13dc735ad6d2eee346dad1ea941bd3b0532dfe8b8c08fce70e0a7` |
| `gcc14` | 3,614,128 | `12e805ef` | `9d1544e30c94c558ff14f9883389c10f34d0eb27b84a4125428c34f15f20fc0e` |

<a id="cas-input-candidate"></a>
## cas-input-candidate · 缩短日常四则和整数矩阵的输入路径（2026-12-15，未刷机）

从[特殊函数版](#cas-special-candidate)出发，不换 Giac，不改变按键。只在默认语义和整条输入都满足条件时，直接构造整数、分数或纯整数向量/矩阵。显示、历史、F<>D 和取消继续使用原结果路径。见[操作与例题](USER_GUIDE.md#exact-input)及[分组测试](PERFORMANCE_RESULTS.md#exact-input)。

GCC10/14 ARM 模拟组合、默认各 170 项；每个 SYS 多 2,048 B，静态 RAM 不变。`build/cas-input-candidate/normal/` 是默认，上一层为 CAS 热布局与中等规模平方根求和组合。加载器仍按对应 `SHA256SUMS` 使用 opt55 配套件，USB 充电仍关闭。旧版本已知问题：复合赋值可能未持久化，两个相近的累计概率直接相减可能假零；均不属于本次短输入改动。[实机回退 dot-plot-point-verify](#dot-plot-point-verify)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,560,908 | `45a5243a` | `c37470111fd69a3008872f068cec4fa0a9aea27a03abf3d804633418c3772cdd` |
| `normal/gcc14` | 3,614,128 | `85021869` | `69f9f4371ec35fb2a8420bfbb2d392c287fbe591667e1fbe7e47ac9548c1d68d` |
| `gcc10` | 3,561,932 | `d6f3bfaa` | `42c59ac99fbfedfc3537944073e06de7bd6ca3a4b5608eafa3a1c6ac63bec20e` |
| `gcc14` | 3,614,128 | `066763cf` | `e89240dd3258bbdd0d1eacc400dab84d2fa04c0b3022acc803b42fa18ed927bd` |

<a id="cas-special-candidate"></a>
## cas-special-candidate · 修正角度误差与不稳定的 Beta 分位数（2026-12-15，未刷机）

在[切线版](#trace-tangent-candidate)上，`DEG` 下的 `Beta(1/2,1/2)` 现在也等于 π，不再是约 114.61。`betad_icdf(600,800,0.75)` 多次计算均为约 0.437474466068，不再随机试根。超出适用范围的迭代会拒算。**两个上尾累积概率很接近时，区间概率仍可能误显为 0**，详见[例题和限制](USER_GUIDE.md#special-functions)及[回归与代价](PERFORMANCE_RESULTS.md#special-functions)。

宿主与 GCC10/14 ARM 模拟通过，组合、默认各 168 项。SYS 分别增加 11,312 B、12,336 B，静态 RAM 不变。`build/cas-special-candidate/normal/` 为默认，上级目录为 CAS 热排序与中等规模 sqrt 求和组合。两种都与本目录 `SHA256SUMS` 指定的 opt55 加载器成套；USB 充电仍关闭。[旧实机回退 dot-plot-point-verify](#dot-plot-point-verify)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,558,860 | `edd15816` | `b0391fce2e7a869294a3f60d6da6c1b1efda0815937d839ee3509de33658cedc` |
| `normal/gcc14` | 3,612,080 | `ab3ec319` | `4b396f79b45c5f193f88af60801edbdc88321da066217238c6983468ad1692e2` |
| `gcc10` | 3,559,884 | `64665c7e` | `bba8b14a81d20cb6a06fbc570ceb3558f0726bbe2eefe98b4af628036d4dc3e8` |
| `gcc14` | 3,612,080 | `c5fd927b` | `1a2c92063d5077bc89d3358594e1d4b80e9f61857d7edfcee3d0ec11dfaa7781` |

<a id="trace-tangent-candidate"></a>
## trace-tangent-candidate · 把斜率和切线带回 Calc（2026-12-15，未刷机）

在[圆弧积分版](#cas-arc-candidate)上，`PLOT` 追踪时按 `5` 看导数，按 `MATH → F2` 复制斜率、`MATH → F3` 复制点斜式切线。回 Calc 后按 `SHIFT + )` 才粘贴，不自动求值、不改图。切线是当前点的数值快照。`f'~` 表示两侧采样近似；不可稳定测量时保留原剪贴板。按 `5` 返回普通坐标复制。[操作示例](USER_GUIDE.md#trace-tangent) · [代价与回归](PERFORMANCE_RESULTS.md#trace-tangent)。

主机回归和 GCC10/14 ARM 模拟通过，组合、默认各 162 项。SYS 四路各增加 1,120 B，静态 RAM 不变。部分 Python 脚本首轮模拟读数增加，未修改解释器或加载器。`build/trace-tangent-candidate/normal/` 为默认，上级目录为 CAS 热排序与中等规模 sqrt 求和组合。配套使用各自 `SHA256SUMS` 中的 opt55 加载器和 SYS；USB 充电仍关闭。[实机回退 dot-plot-point-verify](#dot-plot-point-verify)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,546,524 | `894b9eb8` | `0d2b9251d216208554a1becde95158ca60f444eb90a420c8704d008c6a87e31b` |
| `normal/gcc14` | 3,599,744 | `b0f32e15` | `3e1c65f752ae898659a7a52cd2e8d8d89d8dcf7b9b6cb8de141d932f09b479a2` |
| `gcc10` | 3,548,572 | `5933c6ee` | `5de06b9f7e454b57ac47d950ee00e329c1c6dbc943c7d909aab6fcd2b9a2c114` |
| `gcc14` | 3,600,768 | `ca973c97` | `e49cb92a1b720dee2224d92d9b42cfe8eaf292eeb0864014bf11b59bba269ff9` |

<a id="cas-arc-candidate"></a>
## cas-arc-candidate · 圆弧定积分与单次小数预览（2026-12-15，未刷机）

在[长整数存储版](#grid-decimal-candidate)上，修复 DEG 下 `int(sqrt(1-x^2),x,0,1/2)` 给出互相矛盾的两项。这里求的是同一个面积，EXACT 只应返回等价于 `π/12+√3/8` 的一项，约 `0.478305738745`。可直接用 `F3: F<>D` 预览支持范围内的圆弧面积；不对任意含反三角函数的答案开放近似。[操作与角制](USER_GUIDE.md#arc-preview) · [速度与退化](PERFORMANCE_RESULTS.md#arc-preview)。

主机测试和双编译器 ARM 模拟通过：组合、默认各 160 项。静态 RAM 不变；相对上一版，默认布局 SYS 增加 5,120 B，组合增加 6,144 B。**这不是所有 DEG 特殊函数的修复。** Beta、Gamma 等路径的独立研究与实验性 loader 都不在本包。若只需很窄区间的数值结果，选 DEC；精确根式变形有时更慢。

`build/cas-arc-candidate/normal/` 为默认配置，上级目录为 CAS 热排序与中等规模 sqrt 求和组合。配套使用各自 `SHA256SUMS` 的原 opt55 加载器和 SYS；USB 充电仍关闭。[实机回退 dot-plot-point-verify](#dot-plot-point-verify)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,545,404 | `7e0f8ea6` | `d3035d7f671fce8981d564825a38724bbff88f82eac7ee8585ff40cf329da673` |
| `normal/gcc14` | 3,598,624 | `718287ad` | `c454b669bad31634674338e7f26c12ea585ce97c09b17bee35095b024e949308` |
| `gcc10` | 3,547,452 | `489e0ed2` | `205718b947b46da656c2967c353f7e9938ed58c829a56b19adf5a907ab55e5d1` |
| `gcc14` | 3,599,648 | `93059c87` | `c3ea99a8f2d12e0657f6c2e391ab4bae439b02e89545218cb7f3c0ca367d6cbc` |

<a id="grid-decimal-candidate"></a>
## grid-decimal-candidate · 长整数矩阵与列表读写（2026-12-15，未刷机）

在[有限点极限版](#cas-removable-candidate)上改进数据恢复和保存。`L1` 输入 `123456789012` 后按 `F5`，即使本次保存遇到已检测的内存不足，也有独立提示并保留草稿。没有改动存档格式，也不需要转换现有数据。[使用及重试](USER_GUIDE.md#grid-memory) · [按键、压力和反例](PERFORMANCE_RESULTS.md#grid-memory)。

主机九组及组合、默认各 156 项双 ARM 检查通过。静态 RAM 不变，GCC10 的 SYS 增加 24 B；GCC14 组合增加 40 B、默认增加 2,088 B。`build/grid-decimal-candidate/normal/` 是默认配置，上一级组合配置另开 CAS 排序和中等规模 sqrt 求和。每套只搭配自身 `SHA256SUMS` 中的 opt55 引导器和 SYS；USB 充电仍关闭。**没有加入实验分页器或后续角度研究。[实机回退仍为 dot-plot-point-verify](#dot-plot-point-verify)。**

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,540,284 | `a607483a` | `4a43655fb8ed8680fe7fa7b15cac08e8f8b73d350779aa280529e83c656ad13b` |
| `normal/gcc14` | 3,593,504 | `7a654fdd` | `a4fe275a5d8bc72f5df935a02768e068598c657de7df649c974d73ece38ec19d` |
| `gcc10` | 3,541,308 | `7a4e4396` | `ae2aa37b09bb3b3cf9c245f063eddc9920acbdd1cf73e56e5287af6f1dc4a0ef` |
| `gcc14` | 3,593,504 | `7506686f` | `28465105112e35cfce9a902606f82843ebfe567ba62e323705c363b1ec165fbb` |

<a id="cas-removable-candidate"></a>
## cas-removable-candidate · 展开式不必先手动因式分解（2026-12-15，未刷机）

在 [一元方程与不等式版](#cas-polynomial-candidate) 上修正一类有限点解析商极限。例如 `limit((sqrt(1-2*x+x^2)-1+x)/x^2,x,0)` 过去返回 `undef`，现在直接得到 `0`。没有将 `sqrt(x^2)` 一概替换为 `x`。[操作与边界](USER_GUIDE.md#removable-limit) · [同答成本和回退](PERFORMANCE_RESULTS.md#removable-limit)。

主机九组及两种配置各 154 项双 ARM 检查通过。静态 RAM 不变；SYS 相对此前 S 增加 4,144 B（默认 GCC14 增加 2,096 B）。`build/cas-removable-candidate/normal/` 为默认配置；上一级组合配置另开 CAS 函数排序和中等规模 sqrt 求和。每套仅搭配自身 `SHA256SUMS` 对应的 opt55 引导器和 SYS，USB 充电仍关闭。**没有加入实验加载器、变量存储改动或后续角度研究。[实机回退仍为 dot-plot-point-verify](#dot-plot-point-verify)。**

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,540,260 | `860975bc` | `30d9f635d83f38417e871913c1f9e788525194c0704d8c98222e8e46023c8d9e` |
| `normal/gcc14` | 3,591,416 | `11af1969` | `70a8894fb4eb6d8e8d4355d877b31ba4173dc0422e01b152889b69fafceaf655` |
| `gcc10` | 3,541,284 | `1786fa5e` | `6731d0cda5379f60a056142ae4caa032bde810b032db3c2ad5f8b4267ee42c65` |
| `gcc14` | 3,593,464 | `a3bb1407` | `bfb5f7246c5f8906021c81a4a7b773a4a1e6b9a746bda3eef04ca096b6378ad8` |

<a id="cas-polynomial-candidate"></a>
## cas-polynomial-candidate · 解一元方程组时保留排除条件和端点（2026-12-15，未刷机）

在 [矩阵容差修复版](#cas-epsilon-candidate) 上增加一条有界的实数 `solve` 路径。`solve([x^2=4,x!=2],x)` 只剩 −2；`solve(2*x^2<1,x)` 不再多报一个闭端点。区间很窄时，宁可保留精确式，也不要把两个端点显示成同一个小数。[操作说明](USER_GUIDE.md#scalar-solve) · [验证记录与速度代价](PERFORMANCE_RESULTS.md#scalar-solve)。

主机九组、两种配置各 152 项双 ARM 检查通过。静态 RAM 不变，SYS 比上版增加 8,232 B（默认 GCC 14 增加 9,256 B）。`build/cas-polynomial-candidate/normal/` 是默认配置；上一级另开 CAS 函数排序和中等规模 sqrt 求和。每套只用各自 `SHA256SUMS` 对应的 opt55 引导器和 SYS，USB 充电关闭。**不含实验性加载器，不改设备；[实机回退仍为 dot-plot-point-verify](#dot-plot-point-verify)。**

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,536,116 | `898d411e` | `35ec568fb5d7ffd4e3bdf94802d78ce1b9c66154d265887edcd1e4ba17b5cb6e` |
| `normal/gcc14` | 3,589,320 | `9326da2d` | `8eaa0af05bc86f92ca5551a117de548f9f4762f8b85d4a4d2d7b96f1fcee0a71` |
| `gcc10` | 3,537,140 | `1a1f2f04` | `4e9c9a67534756bf02cc649cff028dd29cbdb2af9711ca1e2c84bacc32a7f0b0` |
| `gcc14` | 3,589,320 | `69349753` | `b0dbf6bd3609520a2c6fbcb722913cc4fc6a77fe780c89713bfc2d241b85a2a7` |

<a id="cas-epsilon-candidate"></a>
## cas-epsilon-candidate · 改过 Digits 后，矩阵不再无故退回慢路（2026-12-14，未刷机）

在 [残差图版](#stats-residual-candidate) 上，只改 DEC 小矩阵的默认容差识别。`Digits(6)` 或 `Digits(12)` 让默认值在 Giac 内重新打包，旧判定误以为用户改了容差。现在仍需通过原有的精确主元判定，**不**放宽容差、尺寸或秩条件。[按键检查](USER_GUIDE.md#matrix-precision) · [成本与代价](PERFORMANCE_RESULTS.md#default-epsilon)。

主机九组、两种配置各 148 项双 ARM 检查通过。静态 RAM 不变；默认 GCC 10 的 SYS 增 1,024 B，另外三套等长。`build/cas-epsilon-candidate/normal/` 为默认配置。上一级的对照额外开启 CAS 排序和中等规模 sqrt 求和。按各自 `SHA256SUMS` 使用匹配的 opt55 引导器与 SYS；USB 充电仍关闭。**没有合入任何加载器实验。硬件回退仍为 [dot-plot-point-verify](#dot-plot-point-verify)。**

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,527,884 | `3f342944` | `2a66dd527f03c1a7fef52a362d068bad87ebbefa80a5d8d832e22ac780938b53` |
| `normal/gcc14` | 3,580,064 | `55349cbf` | `9e73702b7b3c73ee203c287e93bf6827702fc887dfc8868f8edfbdde3a3328b8` |
| `gcc10` | 3,528,908 | `015fb2a6` | `97cea0852a25d8be9c095d99d7296df7f8983a94219c2cc8b9f355dbdcbee1b9` |
| `gcc14` | 3,581,088 | `b7fecd91` | `9b6da579737b09ed68f7c44c6ebf3d933789e4c42305f985bfa386d727ca1f48` |

<a id="stats-residual-candidate"></a>
## stats-residual-candidate · 列表和 Python 可直接读残差图（2026-12-14，未刷机）

在 [cas-atan-candidate](#cas-atan-candidate) 上，配对数据的散点页再按 `F4 Resid` 可读每一行的 `e=Y−拟合值`，`↑` 跳到绝对残差最大的行。再次按 `F4 Plot` 回到原散点，不删点，不改槽位或 `Ans`。详情见[按键和算例](USER_GUIDE.md#residuals)及[数值边界、代价和实测](PERFORMANCE_RESULTS.md#residual-view)。主机九组和两种配置各 146 项双 ARM 检查通过。静态 RAM 区域不变，系统文件增 2,280–4,328 字节。

`build/stats-residual-candidate/normal/` 为默认配置；上一级另开 CAS 函数排序与中等规模 sqrt 求和。按各自 `SHA256SUMS` 使用配套 opt55 引导器和 SYS；USB 充电仍关闭。**硬件回退仍是 [dot-plot-point-verify](#dot-plot-point-verify)。**

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,526,860 | `f4fa5b38` | `e4c333ffafb298907da455406b820b26b8abe6deb2da760a15a38d2824f24e17` |
| `normal/gcc14` | 3,580,064 | `34bb682f` | `94ca7de579cc50aa49701e85a29a1a46e637d80b18220c288ebe926103706372` |
| `gcc10` | 3,528,908 | `cd6cbf4e` | `1af5bddfbdaaba633c667e7edb2d47a9ac39049ddca0d0d4b9f980f9c1cf228c` |
| `gcc14` | 3,581,088 | `3a3d6801` | `1effdb2f45fd8bcd50af3408ae3315ef2b4b4154f5bd3abd0e44a6e3913ae008` |

<a id="cas-atan-candidate"></a>
## cas-atan-candidate · 保留反正切的定义域和角度单位（2026-12-14，未刷机）

在 [python-literal-candidate](#python-literal-candidate) 上只改 Giac 的 `usual.cc`。`atan((1+x)/(1-x))` 不再提前改写成会丢失极点的式子。代入 `x=1` 报 `undef`，角度制代入 `x=0` 得 45。接近特殊角的有理数不再冒充精确角。普通 `atan(x)` 跳过两次不必要的有理化；这不等于所有反三角函数都变快。两种配置各 144 项双 ARM 检查、主机九组通过。[操作说明](USER_GUIDE.md#atan-checks) · [测量与回退](PERFORMANCE_RESULTS.md#atan-domain)。

`build/cas-atan-candidate/normal/` 为默认配置；上一级另开 CAS 函数排序及中等规模 sqrt 求和。按各自 `SHA256SUMS` 使用配套 opt55 引导器和 SYS；USB 充电仍禁用。**硬件回退仍是 [dot-plot-point-verify](#dot-plot-point-verify)。**

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,524,580 | `66d6ca24` | `4b9ea16ef03187810266b480dec200f577c7f285c9452be78abc3c4716a8d136` |
| `normal/gcc14` | 3,575,736 | `c5a1adff` | `3f5e3f2e9072708d66a7a4555c07d572004555651879a37413506b251106966b` |
| `gcc10` | 3,526,628 | `b7c8a33a` | `33eada93f8a369b61b09609fa778051e2040b3d4522bdeaa32a7b29daff6adfe` |
| `gcc14` | 3,577,784 | `0283b5c9` | `35e44f67c340b0629e549d1bbc6c66a81a7017d4d1483efeaec799cf67c10fd3` |

<a id="python-literal-candidate"></a>
## python-literal-candidate · 减少 Python 启动和重跑时的分页（2026-12-14，未刷机）

在 [cas-integrals-candidate](#cas-integrals-candidate) 上只调整 MicroPython 的两个 C 编译单元。保持解释器、变量编号、语法、GC、停止检查和 RAM 不变；文件增加 856 / 848 字节。每种配置通过 142 项双 ARM 检查，主机九组通过。包含 `F5` 按键和输出回显的二十段脚本中，首次模拟页读合计减少 33%–38%；这不是实测启动时间。[操作说明](USER_GUIDE.md#python-rerun) · [局部性、限制和回退](PERFORMANCE_RESULTS.md#python-tokens)。

`build/python-literal-candidate/normal/` 为 CMake 默认配置，上一级另开 CAS 函数排序与中等规模 sqrt 求和。使用各自 `SHA256SUMS` 中配对的原 opt55 引导器和 SYS，USB 充电仍关闭。**硬件回退仍是 [dot-plot-point-verify](#dot-plot-point-verify)。**

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,524,580 | `51c9a180` | `6e56d7cc086cbdbf1002d8b23128e293fb757a83f4f9ba1ba7961dcbfc90c6fd` |
| `normal/gcc14` | 3,574,712 | `35b5dbcb` | `ecce267e0f7ea14a13112652e7531c52892ee0008a9d22c1bdc499ba134d4d3f` |
| `gcc10` | 3,525,604 | `7054b14a` | `35a4a28365d5f8450bd442d29bae99e33bdbea02b5172ebdf36cc029982a75a0` |
| `gcc14` | 3,577,784 | `f6671b9d` | `84574cf9c1a26170220e9cdf8203922296f2e1cd952a83e94619e532a62366a9` |

<a id="cas-integrals-candidate"></a>
## cas-integrals-candidate · 负半次幂积分（2026-12-14，未刷机）

修正 `int((1-x^2)^(-1/2),x,0,1)` 的矛盾双值。现在返回 `π/2`；对应原函数在 `RAD` 是 `asin(x)`。基于 [surface-fast-candidate](#surface-fast-candidate)，保留原有绘图与计算功能。[为什么和怎样检查](USER_GUIDE.md#integral-checks) · [取舍和实测](PERFORMANCE_RESULTS.md#cas-inverse-root)。

`build/cas-integrals-candidate/normal/` 使用 CMake 默认配置；上一级启用额外的 CAS 函数排序与中等规模 sqrt 求和。每种配置均通过 140 项双 ARM 测试，主机九组通过；额外两组各 184 条独立数值对照见性能记录。使用各自 `SHA256SUMS` 中配对的原 opt55 引导器和本轮 SYS，USB 充电关闭。**未实机验收，已验硬件回退仍是 [dot-plot-point-verify](#dot-plot-point-verify)。**

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,523,724 | `e8158a50` | `1e5e582a053ac0bfc99100c6622b28a7c18b6d9c71b562682953d0c97c5adcbf` |
| `normal/gcc14` | 3,573,864 | `50daa7b7` | `ec5361994915ab8b40f888016a3624a995ddb289ec47d73a365d5a8b433ad973` |
| `gcc10` | 3,524,748 | `7988aa9a` | `d45262c6cbcc186a5e11e7bfc0e33e1ae403687764f03c257e43bacd6445c7ec` |
| `gcc14` | 3,576,936 | `5b0a9fe1` | `3797b6a907f371ec1edb8f7ecc13087780a4343bcba863db09e151759754c692` |

<a id="surface-fast-candidate"></a>
## surface-fast-candidate · 缩短 3D 转动重画（2026-12-14，未刷机）

基于 [cas-memory-candidate](#cas-memory-candidate)，只改 3D 的屏幕填色，不改公式、25×25 采样网格、视角、示例或按键。[操作要点](USER_GUIDE.md#surface-camera)与[真机复核](DEVICE_VALIDATION.md)。工具链模拟下，普通右转一步的 ARM 指令约少 35% / 37%，并非 LCD 帧率承诺。已有三角形裁剪器保留，继续处理越界或可能分成两段的行。

`build/surface-fast-candidate/normal/` 使用 CMake 默认配置；该目录的上一级使用复核配置（另开 CAS 函数排序和可选的中等规模 sqrt 求和）。每种配置的 138 条 ARM 回归均通过；每个固件的 10,080 个 3D 视角逐帧对照通过，主机九组也通过。各目录的 `SHA256SUMS` 核验配对的同编译器原 opt55 引导器和 SYS，USB 充电仍关闭。**硬件回退基线仍为 [dot-plot-point-verify](#dot-plot-point-verify)**。[性能、取舍与复现](PERFORMANCE_RESULTS.md#surface-rows)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,519,372 | `98ee86a4` | `a27851008416eb4c8fc18516d2cdb3212469338fc5625f3311c7050762bcbf5e` |
| `normal/gcc14` | 3,570,544 | `25d255e3` | `f3c941b08a616010c212329b65c698382078971eb455e2334bd99e397535a80a` |
| `gcc10` | 3,521,420 | `f79920ea` | `7f2119e4c989c30b2d6c3423641bf2308b366b4b95cc99bb8108d27095fb3118` |
| `gcc14` | 3,570,544 | `01e8c6d9` | `053aa4162ed495a1124f708448ac79da87f2892c06633b250255d55cc609a768` |

<a id="cas-memory-candidate"></a>
## cas-memory-candidate · 组合数、素数与低内存恢复（2026-12-14，未刷机）

基于 [python-fast-parse](#python-fast-parse)。修正 `binomial(-3,2)` 的结果为 6；大参数、低阶或接近上界的组合数按小的一侧计算。`binomial(600,300)` 现在给出 180 位精确整数。之前在组合数或阶乘超限时，错误可能藏在列表、取模和赋值中；现在会报错，并保留原 Ans 和被拒绝的那次显式赋值的目标。保留三参数二项分布、非整数及符号路径。

符号引擎仍为当前 Giac；只更换有界的组合数核和适用的 32 位素性测试轮。目标库中不抛异常的标量分配缺内存时曾进入 abort；候选允许启动、重置等原有失败分支真正接管。**不保证全部内存不足都可恢复**。见 [操作说明](USER_GUIDE.md#combination-checks)、[性能与风险](PERFORMANCE_RESULTS.md#cas-limits) 和[实机清单](DEVICE_VALIDATION.md)。

本地 `build/cas-memory-candidate/`。`normal/` 为 CMake 实际默认选项（关闭 CAS 重排和可选中等规模 sqrt 快路），根目录 `gcc10/` 与 `gcc14/` 开启两者，与上一轮组合包对应。两种配置均保留 VM 优化、关闭 USB 充电，使用同编译器 opt55 原引导器。各组有独立 `SHA256SUMS`，不要跨组混配。两组各 136 条双工具链 ARM 回归均通过，另有主机回归。无真机验证；回退仍用 [dot-plot-point-verify](#dot-plot-point-verify)。

| 构建 | SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `normal/gcc10` | 3,518,228 | `189153e6` | `d4f282584f3f4ec42f1d9c5b2d8561e1ba20d7f2f919fd704eb4e6feb491fbfa` |
| `normal/gcc14` | 3,568,376 | `21c1c54d` | `8824c957b9fe7a92723c230d7062d9da5f12528712bd23ec068a1c999eb214fb` |
| `gcc10` | 3,519,252 | `31a4dc90` | `f0f6eef3cdcd419b559e0957236683157d7340593defbf17629084439817b215` |
| `gcc14` | 3,569,400 | `950aae2f` | `d1557b825129653b96ecfb2387954887c4d3175abc059d4face3ac2ab3a4e1cd` |

<a id="python-fast-parse"></a>
## python-fast-parse · Python 运行与编译（2026-12-14，未刷机）

默认在经过验证的 GCC 10.3.1 / 14.2.1 下加速 F5 脚本运行，保留 MicroPython v1.28.0、相同输入和停止路径。不是用精度或循环上限换速度。[独立台账](PERFORMANCE_RESULTS.md#python-runtime)包含读页、次轮复算、栈、单项退化与三个独立开关。

**三组包的用途不同。** 本机 `build/python-fast-parse/` 下每组均有 `SHA256SUMS`，引导器复用同工具链 opt55 原文件。为与前轮保持变量一致，三组均沿用已审计的 `HP39_ENABLE_AUDITED_SQRT_STREAM=ON`（原始 CMake 此项默认关闭），这里的“默认”只指新 VM 与布局开关。先核验目标子目录，不能用目录名推断编译选项；请勿混配。仍以 [dot-plot-point-verify](#dot-plot-point-verify) 作为真机回退基线。

| 构建（GCC 10 / 14）| SYS 字节 | 符号校验值 | SYS SHA-256 |
|---|---:|---|---|
| `default/gcc10` VM 默认 | 3,518,228 | `ba63a900` | `fdb0d1ca63dcccfeaab959cff9578f54a25d56a11e58dece120b42804c74b9ff` |
| `default/gcc14` VM 默认 | 3,568,376 | `d16a6251` | `4321159c41a5b83f50a365a80b1040c9de21ed360f72df413c8ffb077d5e7361` |
| `gcc10` 另开 CAS 重排 | 3,518,228 | `839103a0` | `2f47b4cb6bc1be3309d9fdfe4ca1694d3c461538c11c6f33391f3dab240dc7ec` |
| `gcc14` 另开 CAS 重排 | 3,568,376 | `392387db` | `f116460158b27e29f3d27828ef937cb945213cc3e11c5fc188e19b90d03ae62f` |

`ordinary/gcc10` 和 `ordinary/gcc14` 是算法相同、两套布局关闭的消融对照。不是默认选项，因为部分脚本显著增加复算读页。三组构建分别通过双工具链合计 128 条 ARM 验收命令，另有主机回归。原 [P](#python-draft-motion) 与 [H](#hot-cas-layout) 路线均用相同源码配置重建、逐字节比对通过。只有模拟数据，见[实机清单](DEVICE_VALIDATION.md)。

<a id="hot-cas-layout"></a>
## hot-cas-layout · 可切换的 VROM 函数布局（2026-12-14，未刷机）

在 [Python 编辑候选](#python-draft-motion) 上只改链接顺序，源码选项 `-DHP39_PROFILE_VROM=ON`；**默认 OFF**，关闭后同编译器 ELF 和 SYS 逐字节恢复。仅使用 ARM GCC 10.3.1 与 14.2.1 已测布局。没有改运行时算法、时钟或引导器。独立候选目录 `build/hot-cas-layout/` 中 `gcc10/`、`gcc14/` 分别使用对应 opt55 引导器，不混用。真机回退仍为 [dot-plot-point-verify](#dot-plot-point-verify)。

| 目录 | System 字节 · 校验字 | System SHA-256 |
|---|---|---|
| `gcc10/` | 3,514,972 · `0f94c522` | `35f58eb8e60c7e8af6debd238a903687fe13c42b9dd391455bce7490a0b6bab7` |
| `gcc14/` | 3,564,080 · `1570e159` | `3474d00a62c425cfc8873e1584712b6d004a56306be74c89d4c76a367b05cd67` |

93 项分组回放模拟读请求 41,540→30,016 / 40,257→28,650；另加 20 项独立冷算和复算输出、模式及备用值一致。静态 RAM 不增加，SYS +1,024 / +0 B。少数 2D、3D、Python 路径读请求增加。验收为 9 组宿主、双 ARM（122 主回归及两组额外内存拒绝）、两次切换、独立冷/热路径与符号和入口检查。详情见 [性能复核](PERFORMANCE_RESULTS.md)；不以读页代替实机耗时。

<a id="python-draft-motion"></a>
## python-draft-motion · MicroPython 草稿和输入框（2026-12-14，未刷机）

在 [cas-surface-candidate](#cas-surface-candidate) 之上，只改 Python 编辑与输入框，不改 VM、时钟、引导器或数学算法。使用 `build/python-draft-motion/` 下同目录配对的 `ExistOS.sys` 和 `OSLoader.sb`。后者仍为本机 opt55 对应版本，不能混用工具链；已验收的真机回退包仍为 [dot-plot-point-verify](#dot-plot-point-verify)。

| 目录 | System 字节 · 系统校验字 | System SHA-256 |
|---|---|---|
| `gcc10/` | 3,513,948 · `64074b06` | `1aa9b40c899115ae08bc3c144f010aea230e7c179e84d053bc22dea20ff6e640` |
| `gcc14/` | 3,564,080 · `5847d0bf` | `61ab3a12f690b913659c76df9b4c6aee9aaae732f68b92d74e2d0a2b2c6a70ce` |

- **输入**：光标同行移动复用行位置，相邻行切换只恢复旧光标、画新行或小范围滚动。`input()` 只重画变化区域。行合并、切页、全刷等仍按需要完整重绘。草稿仍只在 RAM 中，容量 1,024 字节，文件运行上限 8 KiB，输入上限 64 字符。
- **ARM926 模拟**（依次为 GCC 10 / 14，不是实机耗时）：9 字节短稿输入和退格 20 键，翻译块 30,413→13,943 / 30,463→13,098。近 1 KiB 密集多行上下 20 键 265,857→24,813 / 274,668→24,610，刷新 650,240→117,760 像素。长短行混排同按键 263,570→37,864 / 273,036→36,646。两次交互提示的 12 次编辑合计 104,448→1,838 像素。一次运行中包含多键队列的 205 帧共 2,070,016→923,242 像素；勿将这些比值计作计算或整机加速。
- **代价和边界**：两版 SYS 均增加 992 B，静态 data/BSS 不变；打开程序浏览器分配 5,084→5,092 B，另开草稿时 1,172→1,180 B。各 5 处申请失败后均能恢复，重跑并退出，堆占用回到启动前。Calc 的 93 项输出不变，四组起始清缓存的读页模型 41,449→41,540 / 40,537→40,257；GCC 10 单独冷算含四个独立根式的 EXACT 2×4 RREF 仍有 941→1,074 次读的退化。函数重排另行对照，不计入此包。
- **验收**：宿主机 9 组、两工具链各 61 组 ARM 回放，加独立的 [内存拒绝测试](tests/arm/python_bounds.py)。[草稿](tests/arm/draft_motion.py) 709 帧、[输入框](tests/arm/prompt_motion.py) 205 帧的白盒 LCD 逐帧对比均一致。`motion-only/` 单独保留光标改动对照。目录内 `REPRODUCE.md` 记录复现步骤；`sha256sum -c SHA256SUMS` 校验配对文件。

<a id="cas-surface-candidate"></a>
## cas-surface-candidate · 整数核、DEC 根式方阵与 3D 编辑（2026-12-14，未刷机）

**候选与回退。** 在 [cas-dec-log](#cas-dec-log) 的实数流和正值等差对数上分别测试整数核、DEC 证书、3D，以及组合。以下为本地双工具链重编译和 ARM926 模拟结果，不是实机耗时或整机倍数。实机验收基线仍是 [dot-plot-point-verify](#dot-plot-point-verify)。组合包 `build/cas-surface-candidate/` 使用原 [opt55](#dot-hardened-opt55) 同编译器的 `OSLoader.sb`，未改充电设定或引导程序。校验时不要混用两个工具链的文件。

| 本地目录 | System 字节数及 SHA-256 | OSLoader 字节数及 SHA-256 |
|---|---|---|
| `gcc10/` | 3,512,956 · `6490a0192f7f077400da5de9bcaad184afaa778426a0d72b59c9b80769634026` | 100,656 · `1c6749c13727398f2a03a45317bc74ca8c6ab4f1ad256e0001a25a2728097dfa` |
| `gcc14/` | 3,563,088 · `8efc51b5f3ae44fe979fcfaf99081b07537e77b2e5259519e9cc0b9e8513a808` | 98,752 · `be457866ea1baf50fb6a40482ae22f780892fab0cbcf26c6ac916bc1880a8bd5` |

- 组合包根目录和 `math-only/`（无 3D 改动）、`surface-only/`（无本节两项数学增量）均可在各自目录执行 `sha256sum -c SHA256SUMS`。三者共用前序 DEC 对数基础。组合版头校验字为 `5ed6058e` / `aac3a317`，独立重算符号表与原始 ELF 转出的二进制逐字节核对通过。回退到处理器底层原行为须用封存的实机版本，不是上述消融版。
- **数学。** 保留本机 Giac 和原有负数位运算语义；只改小整数分配/比较、单字除法及试除预筛等内核。`mp_div` 各在单独的 1 KiB 页内（`0x11dc00`/748 B，`0x11f400`/776 B）。对使用 3 或 4 个独立平方根生成元的 DEC 小方阵，只有精确消元、逐主元相对间隔和满秩证书都通过，才直接构造唯一的单位阵。非方阵、浮点输入、复数、奇异、非默认 epsilon、近退化或超预算，均不由此捷径返回单位阵。EXACT 不把近似当证明。
- **对照。** 两版各验证 217 个可证明方阵、19 个拒绝分派、4 个 EXACT 对照和 5 个实际旧路径回退。36 项的成功/错误状态和输出、7 次复跑、3 次报错后的 Ans 一致。前 35 项总模拟指令数 33,562,361→24,379,627 / 33,375,578→24,201,385，减少 27.36% / 27.49%，逐例中位数近持平。另列的第 36 项 `rref([[2,0,2],[0,sqrt(5),3],[sqrt(2),sqrt(3),1]])` 在 DEC 为 46,654,588→174,371 / 46,444,182→178,317 条指令。不是所有 RREF 都有该收益。另一个 93 项工作集输出一致，冷启动 VROM 模型扇区读 41,041→41,449 / 40,533→40,537，约 +0.99% / +0.01%，并非全指标下降。
- **3D。** 可从示例召回最近自定义公式及 XY 范围；输入时标注自动闭括号、支持跳转与空模板退格。查阅同一公式再确认时无需重采样，保留 Trace。`sin(x+y)` 的 `F1 ENTER` 加 4 个空轮询，采样 625→0 次，模拟翻译块 475,088→160,738 / 465,697→158,229，LCD 覆盖 102,639→65,024 像素；3D 活动对象 5,872→6,008 B（上限 6,144 B）。相对前序解析版，SYS 增加 2,080 / 2,072 B，静态 data 和 BSS 不增。
- **证据与复现。** `build/cas-selective-opt55/{fourway.log,ablation.csv,IMAGES.sha256}` 留有两项数学增量的四路独立消融。组合目录内 `REPRODUCE.md` 说明了 `evidence/` 中的测试范围、分组和例外。新增 [选择性数学](tests/arm/cas_selective.py)、[2D 示例槽](tests/arm/plot_starter.py)、[3D 召回](tests/arm/surface_recall.py) 和 [3D 括号](tests/arm/surface_pairs.py) 回放；原多曲线用例先确认 f1，避免把占位示例当用户曲线。详见 [操作手册](USER_GUIDE.md#launcher) 与 [真机清单](DEVICE_VALIDATION.md)。

<a id="cas-dec-log"></a>
## cas-dec-log · DEC 正值等差对数（2026-12-14，双 ARM 模拟，未刷机）

在 [已封存的实数流](#cas-dec-stream) 上增加可单独撤下的解析分支，仅在 Calc 顶层 DEC、四参数、整数递增上下限、至少 256 项、`ln(k*x+c)` / `log10(k*x+c)` 的系数均为字面整数且每一项严格为正时尝试。步幅为负时反看同一项集，不改变输入上下限语义。最后一项再前进一个步幅后的值限在 2⁵² 以内。原来的通用遍历仍至多一万项，`seq`、列表、`product`、EXACT 与含副作用的求和均不扩容。

- **为什么快**：不再为每一项都算 log。设最小参数为 a、步幅绝对值为 d，先提取至多 12 项让 u=a/d≥12，以 n 表示余下项数，b=a+nd。将剩余和写成 `n(log b−1)+(u−1/2)log(b/a)+C(u+n)−C(u)`。不直接相减两个很大的 log Γ，跨度短且偏移大时也不把 b/a 先舍入为 1。
- **算术前提及拒绝**：在严格二进制 64 位、基础运算正确舍入、`nextafter` 相邻值与无快速数学重排的前提下，各步向外扩界。对数由整数二进制规约后用 `2 atanh(z)` 展开到 z³¹，0≤z≤1/3，余项≤`2z/(33·3³²·(1−1/9))`。Stirling 修正 C 保留到 −t⁷/1680，t=1/u，正实轴上余项在 0 与 t⁹/1188 之间。无需假定设备 `log` 或 `lgamma` 正确舍入。连同实际 Giac 打包值一起检查 1–13 位有效数字的十进制舍入格；含零/非正或无法确认时不用解析结果。比如 268 项退回实数流；10023 项无法通过舍入格检查，且超出流式预算，交原 CAS，仍可能报列表上限。极小量和严重消去不凭猜测给数值。
- **独立复核**：在 `build/cas-dec-stream/log-study/` 用 320 位 MPFR 对照（报告原例另有 76 位 Decimal 直接累加），3,800 组中 111 组越界/域拒绝，3689 组两端夹住参考数，其中 3601 组通过显示检验、88 组回退。两个实际 ARM ELF 的 3689 对二进制端点均与宿主逐字节相同；这些样本是压力验证，并非本身构成证明。[ARM 对数测试](tests/arm/dec_log.py) 各 60 组 6/9/12/13 位显示，覆盖近 INT_MAX 的短区间、负斜率、大步幅、百万/十亿项、接近零的另一条 log1p 路径、舍入拒绝及在第二次 log 比值计算中按 ON。通用 [DEC 回放](tests/arm/dec_sum.py) 及其 240+36 压测也重跑通过。
- **同输入完整调用**：`sum(ln(x),x,1,5000)`，GCC 10/14 模拟翻译块 2169473→38698 / 2153573→38479，约 56 倍，比较对象是也能算对的实数流版；`sum(ln(x),x,2147483392,2147483647)` 为 84146→28860 / 83782→29194。不是硬件秒数或整机倍数。相对实数流 SYS 增 2048 B，data/bss 均不增。
- **模拟测试校正**：补上 1D 旧回放漏掉的单字母设置桩（原来误把配置锁队列当成计算请求）。大分数、求解器嵌套列表和超长三角闭式改用正向数值断言，并保留不规则标记矩阵、非实数和超范围拒绝；3D 在固定时间下验证每批 5 行、按住 ON 最多 1 行。先在实数流版分别通过 `numeric/fd/analysis/argument_edit/stable_card/recurrence_ui --compact/matrix_fd/radicals/surface/section`。
- 双工具链配对位于 `build/cas-dec-stream/analytic/gcc10/` 与 `gcc14/`，SYS 3510876 / 3561016 B，符号 `6a44a7e1` / `c8d63ea1`。加载器与 opt55 逐字节相同，不等于已验证新的实机电源行为。校验 `(cd build/cas-dec-stream/analytic && sha256sum -c SHA256SUMS)`；ELF 与源文件留在 `build/cas-dec-stream/evidence/v3/`。不覆盖原同级 `gcc10/`、`gcc14/` 实数流对照或既有实机基线。

```text
1c6749c13727398f2a03a45317bc74ca8c6ab4f1ad256e0001a25a2728097dfa  gcc10/OSLoader.sb
a7576154cb59e125e0549c7535627ac1efc262670e3d64f7b36358e80070e26d  gcc10/ExistOS.sys
be457866ea1baf50fb6a40482ae22f780892fab0cbcf26c6ac916bc1880a8bd5  gcc14/OSLoader.sb
f7273d72715619b7e59aafabe2fef61594dae508e6089139a3e7fc184c7f74ee  gcc14/ExistOS.sys
```

<a id="cas-dec-stream"></a>
## cas-dec-stream · DEC 多项求和候选（2026-12-14，未刷机）

在下方 opt55 的主树上只改 Calc 顶层 DEC 求和。双工具链先独立重建 opt55，`sys.elf` 与 `ExistOS.sys` 都和原件逐字节相同；再测试此次改动。配对目录为 `build/cas-dec-stream/gcc10/` 和 `gcc14/`，同目录 loader 复用对应 opt55 原件，**这不是 loader 的新实机验收**。回退基线仍是 `dot-plot-point-verify`。未提交、未推送。

- 报告中的 `sum(ln(x),x,1,5000)`，默认精度为 **37591.1435089**。旧版 1001 项碰巧可算（首项 ln(1)=0 被裁掉），1002 项失败；原因是通用逐项分支建列表，和已有的专用公式/实数流不同。
- 使用 32 指令、最多 8 个栈槽的纯实数计划；仅顶层 DEC、单字母哑变量、字面整数递增上下限、四参数。不对表达式做试求值；每 8 或 64 项筛查区间、定义域和病态抵消，再以 binary64 补偿累加，最后一次转 Giac 数值。条件数筛查**不是** libm 正确舍入证明。一般遍历 32–10000 项且权重×项数 ≤240000；不放宽列表、seq、product、脚本或嵌套求和。纯多项式、已有专用和式、带副作用、分支不明或误差筛查未过的输入回原路径。只保证被接纳的形式，不是任意式均可算一万项。
- [ARM 回放](tests/arm/dec_sum.py)：每个编译器用原 ELF 重现错误，用新 ELF 在自然/线性模式走实际模板键、持久历史、Ans、F3 与 ON（复合式 log 第 73 次调用时打断）、重算。66 位 Decimal 锚点、54 个标准组合、DEG/SCI、10000 项、INT_MAX、35 个原行为对照；另各跑 240 个固定种子组合及 36 个极点/非实域。两套均通过，`calc.py`、`cas_exact.py`、`symbols.py` 及宿主 9 组也通过。旧版本归档中部分其他 ARM 脚本有陈旧断言，不能据此宣称全量实机通过。
- 128 项 `1/(1+x^2)` 的完整调用从 2861480→50398 / 2807668→50478 个 ARM 翻译块；`sqrt(x+1)` 从 750163→63139 / 745639→66677；1000 项 ln 从 1743007→445195 / 1718520→442478。5000 项旧版只返回错误，不用失败路径计算倍数。普通 `x^2` 10000 项分派略增 17452→17840 / 18006→18407。均为模拟工作量，非整机或秒数。两档 SYS 各增 6168 B，data/bss 不增。
- 核验：`(cd build/cas-dec-stream && sha256sum -c SHA256SUMS)`。ARM 环境同项目其余脚本。留档在 `build/cas-dec-stream/evidence/v2/`，早期对照在 `evidence/v1/`，数值和控制日志前缀 `evidence/v2-`。

```text
1c6749c13727398f2a03a45317bc74ca8c6ab4f1ad256e0001a25a2728097dfa  gcc10/OSLoader.sb
8de4e8f81489e5b6eeb3b2556382eaba157e6884e72f20bdeba52dd1b8e75591  gcc10/ExistOS.sys
be457866ea1baf50fb6a40482ae22f780892fab0cbcf26c6ac916bc1880a8bd5  gcc14/OSLoader.sb
c6b10bcb9fd66a37530604aa33f99a47448778ff592c910a0b994aec9d6b4a62  gcc14/ExistOS.sys
```

<a id="dot-hardened-opt55"></a>
## dot-hardened-opt55 · 待实机验收候选 / ARM-Verified Candidate · 2026-12-14

**基于 `dot-plot-point-verify` 同步主工作树 + P0/P1 全栈安全与性能加固（待 HP 39gII 实机验收；`dot-plot-point-verify` 仍为封存实机回退基线）。** 英文界面 · USB 充电关闭 · 同一目录内 `OSLoader.sb` 与 `ExistOS.sys` 成对刷写。核心变更：合入 `plot-rows.patch` 与 `plot-band.patch`；修复 Giac `modpoly.cc` 模运算 FFT **128 KiB 栈溢出**（`131,160 B → 72 B`）；修复 OSLoader 电源寄存器任务/中断 RMW 竞态（含 `LINREG_OK` 校验）、`LL_SWI_CLKCTL_SET_DIV` DVFS 安全钳位、RTC 关中断 50–100 ms 阻塞、重启前 `rtc_sync_before_poweroff()` 与冷启 32.768 kHz 晶振 250 ms 起振稳定（热重启 0 写入/0 延迟）；双工具链 OSLoader 物理 SRAM 净回收 **`+4 KiB`**（`__HEAP_START = 0x00076000`，`36.31 KiB` 堆）；启用无 5V 动态 USB PHY 门控（低电开机峰值电流与电池待机电流大降）、HBUS `AUTO_SLOW_MODE` 与 `TEMPSENSE_PWD` 按需供电；消除 LCDIF ~132 次/帧无效 DMA 中断与 30 s 串口卡顿；修复 System Tier-1 首 16 KiB VROM 钉住区 MicroPython 溢出（100% `libgcc` 软浮点回归钉住区）；FatFs 切 `FF_CODE_PAGE 437` + `giac_cas -fno-ipa-sra` 净瘦身 **`~200 KiB`**；新增 ARM926 `fast_memcpy.S`/`memmove` 与 `stmia` `fast_memset.S`（1 KiB 拷贝仅 178 条指令）；优化 3D Surface 5 行批算、MicroPython 1 Hz 局部计时与 7 KiB 文件列表释放、`UI_Display::draw_box` 接入 `fillBand` 与 `CalcPretty::MAX_SAVED=8`。

| 本机配对目录（Git 忽略） | OSLoader.sb | ExistOS.sys | OSLoader 堆起点 | 系统符号 |
|---|---:|---:|---|---|
| `build/dot-hardened-opt55/gcc10/`（GCC 10.3.1，首选对照） | 100,656 B | 3,502,660 B | `0x00076000` | `2e5e9ba5` |
| `build/dot-hardened-opt55/gcc14/`（GCC 14.2.1） | 98,752 B | 3,552,800 B | `0x00076000` | `0c2aff1d` |

```text
1c6749c13727398f2a03a45317bc74ca8c6ab4f1ad256e0001a25a2728097dfa  gcc10/OSLoader.sb
63a1070fa46d0de2fdaeaa4d74d71a4fa2160782d11dd02b615563936425e5e4  gcc10/ExistOS.sys
be457866ea1baf50fb6a40482ae22f780892fab0cbcf26c6ac916bc1880a8bd5  gcc14/OSLoader.sb
9b46ce0612b4d1e49b51fda0a4d8f3a0b1edc31e4dfc866ab6511835b7c776a3  gcc14/ExistOS.sys
```

```sh
(cd build/dot-hardened-opt55 && sha256sum -c SHA256SUMS)
```

- **验证**：宿主机 9 组 `ASAN_OPTIONS=detect_leaks=1 ./tests/run.sh` 全通过；双工具链 `OSLoader` 0 软浮点、`__HEAP_START = 0x00076000`；ARM926 模拟双工具链通过 `rtc.py`、`memset.py`（2,479 项）、`memcpy.py`（2,410 项）、`calc.py`、`cas_exact.py`、`python_app.py`、`python_flow.py`、`python_input.py`、`symbols.py`。**首次刷写本候选时须先刷 `OSLoader.sb` 再刷 `ExistOS.sys`，并在实机重点核验低电量冷启动、USB 热插拔与重启/关机 RTC 连续保时。**

---

<a id="dot-plot-point-verify"></a>
## dot-plot-point-verify · 当前实机已验回退基线 / Hardware-Verified Baseline · 2026-12-14

**已通过 HP 39gII 实机验证（2026-12-14）· 英文界面 · USB 充电关闭。** 整合自 `v3.0` / `opt38` 以来全部双工具链复核改进：2D 绘图坐标复制（`MATH → Copy X/Y/XY`）、DEC 根式矩阵有界快路径 `rref`、小整数矩阵求逆与阶乘超限保护、有理式/仿射三角/千项级平方根精确与舍入求和、高偏移 2D/3D 绘图局部坐标与极点判定、分页 `Rows` 与大分数 `F<>D` 预览、列表统计拟合与晚取消、单键 `ALPHA:1x`、递推表单与小线性方程快路等；同一目录内成对刷写，不混搭 GCC 10 / GCC 14。[详情与用法](build/dot-plot-point-verify/README.md) · [验收记录](DEVICE_VALIDATION.md) · [交接与架构](HANDOFF.md)

| 本机配对目录（Git 忽略） | OSLoader.sb | ExistOS.sys | 系统符号 |
|---|---:|---:|---|
| `build/dot-plot-point-verify/gcc10/`（GCC 10.3.1，首选对照） | 101,008 B | 3,707,300 B | `29fa9682` |
| `build/dot-plot-point-verify/gcc14/`（GCC 14.2.1） | 99,216 B | 3,755,384 B | `7873a733` |

```text
52890fb47ea207b144a0326f3737068c3c83a8055a735e64922a21d9d8ba947a  gcc10/ExistOS.sys
59a87348b628d032d00c948aa1187b258c607fea1cca0d5e2246fd868fec1061  gcc10/OSLoader.sb
c14469264ca7e1544262cd34198a89b81578e05aecb0508945838feb804f215a  gcc14/ExistOS.sys
e4a75ef28f45666342e47cc2b63726617ebf44668cede58afe50ff753202bcac  gcc14/OSLoader.sb
```

```sh
(cd build/dot-plot-point-verify && sha256sum -c SHA256SUMS)
```

- **清理与源码同步提示**：所有早于 `dot-plot-point-verify` 的本地构建与历史归档目录（含下文 `opt37..opt54` 及更早中间组合包）已从 `build/` 清理，`build/` 当前仅保留 `dot-plot-point-verify` 及 3 个更新的独立实验目录（`editor-plot-toggle`、`editor-plot-overlay`、`cas-upgrade-evaluation`）。注意：主 Git 工作树（`System/`、`Libs/`）目前仍停留在 `opt39`，本基线的完整实机已验源码快照保存在 `build/dot-plot-point-verify/src/`，尚未同步回合并提交。

---

## 历史发布与候选归档：`v3.0` / `opt37`（本机旧目录已清理）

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

<a id="opt39"></a>
## opt39 · 待实机验收 / ARM-verified candidate · 2026-12-14

opt38 仍是已验收的回退版本。opt39 修复二阶递推及部分 2×2 精确线性方程的代数零主元错误，斐波那契两组等价初值都得到一份 47 字符的单分母通项；部分精确求和与根式使用有限范围快路，Calc/SYMB 改为不抢外层闭符并支持参数导航。没有替换 Giac，没有更改 OSLoader 源码，仍关闭 USB 充电。opt40 的选段包裹原型未合入。

| 配对目录（本机，Git 忽略） | OSLoader.sb | ExistOS.sys | 系统签名头第 4 字 |
|---|---:|---:|---|
| `build/dot-opt39/gcc10/`（GCC 10.3.1） | 101,008 B | 3,637,164 B | `2ab8c949` |
| `build/dot-opt39/gcc14/`（GCC 14.2.1） | 99,216 B | 3,684,032 B | `f199f2ef` |

```sh
(cd build/dot-opt39 && sha256sum -c SHA256SUMS)
```

- **已验**：两套固件构建与 SB 读取校验；实际键码回放验证原报错的平移初值、线性方程行序及欠定/不相容、CopyR 后精确求和、1D/2D 输出。宿主机九组内存/行为回归；每套 ARM 12 个核心脚本及四组完整输出对照（共 93 个常见算式，与 opt38 逐项一致），含 Python、M/L 槽位与 F<>D。System 堆起点不变；合并后 93 项的 VROM 模拟扇区读取 GCC 10 为 47,327→48,410（+2.29%），GCC 14 为 44,923→45,614（+1.54%）。
- **证据**：`build/dot-opt39/evidence/` 包含最终两份 ELF、日志、固定构建时间戳、基础提交以及源码补丁；补丁已从空白基线做零模糊应用并逐文件比对，不宣称 ELF/SB 可逐字节重打包。更详细的[计数与回退范围](HANDOFF.md#opt39)和[用户手册](USER_GUIDE.md)。
- **剩余边界**：这不是任意根式方程的通用修复。高阶根式 `p=(sqrt(2)+sqrt(3))^13` 作为方程系数时，现存 Giac 通用 `linsolve` 有一个 opt38/opt39 均可复现的非零残差反例，另行审计；不能把当前候选写成已通过全符号域正确性验证。
- **真机建议**：先在 EXACT 与 DEC 分别跑两套等价初值（后续计算仍应保留原设置），接着检查 `sum(ans[0],n,0,100)=927372692193078999175`；试 `sin(1+23)` 局部配对与 `SHIFT+↑/↓`。核对真实用时、长公式显示及 1 KiB 跨页运行。刷机前备份变量/历史；不要混配 GCC 10 和 GCC 14 的 SYS/SB。

<a id="opt40"></a>
## opt40 · 隔离候选 / Isolated candidate · 2026-12-14

与 opt39 并列封存，未改工作树的 opt39 生产源码、未刷机。新增 Calc/SYMB 选段包裹和 SHIFT 局部刷新；修复一类近邻共轭误选，见[操作与取舍](HANDOFF.md#opt40)。

| 本机配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt40/gcc10/` | 101,008 B | 3,642,636 B | `d6527366` |
| `build/dot-opt40/gcc14/` | 99,216 B | 3,689,504 B | `039bbdcd` |

```sh
(cd build/dot-opt40 && sha256sum -c SHA256SUMS)
```

- **已验**：每套 14 个 ARM 脚本及四组 VROM 重放，另通过实际按键联动测试。93 个普通 CAS 输出与 opt39 完全相同；每套 1,019 帧包裹与 138 帧联动回放通过，静态 RAM 不变，SYS 各 +5,472 B。SB 与同一工具链的 opt39 逐字节相同。
- **来源及边界**：`build/dot-opt40/evidence/METHOD.md` 记录基础提交、两组补丁、零模糊重放和 ELF→SYS 签名；没有物理验收。新 CAS 路径仅在确证实际生成元及容量时使用，已知高次 p=23 模拟内存反例不在此修复中。

<a id="opt41"></a>
## opt41 · 隔离候选 / Isolated candidate · 2026-12-14

与 opt39/opt40 并列封存，工作树生产源码不变，未刷机。新增即时撤销误插模板/包裹，修复高次双根式分母的高内存规约与 DEC 消去误差。详细规则见[交接](HANDOFF.md#opt41)。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt41/gcc10/` | 101,008 B | 3,645,812 B | `40b75102` |
| `build/dot-opt41/gcc14/` | 99,216 B | 3,693,704 B | `35f89271` |

```sh
(cd build/dot-opt41 && sha256sum -c SHA256SUMS)
```

- **验证**：每套 15 个 ARM 测试脚本及 93 项既有输出对照；2,022 帧单次撤销、242 帧编辑+CAS 联动、220 项独立精确代数恒等式、128 项 DEC 位型/精度检查。静态 RAM 不变，SYS 较 opt40 各 +3,176/+4,200 B；VROM 模型读扇区 44,914→44,658 / 41,151→41,637。宿主机 UI Sanitizer 测试通过。
- **来源/限制**：`build/dot-opt41/evidence/METHOD.md`、`POWER_EVIDENCE.md` 和合测日志保留零模糊重放、证据与校验。SB 与 opt40 同工具链文件逐字节相同。没有提高堆/栈上限，也没有对不支持的任意根式给出保证；没有实机时间或刷机验收。

<a id="opt42"></a>
## opt42 · 隔离候选 / Isolated candidate · 2026-12-14

与 opt39–41 并列封存，未写入生产工作树或刷机。新增显式选区复制和有界双根式精确二分幂；不含 opt43 分配单位修正。[操作和取舍](HANDOFF.md#opt42)。

| 同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt42/gcc10/` | 101,008 B | 3,649,964 B | `7bab1bd2` |
| `build/dot-opt42/gcc14/` | 99,216 B | 3,696,832 B | `ae3c8db9` |

```sh
(cd build/dot-opt42 && sha256sum -c SHA256SUMS)
```

- **验证**：每套 18 个 ARM 脚本和四组 VROM 回放，93 个旧算式结果逐字一致；600 项新幂/逆独立恒等式、分支/现场取消、1,896 帧选区复制和 152 帧复制→求值联动。GCC 对既有三角符号项的顺序可能不同，与各自基线核对。实际新增 SYS +4,152 / +3,128 B，静态 RAM 不变。模型读扇区 44,658→45,279 / 41,637→42,623，不能把专项内核收益外推成所有按键都更快。
- **来源**：`build/dot-opt42/evidence/METHOD.md` 和两份 ELF/补丁/日志均在本机；配对 SB 与 opt41 完全相同。现有 DEC 末位偏差、超界的符号幂和实际硬件耗时不属于这次修复。

<a id="opt43"></a>
## opt43 · 单点内存修正 / Isolated candidate · 2026-12-14

与 opt42 并列封存，未改生产工作树、未刷机；只修 HP39 下 `mpz_init2` 的容量单位。保留 opt42 的算术与输入行为，未增加内存上限、改变精度或复用未验证引导文件。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt43/gcc10/` | 101,008 B | 3,649,964 B | `a91dc452` |
| `build/dot-opt43/gcc14/` | 99,216 B | 3,696,832 B | `5d11ea85` |

```sh
(cd build/dot-opt43 && sha256sum -c SHA256SUMS)
```

- **验证**：每套 15 个独立 ARM 脚本及四组分页重放。93 个既有输出和每个冷启动用例完全一致；实际分配、增长、极端位数拒绝、数值位型与精确恒等式通过。System 静态 RAM、堆起点、SYS 尺寸不变。
- **实测及边界**：同一 p23 精确根式的活跃堆采样峰值 18,144→8,412 B，分配器高水位 18,796→8,560 B（两套相同）。模拟扇区读数 45,279→45,500 / 42,623→42,984，普通小算式没有普遍提速。极端请求可在底层返回内存不足，但历史上层调用未统一检查该错误，不能宣称内存故障全面修复。
- **证据**：`build/dot-opt43/evidence/METHOD.md`、`SIZING_OBSERVATIONS.md` 和最终 sizing/cold 日志区分纯 CAS 与整体镜像。未做真机内存压力、用时或刷写验证。见[交接](HANDOFF.md#opt43)。

<a id="opt44"></a>
## opt44 · 隔离候选 / Isolated candidate · 2026-12-14

在 opt43 上只修改 Calc/SYMB 的选区复制反馈重绘。候选并列封存，生产源码未合并，未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt44/gcc10/` | 101,008 B | 3,649,980 B | `c685137c` |
| `build/dot-opt44/gcc14/` | 99,216 B | 3,697,864 B | `e969d69f` |

```sh
(cd build/dot-opt44 && sha256sum -c SHA256SUMS)
```

- **验证**：双编译器的 731 帧反馈与队列对照、465 帧普通编辑、14 帧电量/历史告警、152 帧编辑/CAS 联动、CAS 基线通过。强制全刷对照的 34 路共 598 帧一致，静态 RAM 不变，配套引导与 opt43 同工具链逐字节相同。
- **边界**：自然排版 RREF 历史页的复制成功和提示消失阶段，模拟 ARM 块 32,418→6,666 / 33,705→6,719；LCD 更新像素 57,600→6,176。普通编辑指令数 +0.124%/+0.163%。不代表 CAS 或整机提速；未测真机用时。见[交接](HANDOFF.md#opt44)。

<a id="opt45"></a>
## opt45 · 隔离候选 / Isolated candidate · 2026-12-14

保留 opt44 的复制反馈，另加一个经代数验证的有界符号几何级数快捷路径。生产源码未合并，未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt45/gcc10/` | 101,008 B | 3,651,004 B | `5a4ed379` |
| `build/dot-opt45/gcc14/` | 99,216 B | 3,697,864 B | `c1525c34` |

```sh
(cd build/dot-opt45 && sha256sum -c SHA256SUMS)
```

- **验证**：双编译器各核对 420 项标量恒等式、3 项向量恒等式、4,620 项整点代入、36 项回退控制、5 次计算中断、246 帧按键轨迹和 93 项既有输出。静态 RAM 不变，引导与同工具链 opt44 逐字节一致。
- **收益和限制**：斐波那契通项取自 Ans 时，`sum(ans[0],n,0,m)` 模拟 ARM 块 1,212,767→71,956 / 1,206,198→76,535，约少 94%/94%；固定上界 30 的同题没有提速，结果仍为 2178308。不涉及负区间的 Ans 旧错误或通用多项式求和，也不代表真机时间。见[交接](HANDOFF.md#opt45)。

<a id="opt46"></a>
## opt46 · 隔离候选 / Isolated candidate · 2026-12-14

在 opt45 基础上修正有限负区间求和引用 Ans 的错误。不含新的字段选择手势，未合并生产源码、未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt46/gcc10/` | 101,008 B | 3,654,140 B | `f6733d1b` |
| `build/dot-opt46/gcc14/` | 99,216 B | 3,701,008 B | `410965dd` |

```sh
(cd build/dot-opt46 && sha256sum -c SHA256SUMS)
```

- 双编译器复核 308 项递推、224 项有理数方向/边界、302 帧真按键模拟、六次中断及 93 项既有输出。先求 `2^n` 再求 `sum(ans,n,-2,-1)`，旧值 6 改为 3/4。斐波那契 `sum(ans[0],n,-100,-1)` 旧值错误，现为 −218922995834555169025，模拟约 12.8–13.1 万块。
- 超出已验证范围时明确提示，保留上次 Ans。历史引用的部分无穷负区间未求解，直接输入被求和的式子不受影响。见[交接](HANDOFF.md#opt46)。

<a id="opt47"></a>
## opt47 · 隔离候选 / Isolated candidate · 2026-12-14

在 opt46 上加入显式整项选择：Calc/SYMB 光标放在字段首尾，`SHIFT+F1` 后单按逗号。普通与 Shift 方向键和日常逗号输入保持不变。未合并生产源码、未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt47/gcc10/` | 101,008 B | 3,654,212 B | `9ad40a0b` |
| `build/dot-opt47/gcc14/` | 99,216 B | 3,701,080 B | `e5d85584` |

```sh
(cd build/dot-opt47 && sha256sum -c SHA256SUMS)
```

- **已验**：旧 RREF/F<>D 复制路线仍是 −1.09403081017；显式整项选择也保留负号，原方向键行为不变。用于包装的 `[2,16,9]` 中只选中 16。双编译器各复核 93 个既有 CAS 回放，`Ans` 负区间用例不变。
- **验收**：`build/dot-opt47/evidence/QUICK_ACCEPTANCE.md` 含 65 键真实操作路线；跨编译器 338 帧哈希一致。SYS 各 +72 B，静态 RAM 不变；未实机测时。见[交接](HANDOFF.md#opt47)。

<a id="opt48"></a>
## opt48 · 隔离候选 / Isolated candidate · 2026-12-14

在 opt47 基础上，把已验证的精确几何级数快捷求和扩展到 `m±小整数`，未合并生产源码、未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt48/gcc10/` | 101,008 B | 3,654,212 B | `fae1fff1` |
| `build/dot-opt48/gcc14/` | 99,216 B | 3,701,080 B | `918838d3` |

```sh
(cd build/dot-opt48 && sha256sum -c SHA256SUMS)
```

- 双编译器各复核 552 个形式恒等式、6,624 次整数代入、68 个原路径对照、四次中断，以及 516 帧的求和、全览、复制和重输轨迹。65 键验收、93 项既有 CAS 回放和原 RREF 负号保持不变，镜像大小与静态 RAM 不变。
- 先求移位斐波那契通项后，`sum(ans[0],n,1,m-1)` 从 46,384,837→72,842 / 45,996,575→77,460 模拟 ARM 块；输出从约 254 字节缩为 65 字节，可自然显示和复制。没有接管 `2*m`、已赋值上界或一般非整数上界；不是实机速度。见[交接](HANDOFF.md#opt48)。

<a id="opt49"></a>
## opt49 · 隔离候选 / Isolated candidate · 2026-12-14

在 opt48 上只优化 `simplify` / `normal` 对可证明为正实数的成对共轭嵌套根式乘积。工作树未合并、未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt49/gcc10/` | 101,008 B | 3,655,236 B | `3e2cca94` |
| `build/dot-opt49/gcc14/` | 99,216 B | 3,702,104 B | `a58edbc3` |

```sh
(cd build/dot-opt49 && sha256sum -c SHA256SUMS)
```

- `simplify(sqrt(2+sqrt(2))*sqrt(2-sqrt(2)))` 仍是精确的 √2。双编译器模拟 ARM 块 56,666,355→65,207 / 55,314,216→66,198；相同例的 `normal` 43,996,182→64,394 / 42,885,259→65,388。只代表这一类入口，不是真机计时。
- 双编译器各覆盖 13,754 个支持整数对、44 个显式边界、44 个新旧返回对照、6 次取消、140 帧按键回放及 93 项既有 CAS 输出。SYS 各增 1,024 B，静态数据和内存上限不改。不匹配的根式、负/复根和小数模式走老路径；见[交接](HANDOFF.md#opt49)。

<a id="opt50"></a>
## opt50 · 隔离候选 / Isolated candidate · 2026-12-14

在 opt49 上只优化一类有严格形状和正实根证明的精确 `simplify` 乘积，保持旧版输出逐字一致；不改 `normal`。工作树未合并、未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt50/gcc10/` | 101,008 B | 3,655,236 B | `b211e71e` |
| `build/dot-opt50/gcc14/` | 99,216 B | 3,703,128 B | `8d3b52bd` |

```sh
(cd build/dot-opt50 && sha256sum -c SHA256SUMS)
```

- 例如 `simplify(sqrt(2+sqrt(2))*sqrt(2-sqrt(3)))`，冷 ARM 工作量约 31.38M→233,721 / 30.48M→234,099 块，原 52 字节精确式不变。80 个规定输入及 55 个上下文对照逐字一致，双编译器各 93 项既有输出未变，另通过 150 帧按键回放与 7 次中断；静态数据不变。
- 同题的 `normal` 仍可能输出过长并保留精确 `Ans`；可用 `ratnormal(ans)` 重新取回较短的等价式。本候选不是通用非共轭根式规则。见[交接](HANDOFF.md#opt50)。

<a id="opt51"></a>
## opt51 · 隔离候选 / Isolated candidate · 2026-12-14

修正两类齐次周期递推 `u(n+2)=±u(n+1)-u(n)` 的错位、反序或相依初值。工作树未合并、未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt51/gcc10/` | 101,008 B | 3,656,260 B | `169125ca` |
| `build/dot-opt51/gcc14/` | 99,216 B | 3,703,128 B | `79e6882d` |

```sh
(cd build/dot-opt51 && sha256sum -c SHA256SUMS)
```

- 例如 `u(n+2)=-u(n+1)-u(n)`：初值 `u(1)=2,u(2)=-5` 的正确解从 `3,2,-5` 循环；`u(1)=2,u(4)=2` 应保留一个自由参数，旧版误报 `[]`。矛盾初值仍返回 `[]`。
- 双编译器各复核主用例 70、边界用例 70、78 项实根递推对照和 93 个既有输出。静态数据不变，混合工作集模拟读扇区 +2.84%/+1.38%；这是正确性修复，不是通用提速。见[交接](HANDOFF.md#opt51)。

<a id="opt52"></a>
## opt52 · 隔离候选 / Isolated candidate · 2026-12-14

延伸 opt51 的两种齐次周期递推修复：普通列表中的两条字面精确初值可以正写、反写或混写。未合并、未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt52/gcc10/` | 101,008 B | 3,657,284 B | `2e716ccd` |
| `build/dot-opt52/gcc14/` | 99,216 B | 3,704,152 B | `69ee6712` |

```sh
(cd build/dot-opt52 && sha256sum -c SHA256SUMS)
```

- `[2=u(1),-5=u(2)]` 与 `[u(1)=2,u(2)=-5]` 在 `u(n+2)=-u(n+1)-u(n)` 上给同一通项。双编译器各 120 项方向/正确性对照、47 项排除和 93 个既有输出通过。
- 含变量绑定、赋值、直接多参数、其他关系和非齐次递推不扩展。模型页读相对 opt51 为 +1.16%/−1.33%，不是真机速度。见[交接](HANDOFF.md#opt52)。

<a id="opt53"></a>
## opt53 · 隔离候选 / Isolated candidate · 2026-12-14

修正同一组周期递推加小有理常数时的错解，限普通列表中两条正写、精确字面初值。未合并、未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt53/gcc10/` | 101,008 B | 3,657,292 B | `5af214b3` |
| `build/dot-opt53/gcc14/` | 99,216 B | 3,705,184 B | `e1e781db` |

```sh
(cd build/dot-opt53 && sha256sum -c SHA256SUMS)
```

- `rsolve(u(n+2)=u(n+1)-u(n)+1,u(n),[u(1)=1,u(2)=1])` 应为 `[1]`，旧版给了不满足初值的通项。每套各 124 项专项全通过，原先正确的 64 项字面不变；另外核对 65 项排除、两种键盘布局和既有 93 个常见输出。
- 常数版尚不扩展到反写初值或变量项；**opt52 的齐次反写支持继续保留**。该修复以正确性为主；静态 RAM 不变，非实机验收。见[交接](HANDOFF.md#opt53)。

<a id="opt54"></a>
## opt54 · 隔离候选 / Isolated candidate · 2026-12-14

把 opt52 的字面初值方向修复与 opt53 的字面常数修复合用。不扩大语法，不合入生产源码、未刷机。

| 本机同工具链配对目录 | OSLoader.sb | ExistOS.sys | SYS 签名头 |
|---|---:|---:|---|
| `build/dot-opt54/gcc10/` | 101,008 B | 3,657,292 B | `82132575` |
| `build/dot-opt54/gcc14/` | 99,216 B | 3,705,184 B | `e1e781db` |

```sh
(cd build/dot-opt54 && sha256sum -c SHA256SUMS)
```

- 示例 `rsolve(u(n+2)=u(n+1)-u(n)+1,u(n),[1=u(1),u(2)=1])` 返回 `[1]`。两套工具链各 128 个专项用例全通过，96 个含反写初值的用例与正写答案逐字一致，原本正确的 64 项和 93 项既有输出未变。
- 仅支持这两种周期递推与小有理字面值。输入不重复执行，赋值、绑定和不支持的形式走旧路。镜像大小与静态 RAM 不变；需要真机验收。见[交接](HANDOFF.md#opt54)。

真机验收见[独立清单](DEVICE_VALIDATION.md)，也可在候选 evidence 目录查看同一份 `DEVICE_CHECK.md`。
