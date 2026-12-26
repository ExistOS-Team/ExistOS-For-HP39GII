# Datum R10：宿主与实际 ARM 界面验收

从独立候选的源码根运行 `sh tests/run.sh`；只跑 UI 用 `sh tests/ui/run.sh`。默认采用本包已构建的 GCC10 ELF 和 CMake 标志。**发布验收固定已封存的一对 ELF**；从候选包根运行：

```sh
python3 qa-r10/host_gate.py <已封存的tag>
```

完整 GCC10 总入口与 GCC14 UI 入口并行执行，分别匹配 `evidence/<tag>/gcc{10,14}/FIRMWARE.sha256`。输出在新的 `evidence/<tag>/host/`，含每一项日志、交叉编译的实际布局、校验值和真实进程退出码；已有证据不覆盖。可用 `--out <新目录> --jobs 2`。这里只操作仿真内存卷，不碰设备、USB、真实用户盘或网络。准备相应本地原生/ARM 编译器，Python 和 Unicorn、pyelftools、Pillow；`HP39_ARM_SIM` 可指定已安装的仿真依赖。

手工跑单个候选（从包根；两个工具链分别跑，不能用一个代替另一个）：

```sh
HP39_TEST_CHAIN=10 HP39_TEST_ELF="$PWD/evidence/<tag>/gcc10/sys.elf" \
HP39_UI_EVIDENCE="$PWD/evidence/<新的证据目录>" sh work/tests/run.sh
```

- ASan/UBSan 宿主执行 35 个仍有效的白盒程序场景，以及独立的按键字符映射和 4bpp 传输断言。绘制和动作以真模块执行，含 9580 个符号/公式输入与闪烁的局部/整帧精确对比；图像不设容差。
- 另 14 个历史白盒场景原来使用已移除的窗口、分发或工作线程替身。名称与**必过**的真实 ARM 组的对应关系在 `host_cases.py`。可指定 `HP39_UI_CASE=旧名` 单独诊断以前的契约；**此模式不是整套验收**，发布脚本清除此变量。早期场景原文仍在 `archive/` 及保留的独立基线。
- `arm_contract.py` 须有 **23/23** 个成功的 ARM 独立组：真实物理键历程、数字/当前 G 对象/图形联合视图与历史、待处理工作线程、目录、双语参考与单位、两代求解/ODE/矩阵、概率、工作表数值与真实第256行、14个工作表页/改轴后公式撤销、旧统计、过原点曲线。读取实际选定目标 ABI 而非 x86-64 猜测。Book<496、Desk≤2048、图返回栈≤224。旧测试失败不计通过；任一必需脚本、库或镜像缺失、ELF 更改、ABI 越界、任何子进程超时/失败都令整套非零退出。
- 默认仿真测试从本候选包的 `qa/`、`qa-r{8,9,10}/` 取当前语义与旧对照；独立源码树可用 `HP39_TEST_PACKAGE` 指向同一候选包。通过的仿真/ASan 不证明实机 LCD、NAND 延时、按键手感或续航。
