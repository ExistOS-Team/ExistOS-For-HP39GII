# HP 39gII · 发布校验台账、历史基线与真机验收清单

> **当前版本：`v4.5 Datum`（2026-12-26，对应 `existos-datum-r11` 重大架构升级，先推送个人仓库）** —— 完成 Giac 分区 LTO 与死根裁剪、目录打包压缩、`workspace/*.inc` 彻底解体、2D 图层独显/叠加革命、FFT 幅度谱、控制响应导出、动态参数极值追踪、Python 科学计算桥及 `MATH` `abc/123` 契约统一，并继承 `53399be` 的异步 RTC 开机与 USB 电源 LRADC 复核加固。**USB 充电保持默认关闭（`EXISTOS_ENABLE_USB_CHARGING=OFF`）**。
>
> **实机验证状态**：`existos-datum-r11`（`r11-final`）已通过离线双工具链全门禁验证（2×2 洁净冷构建、每链 35 项宿主回归 + 23 组强制 ARM 合同、106 题 CAS、71 项 GiacPlot、899 组高精度统计/拟合/残差、576 次独立 DFT、2,000+ 对逐像素比对）；**尚未在 HP 39gII 物理真机上刷写验收**（物理反射屏对比度、按键手感、NAND 墙钟耗时、电池与掉电行为均待实测）。
>
> [v4.5 更新说明](../RELEASE_NOTES.md) · [使用手册](../USER_GUIDE.md) · [User Guide](../USER_GUIDE_en.md) · [自然输入详单](NATURAL_INPUT.zh.md) · [RTC 与安全关机详单](RTC_RECOVERY.md) · [弹窗契约](DATUM_DIALOGS.zh.md) · [本地化原则](DATUM_LOCALE.zh.md) · [架构与加固指南](HARDENING_GUIDE.md)

<a id="v45-milestone"></a>
## 0. 当前里程碑：`v4.5 Datum`（`existos-datum-r11`，离线双链全通，待真机验证）

| 镜像（来源 `existos-datum-r11` `evidence/r11-final`） | 字节 | 较 R10 | 4 MiB 余量 | SHA-256（`r11-final`） | 说明 |
| --- | ---: | ---: | ---: | --- | --- |
| **GCC 10.3.1 `ExistOS.sys`** | **3,429,460** | `−530,768 B` | **764,844 B** | `fa8714e1d8b1f7be4f45734a344353a16832eea5f5db3b4a12f3acefa5049ef4` | 离线双链全通（`.data+.bss 54,988 B`，最大 UI 帧 `624 B`） |
| **GCC 14.2.1 `ExistOS.sys`** | **3,447,800** | `−536,912 B` | **746,504 B** | `959c940dc3727f8463021867d8f9f46cb53eef50c5bb5c2f0cad6fa92f0608dd` | 离线双链全通（`.data+.bss 55,224 B`，最大 UI 帧 `640 B`） |
| GCC 10.3.1 `OSLoader` (`rom.bin`) | 101,456 | 同 `53399be` | — | `5e265e282a888f33ccce2c882a9c2f2197901041cbcf392f5af18f4753eb8956` | 异步 RTC 开机 + PMU/USB 活动 + LRADC VBUS 复核 |
| GCC 14.2.1 `OSLoader` (`rom.bin`) | 99,680 | 同 `53399be` | — | `907ac03212e7f1ddad67d52711f21337b080450f86e5e250d4aa60e2a1f50178` | 离线双工具链对照 |

> 注：本仓库已将 `UI_build_stamp.h` 更新为 `GPT+Gemini v4.5 Datum`（`DATUM_SOURCE_REVIEW_DATE "2026-12-26"`），并合入了 `r11-final` 冻结后补齐的 3 处中文渲染修复（`UILang.h` 保留 `UI_UTF8_MARK`、`CalcPlotCanvas.cpp`、`WorkbenchRef.cpp`）；重新编译的本地/CI 镜像 SHA-256 会随版本戳与时间戳变化，请以对应 GitHub Release 或本地构建输出为准。

- **关键性能与页读基准（离线 ARM926 仿真 + 128×1 KiB FIFO 模型，非 NAND 毫秒）**：
  - 256 行首次 `F2` 七模型对比：GCC 10.3.1 `43,497,033 → 5,083,102`（**8.56×**）；GCC 14.2.1 `44,632,902 → 5,082,832`（**8.78×**）；7 类表全部 ≤ `12M`（`4.06×–9.93×`）。
  - 基础算式 `1+2` 页读：G10 英/中 `64→18` / `59→17`；G14 英/中 `65→25` / `80→21`（全部 ≤ `28`）。
  - 历史回看页读：G10 英/中 `103→26` / `107→26`；G14 英/中 `108→30` / `227→29`（全部 ≤ `45`）。
  - 四条约定日常键路总指令降幅：G10 英 `-17.4%` / 中 `-16.0%`；G14 英 `-21.7%` / 中 `-17.5%`。
  - 堆高水位（newlib `heap`）：`1+2`/历史 `31,188→22,236 B`、256 行拟合 `48,492→36,184 B`、Calc→3D→Python→Calc `67,932→58,980 B`。
