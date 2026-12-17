# v3.6 发布核对：启动、RTC 和低压

> 本页记录 R1 的测试条件与结果。当前基线见 [v3.6 R7 发布与回退](RELEASE36_R7.md)。

本候选仅替换 System，不应更换已装 Loader。工作树可构建 Loader 不等于设备烧录过该二进制。用户明确通过实机测试的 build/catalog-v36/final10/System/ExistOS.sys（2cb26409c8805c63620ed46dd239ef4e17cbda6ab113bb4e4f1e6d24ba5622ac）所在构建没有 ROM/SB；不能从此确定实际设备上的 Loader。Datum 和 Datum + Units 的随附参考指向 RTC-overlap GCC10 (ab29da4f…) / GCC14 (b7c26b98…)，完整散列见 loader-reference.sha256；只作原配核对，不提供写入指引。保留实际已装的同工具链 System 备份。

- 回放采用同工具链 RTC-overlap Loader ELF 与现有 Datum + Units System ELF；重跑 RTC 与电源策略测试，早期输入和输出见包内 validation/gcc10-replay.log、gcc14-replay.log。本次最终 SYS 已独立重放，见 validation/arm/g10-rtc.arm、g14-rtc.arm 以及同名 rtc_tree、power_modes、power_tree 记录。含 32 个冷暖/时钟/引脚组合、跨绕回、晶振异常、RTC 写回失败应取消手动关机、ON 释放、紧急关机路径、F2/F3 与三种模式、电池电压和面板防回退。
- 开机重启链中，RTC 的真实秒验证已和面板初始化重叠；主线程等待介质、显示、键盘准备，然后保留 100 tick F2 采样窗口。模型 RTC + LCD + F2 等待合计：健康 1424 mV 约 265–269 ms；0–1296 mV 弱电/保守路径约 836–840 ms。这不是整机启动耗时，没有测到真实晶振、NAND/USB 或 LCD。快速路径受上电和泵负载的新鲜 ADC 采样、早期/当前 brownout 约束；USB 走保守路径。不要拿健康电池的面板等待替代低电压表项，也不要缩短 F2/F3 窗口。举例：将已重叠部分的 RTC 迟到诊断挪出启动主路径，并不能再次省去相同的面板等待。
- 不更改 Loader、LCD PIX 时钟、USB 充电关闭、RTC SFTRST、关机后备域和低压 DVFS。正常或 Save/Low 下的指令回放并不能证明真实电流或时间连续。
- 真机门禁：在不接 USB 的健康电池与已知正常工作的近低压电池下分别重复冷/暖启动，记录按 ON 到首页可操作的中位数与慢例、是否缺屏/重启；分别在三种电源模式用 SHIFT+ON，完全释放按键，关机 15 秒、5 分钟及一夜，核对 F6 上电 RTC 状态、时钟未清零且持续走时；有条件则测关机电流。分别验证 F2 维护盘以及 F3 经 USB 原有恢复入口。不主动制造不稳定电源，不在弱电时写固件。看到 RTC/低压异常时先回退 System、保持同一 Loader 和电池条件，区分加电现象与固件差异。
