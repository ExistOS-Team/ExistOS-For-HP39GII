# Phase 4｜代码质量复核与缺陷修复清单（2026-12-16）

**结论：四配置规定门禁通过，可以进入 Phase 5 重训；不是实机放行。** 门禁外有一条旧版复杂积分在 336 KiB 应用 RAM 模型中没有完成，见 P1 遗留项。没有刷机、提交、推送，未动旧实机包或回滚目录。

基线是已含 Phase 1–3 的本地 refactor/hardening 工作树，不是裸 HEAD。证据目录 `build/phase4/`（下称 J）中 `base10ON.elf`、`base14ON.elf` 与 Phase 3 的 done10 / done14 逐字节相同；OFF 是同份源码重建。固件只动 intgab.cc、intg.cc、CalcApp.cpp、UICore.cpp。`J/phase4.patch` 是相对该基线的增量，工作树里已经有了，不要重复套用。

## P0｜SRAM、生命周期、数据保留

**在规定回归中未发现需要修改 Loader 或池分配器的 P0 问题。** 验证的是指定同步点、资源与缓冲不变量，不是物理总线时序。

- **布局和所有权。** 按 512 KiB SRAM 链接约束复核。ON 时 FTL_META 为 MTD 任务私有的只读元数据缓存，7 个 132 B 片段连标记共 956 B，0x75bec + 956 = 0x75fa8，离堆 0x76000 余 88 B。USB DCD 占 [0x1c800,0x1cb00)，WIDE 第二条带紧接其后 520 B。OFF 按实际符号检查。每版 Loader 的 5,760 个 MMU 范围顺序检查通过，ELF 和 rom.bin 各与 Phase 1A 对应的 base/done 逐字节相同。
- **新增连续保存与重挂。** `loader_flash.py --remount` 每版 32 轮，每轮 6 次改写或 trim、sync、重新装载 FTL 映射、读回 17 扇区；544 次读回，520 次介质更改操作和最终介质在同编译器 OFF/ON 一致。逐轮核对 USB 表、WIDE、ON 余隙标记不变，队列无遗留。FTL/MTD 栈触及字节 G10 为 696→704 / 48→48，G14 为 704→712 / 56→64，低于 1296/1040，不代表所有场景最高水位。另跑既有 1,077 步 FatFs 轨迹、ECC、复位、原始读写、擦除、重试及失效。见 `J/log/remount*.txt`、`done-*-loader*.txt`。
- **LCD/USB 交错。** `J/strips.py` 在已有显示模型上模拟条带在途时独立更新 DCD，核对缓冲归属和表内容。每配置 248 个有效矩形、6 个拒绝、3 个超时/恢复；有效传输共 1,503 次启动、647,127 B，配对字节及传输字一致，栈触及 96 B。含首尾列及底行。USB 枚举中连刷、拔插、断电重挂和电气时序仍待实机验证。
- **A4、IX-B、模态复用。** `J/slots.py` 在最终 ARM ELF 上测试未初始化回退；初始化后 IX-B 256、A4 monomial 64+32、短/长 limb 24+4，共 380 个同时持有。五组满额回退，再释放、重借 127 个稀疏空位；逐次将两套位图和摘要与独立期望值比对，最终空闲量恢复，可继续因式分解及算术。见 `J/log/slots.txt`。压力观察器增加对指定字上对齐 2/4/8 位租用的识别，仍拒绝申请释放混合或错位。32 B 区已有 16 单元，另填 368 至 384；旧固定 370 会使夹具本身溢到堆。每配置 simplify 的 30 次 ON、28 个域对照、168 对压力样本通过。Host 模态 1,744/1,756 B，CalcState 27,160 B；不将 Host 结构体当 ARM 线程栈。
- **存储容错。** 配置写非活动槽，写足、同步及关闭成功才切换。新增 `phase4.py settings` 按键生成两代配置，完整写、限写 0/127/近尾字节、创建失败、坏 JSON，6 次冷开通过 1/7 历史结果核对模式与精度，并检查旧槽和句柄。变量/历史覆盖 CRC、截断、写错、超长、旧格式、序号回卷及重开；Files 覆盖 256 项/4,096 名字字节及 +1、2,047 字节路径、空文件、短读和重试。磁盘满用短写/创建失败建模，非真实 NAND 断电。

## P1｜数学、错误归因、取消