- **已知权衡**：`≤ 3.2 MB` 冲刺目标未达；`four`/`reference`/`six_math`/`explicit_num` 模型页读与直调 6 式引擎页读存在回退；满表直读 FatFs 读调用 `6→23`（换取堆峰值 `−8,244 B`）。
- **真机待验收清单**：成对刷入 `OSLoader.sb` + `ExistOS.sys`；验证空 `SYMB` → `PLOT` 独显 / `SHIFT+PLOT` 叠加 / Data 切回 Calc 视窗不卡死、256 行首开 `F2` 与 FFT 导出、波特/阶跃 `SHIFT+F1/F2`、`MATH` `abc/123` 与 `SHIFT+VARS` 希腊字母、以及 `SHIFT+ON` 关机与 USB 复插。

---

<a id="v43-milestone"></a>
## 1. 历史版本：`v4.3 Datum`（`existos-rtc-availability-r9`，GCC 10.3.1 已实机验证，成对升级）

| 镜像（来源候选包 `existos-rtc-availability-r9`） | 字节 | 较 `v4.2` | SHA-256 | 说明 |
| --- | ---: | ---: | --- | --- |
| **GCC 10.3.1 `ExistOS.sys`** | **3,933,608** | `+1,016 B` | `a80ce3b2433720486b570597d1f43c07cb671aac872f2278ca6b2aee4384f747` | **实机验证通过**（`text 3931733 / data 1864 / bss 64008`） |
| **GCC 10.3.1 `OSLoader.sb`** | **101,552** | `−64 B` | `e1b1a5fef7c1e5c24c4c3fb9ab92c3f721bec015b8a22659c8450f2ed27fd8cd` | **实机验证通过**（`text 100987 / data 336 / bss 382000`，`__data_end__ 0x18bd0 / _dcd_data 0x1c800 / __cached_bss 0x54000 / __HEAP_START 0x76000`） |
| GCC 14.2.1 `ExistOS.sys` | 3,984,892 | `−1,032 B` | `496b06515a83df6e2259466baf42112a86960d4a18dddd299d5d901071ab60f3` | 仅离线双工具链对照（`HP39_TEXT6=OFF`，`text 3983301 / data 1584 / bss 64168`） |
| GCC 14.2.1 `OSLoader.sb` | 99,776 | `−80 B` | `44fd46a9b610ced9b664f705ba00475e7279bc0a4e35a17ed0d2677946fb6582` | 仅离线双工具链对照（`text 99226 / data 320 / bss 383776`，`__data_end__ 0x184e0 / __HEAP_START 0x76000`） |

> 注：本仓库已将 `UI_build_stamp.h` 更新为 `GPT+Gemini v4.3 Datum`；重新编译生成的本地/CI 镜像 SHA-256 会随版本戳与构建时间变化，请以对应 GitHub Release 或构建日志中的哈希为准。

- **候选包完整性**：`existos-rtc-availability-r9/candidate/SHA256SUMS` 复核通过；双工具链 0 warnings，各 41/41 ARM926 验证套全通（含 `r9_natural_and_rtc.py` 的 `ALARM_WAKE`/`WATCHDOGEN`/慢复制/`STALE` 兜底/`NEW` 保护/健康机 0 µs 开销、自然输入矩阵/列表/集合/普通函数/非投影重载/混合嵌套/深度≥5/双行方程退格与方向键导航，以及 R8 全部 19 项核心/RTC/PMU/Flash/数学与 21 项自然输入回归）。
- **重点核对点**：成对刷入 `OSLoader.sb` + `ExistOS.sys`；验证断 USB 多轮 `SHIFT + ON` 关机不再因松键抖动或隐藏唤醒位自动重启，以及自然模式下输入 `[[1,2],[3,4]]`、`gcd(12,8)`、`abs([1,2])` 退格删逗号/括号与方向键逐字符移动正常，且堆叠分式/根式/积分等 2D 保护不变。

---

<a id="v42-milestone"></a>
## 1. 历史版本：`v4.2 Datum`（`existos-rtc-availability-r7`，GCC 10.3.1 已实机验证，成对升级）

| 镜像（来源候选包 `existos-rtc-availability-r7`） | 字节 | 较 `v4.1` | SHA-256 | 说明 |
| --- | ---: | ---: | --- | --- |
| **GCC 10.3.1 `ExistOS.sys`** | **3,932,592** | `+17,200 B` | `6975d21e2e867719c3ff419ad0315a4134d9435c23876e7258d765086e2c4bf3` | **实机验证通过**（`text 3930721 / data 1864 / bss 64008`） |
| **GCC 10.3.1 `OSLoader.sb`** | **101,616** | `+64 B` | `39e1f934059feb5171f834df06a58f692bcb5f197e48db4e6008117cb7eefa2f` | **实机验证通过**（`_dcd_data 0x1c800 / __cached_bss 0x54000 / __HEAP_START 0x76000`） |
| GCC 14.2.1 `ExistOS.sys` | 3,985,924 | `+19,192 B` | `ae98c3dc2c7a76ad79daafe59444d1633230b8519d876e980e10896a7734bae0` | 仅离线双工具链对照（`HP39_TEXT6=OFF`） |
| GCC 14.2.1 `OSLoader.sb` | 99,856 | `+304 B` | `279da56b9539a54cfd45ea979652c3b2bf6e1deb6d2f1a237608274e9b615b0b` | 仅离线双工具链对照（SRAM 边界同上） |

