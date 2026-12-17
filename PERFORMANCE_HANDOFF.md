# HP 39gII 性能优化交接

## 2026-12-17 · R7 与 R6 同工具链对照

主模型总读页 GCC10 从 21,222 增至 21,703（+2.27%），GCC14 从 19,931 增至 20,595（+3.33%）。两套 SYS 各增加 1,216 字节，静态 data/BSS 不变。原始对照见 `../hw-test-v36-r7/validation/ship-scores`。用户确认 R7 实机验证，未提供硬件计时。[分组结果与布局](docs/RELEASE36_R7.md)

## 2026-12-17 · [R3 候选与 R2 对照](docs/RELEASE36_R3.md#performance)

`build/release36r3/log/ship-scores` 汇总 93 题、6 UI、20 留出和 10 边界轨迹。两条编辑器路径因改色而更换帧摘要，逐像素检查记录在 `log/delta{10,14}`；新旧同路文件内容相同。键盘搜索、长序列和 Python 各有独立入口，不用单项倍数推算整机。

## 2026-12-17 · v3.6 R2 性能复核入口

本轮比较同一工具链的 R1 和 R2 发布 ELF。两套布局均选择 `tail`。用户已确认 R2 上机，以下数字来自 ARM926 回放和 VROM 模型。原始设备计时另见[实机记录](DEVICE_VALIDATION.md#r2-device)。

在仓库根目录运行以下命令可检查两版结果一致性并汇总六组读页、缺页及指令计数。第一条命令读取本机打包时保存的基准数据，后两条复核两套最终布局。

```bash
python3 -B build/release36r2/score.py old ship
export PYTHONPATH=build/arm-sim:tests/arm:tools
for g in 10 14; do
    python3 -B tools/check_vrom_profile.py "build/release36r2/plain$g.elf" "build/release36r2/ship$g.elf"
done
```

[性能总表](PERFORMANCE_RESULTS.md#r2-performance) · [各任务与 74 槽对照](docs/RELEASE36_R2.md#vrom) · [多项式测试](docs/CAS_R2.md) · [启动测试](docs/POWER_R2.md)

2026-12-14 · `refactor/hardening` · ARM926EJ-S · 512 KiB 片上 SRAM

**下一步先做纯函数重排。** 在当前 `cas-surface-candidate` 上，沿用 opt55 的热点顺序，仅改变 `.text` 布局，两套编译器各 93 项 Calc 回放输出一致，模型估算的 2 KiB 读页请求分别减少 **27.67% 和 27.50%**。独立练习组也有改善。静态 RAM 不变。此结果来自临时重链接，尚未合入主树或刷机，不能换算为整机提速倍数。

[版本与结论](#baseline) · [实施顺序](#plan) · [布局实验](#layout) · [缓存实验](#cache) · [Python 与 3D](#apps) · [验收与回退](#acceptance) · [可运行复现脚本](#replay)

<a id="baseline"></a>
## 1. 从哪个版本开始

| 版本 | 用途与边界 |
| --- | --- |
| [dot-plot-point-verify](RELEASE_CANDIDATE.md#dot-plot-point-verify) | 2026-12-14 已确认的真机回退基线。保留封存目录和校验文件。 |
| [dot-hardened-opt55](RELEASE_CANDIDATE.md#dot-hardened-opt55) | 本次热点采集、实际 MiniLZO 压缩率、Python 与旋转分析的基线。引导器的电源、RTC 和 LCD 改动待真机验证。 |
| [cas-dec-log](RELEASE_CANDIDATE.md#cas-dec-log) | 位于 `build/cas-dec-stream/analytic/`。用于判断旧排序表能否跨版本复用。不要与同级实数流版本混淆。 |
| [cas-surface-candidate](RELEASE_CANDIDATE.md#cas-surface-candidate) | 下一轮开发对照。包含整数核、DEC 满秩证明和 3D 编辑改进，沿用 opt55 的加载器。GCC 10 / 14 的 System 头校验字为 `5ed6058e` / `aac3a317`。本次已核对两对镜像的 SHA-256。 |

主树已有未提交改动，单看 Git HEAD 不能还原这组对照。先核对 [发布记录](RELEASE_CANDIDATE.md) 和 [设备验收状态](DEVICE_VALIDATION.md)。本机封存目录 `build/cas-surface-candidate/REPRODUCE.md` 记录了源码快照、工具链和独立重建方法。`build/` 属于本地构建目录，新克隆的仓库可能没有这些文件。

**架构判断。** 继续使用 1 KiB 细页、ARM/Thumb 混编、异步 CalcEval 和 Giac 通用回退。先缩小常用运算触及的代码范围，再依据新的访存轨迹决定缓存容量。保留现有时钟、电压策略和默认关闭的 USB 充电选项。现有证据不足以宣称某一种配置对所有应用都最优。

<a id="plan"></a>
## 2. 下一轮实施顺序

每次只改变一个因素。先保存同工具链的对照结果，再测试组合方案，避免把同一批减少的缺页重复计入收益。

| 顺序 | 建议改动 | 何时采用或撤回 |
| --- | --- | --- |
| P0 | 生成纯 `.text` 热点顺序，保留原布局开关 | 两套编译器分别验证 93 项输出、独立工作负载、布局和任务栈。若出现结果差异，先撤回排序并定位。 |
| P1 | 分别试验 MicroPython VM 编译选项、3D 面填充与扫描线、L2 原地交换 | 独立记录脚本指令数、旋转帧耗时、L2 命中成本。检查取消、像素及换页内容。 |
| P1 | 拆分 Giac 大函数的常用与少用分支，补充明确适用域的精确算法 | 优先选高频而实际仅执行少量分支的函数。遇到溢出、未证明条件或非支持输入，交回原路径。 |
| P2 | 试验有上限的动态代码缓存和页面置换策略 | 先测原始页，再比较选择性压缩。若出现更早的内存不足、回收长尾或输入卡顿，关闭借用。 |
| P2 | 逐项评估矩阵 ARM 化、字符串例程、Dhara 元数据缓存 | 先测调用次数、字节分布、实际读放大及额外 RAM。没有端到端改善就不合入。 |
| P3 | LCDIF 时序、多行 DMA、SWI 汇编、按键优先级、C++ 运行库裁剪 | 独立分支验证。保留可回退版本，避免与分页改动同时引入。 |

<a id="layout"></a>
## 3. 函数重排如何验证

[现有链接脚本](Script/sys_ld.script) 已按实测手工聚类，包括 Giac 小对象操作、分配器、软浮点和算子常量。本次采用执行轨迹指导的链接重排，未使用编译器的 `-fprofile-use`。保留原有首 16 KiB 选择器，在其后插入热点输入节顺序。

### 3.1 数据和结论

下表统计 [VROM 回放器](tests/arm/vrom.py) 估算的 **2 KiB 读页次数**。每种编译器分别用 opt55 的 `JOBS[-17:]` 训练，在后续版本上原样复用。每组开始时模型缓存为空，组内保留缓存。35 项常用组已包含这 17 项，另加 18 项补充、20 项代数和 20 项独立练习，共 93 项。模型没有计入 UI、硬件中断、TLB、真实 NAND 等待和 VRAM 争用。

| 93 项对照 | 原布局 | 仅排函数 | 函数和常量一起排 |
| --- | ---: | ---: | ---: |
| opt55 · GCC 10 | 40,919 | 29,506 | 27,005¹ |
| opt55 · GCC 14 | 40,234 | 29,773 | 27,954 |
| DEC 对数版 · GCC 10 | 41,041 | 29,622 | 未测 |
| DEC 对数版 · GCC 14 | 40,533 | 28,997 | 未测 |
| 合并候选 · GCC 10 | 41,449 | **29,980** | 未测 |
| 合并候选 · GCC 14 | 40,537 | **29,389** | 未测 |

¹ 在 opt55 GCC 10 上移动常量后，`int(x*exp(x),x)` 的结果从 `exp(x)*(x-1)` 变成 `(x-1)*exp(x)`。二者数学等价，但字符串回归失败，可能影响排版、历史对比和复制。首轮保持 `.rodata` 原序。

**合并候选分组明细**，每项均为原布局 → 纯函数重排。

| 回放组 | GCC 10.3.1 | GCC 14.2.1 |
| --- | ---: | ---: |
| 常用 35 项 | 12,116 → 7,736 | 11,819 → 7,429 |
| 补充 18 项 | 7,425 → 5,583 | 7,195 → 5,189 |
| 代数 20 项 | 16,238 → 13,073 | 15,987 → 13,354 |
| 未参与训练的练习 20 项 | 5,670 → 3,588 | 5,536 → 3,417 |

合并候选两套 ELF 的 `size` 统计均为 text 增加 4 B，data 和 BSS 不变。`mp_div` 长度为 748 / 776 B，仍分别完整落在一个 1 KiB 页内。IRQ、SWI 与 `vTaskResumeAllFast` 仍在固定驻留区。临时 ELF 还通过了 [选择性数学](tests/arm/cas_selective.py)、[DEC 对数与取消](tests/arm/dec_log.py) 和 [3D 召回](tests/arm/surface_recall.py) 回放。GCC 14 临时链接提示 `libm_a-k_rem_pio2.o` 缺少 `.note.GNU-stack`。本轮没有重跑完整发布验收。

### 3.2 为什么还要拆分大函数

opt55 GCC 10 的 17 项输入触及 658 个 1 KiB 页。实际执行的不同代码字节约 93 KiB，含这些指令的完整输入节合计约 360 KiB。链接器能移动整个输入节，不能把尚未拆分的分支单独打包。因此不宜承诺把所有热点压入 55–75 页。

后续从 `giac_yyparse`、`giac_yylex`、`operator_equal`、`operator_times`、`sym_mult` 和 `rdiv` 中挑一项，先量分支覆盖及调用频次，再拆分罕见类型、错误处理和高阶符号路径。避免直接改生成的解析表。检查 [Giac 升级评估](CAS_UPGRADE_EVALUATION.md) 中的精确结果、Ans、模式和中断约束。保留 20 项练习作为独立对照，另加真实编辑、排版、Python 和 3D 交互，避免布局只适合训练集。

<a id="cache"></a>
## 4. 动态代码缓存与 ZRAM

[分页实现](OSLoader/VmMgr/vmMgr.c) 使用 128 KiB VROM L1，其中前 16 KiB 固定驻留，另有 10 KiB 独占 L2、68 KiB VRAM 和 112 KiB ZRAM。336 KiB 为压缩逻辑容量。`Free PhyMem` 和 `Memory Compression Rate` 都不能直接给出可借用的 ZRAM 字节数。

在 ARM926 模拟器内调用 opt55 GCC 10 的 `rom-10.elf` 中的 `lzo1x_1_compress`，逐个压缩 1 KiB 页面。若压缩后更大，按原始页计。649 个非固定页平均占 887 B，其中代码区 503 页平均占 **952 B**。即使可借用 85 KiB，按混合平均值也只约 98 页，尚未扣除管理成本。实机可借容量和压缩耗时尚未测量。

| L2 总载荷预算，含原 10 KiB | opt55 原布局 | 仅重排函数 |
| --- | ---: | ---: |
| 10 KiB 原始页 | 4,064 | 2,135 |
| 32 KiB 原始页 | 未测 | 1,529 |
| 32 KiB 按压缩长度 | 未测 | 1,298 |
| 48 KiB 原始页 | 3,070 | 989 |
| 48 KiB 按压缩长度 | 2,942 | 897 |
| 85 KiB 按压缩长度 | 2,115 | 未测 |

以上只跑 opt55 GCC 10 的 17 项训练输入。模型仅约束载荷字节数，没有计入 TLSF 元数据、对齐、碎片、CPU 压缩和回收等待。仅把 L2 槽数改为 128 得到的 1,371 次读取，不能作为内存可行性证明。

**建议的验证顺序**

1. 在 [加载器遥测](OSLoader/start.c) 记录 ZRAM 占用峰值、最大可分配块、L2 命中、预取有效次数和写页回收耗时。区分只读代码与不可丢弃的脏数据。
2. 保留固定 10 KiB，先试额外借用 16–24 KiB 的原始页。设置高低水位，优先批量释放只读缓存。数据页分配失败时清空借用页并重试。测量碎片与最坏回收时间。
3. 与同字节预算的选择性压缩比较。只有节省空间足以覆盖管理和压缩成本时才压缩。单独测试 L2 命中时原地字交换，检查对齐、缓存属性与数据完整性。
4. 使用同一访问轨迹对比现有置换、2Q 和重复缺页保护。映射命中不触发缺页，不能假设软件看得见每次访问。预取的另一半页单独统计，避免挤掉高复用页。
5. 运行 [分页压力测试](tests/vm/pager.c)，复查 168 个不可压缩页三轮回读、重复缺页、全零页与交换。另补缓存借满、连续压缩失败、释放后重新分配和反复切换应用的对照。

<a id="apps"></a>
## 5. Python、3D 与底层优化

### MicroPython

在 opt55 GCC 10 下只替换 [VM 核心](System/third_party/micropython/vendor/py/vm.c) 的编译对象。脚本以 `s=0` 开始，执行 `for i in range(500): s+=i`，再输出 `124750`。统计包含编译、执行与一次结束刷新。

| 方案 | Unicorn 指令钩子次数 | 相对基线 |
| --- | ---: | ---: |
| Thumb `-Os` | 830,527 | 基线 |
| 仅 computed goto | 762,867 | −8.1% |
| 仅 ARM `-O2` | 758,329 | −8.7% |
| 两项加属性快速读取 | 735,799 | −11.4% |

组合版 text 增加 4,104 B，静态 RAM 不变，通过 [Python 应用回放](tests/arm/python_app.py)。此循环不包含实例属性读取，不能据此评估属性优化的独立收益。下一步在 [构建配置](System/third_party/micropython/CMakeLists.txt) 分开测试 `MICROPY_OPT_COMPUTED_GOTO=1`、`MICROPY_OPT_LOAD_ATTR_FAST_PATH=1` 和 `vm.c` 的 ARM 编译。增加属性密集、列表、浮点、大整数和长循环样本。保留 [执行预算和中断检查](System/third_party/micropython/hp39_mpy.c)，验证超时、异常、输入、重跑和堆回收。

### 3D 曲面

opt55 GCC 10 的默认曲面向右旋转一帧共记录 931,263 次指令钩子。按符号归属，[面的填充和三角形初始化](System/applications/user/surface/SurfaceApp.cpp) 分别占约 35.4% 和 13.4%，[短扫描线和网格边](System/graphics/UICore.h) 分别占约 21.1% 和 17.7%。四者合计约 87.6%。投影在本次路径中内联，不能将 `renderMesh` 全部计入投影。独立投影函数反汇编已使用移位及有符号舍入修正。

先优化短扫描线写入、重复边处理和三角形初始化。保持裁剪、负坐标舍入、曲面空洞和遮挡顺序。可单独试验连续旋转时 17×17 预览，停手后恢复 25×25，面数从 576 减至 256。17 点网格与原 25 点网格不完全重合，需明确插值或另选对齐采样，不能跨空洞补面。预览不改变 Trace、读数和最终图像。合并候选 3D 活动对象已占 6,008 / 6,144 B，避免另存整张网格。

### 其他改动的决策依据

- **显示。** [LCDIF 时序](OSLoader/drivers/display/stmp_lcdif.c) 按纳秒换算。沿用当前 60 ns 建立时间与至少一个保持周期，24 MHz 下为 2+1 周期，48 MHz 下为 3+1 周期。理论字节时间约 125 → 83 ns。先测同行等待和 DMA 空隙，再测试多行传输。保留 FIFO、RUN、超时恢复检查，真机观察花屏和连续刷新。
- **存储与运行库。** 先统计 [FTL](OSLoader/HAL/FTL_up.c) 的元数据读取和命中分布，再决定是否加缓存。用 map 和调用计数核实字符串函数、iostream、locale 的实际成本。检查对齐、页末、短字符串及启动构造顺序。
- **调度和数学。** 矩阵 ARM 化先看反汇编和缺页，逐函数对照。Fast SWI 汇编和键盘优先级单独测长按、丢键、取消延迟和上下文完整性。算法优化优先保证准确结果、适用域和回退行为。

<a id="acceptance"></a>
## 6. 验收和回退

- [ ] 固定源码快照、工具链、镜像哈希和测试输入。保存原始 ELF、map、编译参数和每组结果。不要覆盖 `build/dot-plot-point-verify/` 或已封存候选。
- [ ] 跑 [宿主机测试](tests/run.sh) 和双工具链 ARM 等价回放。检查输出、错误状态、Ans、变量、取消恢复、栈余量及历史持久化。分组报告平均值、中位数、最慢项和退化样本。
- [ ] 核对 `readelf -l`、`size`、`nm -S`，确认固定驻留区、`mp_div` 页界、加载段、堆起点和 VROM 容量。临时 ELF 只供模拟，正式打包必须重新生成系统符号校验字并核对镜像。
- [ ] 按 [工作流基准](WORKFLOW_BENCHMARK.md) 和 [真机清单](DEVICE_VALIDATION.md) 分测冷启动、重复 ENTER、滚动历史、双曲线平移、3D 连续旋转及 Python 中断。各组保持供电、CPU/HCLK、输入和角度模式一致，记录按键到稳定画面的时间、缺页和 Flash 读取增量。先记录首轮，再分别统计热态中位数和 P95。
- [ ] 若输出变化、出现脏页丢失、提前耗尽内存、取消失效或显示异常，先撤回对应单项。数学与 3D 差异可用 `math-only` / `surface-only` 对照。涉及引导器的真机回退使用已验证的同版本配对。

<a id="replay"></a>
## 附录 · 复现合并候选的纯函数重排

在仓库根目录使用 Bash 执行。需要本机封存的 opt55 对应 ELF 与 map、合并候选的 `src` 和两套完整构建对象、原工具链路径，以及 `build/arm-sim` 中的 Unicorn 2 和 pyelftools。缺少封存对象时先按合并包的 `REPRODUCE.md` 在独立目录重建对照。下面的脚本只在新临时目录生成试验 ELF、map 和日志，未在仓库安装工具或修改链接脚本。

按算式覆盖数降序、共现位图、每字节访问密度降序及地址排序。保留前 16 KiB 的原选择器，跳过超过 32 KiB 的输入节。每组打印两条 `total faults`，依次为原版和试验版，取末列 `sector reads` 相加。每个工具链应看到 35、18、20、20 四次输出一致。若模板标记、关键符号或地址边界发生变化，需先复核再生成新表。

<details>
<summary>展开已在本机执行的重放脚本</summary>

```bash
set -eu
export PYTHONPATH="$PWD/build/arm-sim:$PWD/tests/arm${PYTHONPATH:+:$PYTHONPATH}"
export PYTHONDONTWRITEBYTECODE=1
C=build/cas-surface-candidate
(cd "$C" && sha256sum -c SHA256SUMS)
D=$(mktemp -d)
echo "Results in $D"
python3 - "$D" <<'PY'
import bisect, re, shlex, subprocess, sys
from collections import Counter
from pathlib import Path
from unicorn import UC_HOOK_BLOCK, UC_HOOK_MEM_READ
from vrom import Calc, JOBS

out = Path(sys.argv[1]).resolve()
train = Path('build/dot-hardened-opt55')
for gcc in ('10', '14'):
    calc = Calc(train / 'evidence' / f'sys-{gcc}.elf')
    text = (train / f'obj{gcc}/System/sys.map').read_text()
    pattern = r'^ (\.[^ ]+?)\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+([^\n]+)'
    sections = sorted((int(a,16), int(n,16), name.strip())
                      for name,a,n,_ in re.findall(pattern, text, re.M)
                      if name.startswith(('.text','.rodata','.init','.glue'))
                      and 0x100000 <= int(a,16) < 0x500000 and int(n,16))
    starts = [s[0] for s in sections]
    hits, masks = Counter(), Counter()
    def record(u, addr, size, data):
        hist[addr] += 1
    def read(u, kind, addr, size, value, data):
        hist[addr] += 1
    for kind, cb in [(UC_HOOK_BLOCK, record), (UC_HOOK_MEM_READ, read)]:
        calc.u.hook_add(kind, cb, begin=0x100000, end=0x4fffff)
    calc.u.ctl_flush_tb()
    for i, expr in enumerate(JOBS[-17:]):
        hist = Counter()
        calc.evaluate(expr)
        for addr, count in hist.items():
            j = bisect.bisect_right(starts, addr) - 1
            if j < 0:
                continue
            s = sections[j]
            a, size, name = s
            if a < 0x104000 or addr >= a+size or size > 32768:
                continue
            if re.fullmatch(r'\.text\.[a-zA-Z0-9_.$]+', name):
                hits[s] += count
                masks[s] |= 1 << i
    key = lambda s: (-bin(masks[s]).count('1'), masks[s], -hits[s]/s[1], s[0])
    names = list(dict.fromkeys(s[2] for s in sorted(hits, key=key)))
    base = Path('build/cas-surface-candidate').resolve()
    obj = base / f'obj{gcc}/System'
    src = (base / 'src/Script/sys_ld.script').read_text()
    marker = '/* High-frequency small'
    assert names and src.count(marker) == 1 and '.text.mp_div' not in names
    ld = out / f'text-{gcc}.ld'
    ld.write_text(src.replace(marker, ''.join(f'        *({n})\n' for n in names)+marker))
    args = shlex.split((obj/'CMakeFiles/sys.elf.dir/link.txt').read_text())
    for flag, path in [('-Wl,-T,', ld), ('-Wl,-Map=', out/f'text-{gcc}.map')]:
        idx, = [k for k, x in enumerate(args) if x.startswith(flag)]
        args[idx] = flag + str(path)
    args[args.index('-o')+1] = str(out/f'text-{gcc}.elf')
    subprocess.run(args, cwd=obj, check=True)
PY
for g in 10 14; do
  for suite in core supplement algebra practice; do
    set --
    if [ "$suite" != core ]; then set -- "--$suite"; fi
    log="$D/$g-$suite.log"
    python3 -B tests/arm/vrom.py "$@" --check "$C/obj$g/System/sys.elf" \
      "$D/text-$g.elf" >"$log"
    grep -E '^total faults|^PASS' "$log"
  done
done
```

</details>

在同一终端追加以下回归。`D` 为上一步输出的新目录。上述临时链接不替代完整构建和实机验收。

```bash
for g in 10 14; do
  for t in cas_selective dec_log surface_recall; do
    python3 -B "tests/arm/$t.py" "$D/text-$g.elf"
  done
done
```
