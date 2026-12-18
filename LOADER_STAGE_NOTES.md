# HP 39gII · OSLoader 加速架构与阶段记录

> **`v3.7`（2026-12-18）主线默认配置更新**：在实机验证的 `d-wide-1a`（`VROM_ARM_COPY=ON`, `VROM_BORROW_KIB=64`, `ZRAM_CLEAN_RETRY=ON`, `PAGER_DIAGNOSTICS=ON`, `VROM_PTE=SHADOW`, `ZRAM_BURST=ALL`, `LCD_STRIPS=WIDE`, `MMU_LINES=ON`, `FTL_META=ON`）基础上，发布工作流已同步开启 **`pager-next`**（`HP39_IDLE_PTE_KIB=32`, `HP39_ABT_SOFT=ON`, `HP39_MTD_READCOPY132=ON`）及无复位 `LATE_COPY` RTC 恢复与 `SUPPRESS_COPY2ANALOG` 忙诊断（详见 [docs/RTC_RECOVERY.md](docs/RTC_RECOVERY.md) 与 [RELEASE_CANDIDATE.md](RELEASE_CANDIDATE.md)）。下文保留 R2–R7 及 `d-wide` 分步实验记录以供溯源。

## 2026-12-17 · R7 保留机内 Loader

> **v3.6 R7 EN Datum 已通过 HP 39gII 实机验证。** 仅更新 System，保留机内配套 Loader。[实机记录](DEVICE_VALIDATION.md#r7-device) · [快捷键、镜像和回退](docs/RELEASE36_R7.md) · [已知问题与复现](docs/REVIEW36_R7.md)

R7 不含 SB。已核对 loader-reference.sha256 的两组 SB 和 ELF，参考文件仅供离线对照。

## 2026-12-17 · R2 只更新 System

`hw-test-v36-r2` 已经实机检验。包内只有 SYS 和历史 SYS 回退副本。保留机内实际使用的 Loader，并按原工具链选择 SYS。包内 `loader-reference.sha256` 记录 RTC-overlap 参考文件。设备实际安装版本仍以自己的刷写记录为准。[R2 发布记录](docs/RELEASE36_R2.md) · [启动与电源测试范围](docs/POWER_R2.md)

## 历史 Loader 组合

**2026-12-16 `v3.5` 实机已验收（`d-wide-1a`）：** 在已通过 2026-12-16 真机实测的 **`d-wide`** 之上，Phase 1A 新增两项默认 `OFF` 的 Loader 加速开关并经 Phase 4–5 双 GCC 离线全门禁通过，`gcc10` 版（`hw-test-20261216-final/loaders/d-wide-1a/gcc10/OSLoader.sb`，SHA-256 `ce807f80...`）已于 2026-12-16 在 HP 39gII 真机烧录验证通过（`gcc14` 离线全门禁通过）：
- **`-DHP39_MMU_LINES=ON`**：对恰好 32 行的 1 KiB 缓存维护区间按 4 路原序展开 MCR，每次 1 KiB 维护指令 `168→95`（G10）/ `167→94`（G14），322 次 VROM L2 交换处理指令 `338,482→244,458`；保留首 16 KiB 固定区与全部 D/I/TLB 协议。
- **`-DHP39_FTL_META=ON`**：MTD 任务私有的 7 项 132 B Dhara 只读 map 元数据 FIFO，占用原对齐空隙 `0x75bec`（956 B，距 `0x76000` 堆仍余 88 B），`WIDE` 第二条带 520 B 移至未缓存 `0x1cb00`（位于 USB DCD `0x1c800+768` 与 `0x1d000` 页池之间）；非读/复位/非零 ECC 自动失效；FatFs 直读+扫描读命令 `275→190`，205 连续扇区 `835→478`，32 轮连续保存+重挂（544 次读回）与 LCD/USB 交错回放全通过。
- 离线校验追加参数：`--mmu-lines --ftl-meta`；保持 `EXISTOS_ENABLE_USB_CHARGING=OFF` 与原 PIX 时钟不变。

**2026-12-16 已实机通过基线：** **`d-wide`**（`PTE=SHADOW + ZRAM_BURST=ALL + LCD_STRIPS=WIDE` 基于 `full64` 64 KiB 可回收借页）已作为 `hw-test-20261216` 组成部分于 2026-12-16 通过 HP 39gII 实机测试并合入主线源码树（CMake 默认开关仍维持保守 `OFF`；`d-wide-base`、`rollback-full64` 与 `rollback-arm-copy` 继续保留）。与 System 版本独立，刷机时建议分步替换。

## 推荐分离验证

* 保持 USB 充电禁用，使用原 full64 作为旧对照。实际配置包含 24 字节诊断块和自检，不能把它误当无诊断版。恢复时优先使用同工具链原 full64 包；若需完全去掉借帧则回到原 arm-copy。
* 单测显示或 RAM 加速时，分别试 wide-only 或 burst-only。测试 ROM 命中时只选 A 或 B。A 用寄存器交换帧正文，B 则交换 PTE 物理帧所有权，不再搬运普通 B 命中的正文；两者不叠加。B 仍只同时映射 128 个槽，保留退还借帧的时序、原驱逐次序和首 16 KiB 固定区域。全 202 帧直接映射的原型虽减少缺页，却增加模型读数 17.8%，不提供这个开关。
* B 通过后到 C，再到 D。每个阶段都核对低电冷启动、无 5V 行为、时间连续、ON 中止、压力后关机保存与重开。显示另看光标、滚动菜单、屏幕最左和最右三列、底部和全屏/局部切换。**不改 PIX 时钟。** 没有板级波形，不以软件寄存器设置推算提频安全性。

原 full64 的 CMake 参数如下，另从表中选一行。请使用全新构建目录或显式设置所有开关。未启用新开关时，原配置 GCC 10.3.1 / 14.2.1 ELF 和平面镜像均与旧版逐字节一样。

```
-DEXISTOS_ENABLE_USB_CHARGING=OFF -DHP39_VROM_ARM_COPY=ON
-DHP39_VROM_BORROW_KIB=64 -DHP39_ZRAM_CLEAN_RETRY=ON
-DHP39_PAGER_DIAGNOSTICS=ON -DHP39_VROM_INDEXED=OFF
```

|候选|HP39_VROM_ARM_SWAP|HP39_VROM_PTE|HP39_ZRAM_BURST|HP39_LCD_STRIPS|
|---|---|---|---|---|
|原 full64|OFF|OFF|OFF|OFF|
|a-swap|ON|OFF|OFF|OFF|
|b-shadow|OFF|SHADOW|OFF|OFF|
|c-burst|OFF|SHADOW|ALL|OFF|
|d-pack|OFF|SHADOW|ALL|PACK|
|d-wide|OFF|SHADOW|ALL|WIDE|
|burst-only|OFF|OFF|ALL|OFF|
|wide-only|OFF|OFF|OFF|WIDE|

独立可选的 FRAMES 仅用于 RAM 帧，ALL 还加速 MiniLZO 原工作表的清零。压缩格式、字典宽度与生命周期不变。PACK 沿用原有 2×288 B 行缓冲，WIDE 复用前一条并保留额外的 520 B 非缓存条带。链接断言确保 heap 不越 0x76000 和 cached BSS 不越 0x54000，不挪动 USB 表去挤空间。

## 离线复核

复查 ELF 和同目录的 rom.bin，例为 D-WIDE。其余布局按表增删 --swap、--pte、--burst、--lcd；--diagnostics、--borrow 64 与上方旧 full64 对应。基础检查器仍运行。

```sh
PYTHONPATH=build/arm-sim python3 -B tools/check_loader_pipeline.py \
    build/trial/OSLoader/rom.elf --arm-copy --borrow 64 --diagnostics \
    --pte SHADOW --burst ALL --lcd WIDE
```

* 52 个 CMake 组合独立重链接核对 ELF/平面二进制，16 个错误配置均拒绝。额外布局门故意改变一项参数共 364 次均被拒。52 种配置不是 52 台真机。主机 tests/run.sh（ASan/UBSan）、页管与显示镜像和 ARM 组合专项另列。
* 56 组新生成工作集（WS / SP 两代，各两配置 × 两工具链 × 7 个 RAM 负载）中，旧 full64 与 D-WIDE 的 pager 消息处理约 2.64 亿 → 1.33 亿条 ARM 指令，逻辑读仍为 15,850 次，B 命中仍为 54,749 次。这里用服务桩，不含真实中断、存储等待或应用耗时，绝不能把局部的约 1.99× 当作整机倍数。另做 8 组 CP15 指令分派、11,454 次 PTE 与对应 TLB、252 个借帧迁回。真机缓存一致性仍需单独验证。
* 248 个矩形共 647,127 B 数据，WIDE 的数据 DMA 启动由 8,345 次降至 1,503 次。全屏实际 258×127 B，启动 127→64；GCC10 指令 153,388→105,732，GCC14 为 154,028→105,369。局部极小矩形有代价：GCC10 有 3 框最多多 28 条，GCC14 有 7 框最多多 33 条。带宽和时钟不变，不折算成毫秒。

本工作区 `build/loader-tested-pipeline/` 含 README.md / README.en.md、18 个纯 Loader 包（每工具链 7 种新组合和 2 个逐字恢复包）、反解与构建记录、7 文件可逆差分。先在此目录校验 EVIDENCE.sha256（摘要 `dbdd2e157a48dd71c99d84437a42af34bbc4fd290417fed8a94e3f01e2fba5c0`），再在 release/ 校验 SHA256SUMS。源码回退只针对相符的 evidence/next.sha256，且必须在独立副本先试 evidence/to-lp.patch。不要用它覆盖后续修改。

**English.** All four new loader switches default to OFF in CMake; **`d-wide`** (`PTE=SHADOW + ZRAM_BURST=ALL + LCD_STRIPS=WIDE` on `full64`) passed physical HP 39gII hardware verification on 2026-12-16 as part of `hw-test-20261216`. Keep the existing System fixed when isolating stages, use the matching compiler, and compare one stage at a time. A and B are alternatives; C adds private RAM bursts to B; D batches LCD transfers without increasing the pixel clock. Rollback binaries remain preserved per compiler. Simulation counts above are not elapsed time or end-to-end latency.