1. **有限对称区间把极点误报为 0。** 旧 `q:=int(1/x,x,-1,1)` 成功返回 0，原分支仅凭奇性，至多说明柯西主值。HP39 下有理倒数和直接 tan 交给原单侧计算；其他带倒数的奇函数在中点 c 检查 (x−c)f(x) 的单侧极限，明确为非零精确数或有符号无穷才据此拒算。不能一律禁用倒数，否则会丢掉 sin³(x)/x² 等可去情形的精确零。
2. **整轴奇有理函数漏判尾部。** `int(x/(1+x^2),x,-oo,oo)` 旧答 0，但两端分别对数发散。整轴奇有理分支先看已有实奇点及 x f(x) 在正无穷是否趋零；保留更快衰减的 x/(1+x²)²。不是通用收敛证明。
3. **可去零点误拆成两个不稳定端点。** `int(sin(x)^2/x,x,-1,1)` 旧答复数 poly1 向量。仅在对称有限界、正整数幂且正弦相位证实为整数 k 倍 x 时，不在该幂的零点拆区间；由原奇偶判断和中点检验给出精确 0。sin(1/x) 不满足条件；cos(1/x)/x 的振荡未定极限不能据以判发散，保留条件收敛结果。
4. **新增回归。** `phase4.py poles boundary` 每配置 25 个拒算检查，含 DEC/DEG、换向、平移、缩放、有限及整轴；核对 q=19、Ans=43/47、原槽及重开，不把 Giac 记录空 assumptions 的一次合法写入误报为完全无写。另 39 个对照与奇异矩阵、DEG、绑定、假设、复数专项。含 tan 展开与求解、部分分式、因式、Laplace、ODE、fsolve 极点及细尺度。`cas_phase1b.py` 另核对 124 组高斯幂、192 个有序结果、54 个排除极点、矩阵与 16 个尺度等。见 `J/log/prior-poles.txt`、`domain-limits.txt`、`done-*-phase4.txt`。
5. **Gamma/Beta 旧失败是测试错位，不改固件报错。** A4 租用数字后，Gamma(257/2) 第 2 次 _malloc_r 是 20 B 的整数幂对象，不是 128 B 的 Gamma 数字区。保留正常租用，单验该位置须报 Integer out of memory；再仅模拟借位已满走真实堆分支，核对 20、128、20、128 B 前缀与 Gamma/Beta 的 2+4+4 个位置、Gamma/Beta exact size limit、q/Ans、重试和 ON。没有把两种错误随意放宽为二选一。
6. **旧 calloc 观察点失效。** 例如 `cas_abort_mix.py` 导入的 cas_root_scope.Gate 在缺少公开 calloc 的新 ELF 上初始化即失败。按目的分别观察逻辑 mp_init(_size) 与真实增长的 mp_grow，或模拟 A4 借位已满走现行堆接口，保留 MP_MEM、空 dp 和恢复校验。复用了 Phase 1B 已有测试适配思路，未重放固件补丁。`J/log/original-*.txt` 是旧脚本复现；before.log 另混有历史比较参数不匹配，不是固件缺陷计数。最终 `cas_abort_store.py --strict` 每配置 15 个位置 × 2 模式，28 次提交前无意外变更，另 2 次是提交点观察，不要求撤销既成写入。

**门禁外边界，不能计 PASS。** 另试 `int(sin(x)/(1+x^4),x,-1,1)`，数学上应为 0；G10 Phase 3 与候选均走到 336 KiB 应用模型的堆不足通知，标准模拟器不覆盖该串口服务。单独观察旧版通知后仍未完成计算，不能宣称已正常拒算或实机发生同样现象。本轮不再扩展积分器或更改内存策略。另 `int(sin(x)^2/(1+x^2),x,-1,1)` 两版均给出冲突双值：这是 ck_int_numerically 在候选与数值复核不一致时并列报告两者的旧行为，视作诊断，不作精确正确性证据。

## P2｜键盘、交互与显示

