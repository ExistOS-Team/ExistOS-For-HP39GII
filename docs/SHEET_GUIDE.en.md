# Sheet tutorial

**ExistOS v5.0 (Datum Sheet v8 · R9 RC4)** | [简体中文](SHEET_GUIDE.zh.md) | [All apps and keys](../USER_GUIDE_en.md)

Sheet turns one-off calculations into reusable worksheets. Keep circuit parameters, cutoff formulas, tolerance checks, and component options on one page—or combine lab measurements, curve fits, residuals, and conclusions in one document. Whenever you change an input or observation, every dependent formula updates automatically, and you can edit or print the same `.dnb.md` file on your computer with offline [DatumSheet Studio](../tools/DatumSheet-Studio.html).

Sheet organizes work around named parameters, raw data columns, calculated columns, and tool blocks, calling the built-in CAS, plotting, and matrix engines whenever needed.

## 1. Meet the workspace

Press **0** on the ten-app launcher to open Sheet. If there is no saved worksheet yet, it opens the built-in Calculus & Roots example; otherwise it restores your working sheet.

| View | Use |
|---|---|
| Page (Pg) | Parameters, functions, formulas, assertions, tools and notes |
| Table (Tbl) | Enter observations, see calculated columns, mask records, statistics and scatter plots |
| Cases (Cas) | Save, compare and restore parameter scenarios |
| Library (Pk) | Built-in examples, favorites, exchange files and archives |

`VIEWS` cycles between these views (skipping Table when there are no raw columns). `NUM` goes to Table; press it again in Table to switch between grid and record form. `SYMB` reviews the selected block’s full expression, unit and higher-precision displayed result. `PLOT` opens a function curve or scatter view. Up/down select items and left/right adjust or move as appropriate. At the top of Page, another Up focuses the view tabs; left/right choose a view, Down or ENTER returns to its contents.

In this guide `Shift+F…` means press Shift and then the function key. The six softkeys F1–F6 change with the current view. **F5 may adopt a preview or save the working sheet**, depending on the label. F6/ON normally cancels a dialog or goes back rather than deleting work. Press `Shift+VIEWS` for key help (Shift+up/down changes pages in Table).

## 2. Build your first Sheet in three minutes

No computer or lengthy alphabetic input is required. First save the worksheet you are working on. Creating a new sheet will attempt to back up the current one.

1. In Page, press `F1 (Tools) → 9 (New blank) → F5 (Apply)`. The new worksheet contains a section, parameter `x=1` and formula `y=2*x`. The cursor starts on x.
2. Press `3 → F5` directly. x becomes 3 and y updates to 6.
3. Move down to y. Press `F2 (Edit) → F4 (Clear)`, enter `4*x` with the multiplication and X/T/θ/N keys, then press F5. y becomes 12.
4. Return to x and press `F3 (Seek)`. Enter target `20 → F5`, lower bound `0 → F5`, upper bound `10 → F5`. The preview shows x=5, residual 0. F5 adopts it; F6 cancels.
5. Back on Page, press F5 to save the working sheet. If you see “Save failed / kept in RAM”, do not shut down or cut power before resolving the storage problem.

From here, you can keep adding parameters, formulas, or tables on the same page without re-entering full expressions.

## 3. From a simple calculation to a reusable tool

### Add, edit and organize blocks

On Page, press `F1 (Tools) → 1 (Add block)` and choose:

| Type | Use |
|---|---|
| 1 Param | Numeric input with a unit, step and step sequence |
| 2 Function | One- or two-variable reusable function |
| 3 Formula | Named calculated result |
| 4 Assert | Condition such as `y>=10`, shown as OK or outside the limit |
| 5 Sec/Note | Section or single-line note |
| 6 Check | ENTER toggles a checklist item |
| 7 Tbl/Mat | Calculated column or inline matrix |
| 8 Plot/Slv | 2D, 3D or solver tool block |
| 9 Fit/CAS | Fits, statistical tests, symbolic CAS, uncertainty |
| 0 Circ/Py | Circuits, FFT, Python and the periodic table |

For example, select Param, enter 8 and press F5. This adds a parameter (p4 in the three-block example above). Blocks receive generated names. Select one and press `Shift+F2 (Props)` to edit its name and unit; parameters also have a step size and step mode (linear, E24, E12, 1-2-5). F5 or ENTER accepts the current field and moves forward; use left/right or F2 to switch step mode. Conflicting names, reserved words and renames that break dependencies are rejected.

