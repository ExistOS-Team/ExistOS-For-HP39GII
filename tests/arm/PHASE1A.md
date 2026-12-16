# Phase 1A：通用提速候选，2026-12-16

比较对象为 **12/16 已合并工作树**同一编译器、相同 d-wide + tail + audited sqrt 配置的本地前后构建，不是旧 HEAD，也不是包头、签名和对齐后的刷机文件。以下为 ARM926 仿真指令、软件页模型或模拟介质上的物理读命令；没有真机时延、掉电或电气可靠性结论。

**建议**：GCC10 下一轮集成显式启用下面三个开关；GCC14 可启用前两个，第三个待 Phase 5 重训并复查缩容工作集。三项默认均 OFF，推荐候选尚未刷机。USB 充电始终 OFF，未改 LCD PIX 时钟、CAS、MicroPython 或外设协议。

| 场景与指标 | GCC10 前→后 | GCC14 前→后 |
|---|---:|---:|
| 322 次 VROM L2 交换，处理指令 | 338482→244458 | 341928→247904 |
| 208 次池满未命中，处理指令 | 348748→275967 | 350522→277741 |
| FatFs 直读 + 扫描，读命令 | 275→190 | 275→190 |
| 回放后另做 205 个连续扇区读，读命令 | 835→478 | 835→478 |
| 桌面 + Files 导航，指令 | 1477882→1354552 | 1447154→1351616 |
| Calc 菜单，指令 | 1024989→936704 | 1002610→934123 |
| Python / 3D / Calc 75 帧，指令 | 3526455→3251360 | 3467088→3254138 |
| 独立 93 题，2 KiB 模型读 | 11424→11424 | 10861→10861 |
| Loader 裸 rom.bin，字节 | 99912→100640 | 97912→98648 |

## 改动与边界

1. **HP39_MMU_LINES**：`OSLoader/VmMgr/{mmu.c,CMakeLists.txt}`。切应用、计算与脚本换页均要遍历缓存行。只对恰好 32 行的区间每轮发出四条原序 MCR；其余保留逐行逻辑。每次 1 KiB 维护 G10 168→95、G14 167→94 条。每 ELF 对照 5760 个区间；661 次 VROM 请求及 RAM 回收中 16 个固定页不变，3452 次映射检查，PTE 写和 TLB 各 1419 次，D/I 失效 43872/40192、D 清并失效 6976、排空 3055 均同基线。没有越过 MTD 仲裁或删除刷洗。首版泛化展开令 SRAM 布局进位，退回上述定长分支；已有 sibling 轨迹无一致净收益，不动冷半页策略。
2. **HP39_FTL_META**：`OSLoader/HAL/{FTL_up.c,mtd_up.c,mtd_up.h,CMakeLists.txt}`、`OSLoader/drivers/display/stmp_lcdif.c`、`Script/ldr_ld.script`、`tools/check_loader_pipeline.py`。仅 FTL 只读 map 查询的 132 B Dhara 元数据，按物理页和偏移分键，由 MTD 出队后单独管理 7 项 FIFO。先走原整页缓冲；非读操作、探测、超时复位、非零 ECC 清键；不缓存文件正文，不改变写入、回收、恢复、重试或原始读取路径的查询规则。FatFs 1058 条 I/O + 19 个阶段标记：目录 2806→2694、Python 重挂载 183→183、首次 F5 19→12，其他 F5 仍 0；1170 次写/擦事件及介质内容一致。另测空白、校正、不可校正、重试耗尽、原始写替换。真实链接的 FTL/Dhara/MTD 执行；调度串行化，GPMI、DMA、中断与介质均为替身。
   - CPU 缓存占用原对齐空隙 956 B（0x75bec 起，余 88 B），堆起点仍 0x76000。WIDE 第二条带 520 B 移到未缓存的 0x1cb00，在 USB 表 0x1c800+768 与页池 0x1d000 之间。248 窗口、6 无效输入及超时恢复回放通过，1503 次 DMA、647127 B。FTL 栈采样 G10 696→704、G14 704→712（预算 1296），MTD 48→48、56→64（预算 1040）；未计真实中断嵌套。实机重点看 USB/屏幕并发、连续保存后重挂、ECC 与回收。
