# v3.6 R2 启动配置与电源复核

R2 沿用已装的 Loader。本次优化在 System 读取配置时使用自带引号的 JSON 键，省去逐字段格式化。用户已确认 R2 上机检验，具体供电、计时和 RTC 对照记录尚未提供。[实机记录](../DEVICE_VALIDATION.md#r2-device)

## 单独测量的启动阶段

`boot_ui.py` 在模拟 FatFs 已挂载后执行 `UI_Task`，跟踪桌面首帧和首次按键扫描。对空配置、双槽、损坏主槽及旧临时文件恢复，R1 和 R2 的 LCD 摘要、供电模式、文件顺序和读取字节数一致，四种情况均无写入。

| 双槽配置 | R1 → R2 ARM 指令 | R1 → R2 模型读页 |
| --- | ---: | ---: |
| GCC 10 | 130,319 → 111,775 | 51 → 48 |
| GCC 14 | 133,277 → 114,615 | 47 → 45 |

表中使用最终发布 ELF。包内 `validation/isolated-power-ab.log` 另存单独替换配置对象的实验，布局和计数略有差异。空配置在 GCC 10 多读 2 页，GCC 14 的读页数持平。[四种配置的完整对照](RELEASE36_R2.md)

```bash
export PYTHONPATH=build/arm-sim:tests/arm:tools
for g in 10 14; do
    python3 -B tests/arm/boot_ui.py "build/release36/ship$g.elf" "build/release36r2/ship$g.elf"
done
```

## 设备测量范围

Loader 启动时等待 FTL、LCD 和键盘就绪，并保留 F2 数据盘入口。以上回放覆盖此后的桌面配置读取。按 ON 到首键可用的耗时、物理 NAND 延迟和 Calc 自启动需单独测量。若复核 RTC，分别记录 Normal、Save、Low 模式在断开 USB 后关机 15 秒、5 分钟和隔夜的时间差。关机电流和低压开机另记供电条件。