Use F2 to edit an existing block. In formula editing, `VARS` inserts existing parameter, function and column names. Move the caret with left/right, use Shift+left/right to jump to start/end, Backspace to delete the preceding character, and F4 to clear the field. ALPHA toggles letter input and Shift+ALPHA toggles alpha lock. F5 commits a formula; F6 cancels. ENTER or left/right folds and unfolds a section; Shift+up/down moves a block. Backspace requests deletion of the selected block; a block still referenced by formulas cannot simply be removed.

### Useful formulas

Sheet uses named parameters and columns rather than A1/B2 references.

| Formula | Meaning |
|---|---|
| `4*x`, `sqrt(x)`, `sin(x)` | Ordinary numerical calculation (check the sheet's RAD/DEG indicator) |
| `if(x>=0,x,0)` | Conditional expression |
| `f(x)` | Call a defined function f |
| `deriv(f,0)`, `integ(f,0,2)` | Numerical derivative and definite integral |
| `sum(k)`, `mean(k)`, `stdev(k)`, `ua(k)` | Sum, mean, sample standard deviation and Type-A standard uncertainty of column k |
| `slope(L,T2)`, `intercept(L,T2)`, `r2(L,T2)` | Linear regression on valid paired records |
| `(y>=10)&&(y<=20)` | Boolean assertion checking both bounds |

In the formula editor F1 inserts a comma, F2 an equals sign, F3 `>=`, Shift+F3 `<=`. Use VARS to pick available variables or functions. More elaborate expressions, including operators awkward to enter on the keypad, are best authored in Studio.

Identifiers start with a Latin letter, use at most 11 ASCII characters (letters, digits or underscore afterward), and are case-sensitive. Units are labels, not automatic conversions. If R is labeled kOhm, multiply by 1000 where ohms are required. Numeric literals also support SI suffixes such as `1k` and `100n`. Expressions have a 95-byte limit, unit labels a 9 UTF-8-byte limit. Short names also fit the screen better. Angle mode belongs to the worksheet; select RAD or DEG when creating it on the computer.

### Read the status marks

- `--`: missing value. Blank does not mean zero.
- `~`: external tool result needs refreshing, or a case contains a value from another revision.
- `?ERR`: a calculation is invalid, for example because of a domain error or missing dependency.
- `!` / Fail: an assertion is not satisfied, not a decoration to ignore.
- Parenthesized table ID, e.g. `(6)`: the record is excluded from analysis, but its raw values remain.

Parameter trial (Shift+left/right on a parameter), goal seeking, fitting and engine tools use previews; F5 adopts, F6 cancels. F4 pins an output so it remains visible during data entry. Shift+F4 previews sensitivity for a suitable parameter/output in Page, or toggles the statistics area in Table.

## 4. Learn the experimental-data workflow

Start with a template rather than a blank table. The built-in pendulum example below uses synthetic teaching data, not real measurements.

1. In Sheet, press `Shift+F1` to enter the library. If only favorites are listed, use Shift+F3 to return to All. Choose Lab Fit & Stats (third item in the default All list), open its preview and press F5 to adopt.
2. Page contains raw length L and period T observations, calculated columns `T2=T*T` and residual Res, formulas `slope(L,T2)`, `g=4*pi^2/Slope`, and a fit-quality assertion. Five observations are included and the sixth is already excluded. g reads about 9.80622 m/s² and R² about 0.999999.
3. Press NUM for Table. Up/down moves between records, left/right between raw columns. Enter or F2 edits a value, or start typing a number to replace it. F5/ENTER accepts and advances to the next cell. Enter values on the new row at the end to append. Backspace clears a cell to missing; Shift+Backspace deletes the selected record directly, so be sure which row is selected.
4. On record 6, press F3 (Mask) to preview the linear fit with that excluded record restored. F6 cancels, leaving the observations and mask intact; F5 adopts. This default fit uses the first two raw columns L and T. The g formula on Page uses L and T², so do not confuse these two models.
5. Press PLOT to see a scatter of the first two raw columns, including included and excluded points. Arrows track records; F5 (Row) returns to the tracked record in Table. This is not an arbitrary column picker. For another column pair, use a named fitting block or Studio.
6. Shift+F3 cycles through existing calculated columns, Shift+F4 toggles the statistics area, NUM switches from grid to record form. F6 returns to Page for formulas and assertions.

The Table F1 menu also finds the next missing/error/failed item, lists passing records, compares seven fits on the first two raw columns, enables Repeat X (the first value of the previous record is carried to a new row; enter Y directly), inserts/deletes rows, starts another batch and exchanges data with the Data app.

### Raw observations, calculated columns and statistics are different

Raw columns contain the numbers you entered or imported. A calculated column is a formula evaluated for each record, not a replacement for raw observations. Page formulas may aggregate the valid data set: in Lab Fit & Stats, Slope uses valid L/T² pairs, not the different L/T fit in the raw scatter. Never treat a missing, invalid or excluded record as zero or a pass.

A new blank Sheet has no raw columns. Add block → Tbl/Mat → calculated column adds a derived formula for existing raw columns; it does not create arbitrary raw inputs. Use Studio to define your own raw column names and units, or capture existing observations from Data.

### Capture calculation history

Finish a numerical calculation in Calc, then press Up to focus the history card and choose `F1 (Inspect/process) → 4 (To Sheet)`. For example, from 2+3=5, choose the input number in the preview with left/right. Adopt to obtain a parameterized table (the default choice is 2, yielding columns `A` and `out`). The Repeat item (number 5 in the F1 menu) compares with the previous calculation and can build a table after confirmation. If a history expression cannot safely become Sheet rules, keep a read-only reference or cancel; arbitrary CAS expressions are not guaranteed to parameterize.

### Exchange data with the Data app

- **New worksheet from Data:** first open Data and prepare observations. Return to the launcher, open Sheet, then `Shift+F1 (library) → Shift+F4 (Capture) → 2 → F5`; inspect the preview and adopt. It copies four raw columns and the exclusion mask into an independent worksheet without modifying Data.
- **Append to a reusable template:** ensure Data has observations and the Sheet already has raw columns. In Table use `F1 → 0 (From Data)`, inspect mappings, swap source columns with left/right and select targets with up/down, then F5 to append. Data has no unit metadata; interpretation/conversion is your responsibility. Insufficient row or ID capacity is rejected rather than silently dropping rows.
- **Send a raw column to Data:** select the column in Table, open `F1 → 9 (To Data)`, check the prompt and adopt. Only an empty Data column is written; it does not overwrite an occupied column.

## 5. Call the calculator's engines

Five built-in templates in the library illustrate different jobs. Add your own `.dnb.md` files too.

| Template | Try |
|---|---|
| Calculus & Roots | Vary a; integral, roots, curve, symbolic derivative and samples |
| Periodic & Chem | Inspect 118 elements, adopt supported atomic weights, calculate mass and concentration |
| Lab Fit & Stats | Pendulum, regression, exclusion and statistical tests |
| RC & E24 Design | E24 resistance, capacitors, cutoff frequency, tolerance window and Bode plot |
| Matrix, Uncert & Py | Inline matrices and M1–M9 sync, combined uncertainty, FFT, surfaces and Python |

Select a tool block and press `ENTER` to open it, check the preview, and apply when ready. Unlike formulas, tool blocks don't auto-rerun—re-open them after changing upstream parameters. Press `PLOT` on a function row to graph it (`F4` opens the native 2D plotter when compatible); use a 3D tool block for two-variable functions.

**Periodic Table quick tip**: Open the *Periodic & Chem* template and press `ENTER` on the `Elements` row for the full 118-element grid. Move with the arrows, press `F1` to toggle the detail card (family, shells, electronegativity, CIAAW 2024 atomic weight, molar mass estimate), `F2` to jump by atomic number (`ALPHA` for symbol), and `F5` to adopt a supported standard atomic weight into mass and concentration formulas. Radioactive elements without a standard atomic weight stay view-only instead of substituting a mass number.

`CAS query` in the Page Tools menu runs symbolic operations on the selected function (`F2` changes operation, `F5` runs). Inline matrices support up to 5×5 with optional M1–M9 slot sync.

## 6. Cases, archives and favorites

- **Cases:** choose Save case in Page Tools or F1 in Cases. It records up to 16 parameters and four watched outputs (up to eight cases). F2 renames, F3 deletes, F4 toggles differences, Shift+F4 switches inputs/outputs, and left/right selects cases. F5/ENTER previews an applicable case; confirm to restore parameters. A verdict with a record ID applies to that record, not the whole table. Other revision (~), unknown or invalid cases do not certify the current work.
- **Favorites:** Shift+F1 opens the library; F4 toggles favorite status on the highlighted item. You can favorite the five built-ins and up to eight external files. Shift+F3 switches Favorites/All, F3 changes category. Digits 1–7 open only visible items on the current screen; arrows and F5 also work.
- **Find files:** from the library, Shift+F5 opens filename search. Enter an ASCII filename keyword and press F5. The search covers `/packs/` and `/sheets/`. The ordinary list has a display limit; narrow the search if too many names match. ON stops searching. Partial results are not proof that a file does not exist; retry. F3 leaves the keyword search.
- **Delete:** Backspace in the library requests a full-path confirmation only for deletable external files in `/packs/`. F5 deletes, F6 returns. Built-ins and `/sheets/` archives are not targets of this action.
- **Re-use:** Make tool in Page Tools creates a template copy without observations, cases or personal notes in `/packs/`. Next batch backs up the current worksheet before clearing the batch observations and cases; rules remain. Failed backup keeps the original page. Save before creating or changing sheets. The replacement preview explains the archive step (an extra backup can be unnecessary for an unmodified source template), and source files are not edited in place.
- **Recovery:** F5 saves the current working sheet; normal exit and shutdown also have save handling. Do not edit the internal working files `/sheet1.dat` and `/sheet2.dat` on a computer or delete a generation. After a read error, preserve originals, retry with F5 or back up before further recovery. Do not rewrite a new format with old firmware.

## 7. Export the right file for the job

On Page press `F1 → 2 (Export)`, or F2 (Sync) in the library. Select the format and press F5.

| Item | Location and purpose |
|---|---|
| 1 Complete sheet `.dnb.md` | `/sheets/`: reopenable text exchange, including rules, parameters, data, exclusions, cases and supported attachments |
| 2 Markdown report `.md` | `/sheets/exports/`: readable calculation summary |
| 3 LaTeX report `.tex` | `/sheets/exports/`: typeset calculation summary |
| 4 CSV raw observations `.csv` | `/sheets/exports/`: record IDs, exclusion reasons, raw columns and units for recalculation in Excel/Origin |
| 5 CSV calculated results `_calc.csv` | `/sheets/exports/`: per-record values and statuses, including assertions; shown when there are records and reportable table results |

Only the first three items appear without raw columns. New exports do not overwrite existing ones. Markdown/TeX reports on a table identify the selected observation's ID and inclusion status; their row assertion result is not a whole-table certification. Check the calculated CSV for all records, missing values, errors, exclusions and assertions. No valid observations, or all observations excluded, does not mean pass.

## 8. Create and edit a worksheet on a computer

### From Excel or CSV

1. Open [DatumSheet Studio](../tools/DatumSheet-Studio.html) directly in a browser. It is a standalone HTML file; no network, account or experimental-data upload is needed. The current Studio controls use Chinese labels; they are given below alongside their English meaning.
2. Click 从 Excel/CSV 建活页 (Create Sheet from Excel/CSV). Paste a selected numeric region including headers from a spreadsheet as tab-separated text, or open UTF-8 CSV/TSV. It does not import the workbook structure of an `.xlsx` file or Excel formulas, only column values. Check delimiter, header and decimal format.
3. Choose up to four raw columns and give each a unique short Latin identifier starting with a letter, such as `L` and `T`, and a unit. Up to 256 records are supported. Blank values remain missing; mismatched columns, invalid numbers and duplicate IDs are rejected. Original column headings can be kept in the notes.
4. After 生成新活页 (Generate new sheet), use 可视编辑 (Visual editor) to set title, category, angle, parameters, functions, computed columns, assertions and tool blocks. For example, name a column `T2`, set its formula to `T*T`, then add `mean(T2)` or `slope(L,T2)`. 活页原文 (Sheet text) edits the structured text directly. Run 校验活页 (Validate) before downloading.
5. On the right, choose 表格散点 / 拟合 (Table scatter/fit) and choose L and T2 for X and Y. Inspect the fit preview. 原生点阵 (Native bitmap) preview uses the included font at integer magnification; default 清晰阅读 (Clear reading) redraws the layout at high resolution with browser fonts. A PNG export is a Studio preview, not a physical LCD photo or ARM frame.
6. Click 下载 .dnb.md (Download) to keep the complete worksheet. CSV/TSV exchanges data and cannot substitute for the full sheet. Download a separate copy before discarding unsaved computer edits.

#### A tiny example to build yourself

After clicking Create Sheet from Excel/CSV, paste these synthetic observations:

```csv
Time (s),Distance (m)
1,3
2,5
3,7
4,9
```

Name the columns `t`, `d`. Add a formula named speed, expression `slope(t,d)`, unit m/s. Add offset, expression `intercept(t,d)`, unit m. You should get 2 m/s and 1 m: in these fabricated observations distance increases by two metres per second. Use that as a small check, then open the worksheet on the calculator.

The Studio's built-in displacement-sensor calibration example ([complete worksheet](../examples/sheet/sensor_cal.dnb.md), [raw data CSV](../examples/sheet/sensor_cal-data.csv)) also lets you practice exclusion, fits and goal seeking. It has five included observations and one excluded value, a slope of 0.08 V/mm and an intercept of 0.5 V. Seek target 2.5 V over 0..50 mm to preview 25 mm. Only click 采用 (Apply) to update pos; you can still undo the last computer edit. Studio's numerical solve/preview covers its supported subset. Execute full CAS, native plots, Python and the uncertainty bridge on the device; the browser does not pretend to run those engines.

### Append or replace data in an existing worksheet

Use 导入表格 → 写入当前活页 (Import table → Write to current sheet). Check the mappings carefully. If the source header declares a unit different from the destination, Studio rejects the import instead of guessing a conversion. Append or replace the entire table (replacement needs a second confirmation). Device CSV IDs and Excluded columns can be preserved. An ID is a stable record identifier, not a current row number; do not duplicate or reuse it. 版本对比 (Compare versions) shows differences by ID, rule and case. Keep the original document until a download is verified.

## 9. Move worksheets through USB

1. Press F5 on the calculator to save the working page. Export a complete sheet or report from Page (section 7).
2. Shut down normally, then boot while holding F2 for USB storage mode. See [installation and safety instructions](INSTALL.en.md). Connect with a data cable, back up originals, copy the complete sheet from `/sheets/` to the computer and open it in Studio using the file picker.
3. Edit and download in Studio. Use a different short ASCII filename such as `experiment_v2.dnb.md` and copy to `/packs/` on the calculator. Chinese titles may be stored inside the file.
4. When all writes have finished, safely eject the volume on the computer, leave USB mode and return to the normal OS. In the Sheet library select the new file (or search with Shift+F5), preview and press F5 to adopt. Do not replace active work without checking.

Some Chrome/Edge environments supporting File System Access can use Studio's 直连 U 盘目录 (Connect flash-drive directory). Choose the root containing sheets or packs. Studio creates a new copy in packs, handles name collisions and reads it back for verification. Permissions and mounting vary; use manual download/copy if this is unavailable. Do not allow another program to write the directory concurrently. The safe-copy logic was verified using simulated directory handles, not physical USB or browser USB permissions.

## 10. Exchange formats, limits and sign-off

The calculator and Studio read old `@sheet 1/2` texts, `@sheet 3` with richer cases and `@sheet 4` with assertion labels. Raw CSV, calculated CSV, Markdown and LaTeX reports are not a complete Sheet. The internal binary working files are also not PC-editable exchange files.

Add a single-line assertion label in Studio (`@label Name Description`, at most 95 UTF-8 bytes per label and 2 KiB overall, valid UTF-8 with no control characters). The label is a reading aid, not the condition itself. On the calculator a long label may be truncated; F2 shows/edits the expression. Complete texts with labels use v4; native working files with labels use a newer binary format. Before rolling back to R6 or earlier, back up the old working files and the new complete worksheet separately. Do not edit version numbers or strip unknown fields to force an old firmware to load a file. Its explicit refusal is not evidence of corruption.

| Limit | R9 RC2 |
|---|---:|
| Page blocks (including sections, formulas and tools) | 64 |
| Raw columns × records | 4 × 256 |
| Cases | 8; up to 16 parameters / 4 outputs each |
| Inline matrices | 4, each at most 5×5 |
| External favorites | 8 (plus five built-in templates) |

Complex formulas, tables and engines require free memory. Split a large task into smaller worksheets if capacity is reached; do not ignore errors.

Before a formal report, check raw observations and units, missing data, exclusion reasons, dependencies, freshness of external results, whether the report covers a single record or an entire table, whether scenarios match the current revision, and whether the actual assertion expression (not its explanatory label) is satisfied. Studio's 计算书 HTML/PDF (Calculation report) prints through the browser. Scalar checks and row-wise checks are summarized separately; row results report passed, failed, missing, error and excluded counts, plus the first failed ID. Independently verify device-engine results with the calculator's calculated CSV. Historical snapshots are not current sign-off.

**Validation:** This tutorial was checked against the R9 RC2 source, execution of the linked ARM firmware in software and the sealed Firefox offline Studio acceptance results. Physical LCD optics, USB, NAND, key feel and battery life have not been verified on hardware. All observation values in the examples are synthetic teaching data.
