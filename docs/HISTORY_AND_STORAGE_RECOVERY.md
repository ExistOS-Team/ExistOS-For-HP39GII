# 历史扩容（`/history5`）与变量歧义恢复指南 / History & Storage Recovery Guide

> 本文档保留 Calc 64 条扩容历史文件分流规则与 `/calc_vars.txt` 歧义八进制整数保护恢复步骤，供遇到异常或刻意从备份重建时查阅。平时请勿通过“格式化数据盘”排查历史或变量问题。

---

<a id="history5"></a>
## 1. Calc 64 条扩容历史（`/history5.txt` / `.bak`）存储与恢复

自 `v3.6 R5` 起，Calc 历史采用 `8,960 B` 紧凑字符环，在全部最短卡片下可保存至多 **64 条**日常记录（全为最大长度 `191 B` 输入 + `255 B` 结果时保底容纳 **20 条**；备用标量仍各限 `63 B`）。

### 分流与回退规则
- **≤ 20 条**：继续读写 `/calc_history.txt` 与 `/calc_history.bak`，与旧固件兼容。
- **首次成功保存超过 20 条**：将当前可见完整历史写入独立的 `/history5.txt` / `/history5.bak`（双代 CRC 互保），**原有 `/calc_history.*` 保持原样不改写**；此后优先读写扩展档。
- **回退到 `R4` 及更早固件**：旧固件仅读写 `/calc_history.*`，不会覆盖 `/history5.*`；重新升级后扩展档自动恢复可见。回退期间在旧版产生的新历史**不会自动合并**。
- **清空与恢复**：
  - 日常清空请使用 Calc 菜单 `F5 Menu` 中的清空命令（会在 `/history5.*` 写入带校验的空档，不会偷偷重新导入旧档；注意上一备份代仍可能留在磁盘上，这不等于安全擦除）。
  - 若出现 `HIST!` 或 `Expanded history unavailable - session only`，表示扩展档双槽损坏或读取异常，当前会话以只读方式打开（新算式不写盘）。请先通过开机按住 **`F2`** 进入 `USB MSC Mode` 备份全部 `.txt`/`.bak`；如确认需要从旧 `calc_history.*` 重建，可先备份再将损坏的两份 `/history5.*` 移离根目录，使固件重新从旧档导入。

---

<a id="integer-recovery"></a>
## 2. 变量文件 `VARS!` 歧义前导零整数恢复（`/calc_vars.txt`）

### 原因说明
早期版本曾将八进制大整数输出为不带 `o` 前缀的形式（例如 `0200000000000000000000047`）。在自动进制下，带前导 `0` 会按八进制扫描，超出有符号 64 位整数时早期解析器又退回十进制，`#Calc1` 文件头仅校验代次与 CRC32、无法判断原意。

新版出于数据安全**拒绝猜测此类歧义大数**：读取时若检测到此类记录，Calc 提示 **`VARS!`** 并在原地保护旧档、拒绝写回覆盖（原先合法的短八进制如 `021 = 17` 仍可正常读取）。

### 手工恢复步骤
1. 开机按住 **`F2`** 进入 `USB MSC Mode`（勿用 `F3` 维护盘），把根目录中全部 `calc_vars.txt`、`calc_vars.bak` 以及可能存在的 `calc_vars.tmp` **完整备份到电脑**，保留原始副本。仅在副本中核对最新有效载荷。
   > 若文件含 `#Calc1` 头部，CRC32 覆盖范围是 `#Calc1 <8位代次> `（含末尾空格）及后续正文，不包含校验值本身与首行换行；**请勿直接手工篡改带 `#Calc1` 校验头的原文件**。
2. 逐条核对报错前的计算意图：
   - 例如源于八进制 `2^70 + 39`，应补充前缀写作 **`0o200000000000000000000047`**（`1180591620717411303463`）；
   - 若原意是十进制数字，则去掉多余前导 `0`。无法确认时请停止，勿盲目猜测。
3. 将原 `calc_vars.txt`、`calc_vars.bak` 和 `.tmp` 从计算器根目录移走（保留电脑备份），只在根目录放入一份**不带 `#Calc1` 校验头的纯文本 `calc_vars.txt`**（保留原变量名、制表符 `\t` 与修正后的值）。
4. 在电脑安全弹出 USB 磁盘后按计算器 **`VIEWS`** 退出，重启进入 `Calc` 检查全部变量与 `M1..M9` / `L1..L9` 槽位；确认无误后再归档备份。

---

## English Summary

- **Expanded 64-Entry History (`/history5.txt` / `.bak`)**: Calc keeps using `/calc_history.*` up to 20 entries and forks once to dual-generation CRC-protected `/history5.txt` / `.bak` when more than 20 entries are saved (`8,960 B` pool: up to 64 short entries or 20 max-length entries). Clear via Calc `F5 Menu` (`Clear History`). On `HIST!` or read-only fallback, hold `F2` at boot (`USB MSC Mode`) to back up all `.txt`/`.bak` files first instead of formatting; moving both broken `/history5.*` files aside allows re-importing from the intact original `/calc_history.*` pair.
- **Ambiguous Leading-Zero Integer Recovery (`VARS!`)**: Legacy firmware could emit large octal integers with a leading `0` instead of `0o` (e.g., `0200000000000000000000047`). To prevent silent radix misinterpretation, current builds report `VARS!` and protect the files read-only. Back up `calc_vars.txt`, `calc_vars.bak`, and `calc_vars.tmp` over `F2` USB MSC, rewrite ambiguous lines with explicit `0o...` (or strip leading zero if decimal) into a **headerless** (no `#Calc1` CRC line) `calc_vars.txt` while moving the `.bak`/`.tmp` originals off the drive, safely eject, press `VIEWS`, and verify in `Calc`.