> 注：本仓库已将 `UI_build_stamp.h` 更新为 `GPT+Gemini v4.2 Datum`；重新编译生成的本地/CI 镜像 SHA-256 会随版本戳与构建时间变化，请以对应 GitHub Release 或构建日志中的哈希为准。

- **候选包完整性**：`existos-rtc-availability-r7/candidate/SHA256SUMS` 复核通过；双工具链 0 warnings，各 18/18 ARM 验证套全通（含 R7 10 项低电刷屏/关机/高内阻测试、R6 6 项冷启压降测试、R5 断电重试与有界队列测试、R1–R3 RTC 异步/会话时钟矩阵、6 场景 72 帧日常工作流与 93 项数学回归）。
- **重点核对点**：成对刷入 `OSLoader.sb` + `ExistOS.sys`；验证健康电池与单节/弱电冷启进桌面、`SHIFT + ON` 先降频居中弹窗关机、USB 连接时提示取消并保持开机、坏 RTC 下 `~HH:MM` 会话时钟与 `ON + F3` 备用直关、以及 `MATH`/`SHIFT+F6` 5 行+释义卡、`SHIFT+VARS` 30 项网格与 Python 中文界面。

---

<a id="v41-milestone"></a>
## 1. 历史版本：`v4.1 Datum`（`natural-r3` + `loader-r3`，GCC 10.3.1 已实机验证）

| 镜像（来源候选包） | 字节 | 较 `v4.0` | SHA-256 | 说明 |
| --- | ---: | ---: | --- | --- |
| **GCC 10.3.1 `ExistOS.sys`** (`existos-v40-natural-r3-candidate`) | **3,915,392** | `+6,384 B` | `f3194c78642e8defea65e09c662449d396afa901e178cd534754e7c1220bb0df` | **实机验证通过** |
| **GCC 10.3.1 `OSLoader.sb`** (`existos-daily-loader-r3`) | **101,552** | `+96 B` | `b4eb0a2eaca6909f5f67e1af4c104f84408b87f43c3049fdd78cf9b59e8a2378` | **实机验证通过**（横向 USB-A 插头） |
| GCC 14.2.1 `ExistOS.sys` (`existos-v40-natural-r3-candidate`) | 3,966,732 | `+5,368 B` | `de8a29d01b8451ac3245747e9b09c5ecae0e6a4377561eef7b3b6086ea4dad18` | 仅离线双工具链对照（`HP39_TEXT6=OFF`） |
| GCC 14.2.1 `OSLoader.sb` (`existos-daily-loader-r3`) | 99,552 | `+96 B` | `b59b343f3c3e5122234aa5e368358d1ba76578fa74fcaf5a1bac221e0dad5397` | 仅离线双工具链对照 |

> 注：本仓库已将 `UI_build_stamp.h` 更新为 `GPT+Gemini v4.1 Datum`；重新编译生成的本地/CI 镜像 SHA-256 会随版本戳与构建时间变化，请以对应 GitHub Release 或构建日志中的哈希为准。

- **双候选包完整性**：`existos-v40-natural-r3-candidate/SHA256SUMS` 与 `existos-daily-loader-r3/package/SHA256SUMS` 均复核通过。
- **关键核对点**：三层嵌套分式自动增高至 82/97 px 并随光标滚动（删短/撤销自动恢复，`SH+F4` 固定/自适应）；历史 `F2` 复制 `1/2` 插入原生分式；中文参数/极坐标及 `R(t)=-2, t=45° (DEG)`；`USB EDB Maintenance` 横向 USB-A 插头图标。

---

<a id="v40-candidate"></a>
## 1. 历史版本：`v4.0 Datum`（339 项统一模板，GCC 10.3.1 已实机验证，System-only）

| 镜像（`existos-v40-templates-candidate`） | 字节 | 较 326 项包 | 较 `v3.7.1` | SHA-256 | 说明 |
| --- | ---: | ---: | ---: | --- | --- |
| **GCC 10.3.1 `ExistOS.sys`** | **3,909,008** | `+2,188 B` | `+113,612 B` | `62eae4f4a0b5f3b4905f54bd46848fb7041520f520d5293ee6bdc0f41a6317e9` | **实机验证通过**（保留同链 `v3.7.1` `OSLoader.sb`） |
| GCC 14.2.1 `ExistOS.sys` | 3,961,364 | `+2,188 B` | `+111,412 B` | `9d5efab9c5f38c92491d5f5a65e22ca179d4312571067bd04018f63ab285e08d` | 仅离线双工具链对照（`HP39_TEXT6=OFF`） |

