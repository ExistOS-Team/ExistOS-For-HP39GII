# LAB02 · Check a field log without replacing a worksheet / 查日志，不替换当前实验

`field.csv` is a six-observation teaching fixture, not a measurement of hardware. In Files, open the CSV, press F5 (Data), then F4 (Range). F3 goes to Temperature. Expect five valid samples, one blank, minimum 22.2 °C at source line 6 and maximum 23.1 °C at line 5. Lines count the header; equal extrema use the first source line. F5 and ENTER in Range never import. F6 returns to the previous preview; an occupied or unfinished Data worksheet remains untouched. `check.py` explicitly repeats these six sample values for an independent arithmetic check; it does not access your disk, import the CSV or overwrite Data.

`field.csv` 中是六条教学示例，不是真机测量。Files 打开 CSV，按 F5（数据）→ F4（范围）→ F3（后列）。温度列共有 5 个有效观测，1 个缺测；最低 22.2 °C 在源文件第 6 行，最高 23.1 °C 在第 5 行。行号包含标题；并列极值取第一次。范围页的 F5 / ENTER 不会导入，F6 返回预览。已有 Data 表或未提交单格保持不变。`check.py` 只用同样六个输入独立复算，不读盘或替换工作表。
