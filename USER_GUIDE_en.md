# ExistOS for HP 39gII `v3.0` User Guide

[简体中文](USER_GUIDE.md) · [v3.0 Release Notes](RELEASE_NOTES.md) · [Installation and build](README_en.md) · [Current release and checksums](RELEASE_CANDIDATE.md)

This guide matches the **`v3.0`** (`opt37`) firmware and physical HP 39gII keypad. To maximize on-chip SRAM and Flash headroom, **`v3.0` is English-only** (legacy configs migrate automatically to English while preserving all other preferences). Press key sequences separated by `→` in order; `F1`–`F6` follow the softkey bar on the current screen. The current `v3.0` release has passed host regression, ARM926 emulation, and physical HP 39gII hardware verification with good results.

- [Quick start](#quick-start)
- [1. Global & Boot Shortcuts](#keys)
- [2. Launcher, 3D Plot & Desktop Pages](#launcher)
- [3. Native Calc, History, Matrix/List, Statistics & 2D Plotting](#calc)
- [4. MicroPython](#python)
- [5. Precision, Limits & Storage Recovery](#limits)

---

<a id="quick-start"></a>

## Quick start

Press `HOME` for the launcher or `APPS` for `Calc`. Inside `Calc`, use `VIEWS` to switch views without importing the editor draft into a plot slot.

1. **Live fraction/decimal preview**: Open `Calc`, evaluate `1/3` in `EXACT`, press `F3` (`F<>D`) to preview the decimal, and press again to restore the fraction. Even with the decimal shown, `3*ans` still evaluates to the exact integer `1`.
2. **2D plot & signed integral**: Enter `x²` in `Calc`, press `PLOT` → `0` → `→` → `←` (Trace returns to exact `x=0`), then press `9` → `F3` → `ENTER` to estimate the signed integral on `0..1` (approx. `1/3`).
3. **List statistics & linear fit**: Open `SHIFT + 7` to save `L1=[1,2,3]` and `L2=[5,7,9]` (press `F5` for each). In the list catalog highlight `L1` and press `NUM` → `2` → `F3` to see `y=2x+3`.
4. **3D surface & MicroPython**: On the launcher press `3` for `3D Plot` (`PLOT` shows cross-sections) or `2` for `Python` (`SYMB` opens the RAM-only scratchpad).

---

<a id="keys"></a>

## 1. Global & Boot Shortcuts

| Key / Combo | Action |
| :--- | :--- |
| **`F1`–`F6`** (Desktop) | Jump directly to `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| **`HOME`** | Return to launcher (prompts to save or discard dirty Matrix/List edits); hold at boot to skip auto-start |
| **`HOME` → `2` / `3`** | Launch **MicroPython** (`2`) or **3D Plot** (`3`) directly from `Apps` |
| **`APPS`** | Open `Calc`, or return to its editor without restarting the active session |
| **`VIEWS`** | In `Calc` choose `1 Calc / 2 SYMB / 3 Plot / 4 NUM / 5 Matrix / 6 List` (or arrows + `ENTER`/`F5`); back in dialogs; parent/last tab on desktop; hold at boot to skip auto-start |
| **`SHIFT + ON`** | Persist config, history & variables, sync flash, and power off safely |
| **`ON + [+]` / `ON + [-]`** | Adjust LCD contrast in real time from any screen |
| **`ON + F5`** | Open OSLoader Maintenance Menu (Erase All Flash / Reboot) |
| **`ON + F6`** | Hardware forced reboot |
| **Boot + `F2`** | Enter `USB MSC Mode` data drive |
| **Boot + `F3`** | Enter writable `USB EDB Maintenance` flashing mode (`RO=0`) |
| **No batteries + hold `ON/C` + plug USB** | Enter STMP3770 ROM HID Recovery Mode (`066f:3770`) |

---

<a id="launcher"></a>

## 2. Launcher, 3D Plot & Desktop Pages (`F1`–`F6`)

**`F1: Apps` 6-Tile Grid** (navigate with arrows and press `ENTER`):

| Left Primary Tiles | Middle Column | Right Column |
| :--- | :--- | :--- |
| **Calc** (or `APPS` anywhere) | **Files** (`F2`) | **Term** (`F3`) |
| **3D Plot** (or `3` on `Apps`) | **Python** (or `2` on `Apps`) | **Set** (`F5`) |

- **`HOME` during background evaluation**: During a normal `Calc` evaluation, `HOME` shows the launcher without interrupting the job. Move focus freely, press `APPS` to resume the same session, or press `ON` to cancel. Other apps remain locked until the job completes; waiting on the launcher lets `Calc` record the result, exit, and unlock. Reopening restores saved history and variables, not temporary `Ans` or an unsubmitted draft.

### 2.1 3D Surface Plotter (`3D Plot`)

Open via `HOME` → `3` (or select `3D Plot` and press `ENTER`). Starts with `sin(x)*cos(y)` and includes 6 built-in examples (`sin(x)*cos(y)`, `x^2-y^2`, `cos(2*sqrt(x^2+y^2))`, `sqrt(9-x^2-y^2)`, `x*y`, `exp(-(x^2+y^2)/4)`). The footer displays azimuth `A`, elevation `E`, zoom percentage, and domain limits.

| Mode | Key / Combo | Action |
| :--- | :--- | :--- |
| **Orbit** | Arrows (hold to repeat) | Fine azimuth / elevation rotation |
| | `4` / `6`; `2` / `8` | Turn 90° left/right; jump to 15° / 75° elevation |
| | `+` / `-`; `BACKSPACE` | Zoom camera (view-only, does not alter XY domain); reset view |
| | `F1` / `SYMB`; `F2` | Edit `z=f(x,y)`; cycle 6 built-in examples |
| | `F3`; `F4` | Toggle wireframe (`Mesh`) / shaded (`Shade`); cycle symmetric XY range (`±1, 2, 4, 8, 16`, auto Z) |
| | `F5` / `ENTER` / `NUM` | Toggle point tracing (`Trace`) |
| | `PLOT` / `SHIFT + F5` | Open cross-section view (`Slice`) |
| | `MATH` / `VIEWS`; `F6` / `ON` | Help overlay; return to launcher (`APPS` jumps to `Calc`) |
| **Trace** | `←` / `→`; `↑` / `↓` | Step along x / y grid (partial cursor + readout redraw only) |
| | `PLOT` / `SHIFT + F5` | Slice through the traced point |
| | `F5` / `ENTER` / `F6` / `ON` | Return to Orbit |
| **Slice** | `F1` / `F2` | `F1` fixes y for **X-Z** cut; `F2` fixes x for **Y-Z** cut |
| | `←` / `→`; `↑` / `↓` | Trace samples along the cut; move the cut plane |
| | `F3` / `F4`; `BACKSPACE` | Jump to first / last sample; center at `(0, 0)` |
| | `ENTER` / `F5`; `F6` / `ON` | Trace this point in 3D with original camera; return to previous mode |
| **Editor (`F1`)** | `F1` / `SHIFT+F1` / `F2` | Insert `x` / `y` / `y` |
| | `F3` / `SHIFT+F3` / `F4` | Insert `sqrt(` / `abs(` / Clear |
| | `SHIFT + LN` / `a b/c` | Insert `exp(` / `pi` (standard trig, log, power keys also work) |
| | `ENTER` / `F5` / `PLOT` | Draw surface (`ON`/`F6` cancels editing; during sampling `ON`/`F6` cancels and keeps the previous plot) |

- **Syntax & limits**: Type explicit multiplications and closing parentheses (e.g. `sqrt(9-x^2-y^2)`). Radians only; uses a `25×25` numerical grid (not full CAS or implicit surfaces). Invalid vertices leave gaps, and poles between grid points can be missed. Slices reuse the 25 committed samples and surface-wide Z scale; a caret at the top marks a missing sample, not zero. The formula is not saved on exit.

### 2.2 Other Desktop Pages (`F2`–`F6`)

- **`F2: Files`**: File explorer and text preview. `LEFT` / `VIEWS` moves up; `BACKSPACE` requests deletion (with confirmation). Ordinary files preview up to 4 KiB ASCII with truncation notice; `.py` files open in a dedicated 8 KiB source preview and execute only on `F5`. Non-ASCII filename bytes render as `\xHH`, while FatFs receives original paths without renaming.
- **`F3: Term`**: Interactive shell with 4-command history (`UP`/`DOWN`), `ON` or `SHIFT + BACKSPACE` line clear, `LEFT` backspace, and shifted `?`/`%`/`\`. 13 built-in commands:
  `help` · `clear` · `ver` · `free` (RAM/ZRAM/heap/Swap) · `sys` (CPU/temp/battery/time) · `ps` (FreeRTOS tasks) · `df` (disk) · `ls [dir]` · `cat <file>` · `rm <path>` · `sync` · `reboot` · `off`
- **`F4: Sys`**: Live gauges for dynamic `RAM`, physical `ZRAM` (+ compression ratio), `Disk`, CPU MHz, SoC temperature, and battery voltage.
- **`F5: Set`**: Scrollable settings (dirty-tracked and persisted atomically to dual slots):
  `Power Save` (`Save` / `Low` / `Off`) · `LCD Contrast` (`20`–`110`, live) · `Auto Off` (`Off` / `5m` / `10m` / `15m`) · `Memory Swap` (Flash swap, 1 MiB virtual RAM cap, effective after reboot) · `Auto Start` (`Calc` / `Off`) · `Clock` (`ENTER` for inline `HH:MM:SS` edit via `F1`/`F2` or arrows) · `USB Charge` (compile-locked off by default).
- **`F6: Info`**: Version stamp, UTC build timestamp, and quick shortcut reference.

---

<a id="calc"></a>

## 3. Native `Calc`, History, Matrix/List, Statistics & 2D Plotting

### 3.1 Calc Editor, Softkeys & Direct Keys

- **Editing & evaluation**: Stack-based bracket auto-completion (`([{}])`), `SHIFT` scientific functions (`sqrt`, `asin`/`acos`/`atan`, `exp`, `10^()`, `pi`, `e`, `i`, `!`, `ans`), `ALPHA` letter entry (prefix search in `MATH` types letters directly without `ALPHA`), and auto `ans` continuation. `SHIFT + ←/→` jumps to line start/end. Pressing `ENTER` auto-closes missing trailing brackets outside double-quoted strings; if the closed string would exceed 191 bytes, the draft and cursor stay intact without submitting. Press `ON/C` during evaluation to interrupt Giac immediately.
- **Live pairs (Calc and SYMB expression editor)**: At the end of the line, or before a space, comma or closing bracket, type `(`, `[` (`SHIFT + 5`) or `{` (`SHIFT + 8`) to get a pair with the caret inside. Type `)`, `]` (`SHIFT + 6`) or `}` (`SHIFT + 9`) to step over a matching generated closer, including one from a template such as `sin()`. Backspace between an empty generated pair deletes both. Matched brackets next to the caret are shaded and underlined; an unmatched bracket appears in reverse video.
- **Jump to the matching bracket**: In a Calc draft or an active SYMB formula, press `SHIFT → F2` next to a bracket to jump to the inside edge of its partner. Repeat to move back; inside a term it finds the innermost enclosing close. Inside an empty pair it exits to the right. A dark edge pointer indicates a mate outside the viewport. No jump occurs in quoted text or across a mismatch. In history, `F2` still means CopyR.
- **Literal editing**: Insert a single opening bracket before an existing number to wrap an expression yourself. Quoted strings do not auto-pair. Recalled, pasted or manually accepted closers remain ordinary text. Near 191 bytes, actual input takes priority over trailing generated closers; if `ENTER` cannot close the draft, it will not submit a shorter number.
- **Destructive confirmations**: Clear History and Restart CAS (which clears session variables) require confirmation with `ENTER` or `F5`; press `F6` to cancel.

| Editor Softkeys (`F1`–`F6`) | Action |
| :--- | :--- |
| **`F1: CAS`** | 10 calculus/algebra templates (select with `1`–`0` or arrows) |
| **`F2: Func`** | 10 common function/constant/matrix templates (press `F2` inside popup for full Catalog); **`SHIFT + F2`** jumps to the matching bracket in Calc / SYMB |
| **`F3: F<>D`** | **Temporarily toggles only the latest live result's display** (unshifted `a b/c` when editor is empty) |
| **`F4: Rad/Deg`** | Toggle Radians / Degrees (persisted); **`SHIFT + F4`** opens full-screen 2D viewer on latest result |
| **`F5: Menu`** | 9-item menu: `CAS Catalog`, `Variables (VARS)`, `Matrix Editor (SH+4)`, `List Editor (SH+7)`, `Plot f1..f4 (SYMB)`, `2D Math View`, `Modes (SH+HOME)`, `Clear History`, `Restart CAS` |
| **`F6: Plot`** | Same as physical **`PLOT`** key: non-destructively imports editor/selected expression to an empty plot slot |

#### Live `F3: F<>D` Preview Rules & Limits

> **[opt38 candidate](RELEASE_CANDIDATE.md#opt38): stable input.** With natural display on, evaluate `rref([sqrt(3),sqrt(2),1],[1,2,3])`. The input shows radicals immediately. Tapping `F3` switches just the answer, without turning the radicals back into `sqrt(...)`. The card reserves room for the taller answer, so the shorter one may have more white space. An input too wide or tall to fit stays linear in both views. Press `↑ → F4` for the 2D viewer and cycle Both, Result and Input with `F2`. Input alone has no `F<>D`. With natural display off, the card stays linear.

- **Display-only toggle (exact `ans` preserved)**: In `EXACT`, evaluate `1/3`, press `F3` for a decimal preview, and press again to restore the fraction; even with the decimal shown, `3*ans` yields exact `1`. No expression is rerun, and variables, `ans`, the draft, and saved history remain untouched. To change the default mode for future calculations, press `SHIFT + HOME` → `↓` → `←/→` → `F6` (`EXACT`/`DEC`). `CopyR` and `SHIFT + (` on an empty editor copy the displayed text (which may be rounded); use `ans` for the exact value. Submitting a new calculation or resetting CAS ends the preview; errors, cancellation, deleting the newest card, or reopening `Calc` never reactivate older cards. While busy, `ON` cancels.
- **Matrices, radicals & flat lists**:
  - *Matrix example*: Evaluate `inv([[1,2],[3,4]])` in `EXACT` to get `[[-2,1],[3/2,-1/2]]`; press `F3` to preview `[[-2,1],[1.5,-0.5]]` and press again to restore. Applies only to the **latest evaluated result** (including its full-screen `F4` result page); selecting `M1` or editing cells in the Matrix catalog is not an evaluation—return to Calc and evaluate `M1` or `inv(M1)` first.
  - *Radicals & lists*: Try `rref([sqrt(3),sqrt(2),1],[1,2,3])` in `EXACT` (nested matrix brackets also work); `F3` previews `[[1,0,-1.09403081017],[0,1,2.04701540508]]`, while the exact third column remains accessible via `ans[0,2]` and `ans[1,2]`. Flat real vectors/lists (e.g. `[1/3,sqrt(2)]`) support up to 24 items (`n=` in full-screen title). The checked radical path skips unsupported branches, extreme ranges, and severe cancellation; it is not arbitrary-precision arithmetic—keep `EXACT` for differences of nearly equal numbers.
- **Result size & adaptive precision**: Matrix slots remain `5×5`, while **evaluated results** may be up to `8×8` (each representation has its own 255-byte limit; `~` marks an approximation). Press `↑ → F4 → F2` to view the full page (the title shows shape and preview precision cap, e.g. `5x5 ~5 sig`; pan with arrows or jump edges with `SHIFT + arrow`). Significant digits scale with element count (also bounded by your selected precision, default 12, and total length; partial matrices are never substituted):

  | Matrix / list element count | ≤ 9 | ≤ 16 | ≤ 25 | ≤ 36 | ≤ 49 | ≤ 64 |
  | :--- | :---: | :---: | :---: | :---: | :---: | :---: |
  | **Max significant digits / cell** | 13 | 8 | 5 | 4 | 3 | 2 |

- **When no alternate is offered**: Simple fractions, radicals, `π`, and bounded integers/ratios qualify (all-integer results usually need no conversion). Sets, ragged nested lists, unbound symbols, complex values, range errors, excessive complexity, and oversized views may have no alternate. In `DEC`, only a genuine exact form saved during evaluation (e.g. `1/3`) can toggle back—rounded decimals (`0.75`) and mixed floating-point matrices are never reverse-engineered.
- **`Result too long - use ans` is not always a failure**: If `F3: preview; Ans kept` appears, evaluation completed but the original text is too wide. Press `F3` for the decimal preview and press again to restore the warning (history keeps the warning; previews are never saved to disk). If the draft remains, clear it with `ON/C` and use `ans[0,0]` to inspect elements. `CopyR` never pastes a truncated view over 191 bytes—use `ans` directly.

| Physical Key / Combo | Action |
| :--- | :--- |
| **`SYMB`** / **`PLOT`** / **`NUM`** | Switch `f1..f4` Symbolic Setup / Graph / Value Table (`VIEWS → Plot` does not import the draft; direct `PLOT` does) |
| **`SHIFT + SYMB`** / **`PLOT`** / **`NUM`** | Modes / Plot Window Setup / Table Setup |
| **`MATH`** / **`SHIFT + MATH`** | Searchable 125-command CAS Catalog (`F4`/`SHIFT+F4` page by 5, `SHIFT+↑/↓` first/last, `←/→` category, `F3` clear) / 10 CAS templates |
| **`VARS`** / **`SHIFT + VARS`** | Variable Manager / 24-item Special Chars grid (`:=`, `->`, `!=`, `<=`, `>=`, Greek letters) |
| **`SHIFT + 4`** / **`SHIFT + 7`** | 5×5 **Matrix Catalog/Editor** (`M1..M9`) / 24-item **List & Stats Catalog/Editor** (`L1..L9`) |
| **`SHIFT + (`** / **`SHIFT + )`** | Clipboard Copy / Paste (`SHIFT+(` on empty editor copies latest result) |
| **`SHIFT + 1`** / **`(-)`** / **`+`** / **`-`** | `:=` / `abs()` / `sum(,x,1,10)` / `\|_` |
| **`SHIFT + a b/c`** / **`SHIFT + ,`** | `*pi/180` / Free RAM toast |
| **`SHIFT + HOME`** / **`SHIFT + VIEWS`** (`SHIFT + 0`) | Modes & live LCD contrast / 2-page Keymap Help |

### 3.2 History & Full-Screen 2D Math Viewer

| View | Key / Combo | Action |
| :--- | :--- | :--- |
| **History** (`↑` from editor) | `←` / `→` (`SHIFT` larger step) | Pan input and result together (each stops at its own end) |
| | `↑` / `↓`; `SHIFT + ↑/↓` | Select entry; jump to oldest / newest entry |
| | `F1` / `F2` / `F3` | `CopyE` expression / `CopyR` result / live-only `F<>D` on latest entry (older cards unchanged) |
| | `F4`; `F5` / `BACKSPACE`; `F6` / `ON` | Full-screen 2D viewer; delete entry; return to editor |
| **Full-Screen 2D Viewer** (`F4` or `SHIFT+F4`) | Arrows (`SHIFT` jumps to edge) | Pan wide formulas or tall matrices |
| | `F1` / `ENTER`; `F2` | Insert result (`CopyR`), or expression on Input/error pages (`CopyE`); cycle `Both / Res / In` (softkey labels next page) |
| | `F3`; `F4` / `F5`; `F6` / `VIEWS` | `F<>D` on latest live result with alternate only (not on Input page); `<Prev` / `Next>`; return to viewed card (or draft if opened via `SHIFT+F4`) |

- **Infinity and long formulas**: For positive infinity use `oo` (two lowercase letters o), for negative infinity use `-oo`. For example, `int(1/(1+x^2),x,-oo,oo)` returns π in EXACT. To see both bounds, press `↑ → F4` and use `F2` to switch from Both to Result to Input. In natural display, `oo`, `inf`, and `infinity` use the same seven-column ∞ glyph; a leading sign is separate. This is a display convention, not a rewrite of Giac values. A wide formula can still be partially outside the viewport: use `SHIFT + ←/→` to inspect either end.
- **History persistence & recovery**: Up to 20 entries are written on clean exit from `Calc` (`/calc_history.txt` and `.bak`). If `History read failed - session only` (`HIST!`) appears, new entries live only for the current session and existing files stay untouched; back up both files before attempting recovery.

### 3.3 Matrix / List Catalogs (`M1..M9` / `L1..L9`) & Statistics

Open via `SHIFT + 4` (Matrix), `SHIFT + 7` (List), or `VIEWS → 5/6`. `Empty` denotes an unused slot; `Other` denotes an incompatible type or shape. Stock `M0`/`L0` and transfers are outside this catalog.

| Context | Key / Combo | Action |
| :--- | :--- | :--- |
| **Catalog** | `1`–`9` or arrows + `ENTER`/`F1` | Open slot in editor |
| | `F2` / `BACKSPACE` | Clear selected slot (`F5`/`ENTER` confirm, `F6` cancel) |
| | `F3` / `F4` / `F5` | Cycle operation (e.g. `det`, `rref`, `mean`) / insert reference / evaluate (e.g. `det(M1)`, `mean(L8)`) |
| | `NUM` (List catalog) | Open **List Statistics** for highlighted list X |
| **Matrix Editor** (1–5) | `F1` / `F2` (`SHIFT` shrinks) | Add / remove row or column (blank cells count as `0`) |
| **List Editor** (up to 24) | `F1` / `SHIFT+F1` / `F2`; `←`/`→` | Append / insert before cursor / delete row; jump 5 rows |
| **Shared Editor Keys** | `ENTER`; `SHIFT + ↑/↓`; `SHIFT + BACKSPACE` | Advance cell; jump to first / last row; clear cell |
| | `F5`; `F4`; `SHIFT + F5`; `F6` | Save; insert reference (`S+Ins` saves first); evaluate (`S+Eval` saves first); back (asks before discarding changes) |
| **List Statistics & Plots** | `1`–`9` / `F5` | Pick equal-length partner Y / cycle equal-length partners |
| | `F1` / `F2`; press same key again or `NUM` | View X / Y summary (n, mean, pop/sample SD, min/max); toggle **5-Number Summary & Boxplot** |
| | `F3`; `F4`; `F6` | Least-squares fit & Pearson `r`; scatter + fit line (`←/→` trace original row order, `↑/↓` first/last row); return (no history/Ans write) |

- **Limits & blank-row handling**: Limits are 25 bytes per cell and 431 printed bytes per evaluated slot (including brackets and separators); failed saves preserve the draft, and unsaved drafts do not survive shutdown. Trailing blank list rows are ignored; **if a blank precedes data**, Save/Insert/Evaluate stops at the first gap (`ENTER`/`F6` returns to fill it, while a separate `F5 Omit` removes all gaps and shifts later values up—check paired lists, as the other column does not shift).
- **Statistics & boxplot definitions**: Statistics are numerical approximations; undefined metrics display `n/a`. Example: `L1=[1,2,3]`, `L2=[5,7,9]` → highlight `L1`, press `NUM → 2` for slope `2` and intercept `3`. For boxplots, `Q1`/`Q3` use 1-based sorted ranks `ceil(n/4)` and `ceil(3n/4)`, even-`n` median averages the middle pair, and whiskers reach both extremes (including outliers); `[1,2,3,4]` yields `1, 1, 2.5, 3, 4` (unlike default Giac `median`, which returns `2`).

### 3.4 4-Curve 2D Plotter (`SYMB` / `PLOT` / `NUM`) & 9-Action Analysis

Draws up to 4 solid 2 px 16-level grayscale curves (`f1..f4`: shades `0 / 68 / 119 / 153`) for explicit `y=f(x)` and implicit equations `F(x,y)=G(x,y)` on a default `1:1` square window. Pressing `PLOT` from `Calc` reuses a matching curve or empty slot; if all 4 slots are full, `SYMB` opens without overwriting. Enable at least one curve when all are off. Invalid setup forms remain open for correction.

| View | Key / Combo | Action |
| :--- | :--- | :--- |
| **`SYMB`** | `↑/↓`; `ENTER` / `F1` or direct typing | Select `f1..f4`; inline edit (`F3` inserts `y`, `F4` inserts `=`) |
| | `F2`; `F3` / `BACKSPACE`; `F4`; `F5` / `PLOT` | Enable/disable slot; clear slot; Window Setup; draw plot |
| **`PLOT`** | `F1`; `←/→` (`SHIFT` 10 cols); `↑/↓` | Toggle `Trace` / `Pan`; trace or pan; in `Trace`, `↑/↓` cycles enabled curves & visible implicit branches top-to-bottom (reversible; still pans if only one point), `1`–`4` jumps to `f1..f4` |
| | `F2` / `+`; `F3` / `-`; `F4`; `BACKSPACE` | Zoom In; Zoom Out; merged explicit `Auto Y` ↔ `1:1`; reset default `1:1` window |
| | **`0`**; **`6`** (or `MATH → 6`) | **Pin `x`**: jump to `x=0` or enter any `x` (works in `Pan` too; returning to anchor, switching curves, Trace zoom, and `NUM` keep the exact abscissa; horizontal Pan, Pan zoom, or reopening releases it) |
| | **`5`** | **Live slope `d/dx`**: binary64 chain-rule derivative on compiled explicit curves (e.g. `x+10^15` gives `1` at `0`); crosshair stays on `f(x)`; unsupported/corner/unstable shows `undef`; press `5` again for `y` (use `MATH → 5` for slow Giac curves) |
| | **`9`** (or `MATH → 9`) | **Signed integral** (explicit curves): defaults to visible x-interval; `↑/↓` picks From/To, `F1` clears, `F2` uses Trace `x`, `F3` sets `0..1`, `F4` swaps bounds, `F5`/`ENTER` estimates (`ON`/`F6` cancels, `F6` returns, no `Ans` change) |
| | `MATH` / `SHIFT + F4` | **9-Action Plot Analysis**: `1 Root`, `2 Minimum`, `3 Maximum`, `4 Intersect` (active + next enabled curve, ≥1 explicit), `5 Slope dy/dx`, `6 Jump x`, `7 Window Setup`, `8 Value Table (NUM)`, `9 Signed integral` |
| | `F5` / `SYMB`; `NUM`; `SHIFT + PLOT` | Back to `SYMB`; open Value Table; Window Setup |
| **`NUM`** | `↑/↓`; `F1` / `F2`; `F3`; `←/→` or `F4` | Scroll rows; page; jump to `x=0`; change step (`SHIFT+NUM` manual start/step) |
| | `1`–`4`; `F5` | Select curve; cycle columns when >2 curves are active |
| | **`NUM`** (press again in table) | **Single-row full readout**: shows current `x`, step, and all enabled curves (up to 17 significant digits, not extra precision); `↑/↓` steps rows, `NUM`/`F6` returns to grid |
| | `ENTER` / `PLOT`; `F6` | Trace first row in `PLOT` (pans only if outside window); back without moving Trace |

- **Analysis, branch & integral notes**:
  - `MATH → 2/3` finds sampled min/max on the visible x-interval including endpoints. Example: `max((x-0.123)^2, x-0.25)` gives minimum at `x≈0.123` and `MATH → 6` (`0.25`) → `MATH → 5` gives slope `≈0.254`. Cancel slow curves with `ON/C`; finite grids can miss narrow peaks or unsampled gaps.
  - Branch order example: with sine in `f1` and a unit circle in `f2` near `x=0`, `↑` from `f1` enters the lower semicircle and `↓` returns to `f1`.
  - Signed integral (`9`) supports screened explicit RPN programs (constants, `x`, arithmetic, literal integer powers 1–8, `abs`, `sqrt`, `sin`/`cos`, `ln`/`log10`, `exp`). Example: `x² → PLOT → 9 → F3 → ENTER` gives `~ 0.33333333` (negative when reversed). Not unsigned area, a principal value, or a proof; poles, narrow peaks, oscillation, cancellation, or unsupported operators may be refused—use `int(expr,x,a,b)` in `Calc` for general cases.
  - `NUM` markers: `~` marks interpolation or implicit estimate, `eq` marks an implicit curve, `--` marks out-of-range. When absolute coordinates do not fit, the header displays `Base` and column 1 shows `x - Base` (e.g. `10¹⁵` with step `0.5` shows `0, 0.5, 1...`).

---

<a id="python"></a>

## 4. MicroPython

### 4.1 Try Python without a computer (RAM-only Scratchpad)

Press `HOME` → `2` → `SYMB` to open the **RAM-only scratchpad**. Press `F4` → `ENTER` to insert `print()`, type `2`, press the square key, and press `F5` to see `4`. From results, `F1` returns to the editor and jumps to the failing line when the VM supplies one. In any source preview, `F1 Edit` or `SYMB` copies the snapshot into RAM without modifying the file.

- Cap: **1,024 bytes** of printable ASCII and line breaks. When copying a file, UTF-8 BOM is excluded, but the cap applies to raw bytes before `CRLF`/`CR` → `LF` conversion. Scripts containing tabs or non-ASCII bytes can still be previewed and run, not edited.
- **Nothing is saved to disk; confirming exit, auto power-off, or power loss discards the draft.** Edit persistent programs on a computer and copy them over.

### 4.2 Copy a program from your computer and run it

1. Save a script on your PC (e.g. [hello.py](examples/python/hello.py)) as UTF-8 with a short ASCII name. File limit: **8 KiB** (including optional BOM; CRLF allowed; empty files and embedded NULs rejected).
2. **Hold `F2` at boot** for USB MSC data drive mode and copy `.py` files to the root (do not use `F3` EDB maintenance). **Eject on your PC first, then press `VIEWS` on the calculator.** No desktop Python or serial driver is needed.
3. On the launcher press `2` for `Python` (the built-in Math demo works without a disk): `ENTER` previews only; `F5` runs or repeats the loaded snapshot. The quick list scans up to 512 root entries and shows up to 24 ASCII `.py` names (≤63 bytes); use `F2 → Files` for subfolders, longer names, or more files.

```python
import math

print("Hello, HP 39gII!")
print("sqrt(2) =", math.sqrt(2))
for i in range(1, 6):
    print(i, i * i)
```

- **Interactive `input()`**: Copy [scale.py](examples/python/scale.py), press `F5`, and enter `34` then `-1.25e1` (`ENTER` after each) to get `Total: -425.0`. `input()` returns a string (empty line allowed, up to 64 ASCII chars) and echoes input (do not enter secrets). Wait time pauses the 30-second execution budget, not idle power-off.
- **Plot script data (`show_data()`)**: Run the built-in demo via `HOME → 2 → F5`, press `F4 Data` for the scatter plot, and press `F3` for `y=2x+3` (or copy [fit.py](examples/python/fit.py)). `show_data(x)` shows 1-column stats; `show_data(x, y)` shows a paired plot/fit/boxplot. Pass equal-length lists or tuples of 1–24 finite floats or integers with `abs(i) < 2**53`. Only the last valid snapshot of a successful run is shown; no `L` slots, `Ans`, or disk state are modified.

### 4.3 MicroPython Keybindings & Runtime Limits

| Screen | Key / Combo | Action |
| :--- | :--- | :--- |
| **Library** | `↑/↓`; `←/→`; `ENTER` / `F1`; `F5` | Select / page; preview source; run directly |
| | `SYMB` / `SHIFT + F1`; `F2`; `F3`; `F4` | New RAM scratchpad; open `Files`; rescan preserving name; transfer help |
| **Source / Result** | `↑/↓` / `←/→`; `F2` / `F3` | Scroll / page; jump to top / end |
| | `F1`; `F4`; `F5`; `F6` / `ON` | Edit source (or `Locate`/`Fix` error line / back to source); `Data` when available (else Help); run / rerun; back |
| **Scratchpad (`Editor`)** | `F1` / `ALPHA`; `F2` / `SHIFT+F2`; `F3` / `F4` | Cycle `123`/`abc`/`ABC`; 1 space / 4 spaces; symbols / templates |
| | `ENTER`; `SHIFT + arrows`; `SHIFT + BS`; `VIEWS` | New line keeping indent (+4 spaces after `:`); line / document ends; clear (`F5` confirm, `F6` keep); help |
| **Running / `input()`** | `ON` / `F6`; `HOME` / `APPS` | Request stop immediately; stop, reclaim worker, then switch |
| | `F1`/`ALPHA`, `F2`, `F3`, `F4`, `ENTER`/`F5`, `SHIFT+BS` | `input()` charset cycle, space, `e`, EOF on empty line, send, clear (`←/→` move, `↑/↓` ends) |
| **Data View** | `F1` / `F2` (press again for boxplot); `F3`; `F4`; `F5`; `F6` | Select X/Y; linear fit; scatter; rerun script; back to output |

- **Runtime limits**: Built-in [MicroPython 1.28.0](System/third_party/micropython/vendor/LICENSE) (MIT; double precision, `math`, big integers, GC) with no REPL, script filesystem I/O, or package installs. Each run starts a fresh VM and keeps the last 64 `print()` rows. Compilation shares the **24 KiB GC arena** (even short scripts can raise `MemoryError`). Limits of **30 seconds** or **1,000,000 checkpoints** are cooperative (a single C operation can delay cancellation; not a security sandbox—run trusted code only).

---

<a id="limits"></a>

## 5. Precision, Limits & Storage Recovery

| Resource | Limit / Rule |
| :--- | :--- |
| **Variable payload** | `12 KiB` total (`/calc_vars.txt` and `.bak` alternating) |
| **Ordinary variables** | Up to `24` bindings sharing `4 KiB`; values over `96` printed bytes or overly complex values are skipped; `VARS` truncates names `>23` bytes with ellipsis and blocks insert/delete on shortened rows |
| **Matrix / List slots** | `18` dedicated slots (`M1..M9`, `L1..L9`), up to `25` bytes/cell and `431` printed bytes/slot |
| **History / Editor** | Up to `20` history entries (`255` bytes/result); Calc editor holds `191` bytes (oversized copy leaves input unchanged; use `ans`) |

- **`VARS!` & `HIST!` protection**: If a direct CAS assignment makes a Matrix/List slot too large to serialize, commit fails rather than skipping the slot and overwriting the backup—simplify or clear it first. `VARS!` indicates a failed restore and blocks variable writes for the session rather than showing an empty catalog; inspect storage, exit via `HOME`, and reopen with `APPS`. Restore only trusted backups (Giac evaluates saved expressions). `HIST!` keeps new history session-only while protecting existing history files; variable and history files are independent. Ordinary decimal cells keep extra precision beyond Calc's rounded display (inspect in the cell editor); digits already rounded in older snapshots cannot be recovered.
- **Quick sum & summation limits**: Press `SHIFT + +` or `F2 → 7` for `sum(,x,1,10)` with the cursor in the summand; `X,T,Φ,n → ENTER` gives `55` (add square for `385`). `MATH` templates for `sum`, `product`, and `seq` also use `x` (manual `k` still works; `i` is the imaginary unit; bounds are editable numbers). There is no single ceiling: `sum(x^2,x,1,1000000)` returns exact `333333833333500000`; in `DEC`, real sums of `sin(x)`, `cos(x)`, `sqrt(x)`, `1/x`, and `1/x^2` over consecutive increasing integers stream up to `10,000` terms (interruptible with `ON/C`); other forms use Giac and `EXACT` never silently switches to `DEC`.
- **Display digits & scientific notation**: `SHIFT + HOME → ↑` chooses significant digits (CAS default `12`, or force `6`/`9`/`12`/`13`), and another `↑` toggles `Auto`/`SCI` (`←/→` changes, `F6` closes). Saved preferences affect new scalar decimals and `F<>D` decimal previews only (including matrices; the original `DEC` matrix follows Giac formatting)—not `ans`, stored values, plots, or prior history. `1e-309` is visible (subnormals lose precision); use `EXACT` `10^(-400)` instead of out-of-range `1e-400`. Extra display digits do not enable arbitrary-precision floating-point arithmetic.
- **Integer bases**: `integer_format(2)`, `integer_format(8)`, or `integer_format(16)` switches output base (`integer_format(10)` restores decimal); input accepts `0b`, `0o`, and `0x`. Prefixed 32-bit words use two's complement (`0xFFFFFFFF` = `-1`), so ambiguous magnitudes `2147483648…4294967295` stay decimal. M/L cells and snapshots prefer decimal (a shorter explicit `0x` literal may be used when needed). Legacy ambiguous leading-zero integers overflowing signed 64-bit octal trigger `VARS!` and protect the file in place; see [recovery notes](HANDOFF.md#integer-recovery).