> 注：`v4.0` 归档当时本仓库 `UI_build_stamp.h` 为 `GPT+Gemini v4.0 Datum`；当前 `v4.1` 主线见上方第 0 节。

- **沿用的 `OSLoader.sb`（本轮零源码改动）**：GCC 10.3.1 `v3.7.1` 里程碑基准（`101,456 B`，SHA-256 `cb819c42c8726ead7efbb79670155cd7720c97ddea7514a9b430f339636ff7f0`）；GCC 14.2.1 离线对照（`99,456 B`，SHA-256 `b6534ccdd0792611fa23588c3705b5f6b06b60473986721d80eeef9e8ea72a3e`）。
- **相对 `v3.7` / `v3.7.1` 的离线与实机验证摘要**：双工具链洁净重编 ELF / System / 符号表逐字节一致；原 326 项逐项核查绑定/主槽/首光标 + 每链 74 个实值重载对照；新增 13 项（至 **339 项**）通过 45 个确定性/错误边界、32 次随机属性与 99 条物理键码回放；EN/Linear 与 ZH/Natural 每链 1,356 次 `MATH` / `SHIFT + F6` 插入对齐验证；每链 30 项宽门禁 + 47 项跨应用回放 + 93 题答案与 326 项一致。

| 历史 `v4.0` 离线中间包（仅供追溯） | GCC 10.3.1 `ExistOS.sys` | GCC 14.2.1 `ExistOS.sys` |
| --- | --- | --- |
| `v4.0` 326 项补全候选 | `3,906,820 B` · `92293dcf...` | `3,959,176 B` · `d193655d...` |
| `v4.0` 318 项 MATH 候选 | `3,902,256 B` · `87b78870...` | `3,954,612 B` · `87f788ad...` |

### `v4.0` 重点核对项
1. **统一模板与 `VIEWS` 跳格**：`MATH` 输 `normalcdf` 与 `ALPHA` 输 `normal_c` 按 `SHIFT + F6` 均插 `normal_cdf(0,1,)`，填 `0` 得 `1/2`；`zip` 填 `1,2` 按 `VIEWS` 直入第二个空 `[]`；`fouriercn` 周期与序号为空槽 `(,x,,)`，无 `T2`/`n0`。
2. **中文与自然输入**：`F5 Set → Language / 语言` 切中文（`HOME → F5 → SHIFT → 0` 一键回英文），Calc `SHIFT + HOME → F2 输入` 切「自然」，验证 `a b/c`、根式、`2x+3=7` 直解与 `F5 → F4 → 4` 双行方程组。
3. **跨视图与文件**：验证 `SHIFT + VIEWS` A/B 双草稿、`NUM → VARS` 插 X、`Files` 预览 `tools/viewer-font/DEMO.TXT` 及退格删除对象确认弹窗。

---

<a id="v371-device"></a>
## 1. 历史版本：`v3.7.1 EN Datum`（2026-12-18）与 `v3.7` 真机核验基线

### 1.1 `v3.7.1` 主线洁净构建产物与离线校验（USB 充电 `OFF`）

| 镜像（`v3.7.1` 主线洁净构建） | 字节 | ELF `text / data / bss` | SHA-256 | 说明 |
| --- | ---: | :--- | --- | --- |
| **GCC 10.3.1 `OSLoader.sb`** | 101,456 | `100875 / 344 / 382104` | `c384c79118fbe8a9471a3ed3e8b3fd20f5b7625b9e078b774558eb10419cd658` | 含 `panel_retry` + `SUPPRESS` 复核 + `QuickOff` `0xee36` + 启动条合并，`__HEAP_START = 0x00076000` |
| **GCC 10.3.1 `ExistOS.sys`** | 3,795,396 | `3793549 / 1840 / 63968` | `a5db21074e849aa80a8a02299c9f09df0bed412538c5f645b616836dda80c4a1` | 含 `QuickOff` UI + `Alpha Once` + 词法/积分/Beta + 7 列 `∞` + `Files`，堆起点 `0x02016fc0`，`mp_div 0x001de000` |
| GCC 14.2.1 `OSLoader.sb` | 99,456 | `98894 / 328 / 384104` | `b7b601d3086f4e3f9acc083fa96db6efcf9441d2ad296fbe46815262c7e90907` | 双工具链离线全门禁对照（`__HEAP_START = 0x00076000`） |
| GCC 14.2.1 `ExistOS.sys` | 3,849,952 | `3848397 / 1552 / 64152` | `2ac4e2565f1b519f94b06b3b40216611768b9b22777238be7e48e9fa8c5b11e3` | 双工具链离线对照（`HP39_TEXT6=OFF`，堆起点 `0x02017050`，`mp_div 0x001dd000`） |

