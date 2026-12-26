# 原生 12px 中文字形：新增与复检

**默认字源是固定的缝合像素字体 12px 等宽简体中文。** 此目录的 PNG 为透明 RGBA，黑色像素只用 0/255 alpha。不是由屏幕截图或放大样张反推的，也不在设备端栅格化字型。每字占 18 字节；索引和翻页机制不变。

## 安装和增量合并
将本目录放于目标工程的 tools/ui-font/，保留 licenses/、glyphs/ 和原有的字体许可证。工程中已存在的 generate.py 和历史快照不删除。另附的 generator-guard.patch 只阻止旧工具的自动轮廓追加，不破坏 --from-snapshot 复现旧版的路径。勿用历史全量 generate.py 覆盖现有字体。

以下命令从工程根目录执行，输出指向新的临时文件。**不要直接用整表覆盖并行版本。**

    D=tools/ui-font/han12-native
    F=System/graphics/UIFontData.inc
    python3 -B "$D/native12.py" apply --font "$F" --with-r4 --output /tmp/review-r4.inc
    python3 -B "$D/audit.py" . --font /tmp/review-r4.inc --json

默认不带 --with-r4 只校正 R3 旧字；带此开关另加入清单所列 R4 缺字。输入中独立添加的其他码点原样保留，每个已有拟改码点必须仍与冻结的 18 字节一致或已经是目标；发生分歧时工具中止且不产出文件。非 ASCII 文案扫描检查源字符串，不等于实机用户一定能到达对应 UI。交付时重扫；正在开发的新字符串会继续变化。

## 新字流程
1. 用上面的 audit.py 取真实文案缺字和文件，非 BMP 字符单独决策，不能直接塞入 uint16 索引。不要因注释、测试记录或输入未使用的字符盲目扩表。
2. 官方固定归档：[Fusion Pixel 2026.11.10](https://github.com/TakWolf/fusion-pixel-font/releases/tag/2026.11.10) 的 fusion-pixel-font-12px-monospaced-bdf-v2026.11.10.zip。归档 SHA-256 为 bbf8efa39f165dee5e52ed1c2ccc21f7d7d32dd6e536190cba55065220b2c0a5。脚本同时锁定文件内 zh_hans BDF 的校验；不得用 zh_hant、ja、粗体、较大字号或截图二值化代替。BDF 以 FONT_ASCENT=10、DESCENT=2，将 BBX 的偏移换算到 12×12 画布，绝不按黑框居中或缩放。
3. 先在临时目录分期绘制；下列命令不能直接生成固件。这里的 FONT 是已合并前轮、仍待补字的候选表，可位于临时路径。若缺字为空，不必创建新轮。

       NEW=$(python3 -B "$D/audit.py" . --font "$FONT" --missing-chars)
       python3 -B "$D/native12.py" stage --font "$FONT" --fusion-zip "$ZIP" --chars "$NEW" --out "$STAGE"

4. 在逐字 PNG 编辑器以 1px 铅笔改。主要判断依据是候选在实际 1× 普通、反白、说明文字中的字腔和重心，不是墨点总数或放大后的毛边。把双竖、口/日/目、讠与右部、氵/辶等邻近笔画分清，优先保留 1px 空白和正常字面。单字不统一硬压到同一面积：例如一、口本来就应留白。放大只准 nearest-neighbor 作诊断。
5. 记录改动理由（或足以保留原生的理由）。例：「奇右部口框与竖钩留出一列」。逐字运行，不要空写整批审核；任何后续像素变化都要重新审。若无固定原生宽字形，stage 列出缺项，不能自动退回 Noto。先查方舟简体 12px、Z 工坊 CN；先锁原版、完整版权和字体许可，再手工放置；或独立在格上绘制并标明作者/来源和许可。未建立可靠来源不要填写 donor 或批准。文泉驿可作视觉参照，不将其位图混入此 OFL 字库。

       python3 -B "$D/native12.py" review --manifest "$STAGE/glyphs.json" --char '滤' --note '虍与心不连成团，真实大小复看通过'
       python3 -B "$D/native12.py" apply --manifest "$STAGE/glyphs.json" --font "$FONT" --output /tmp/review-future.inc

6. QA 顺序：PNG alpha 与 18B 往返；排序、重复/缺字/冲突检查；重扫真实源码；实际编译链接；通过实际按键进入含字菜单/文件查看，逐字对比提交的 LCD 帧。重点标签另做反白/自适应换行/截断检查。即便模拟验证通过，真机 LCD 对比度、观察角度和视觉偏好也需要另验。已批准缺字若后来被删除文案，不自行删除基础字库；由封版者酌情删未使用增补。

若固定缝合版没有该码点，请先生成独立手绘或确认许可相容的其他原生字源，再为「缺 donor」的草稿运行 register。--png 接受已在 12×12 格上排好的透明 PNG；--source-file 是用于审核的原始字体/点阵源（原创可用原始设计图）；--license-file 是对应的完整字体许可，脚本留存其原文和校验值。register 不替代随后「复看词组」的 review。

    python3 -B "$D/native12.py" register --manifest "$STAGE/glyphs.json" --char '≤' --kind original --png "$GLYPH" --label 'Datum original glyph' --reference 'hand-drawn native grid' --source-file "$GLYPH" --license-file "$OFL"

## 冻结终版
统一清单共74个码点（36个校正、38个追加），包含晚到设置六字以及地、尚；--with-r4 可一次应用到原始750字源表，保留其它独立加入的字。冻结源码的字符串扫描为774个非ASCII码点，终版788字、无缺；之前已做双链真实ARM验证的是780字，最后8字待R4集成后复验。


## R7 扩展（从封存 R6 的 793 字起）

R7 另增「济」「备」，均为固定版本缝合像素字体 zh_hans 12px 原始 18 字节点阵，未经缩放。完整逐字来源与审核见 r7-reviewed/glyphs.json。可在空输出目录用 native12.py apply --font 指向 R6 起点的 UIFontData.inc，--manifest 指向 r7-reviewed/glyphs.json，--output 指向新的 .inc；全部 793 个原有记录必须逐字节保持。真机 LCD 清晰度未测。
