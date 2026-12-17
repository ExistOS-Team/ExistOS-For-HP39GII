# v3.6 R7 系统审查 · 2026-12-17

> 这份文档保留 R7 复现与范围；三项在独立的 [R8 离线候选](RELEASE36_R8.md) 修复，R7 实机包保持原样。

用户已确认 [R7 实机验证](../DEVICE_VALIDATION.md#r7-device)。以下三项在 R7 的 GCC10、GCC14 发布 ELF 上均可复现，R6 两套 ELF 走菜单也可复现。它们是已有逻辑问题，R7 键帽快捷键也能触发文件操作问题。本轮保留发布固件，以下问题均未修复。

## 1. 高优先级 · Copy 被拒后，Paste 仍会移动先前剪切的文件

在模拟盘根目录放文件 `z` 和空目录 `box`。选中 `z` 按 VARS → 3 Cut，再选中 `box` 按 SHIFT+(，屏幕提示 `Files only`。进入 `box` 后按 SHIFT+)。结果是原路径消失，`/box/z` 内容完整。没有观察到字节丢失或同名覆盖。风险在于用户以为正在复制，实际执行了旧的移动操作。

[UICore.cpp](../System/graphics/UICore.cpp#L1605) 的 fmActionKey 在目录检查处直接返回，原 source 和 cut 仍有效。进入目录后提示消失，fmActionCommit 仍按 cut 调用 move。**临时处理**为退出 Files 再进入，重新选中普通文件并确认 Copy 成功。建议在新 Copy/Cut 请求失败时撤销待移动状态，或在 Paste 前明确提示待移动的源路径并确认。回归时也要保留目标重名后换目录重试的能力。

## 2. 高优先级 · 配置槽暂时读错后，旧设置会覆盖较新设置

主槽第 8 代对比度为 101，备槽第 7 代为 65。启动时只让主槽 f_read 返回磁盘错误，桌面出现后恢复读取。按 F5 → RIGHT → HOME，仅更改电源模式。主槽被写成对比度 65 的第 8 代。此例影响系统偏好，未涉及用户计算历史。

[SystemConfig.c](../System/core/SystemConfig.c#L304) 的 read_config_slots 同时返回有效槽和读取错误。config_load 只要得到一个有效槽就将其缓存为已知最新槽。config_save 因此跳过重读，用 FA_CREATE_ALWAYS 写另一槽。正常的损坏 JSON 回退测试没有覆盖暂时 I/O 故障。**临时处理**为发现开机设置异常时先备份两个 existos_config 文件，避免改动设置。建议将读取错误与缺档、内容无效分开处理，未能确定最新代时禁止覆盖并提示。恢复后应重新加载或合并本次明确改动的字段，仅重新选择写入槽仍可能持久化旧值。

## 3. 较低优先级 · 改名冲突会清空剪贴板，却仍显示复制成功

根目录另放 `za`。复制 `z`，VARS → 1 Rename，追加 a 后 ENTER，重名失败后按 F6。列表仍提示 Copied，进入空目录粘贴却提示 Nothing to paste。两个源文件内容均未变。

[UICore.cpp](../System/graphics/UICore.cpp#L1562) 在 f_rename 返回前调用 fmForgetSource，取消时 fmActionEnd 没有更新旧提示。建议在明确未改盘的重名错误下保留剪贴板。结果不确定时保守清空并同步清除旧提示。成功改名、删除及父目录改名后仍需防止对同路径新文件执行旧 Cut。当前遇到冲突请重新复制。

## 复现与核验范围

在仓库根目录使用本机保存的发布 ELF。脚本仅使用内存文件系统，断言对应上述已知现象，修复后应改为断言期望行为。

```bash
(cd ../hw-test-v36-r7 && sha256sum --quiet -c SHA256SUMS)
sha256sum -c ../hw-test-v36-r7/loader-reference.sha256
bash tests/run.sh
export PYTHONPATH=build/arm-sim:tests/arm:tools
python3 -B tools/reproduce_r7_review.py build/release36r{6,7}/ship{10,14}.elf
```

- 发布包 597 项、4 个 RTC-overlap 参考文件校验通过。两套 ship ELF 经 objcopy、nm、sysigner 还原的 SYS 与包内逐字节一致。R2–R6 的 10 个回退 SYS 与各自原包一致。文档更新前 changed-r7.json 的 17 项均匹配。System、OSLoader、Libs 和 Script 与 build/release36r7/src 下对应目录一致。
- 宿主 ASan/UBSan 测试通过。另重跑下列 ARM 脚本，两套 GCC 各 14 项均通过。制包时的 360/360 是历史记录。
- 审查聚焦 R6→R7 差异、桌面派发和模态优先级、Calc 工作线程与剪贴板、历史迁移、FatFs 写入和配置双槽。数学、绘图、Python、RTC 和电源另有下表回归。未逐行审计所有第三方库，未做真实断电、NAND 写入、耗时或续航测量。

| 范围 | tests/arm 下的脚本名（省略 .py） |
|---|---|
| Apps、Calc、Lab、Files | app_caps_r7、clipboard_r7、clipboard_lab_r7、files_clip_r7、files_r6 |
| 历史及 Python | history_r5、history_io、python_eof_r5 |
| 数学、2D 和 3D | cas_poly_release、plot_region、surface_recall |
| 启动、参考 Loader | boot_ui、power_modes、rtc |

对照版本按制包脚本选择。clipboard_r7 对照 R6，history_r5 和 python_eof_r5 对照 R4，boot_ui 和 cas_poly_release 对照 R1。power_modes 和 rtc 使用 RTC-overlap 与 RTC-reset 参考 Loader，rtc 另加载 R7 System。实际机内 Loader 未据此推断。