- **`v3.7.1` 主线离线全门禁**：已通过双工具链洁净编译、`ASAN_OPTIONS=detect_leaks=0 bash tests/run.sh`（默认及 `x86-64-v3`）、`sbtoelf`、`readelf -lW`（5 个 `LOAD` 段、零 `RWE`）、`giac_yyparse #200`、双工具链 16 项 ARM System 回归（含 `alpha_once_v37.py`、`input_walkthrough_v37.py`、`empty_math_fields.py`、`cas_affine_poles.py`、`cas_beta_interval.py`、`calc_atomic_symbols.py`、`files_active_tab.py` 等）+ `vrom.py --check`（35 式一致）、以及双工具链 `rtc.py`、`replay-b21.py`、`matrix-b21.py`（192 组矩阵）、`replay-boot.py`、`replay-clockless.py`、`replay-swi.py` 与 `replay-quickoff.py`。

<a id="v37-device"></a>
### 1.2 `v3.7 EN Datum` 已真机核验来源包（`rtc-field-11/followup-gcc10`，GCC 10.3.1，USB 充电 `OFF`）
- `01-System-only/ExistOS.sys`：**`3,785,220 B`**（SHA-256 `e5f9b4e3cdee67e07667760344155975048a99f2dd69776716ca0f3d4fe9b6bd`）—— 合入 `rtc-clock-ui.patch` + `f5-same-sample.patch` + `v3.6.1` 性能优化。
- `02-Loader-optional/OSLoader.sb`：**`101,520 B`**（SHA-256 `29689f5ab694ac01d5661b6966a93bb3672d9e7667bf76a97f978fe1ab813532`）—— 合入无复位 `LATE_COPY` RTC 恢复 + `SUPPRESS_COPY2ANALOG` 忙诊断 + `pager-next`（`HP39_IDLE_PTE_KIB=32` / `HP39_ABT_SOFT=ON` / `HP39_MTD_READCOPY132=ON`）。

### 1.3 主线 `v3.7` 历史洁净构建参考（USB 充电 `OFF`）

| 镜像（`v3.7` 主线洁净构建） | 字节 | ELF `text / data / bss` | SHA-256 | 说明 |
| --- | ---: | :--- | --- | --- |
| GCC 10.3.1 `OSLoader.sb` | 101,520 | `100947 / 344 / 382032` | `2574656e788029fecf92225cf12e7cbb4ae0b789f1739870942f224bbe8dd069` | 与真机核验 Loader 源码一致，`HP39_TEXT6=ON` |
| GCC 10.3.1 `ExistOS.sys` | 3,785,004 | `3783157 / 1840 / 63968` | `31acd811913c9ad920e1646486acc027659c8a157abb4eb4e16808acd7f24c41` | 合并真机补丁，堆起点 `0x02016fc0`，`mp_div 0x001e0000` |
| GCC 14.2.1 `OSLoader.sb` | 99,536 | `98978 / 328 / 384016` | `5bc235d92b12eabfe7a802dfd164dd7a5c12b7ab866e6926d380e34035685996` | 双工具链离线全门禁对照 |
| GCC 14.2.1 `ExistOS.sys` | 3,836,488 | `3834929 / 1552 / 64152` | `a9f43ae357bcdb2b93596dd84ae8ef864c8c03227c2b366ff064b29a5ec31e3a` | 双工具链离线对照（`HP39_TEXT6=OFF`，堆起点 `0x02017050`，`mp_div 0x001dc400`） |

> **提示**：`F6 Info` 版本字样由同代多个构建共用，请务必以完整 **SHA-256** 区分镜像；仅更新 System 时必须匹配机内已刷入的 Loader 工具链，升级完整 `v3.7.1` 建议从 [GitHub Releases](../../releases) 成对刷写 `OSLoader.sb` 与 `ExistOS.sys`。

---

<a id="v36-and-history"></a>
## 2. 历史实机验证基线与 `v3.6.1` / `v3.6` R1–R8 档案

### 2.1 累计重要里程碑与性能优化摘要
- **2026-12-17 · `v3.6.1` 性能优化与早期 RTC 恢复**：
  - **System 性能优化**（静态 `.data/.bss` 零膨胀）：整数±最简分数快路、2–4 阶整数/分数/混合矩阵行列式快路（ARM 模拟指令 `−12.85% / −24.83% / −28.90%`）、大整数 `bn_mp_toradix` 分块加速（30 组作业 `−11.39%`）、四曲线 2D Auto-Y 排序键复用、3D 曲面旋转加速、Files 近有序目录排序、双工具链 VROM 重排（GCC10 主模型总指令 `−3.25%`、读页 `−1.83%`）与 `-z noexecstack`。
  - **早期 `boot_reload` RTC 恢复参考 Loader**：GCC 10.3.1 `101,344 B`（`f861e291...`）、GCC 14.2.1 `99,392 B`（`d2e5f63c...`）；在 `v3.7` 中已全面演进为不重置硬件毫秒计数器的无复位 `LATE_COPY` 方案（[RTC_RECOVERY.md](RTC_RECOVERY.md)）。
