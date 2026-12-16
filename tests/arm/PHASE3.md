# Phase 3｜HP 39gII 交互与显示验收（2026-12-16）

基线是本地 Phase 2 工作树，不是裸 HEAD。两份重新构建的基线 ELF 与 Phase 2 的 done10 / done14 逐字节相同。**限 ARM926 模拟及主机验收**，没有刷机；不以软件读页、提交面积或帧数代替实机时间。

## 49 键交互约定

按当前屏幕的软键动作操作；切换层不能改变危险操作的确认语义。数字、算术、括号、函数、删除和 ALPHA 字母输入仍归当前编辑器，不把导航快捷键硬套到输入状态。

| 场景 | 主操作与保留的例外 |
|---|---|
| 全局 | HOME 回桌面，APPS 进 Calc。ON 优先中断正在计算的任务，其次退出一层；F6 在标有 Back/Close 时等价。SHIFT+ON 仍为关机请求，草稿保护不跳过。 |
| 桌面 | F1–F6 为 Apps、Files、Term、Sys、Set、Info，不抢 F5/F6。VIEWS 返回一层或在 Apps 重开上次页。非终端页的 SHIFT 只作用于下一键，包括无效键，翻页后再按 ON 不再误用上一层修饰符；Term 的 ON 保留清行。 |
| Apps | 方向选中，ENTER 打开。1 Calc、2 Python、3 3D、4 Lab、5 Units、6 Base、7 Solver、8 Probability、9 Complex、0 Keys。0 与 4→F4 同页，少按一次；不占编辑中的数字键。 |
| Files / Set | SHIFT+↑↓ 按页走：列表 5 行、过滤 4 行、阅读器一页、设置 5 行。阅读器 F4 End，ON/VIEWS 后退。时钟 ENTER/F5 完成，ON/VIEWS/F6 退出编辑；原本即改即生效，不承诺撤销。 |
| Calc | 根页 F5 Menu、F6 Plot，SHIFT+F5 Lab、SHIFT+F6 Guide。菜单 ENTER/F5 打开，模板和 VARS 以 ENTER/F5 插入，截短变量名照旧拒绝；从 Calc 模板转 Menu 改为 SHIFT+F5。菜单 SHIFT+↑↓ 到首尾，VARS 翻 5 行。ON 在根页保留清除或收焦。 |
| 编辑与数据 | SHIFT+( 复制、SHIFT+) 粘贴，选区也支持 SHIFT+F3。ALPHA、参数跳转、SYMB、MATH、VARS、VIEWS 依当前输入/视图处理。列表/矩阵 F5 保存，放弃脏草稿仍确认；Base-N 十六进制的 F6 为数字 F 时用 ON 后退。 |
| 2D / NUM | PLOT 看图，SYMB 编辑，NUM 表格。追踪 SHIFT+←→ 快移 10；NUM SHIFT+↑↓ 相当于 F1/F2 移 6 行。ON 与 F6 同路：详情→表格→图。Phase 2 的 SHIFT+F1–F5 取数不变。 |
| 3D | ENTER/F5 在编辑器绘图、在图上追踪。PLOT 或 SHIFT+F5 进切片，MATH/VIEWS 看帮助，ON/F6 逐层退出。 |
| Python | 库中 ENTER 预览，SHIFT+F1 新建；源码页 ENTER 只开 RAM 副本，**不执行**。编辑中 ENTER 换行，F5 运行。库/源码/结果 SHIFT+↑↓ 翻页，ON/F6 返回或停止。 |
| Study Lab | 卡片 ENTER/F5 打开；常量与公式 SHIFT+↑↓ 等同 ←→ 翻 4 项。多字段输入 ENTER 前进，末字段确认，F5 可直接运行。 |

## 16 级灰度与已闭环缺陷

4bpp 色阶 0–F。白底 F、浅卡 E、软键底 D、胶囊 C、分隔 A、次文 6、焦点 2、正文/标题底 1、黑 0。顶栏 y=0–13、正文 14–111、软键 112–126。六格左闭右开，x 边界 0/42/85/128/170/213/256；6×12 字形从 y=113 居中，最多六字符。深底反白用于主动作或当前项，动态 SHIFT 层加深上沿。保留 4bpp、合并帧和独立脏区，未改 drawText6 或 Loader。

