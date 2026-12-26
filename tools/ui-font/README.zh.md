# ExistOS Datum 12 核心字形

字形是单独按 OFL 1.1 发布的字体数据；System 绘制代码维持项目许可。OFL.txt 和 OFL-Noto-Sans-CJK.txt 必须随 System 分发包保留。编辑源快照 `resources/core-source` 含每个已用字形的 PNG、来源、路径、代码点、实际引用文件和 SHA256。构建 System 不需要 Python、FreeType 或字库文件；从 PNG 再生成时需 Pillow。

- 原生字形：Ark Pixel Font，git `e96b09037c98bd8e33f4a7622074d53b8682512d`，TakWolf (c) 2021，[固定上游](https://github.com/TakWolf/ark-pixel-font/tree/e96b09037c98bd8e33f4a7622074d53b8682512d)。优先简体 zh_hans、同系通用补足；R2 重新选用 34 项地区点阵，见交付包的字体台账与差异图；标点可用同一字体等宽目录；6 像素宽字形在字格中居中。仅采用原生二值 PNG，不采用其 MIT 构建程序。
- 少量缺字：Noto Sans CJK SC Regular 2.004，TTC face 2，Ubuntu `fonts-noto-cjk 1:20240730+repack1-1build1`，SHA256 `b76b0433203017ca80401b2ee0dd69350349871c4b19d504c34dbdd80541690a`，[固定许可](https://github.com/notofonts/noto-cjk/blob/Sans2.004/LICENSE)，Adobe (c) 2014-2021，保留名称 Source。本项目将 Noto 字形变为 12×12 的二值点阵（48 px 取样、保比例嵌入 48 px 格、BOX 缩至 12 px、覆盖阈值 76/255）；已封存可编辑输出 PNG，因此不依赖宿主 FreeType 版本重现位图。清单逐字区分 Ark 与 Noto。
- 另有 Firefly 内嵌原生点阵的 AR PL UMing 因字形层授权未核清而未采用，Fusion Pixel 多来源链也未引入。
- 全新派生名称 `ExistOS Datum 12`，不使用上游保留名。所有字体数据保持 OFL 1.1。不得把字形数据重新标为 GPL，OFL 允许字形嵌入软件和随软件分发，不得单独出售字体。

从固化可编辑源复建，用显式输出路径可作 A/B 比对：
```sh
tools/ui-font/generate.py --ark /path/to/resources/core-source --retain-snapshot --output /path/to/font-rebuilt.inc
cmp /path/to/font-rebuilt.inc System/graphics/UIFontData.inc
```
新增译文时，可在同一份源树中，以固定 Ark Pixel 仓库重新生成，并用 `--editable` 保存新快照。扫描避开注释；不以字数代替覆盖清单。以何种语言显示由 UI 调用点决定。字体缺失显示空心字符框；`draw_utf8` 可接收仅访问内存的外挂查找回调；普通 ASCII 路径不查字形表。12 px 双行位打包为 3 B，一个汉字字形共 18 B，另存有序码点。

宿主与两链 ARM 重测：
```sh
c++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie \
    -ISystem/graphics -ISystem/drivers tools/ui-font/renderer-test.cpp -o /tmp/existos-font-test
/tmp/existos-font-test
PYTHONPATH=/path/to/arm-sim:tests/arm python3 -B tools/ui-font/arm-renderer-test.py /path/to/gcc10/sys.elf /path/to/gcc14/sys.elf
```

## 行高、截断与 TXT 外挂

- 编辑器和普通 ASCII 保持原有字面宽度。中文混合标签使用 12 像素行；与顶栏分隔线、弹窗边框相邻时，调用方预留独立像素。旧的透明 size-8 中文绘制入口仍兼容既有 12 像素字形，不用于新的紧凑控件。不透明 size-8 的背景与墨迹只写指定 8 行；size-16 补齐 12 像素字形之外的上下背景各两行。
- 居中和截断复用同一段有界测量：超出可见宽度即停止解码；绘制阶段只重读要输出的字符，不绘制半个 UTF-8 字符。
- TXT 外挂字形缓存按需申请（64→128→256），一旦遇到第 257 个不同的扩展字形、缺字、包不可读或内存不足，正文仍可预览，未覆盖字形显示方框，页脚明确提示。打开时只读匹配的包页，滚动没有额外文件 I/O；关闭或从 USB/休眠恢复时不沿用旧外挂字形。平常含少量外挂的文本仍只付 64 项成本，上限缓冲约 6 KiB（不含一次性 2 KiB 读取页和正文）。目前字体为 Datum 12，不尝试缩小汉字以塞入 8 行。
- 静态审计：`python3 -B tools/ui-font/audit-layout.py` 检查直接传入的中文 8 像素调用、套娃翻译和会随首次调用冻结的静态翻译数组；动态传递仍需实测。
- TXT 缓冲/容量的宿主回归：
  ```sh
  c++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie \
      -ISystem -Itools/viewer-font/test-includes tools/viewer-font/renderer-test.cpp -o /tmp/existos-viewer-font-test
  /tmp/existos-viewer-font-test
  ```

## Plot / Engineering Workbench 字形增量

本轮从已审计的 681 字核心表出发，不重做旧字位图。用源码字面量去重差集只追加 13 字（八、冲、想、控、旧、杂、波、益、矢、短、通、门、阻）；全表 694 字，新增 260 B 的 18 B 点阵加 16 位码点数据。ARM BMP 查表以低字节页索引替换码点表，不扩大字宽。使用上述固定 SHA256 Noto TTC、已有 raster_noto/pack 算法，独立 editable PNG 及逐字 SHA、源码使用位置、原表 SHA 保存在 `plot-workbench-glyphs/`，OFL 许可同上。无需联网或运行时读取额外字体。

以保存的上一版 UIFontData.inc 作 `--baseline`：
```sh
/usr/bin/python3 -B tools/ui-font/extend-core-font.py --baseline /path/to/frozen/UIFontData.inc --snapshot tools/ui-font/plot-workbench-glyphs
# 从固化编辑快照复建（不再打开 Noto TTC）；产物应与当前 UIFontData.inc 完全相同：
/usr/bin/python3 -B tools/ui-font/extend-core-font.py --baseline /path/to/frozen/UIFontData.inc --snapshot tools/ui-font/plot-workbench-glyphs --from-snapshot
```

`plot-workbench-labels.tsv` 列出重点双语按钮、行标签、标题、提示的真实内容宽度（软键使用最窄可用 40 px，非含边距的物理列宽）。链接完成后使用以下两链验证，不将宽度检查替代实际用户入口的画面检查：
```sh
PYTHONPATH=/path/to/arm-sim:tests/arm python3 -B tools/ui-font/arm-label-widths.py gcc10/sys.elf gcc14/sys.elf --manifest tools/ui-font/plot-workbench-labels.tsv --new-glyphs tools/ui-font/plot-workbench-glyphs/glyphs.json
```