- **2026-12-16 · `v3.5`（Phase 1A–5 + `d-wide-1a` 真机验收）**：
  - 实机包：`d-wide-1a` `OSLoader.sb`（GCC10 `100,864 B`，SHA-256 `ce807f809983b2c05a3375ee3b5a29dd723ef6257e71f561b4e6f6ff4c0aabbb`）+ `ExistOS.sys`（`3,745,812 B`，SHA-256 `59ac71f33136ce3c0a6fb7deccf11718f024c1ae87dde6af9511639500aebb7a`）。
  - 相比合并前基准（ARM926 离线模拟计数，不直接折算壁钟秒数）：`solve(tan(x)*tan(5*x)=1,x)` 指令 `68.62M → 486.6k`、矩阵 145 题 `88.20M → 43.91M`、区间 `fsolve` 138 题 `147.47M → 90.33M`；`d-wide-1a` VROM L2 交换指令 `338,482 → 244,458`、FatFs 直读+扫描读命令 `275 → 190`；Lab 24 步提交像素 `−76.8%`；78 场景 `tail` VROM（35 式 `vrom.py --check`）GCC10 2 KiB 读页降幅 `36.9%–38.4%`、GCC14 `38.1%–41.1%`。

### 2.2 `v3.6 EN Datum`（R1–R8）迭代演进与实机验收

<a id="r8-device"></a>
- **R8（2026-12-17，真机实测基线）**：`hw-test-v36-r8/system-gcc10/ExistOS.sys`（`3,783,172 B`，SHA-256 `9713e30999240c9a0faa253d98ce6a3fed264e7d89975f9cc6d2a38070d3a79c`）在 HP 39gII 真机通过。修复 R7 审查发现的三项问题：① Files Copy 被拒/改名重名后彻底清旧或按规则处理 Cut 剪贴板；② 双槽配置单槽暂读错误时不覆写较新槽，恢复后合并当前编辑字段写另一槽；③ Calc/SYMB `Wrap` 选区去除四角短横线。双工具链 ARM926 **366/366** 与宿主 ASan/UBSan 全通过。
<a id="r7-device"></a>
- **R7（2026-12-17，实机验证）**：合入全系统键帽复制/粘贴（`SHIFT + (` / `SHIFT + )` 覆盖 Files/Calc/Units/Constants/Solver/Prob/Algebra/NUM/List）与桌面 **`SHIFT + 7 / 4 / 1 / 0`** 直达捷径，ARM **360/360** 通过。
- **R6**：引入内置 `Files` 文件管理（`VARS → 1–6`：重命名/复制/剪切/粘贴/新建目录/文件）、从子目录打开脚本按 `F2` 返回原目录、近有序目录归并快路。
- **R5**：将 Calc 历史扩展为 8,960 B 紧凑字符环（最多 64 条短记录 / 双代 CRC `/history5.txt/.bak`）及 MicroPython EOF 报错行 F1 Locate 定位修复（ARM **346/346**）。
- **R4**：引入 128 B 书签索引优化 `Files` 4 KiB 文本预览、修复高偏移最小二乘截距与均匀/指数 CDF 支持域（含 `expm1`/宽区间缩放）。
<a id="r3-device"></a>
- **R3（Datum / MATH R3 校准）**：Calc/SYMB `6×12` 局部底纹由 `D → B`、未确认右括号由 `6 → 4`；`MATH` 扩展至 **312 条**、前缀优先与跨下划线/数字搜索（如 `negbinomialicdf`），并修复离散概率（负二项分位数 324 例、Weibull 右极限 `weibull(1,1,0)=1`）边界（[MATH_RELEASE.md](MATH_RELEASE.md)）。
<a id="r2-device"></a>
- **R1–R2（2026-12-17，实机验证）**：`hw-test-v36-r2` 通过真机实测；整合 `Datum` UI、91 原生 Giac 单位、短吨/英长吨与英制单位一致性修正。