1. **恢复空屏/残影。** UI_Resume 清空共享显存后，Calc 未消费 UIForceRefresh。现清持键状态，刷新指示，并在队列与工作线程返回处理完后补一帧完整底图。已有表达式、模板、选区、图、表、区域及 Lab 等 17 个状态，从 0/17 恢复到 17/17，下一空闲帧不再重刷。测试调用链接后的 UI_Suspend、UI_Resume，模拟调度器交接标志，不等于真机休眠测试。
2. **软键错位/提示不符。** 桌面、Calc、3D、Python、Lab 共用 UI_SoftBar。原七字符 Discard 改 Drop，弹窗仍完整询问；菜单和模板分别标 Open/Insert。时钟、阅读器、3D 帮助按真实动作标键。Python 报错时结果页定位标 Locate，不伪称 Edit。3D 长标题避开 SH 与 RAD；切片轴改反白，Guide 和动态键层有一致提示。桌面浅卡补 Python 的 2 与按空间显示的 0 Keys，Lab 统一 SH、电源、时间顺序。
3. **数学标注歧义。** 自然排版输入与标量结果超宽也显示边缘滚动提示。保护四曲线图例，X 标注至多 20 字符；不能显示完整端点或两端舍入相同时显示 span，不截指数。局部 Y 轴能放下时用中心 ± 半宽；绝对值仍查 Window/Trace。概率图加端点刻度及界标，仅对称连续轴标中心 0，不改采样与计算。
4. **快速导航多刷/漏清。** Lab 保留整批按键最初的焦点，只更新旧卡、新卡和提示，往返原位可跳过。24 步累计提交面积 780,288→180,960 像素（−76.8%，含向左三列对齐），每步 7,540。Python 分开列表滚动与修饰层，翻页撞边也消除旧 SH；库/源码单按 SHIFT 的对齐前脏区由各 32,512 降到 3,936/96。3D 的 SHIFT 单独更新状态、横线及变化的键标，不重采样网格。

## 证据与剩余风险

- Host ASan/UBSan 全量通过。新增 56 种软键组合、1,820,672 个标量像素对照（含左右三列、底行、只重绘 F1）、369 对 X/Y 轴标签与 45 组 Lab 多键队列局刷对全刷。已有 47,016 组打包矩形/线、23,142 条带、9,580 次编辑与闪烁、355 对 Box / Shade 帧等通过。
- GCC 10.3.1 / 14.2.1 普通与 profile 零警告；MMU_LINES、FTL_META 开，只有 G10 开 TEXT6。USB 充电 OFF、宏 0。check_vrom_profile.py 两版通过固定 16 KiB、RAM 映射和 VROM 顺序，profile mp_div 在 0x1dc400 / 0x1d9000，均 1 KiB 对齐。未改 OSLoader，不重跑 Loader 门禁。
- profile SYS 3,742,740→3,743,732 / 3,797,296→3,798,280 B；静态 data/bss 仍 1,832/63,960、1,552/64,152 B，堆起点仍 0x2016fb0、0x2017050。Phase 3 专项 Calc UI/worker 最大栈触及 1,928/3,288、2,016/3,344 B，低于模拟预算 4,096/28,672 B；不是全系统上限。
- ARM 80 项核心、27 项扩展、2 项 Phase 3 专项均通过。专项每版 253 帧、105 种键标（含空）、11 组等效操作，帧摘要 e0af0d90955e… 相同。Phase 2 每版 40 路 831 帧摘要 54095bff57a8… 相同，91 帧局刷与显存一致。相对旧版，模板页、3D、Python 有意改变外观，旧 UI 工作流中 sum、3d、python 摘要变化，fractions、history、2d 未变；不把新旧图像说成全同。四组 93 题计算输出相同。
- 以下为同编译器、同旧布局的 **2 KiB 软件读页模型**。G10 93 题 +41 读，G14 旧 UI +38 读（2D 235→254，3D 64→70，Python 78→86），交 Phase 5 重训后复验。不代表全项提速。覆盖内未留未处理显示差异；物理液晶拖影、实际键盘连按、休眠唤醒与并发调度仍须真机确认。

| Phase 2 → Phase 3 | GCC10 | GCC14 |
|---|---:|---:|
| 93 题读（缺页） | 11287→11328（14776→14798） | 10472→10266（14297→14292） |
| 20 题留出首轮 / 重复 | 3111→3104 / 2851→2839 | 3050→3000 / 2631→2547 |
| 10 题诊断首轮 / 重复 | 1965→1935 / 1820→1808 | 1862→1834 / 1734→1683 |
| 6 条旧 UI 读（缺页） | 1232→1212（1787→1737） | 1282→1320（1823→1902） |

仓库根复验（本机 build/phase3 保存本轮脚本、ELF、日志及 base10 / done10 的 a、0、1 三组屏帧拼图）：

```bash
ASAN_OPTIONS=detect_leaks=0 nice -n 10 bash tests/run.sh
j=build/phase3
bash "$j/build.sh"
bash "$j/gates.sh" 1 2 3 4 5
bash "$j/extra.sh"  # 同时检查输出中无 FAIL、两份 log/workflow*.log 均完成
for g in 10 14; do
  PYTHONPATH=build/arm-sim python3 -B tests/arm/phase3.py "$j/done$g.elf" --baseline "$j/base$g.elf"
done
```

工作树已含此阶段，勿重复应用。撤回前先确认后续依赖，并从根目录执行 `git apply -R --check build/phase3/phase3.patch`。未改 CAS、Loader、受保护包、索引或远端。