- **目录误亮“关闭”。** 旧 Catalog 高亮 F6 Close，和 ENTER 默认插入不符。现 F5 Insert 高亮、F6 Back；VARS 保留 F1 Ins 兼容旧键序，F5 Insert 为主，ENTER 同效。新增按键、标签和帧对照，验证 ON、F6、APPS 退出。见 `J/log/prior-pickers.txt`。
- **桌面 0。** 显式补 clearDesktopModifiers()，与其他数字入口一致。旧版已由 switchPage 清除，非独立缺陷。ALPHA+SHIFT 后进 0，核对进入 Keys 时两标志清零、与 4→F4 同屏。
- **同 tick 恢复。** Python 完整重画会抑制局刷，Surface 也优先完整重画。每次调用 UI_Suspend/UI_Resume 后，不留空闲帧，置刷新标志并给首个键，LCD 预填异值。Python 16、3D 19，共 35 次逐半字节与不中断对照一致，标志已消费，无需改两应用。另覆盖快速队列、长按、空输入、超长历史、嵌套退出及计算/画图/Python 中断。
- **对照口径。** plot_motion.py、surface_orbit.py 增加 `--taps`，用同功能 Phase 3 的分次点按对比长按，保留原比较方式。2D 9 组；3D 12 个手势、106 个预览帧、36 个精确释放/动作帧。Host 1,820,672 标量像素、369 对轴标、9,580 编辑/闪烁帧、47,016 打包图形、孔洞及越界曲线测试通过；面板灰阶和实际边缘仍待实机确认。

## 构建、读页与交接

- d-wide，ARM GCC 10.3.1 / 14.2.1。OFF 三项都关；推荐 ON 为 MMU_LINES、FTL_META 都开，TEXT6 仅 G10 开。默认值未改。USB 充电 cache OFF、实际宏 0，PIX 时钟路径未改。
- 每配置 clean-first 普通布局，再生成 profile；零警告，固定首 16 KiB、跨界及 RAM 映射、8,371/8,378 个对象顺序通过。G10/G14 profile SYS 3,743,732 / 3,798,280 B，data+bss 为 1,832+63,960 / 1,552+64,152 B；堆起点 0x2016fb0 / 0x2017050 不变；普通 mp_div 0x124800 / 0x126400、profile 0x1dc400 / 0x1d9000，均 1 KiB 对齐。
- Host ASan+UBSan 全套通过。ARM926 最终四配置合计 **562/562 个执行项**：每配置 133 个 tests/arm 常规入口、4 组 VROM 和 2 个附加数学合约；每编译器另 3 组 OFF/ON Loader 配对。支持模块 a4_test、desktop_panel、fatfs 由其他脚本调用。不是 562 个互异功能，也不含另跑的池分配、重挂、交错及工作流。见 `J/build.log`、`host.log`、`arm.log`、`log/done-*.txt`。名称带 provisional 的是中途记录，不作最终验收。
- 同一旧 tail、推荐配置，Phase 3→本次：93 题结果一致，2 KiB 读页 G10 为 11,328→11,291，G14 为 10,266→10,276；单题增加最多是 G10 `solve(x^3-x,x)` 369→380、G14 `expand((x+y)^6)` 80→90。20 个未见题首次 3,104→3,108 / 3,000→3,002，重复 2,839→2,858 / 2,547→2,561；10 个诊断题首次 1,935→1,941 / 1,834→1,819。6 条 UI 摘要一致，读页 1,212→1,262（G10 **+4.13%**，其中 2D 236→265）/ 1,320→1,291。均为模型，不是实机时间。Phase 5 请用最终 ELF 重训，特别复核 G10 的 UI、全谱及未见题，用上一版推荐包而非普通布局作发布对照。

本机复现（仓库根目录，沿用已有工具链、历史比较 ELF 及 ARM/显示回放依赖；保留 J 内原始 base*.elf，**不要**重跑 build.sh base）：

```bash
J=build/phase4
ASAN_OPTIONS=detect_leaks=0 nice -n 10 bash tests/run.sh
bash "$J/build.sh"
python3 -B "$J/arm.py" done
export PYTHONPATH=build/arm-sim:tests/arm:tools:build/ui-draw-audit:build/loader-tested-pipeline
export LD_LIBRARY_PATH=$(realpath ../toolchains/host-deps/usr/lib/x86_64-linux-gnu)
python3 -B "$J/slots.py"
python3 -B "$J/strips.py"
for g in 10 14; do
  python3 -B tests/arm/loader_flash.py "$J/g${g}OFF/OSLoader/rom.elf" "$J/g${g}ON/OSLoader/rom.elf" --remount
  python3 -B "$J/work.py" "${g}ON"
done
```