| 里程碑（历史档案） | 版本 / 说明 | GCC 10.3.1 `ExistOS.sys` 字节 / SHA-256 | GCC 14.2.1 `ExistOS.sys` 字节 / SHA-256 |
| --- | --- | --- | --- |
| **`v3.6` R8（实机）** | Files 剪贴板/配置恢复/Wrap 修正 | `3,783,172` · `9713e30999240c9a0faa253d98ce6a3fed264e7d89975f9cc6d2a38070d3a79c` | `3,835,688` · `31dd0eac46d5a7c04a108cb598f7e430bb192671e40866addfd27beb159fee24` |
| `v3.6` R7（实机） | 全系统键帽复制粘贴 + `SHIFT+7/4/1/0` | `3,782,148` · `9ecaad14a566d7114aaf23e1ff3b4bf8a03c5bc05c8ac39055166b89035fd4f8` | `3,835,688` · `893530874283056a7894b08034beafab88a905ad4567b3989ce960cf88e949ed` |
| `v3.6` R6 | Files `VARS → 1–6` 与排序快路 | `3,780,932` · `d4177d6e4dd668d0f93422c463acad01194eea29a1cebb59e810d075886b4dad` | `3,834,472` · `c06eb81255f361845c1c77ac7c69ac05e58644b805d6eeb4780239eef1a94354` |
| `v3.6` R5 | 64 条 `/history5` + Python EOF | `3,777,308` · `3acb14806a7b53b2c2b7d3dae61a48b1d1eb34364f1ea1a88eff09cfd9225d8a` | `3,829,824` · `16092cf6af1bea9d391dfc7ff0def2948762ace4ea54d3d064419271a0d70175` |
| `v3.6` R4 | 128 B 书签 + 高偏移拟合 + CDF | `3,776,204` · `7eee2fda77ef497b7fe5b050fae92dcf9a9b481825ca95ef3a81332099c8b150` | `3,828,712` · `fa99400d75e3daa25346122fd7bd3fb754a4fca8fdebd05890d78f2554fb0aa7` |
| `v3.6` R3 | 选区校准 + 312 `MATH` + 离散分布 | `3,770,060` · `e19d71a76e8f98820c50956281daf3d3c9b9982978ce0c76cdcf3aeee868488a` | `3,824,616` · `0bf2f1773adaacf330ee68b0e414638b9fde17f219f28366ac395b15f3af2650` |
| `v3.6` R2（实机） | Datum + 91 原生单位整合包 | `3,765,964` · `9d91ee028014c4ca1f444908f52682a3f401e136a1488876760cd4caeb2e38ba` | `3,821,552` · `d8ebd287dbb9b8323e27c528c6356967befa15231c009fda4063147367198d30` |

<a id="v35-candidate-20261216"></a>
<a id="hw-merged-20261216"></a>
<a id="hw-merged-20261215"></a>
| 更早实机基线 | `OSLoader.sb`（GCC 10.3.1） | `ExistOS.sys`（GCC 10.3.1） |
| --- | --- | --- |
| `2026-12-16` `v3.5`（Phase 1A–5 + `d-wide-1a`） | `100,864 B` · `ce807f809983b2c0...` | `3,745,812 B` · `59ac71f33136ce3c...` |
| `2026-12-16` `v3.5`（`d-wide` + CAS 五层） | `100,144 B` · `c491218f5c369be3...` | `3,730,668 B` · `ed2d0a00c88972d0...` |
| `2026-12-15` `full64` + 均衡 VROM | `100,544 B` · `31587509cfbaf91f...` | `3,599,556 B` · `2b6d838b398be316...` |

---

<a id="checklists"></a>
## 3. 真机重点抽测与递推/大整数核对清单