3. **HP39_TEXT6**：`System/{CMakeLists.txt,graphics/UICore.h}`、`Script/vrom-gcc{10,14}.ld`。Files/菜单中 6 px 透明文本约占四成指令；原函数已是 A32 O2，改为寄存器流水合并 4bpp 掩码，第四字零掩码时不读写。双编译器各 1536 个独立逐像素用例、87 帧导航和另 75 帧逐字节一致。函数 G10 948→840 B、G14 1624→852 B。首版直接缩短使 G10 93 题模型读 11424→11462，故仅在本轮 tail 保留旧函数槽位，不动常量顺序，系统镜像不增。**Phase 5 重新生成两个 .ld 时自然去掉保留槽**，再测读页。G10 L2 10/74 槽导航读数不变；G14 74 槽矩阵 196→194，10 槽菜单 115→117、矩阵 279→286，故不建议 G14 现在启用文本开关。System data/bss/堆起点不变：G10 1832/63960/0x2016fb0，G14 1552/64152/0x2017050。

## 验证与回滚

双 GCC 10.3.1 / 14.2.1 终版 clean-first 重新编译无警告，固定 UTC 后与已测试 ELF 完全一致；三项全关时 Loader ELF/BIN 与各自基线逐字节相同，System 三个 PT_LOAD 地址、长度和内容均相同。G14 使用 `-DCMAKE_EXE_LINKER_FLAGS=-Wl,-z,noexecstack`，避免其 libm 缺少 GNU-stack 标记的历史链接警告。保留 16 KiB 固定区、1 KiB 对齐 mp_div、数据映射和常量次序。主机 ASan/UBSan、每编译器 18 项 ARM 核心回归、四组共 93 题同答案同缺页及模型读。正式 `cas_abort_store.py --strict --items 0 2 7 9 12 13` 每版 12 次提交前中止均无变量改变，重开及 Ans 通过。额外旧脚本 `cas_abort_mix.py` 在双基线和双终版均因不存在的 calloc 符号而未进入回放，**不计通过**；未改 CAS 测试。

复测从项目根目录执行。每个 GCC 分别设 PATH 和主机依赖库路径，选新的构建目录 B，先测三个开关 OFF 作基线，再 ON；ordinary 只切 HP39_PROFILE_VROM=OFF。回滚只需关闭相应开关，不必改源码。

```bash
ASAN_OPTIONS=detect_leaks=0 nice -n 10 bash tests/run.sh
# G10: LDOPT= ; G14: LDOPT=-DCMAKE_EXE_LINKER_FLAGS=-Wl,-z,noexecstack
cmake -S . -B "$B" $LDOPT -DEXISTOS_ENABLE_USB_CHARGING=OFF \
  -DHP39_VROM_ARM_COPY=ON -DHP39_VROM_BORROW_KIB=64 -DHP39_PAGER_DIAGNOSTICS=ON \
  -DHP39_VROM_PTE=SHADOW -DHP39_ZRAM_CLEAN_RETRY=ON -DHP39_ZRAM_BURST=ALL \
  -DHP39_LCD_STRIPS=WIDE -DHP39_ENABLE_AUDITED_SQRT_STREAM=ON -DHP39_PROFILE_VROM=ON \
  -DHP39_MMU_LINES=ON -DHP39_FTL_META=ON -DHP39_TEXT6=ON
cmake --build "$B" --target rom.bin sys.elf -j6
grep -x 'EXISTOS_ENABLE_USB_CHARGING:BOOL=OFF' "$B/CMakeCache.txt"

export PYTHONPATH=$PWD/build/arm-sim:$PWD/tests/arm
p=build/phase1a; g=10  # 或 14；以下重放保留证据，不会写入设备
L=$p/g$g/OSLoader/rom.elf; S=$p/g$g/System/sys.elf
python3 -B tools/check_vrom_profile.py "$p/ord$g.elf" "$S"
python3 -B tools/check_loader_pipeline.py "$L" --arm-copy --borrow 64 --diagnostics \
  --pte SHADOW --burst ALL --lcd WIDE --mmu-lines --ftl-meta
python3 -B tests/arm/loader_lines.py "$p/base$g.elf" "$L"
python3 -B tests/arm/loader_flash.py "$p/base$g.elf" "$L"
python3 -B tests/arm/loader_flash.py "$p/base$g.elf" "$L" --trace build/fat-real-replay/evidence
python3 -B tests/arm/text6.py "$S"
for suite in '' --supplement --algebra --practice; do
  python3 -B tests/arm/vrom.py $suite --check "$p/sysbase$g.elf" "$S"
done
```

`build/phase1a/` 只留对照 ELF/BIN、配置与日志，不作增量构建目录；`final*.log` 为终验。额外 `bash build/phase1a/observe.sh` 依赖本机历史观察器，重放页处理、显示及 87+75 帧；旧显示观察器仅在内存中更新输入路径与第二条带的地址断言。核心新增用例在 `tests/arm/`： `loader_lines.py`、`loader_flash.py`、`text6.py`。