> 以下清单供刷机后实机复测与回归核对（实机测试前务必按 [../USER_GUIDE.md#usb-archive](../USER_GUIDE.md#usb-archive) 备份用户盘）。

### 3.1 系统与 Loader 运行时核心抽检
1. **安全与 USB 保护**：`F5 Set` 中 `USB Charge` 显示锁定关闭（`Locked OFF`）；正常开机 128 KiB EDB 卷为 `RO=1`，仅开机按住 `F3` 至 `USB EDB Maintenance` 才切为 `RO=0`；按住 `F2` 进入 `USB MSC Mode` 读写后安全卸载并按 `VIEWS` 退出，再次进入核对落盘一致。
2. **RTC 时钟与关机恢复（`v3.7`）**：拔 USB 设时间后分别测试 `ON + F6` 重启与 `SHIFT + ON` 关机静置重启；若偶发总线忙，检查桌面/`Calc`/`Study Lab` 是否统一显示 `--:--`（不误显 `06:28`）、`F5 Clock` 秒位是否无局部撕裂，`F6 Info` 中 `RTC`/`PRE` 与 `SUPPRESS_COPY2ANALOG` 诊断是否一致（详情见 [RTC_RECOVERY.md](RTC_RECOVERY.md)）。
3. **存储与配置双槽保护**：交替保存变量、历史与偏好；超 20 条历史确认生成 `/history5.txt/.bak`；遇到歧义旧变量文件时参考 [HISTORY_AND_STORAGE_RECOVERY.md](HISTORY_AND_STORAGE_RECOVERY.md)。

### 3.2 数学、CAS 与边界复核项

<a id="word-radical"></a>
- **根式与实立方根**：`EXACT` 下 `sqrt(72) → 6*sqrt(2)`、`sqrt(-9) → 3*i`、`surd(-8,3) → -2`（`(-8)^(1/3)` 维持主值分支）；`simplify(sqrt(2+sqrt(2))*sqrt(2-sqrt(2))) → sqrt(2)`，按 `F3` 切换小数预览不改变 `Ans`。
<a id="ratio-round"></a>
- **分数小数转换与舍入**：`EXACT` 下 `Digits(2)` 计算 `23/20` 后按 `F3` 切换 `23/20 ↔ 1.2`（`20*Ans-23 → 0`）；`solve([20*x-23=0,3*y-1=0],[x,y])` 按 `F3` 查看 `list[[1.2,0.33]]` 后还原精确值。
<a id="vars-status"></a>
<a id="integer-roots"></a>
<a id="integer-powers"></a>
<a id="integer-safety"></a>
<a id="saved-bindings"></a>
- **大整数、幂、变量与中止保护**：
  - `q:=2^375` 退出重开可无星号精确恢复，`q:=2^376` 超限标 `*q` 且部分遗漏提醒；
  - `(-7)^3 → -343`、`irem(2^1024,97) → 61`、`powmod(2,9999999,97) → 79`；超限幂 `a:=2^32768` 拒绝并保留先前 `a` 与 `Ans`；
  - `sqrt((2^70+3)^2) → 1180591620717411303427`；`gcd(2^1901+7,3^41+17) → 13`；`binomal` 等 `ON/C` 异步中断与未完成赋值不覆写已保存 `Ans` 或变量。
<a id="harmonic-division"></a>
- **长分式与 DEC 流式求和**：`DEC` 下 `sum(ln(x),x,1,5000) → 37591.1435089`、`sum(ln(x),x,1,1000000) → 12815518.3847`（专用公式）；`EXACT` 下 `harmonic(1000)` 提示结果过长时可通过 `F3` 预览 `7.48547086055` 或 `numer(ans)` 读取精确分子。
- **高偏移拟合与概率边界**：`L1=[2^48+i/8]` 与 `L2=3*L1/2+1/8` 拟合截距精确得 `0.125`；`negbinomial_icdf(1,1/10,19/100)=1`、`weibull(1,1,0)=1`、`uniform_cdf(2,6,-3,3)=1/4`、`exponential_cdf(2,-3)=0`。
- **2D / 3D / Python / UI 复查**：
  - **2D 绘图**：四曲线（含隐式 `x^2+y^2=1`、`1/x=0`、三角隐式曲线中断后重绘）、`PLOT 5` 实时斜率、`7` 框选、`8` 阴影、`9` 定积分、`MATH → 2/3`（`max((x-0.123)^2,x-0.25)` → 极小点 `0.123` / 斜率 `0.254`）、`F4` Auto Y、`NUM` 跨零往返滚动；
  - **3D Plot**：`13×13` 长按旋转、缩放、`F2` 示例、`F3` 线框/填色、`F5 Trace`/`X-Z`/`Y-Z` 截面后 `F6` 返回无残影；
  - **Python**：预览/运行 `examples/python/{hello,scale,fit}.py`、`ON/C` 停止长循环、`F1 Locate` 定位异常行、从 Files 子目录打开返回不跳回根目录。

### 3.3 线性递推 `rsolve` 真机按键核对序列
> 清空输入栏，设为 `EXACT`、实数、关闭 `ALPHA`，未赋值 `n`（`S`=SHIFT、`A`=ALPHA、`BS`=退格、`S .`=`=`、`S 5`/`S 6`=`[`/`]`）：

1. **标准斐波那契（86 键）**：输入 `rsolve(u(n+2)=u(n+1)+u(n),u(n),[u(1)=1,u(2)=1])` → `ENTER`，得通式 `[(((1+sqrt(5))/2)^n-((1-sqrt(5))/2)^n)/sqrt(5)]`。
2. **前缀求和**：在 v3.7 输入候选上，紧接按 `S + S ENTER S 5 0 S 6 S ↓ BS A ÷ A A S ↓ 0 S ↓ 1 0 ENTER`（字母偏好 Lock）。在本页 §1 的原实机包上按 `F2 7 S ENTER S 5 0 S 6 S ↓ BS A ÷ A A S ↓ BS 0 ENTER`（即 `sum(ans[0],n,0,10)`），应得 **`143`**。
3. **常数项 + 反向等式（32 键）**：按 `↑ ↑ F1` 调回第 1 式，编辑为 `rsolve(u(n+2)=u(n+1)-u(n)+1,u(n),[u(1)=1,1=u(2)])`，预期得 **`[1]`**（旧版误报长复根式）；再试 `[u(1)=1,1=u(4)]` 得含 `rsolve_x0` 通式，改为 `[u(1)=1,2=u(4)]` 得 **`[]`**。


## 离线双语候选补充
本文中原有 v3.7.1 实机台账不等于本次双语候选的实机认证。双工具链分开，保留同链 Loader，使用交接包 README.zh.md、COVERAGE.zh.md 和 evidence 核对实际测试与待上机项。

### VIEWS／中文 R2 候选

从双 GCC 匹配的离线证据开始，实际换包仅考虑已确认原同链 Loader、原用户盘备份和维护流程。单测按键停留、旧图回到原草稿、中文长按目录边缘、英文回切和目录删除取消，再测打光角度、等待时间与可选字库异常。VIEWS R2、中文 R2 及外置字库未实机验收；模型指令、缓存模型读页和矩形提交不得换算真机毫秒。
