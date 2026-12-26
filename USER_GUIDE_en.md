# ExistOS for HP 39gII `v4.5 Datum` User Guide

[简体中文](USER_GUIDE.md) · [v4.5 Release Notes](RELEASE_NOTES.md) · [Natural Input Guide](docs/NATURAL_INPUT.en.md) · [Installation & Build](README_en.md) · [Validation Ledger](docs/DEVICE_VALIDATION.md)

> **Version & verification status**: This guide matches **`v4.5 Datum`** (bilingual **English / Simplified Chinese** System UI, English by default; corresponding to **`existos-datum-r11`**, **offline dual-toolchain gates passed, physical HP 39gII hardware verification pending**; USB charging OFF by default).

Press sequences separated by `→` in order; `F1`–`F6` follow the shared 6-cell `UI_SoftBar` at the bottom of the screen (a short underline marks the current tab or mode, not a one-shot command; dynamic `SHIFT` layers darken the top border).

## `v4.5` (R11) Quick Reference

- **2D Layer Revolution (Solo vs. Overlay)**: Factory `SYMB` starts empty (no `sin(x)` pollution). In `Calc`, **`PLOT`** = **Solo** (hides others non-destructively and resets/fits the window); **`SHIFT + PLOT`** = **Overlay**; in `SYMB`, **`SHIFT + F2`** solos the selection and **`SHIFT + F4`** freezes up to 24 valid data pairs as an independent snapshot (up to 16 mixed objects, tag `07` persistence migrating tag `02`).
- **FFT Amplitude Spectrum (`Apps 4 → F3 → 5`)**: 8/16/32/64/128/256 uniformly spaced real samples (rectangular window, no zero padding). `F1` peak, `F2` DC toggle, `F3` send frequency to Calc, `F5` send amplitude, `F4` non-overwriting CSV export.
- **Control Response Export (`Apps 7 → 1 → F5`)**: From Bode, Nyquist, or Step plots, **`SHIFT + F1`** sends to an empty Data sheet and **`SHIFT + F2`** exports non-overwriting `/BODE*.CSV`, `/NYQ*.CSV`, or `/STEP*.CSV` (61 rows with units & model coefficients).
- **`MATH` `abc` / `123` Contract**: Default `abc` mode searches names/pinyin with no misleading row badges (16 px wider signatures); **`SHIFT + 1..5`** moves focus; **`ALPHA`** toggles true numbered `123` mode (`1–5` select visible rows, `ENTER` inserts).
- **Dynamic Parameter Slider & Python Science Bridge**: Slider supports `0.1x / 1x / 10x` step scaling and live extremum/root tracking; Python exposes native `fit`, `fft`, `roots`, `croot`, `send_calc`, `matrix_get`, and `matrix_set`.
- **UI & Chinese Fixes**: `"ExistOS"` top-bar branding, unified gray desktop badges, 15 native `6×12` Greek glyphs in `SHIFT + VARS`, localized `弧度/角度` & 3D labels, persistent `A B [VIEWS]` during `BUSY.`, and `UILang.h`/`CalcPlotCanvas.cpp`/`WorkbenchRef.cpp` UTF-8 marker fixes.

## Previous `v4.3` Reference

- **`v4.3` RTC shutdown hardening & Natural editing unification (R8 + R9)**:
  - **RTC anti-spurious-restart hardening (`OSLoader.sb`)**: Extends `OFFPOL` with `ALARM_WAKE` (`0x30096`), clears `WATCHDOGEN` if set, removes the slow-copy `READ_LATE` bypass, refreshes the analog master and verifies `OFFPOL` clear up to twice on failed/busy RTC (plus `STALE` best-effort fallback when `NEW_REGS == 0`, 0 µs / 0 writes on healthy clocks), and raises `ON` key-release debounce to ~25 ms.
  - **Natural Input backspace & navigation (`ExistOS.sys`)**: Only invisible 2D template scaffolding is protected on Backspace—visible commas and brackets in matrices (`[[1,2],[3,4]]`), lists, sets, ordinary functions (`gcd`, `round`, `solve`), literal overloads (`abs([1,2])`, `root(-8,3)`), depth ≥ 5 fallbacks, strings, and 2-row equations now delete cleanly, and Left/Right arrows no longer skip visible `(` in literal `abs(...)`/`sqrt(...)` overloads.
- **`v4.2` Shutdown reliability, RTC availability & unified Datum dialogs**:
  - **Safe shutdown, low-battery cold boot & LCD flush protection (paired `OSLoader.sb` + `ExistOS.sys`)**: Caps cold-boot `VDDD` at `1375 mV` until after the first UI frame (`EVT_UI_READY`), detects rested/high-ESR battery sag (`ΔV >= 64 mV`), throttles CPU before drawing only the centered shutdown modal (zero full-screen white surge), throttles large `>= 16`-row LCDIF flushes on weak/high-ESR batteries (zero overhead on healthy cells / USB 5V), uses atomic `waitIRQ`, byte-only `HW_CLKCTRL_FRAC`, bounded LLAPI/FTL/MTD/LCDIF timeouts, and up to 4 hardware power-cut retries with safe rollback (`Power cut failed.`, `Unplug USB and retry.`, `Release ON, then try again.`, `Final sync failed.`, etc.) — plus **`ON + F3`** direct Loader shutdown fallback.
  - **RTC availability & session clock (`~HH:MM`)**: Async non-blocking RTC boot; stale/stopped clocks never veto `SHIFT + ON` power-off or reboot; after ~3.5 s without advancing seconds, top bars provide a `~HH:MM` session clock editable in `F5 Set → Clock` without writing to a failing RTC; low-battery and idle Auto Off run on the monotonic system tick.
  - **Datum dialog & locale unification**: `MATH` and `SHIFT + F6` share the 5-row + footer template; `SHIFT + VARS` (`Sym` / `Unit`) expands to **6×5 = 30 items per page**; Python, stats, Files, and 3D dialogs/errors are localized end-to-end while preserving user code, filenames, and raw tracebacks.
- **`v4.1` Natural auto-height, fraction recall & Plot polish**: Ordinary Natural expressions stay at `36 px` (history visible), automatically growing to `82 px` / `97 px` and scrolling with the caret for nested formulas (`SHIFT + F4` toggles pin/auto-fit). History **`F2`** pastes simple exact fractions (`1/2`, `sqrt(2)/2`) as native stacked fractions. Parametric/Polar plots follow Chinese/English UI language, both `F3` and `F5` zoom at box corner 2, `SYMB` after Param→Polar focuses `R(t)`, and `DEG` negative radius `R(t)=-2, t=45°` yields `(-√2,-√2)`. `OSLoader` shows a horizontal USB-A plug silhouette in `USB EDB Maintenance`.

- **Change the display language (English / Simplified Chinese)**: On the launcher press `F5` (`Set`), move to the last row **Language / 语言**, and press `ENTER`. To restore English without reading the labels, press **`HOME → F5 → SHIFT → 0`**. Inside `Calc`, use **`SHIFT → HOME → F3 System → Language → ENTER → F6`** to switch live without leaving your draft. Loader startup and USB recovery remain English.
- **Natural Input & Auto Solve**: In `Calc`, open **`SHIFT → HOME → F2 Input`** and set **Layout** to **Natural**. `a b/c` builds stacked fractions, `SHIFT + x²` inserts roots, top-level equations (e.g. `2x+3=7`) solve directly on `ENTER`, and **`F5 Menu → F4 Eq opts → Add second equation`** adds row 2 (`F6` stays `Plot`). See the [Natural Input guide & practice](docs/NATURAL_INPUT.en.md).
- **Search `MATH` (339 entries)**: Type a command name or contiguous Chinese pinyin initials (≥2 letters) directly without `ALPHA`. Mid-name fragments appear after existing hits (e.g. `ls` → `det`, `lmc` → `lname`, `ljgl` → 14 CDFs). Use `←/→` for categories, `F3` to clear, and `ENTER`/`F5` to insert. Adds 27 entries over `v3.7` (312); `fourier_an/bn/cn` use `(,x,,)` empty slots, and `VIEWS` jumps out of a filled generated list in `zip([],[])` into the second empty `[]`.
- **Complete a draft (`SHIFT + F6`, unified templates with `MATH`)**: Type a command prefix (such as `ni`, `normal_c`, or `tr`), leave the cursor at the end of the name, and press `SHIFT + F6`. Prefixed completion searches all **339 `MATH` command names** case-insensitively and inserts the **exact same template, default arguments, bracket layers, initial caret, and undo mark as `MATH`** (e.g. `normal_cdf(0,1,)` lands in arg 3; existing parentheses and arguments are preserved). An empty prefix retains 43 curated examples (`SH F5` appears only for entries with an example). `F3` switches to variables (case-sensitive).
- **Next field and dual drafts**: In inline `Calc` or `SYMB` editing, **`VIEWS`** jumps to the next argument (empty slots first in Natural mode). In `Calc`, **`SHIFT + VIEWS`** swaps between RAM-only **A/B drafts** with independent carets, content, and selections (shared `Ans`, history, clipboard, and settings; exit prompts before discarding the hidden draft). **`SHIFT + 0`** opens `Calc` keymap help.
- **Insert `x` from `NUM`**: Highlight a row in `NUM` and press **`VARS`** (`Insert X`) to insert that row's `x` at the existing `Calc` cursor without altering the clipboard or evaluating (unavailable while `Wrap` is active).
- **Chinese TXT preview**: Core CJK glyphs are built into `System` (no pack needed for Chinese menus). To test UTF-8 preview, copy [tools/viewer-font/DEMO.TXT](tools/viewer-font/DEMO.TXT) to the drive root and open it in `Files`; optional extended glyphs can be generated with [tools/viewer-font/generate.py](tools/viewer-font/generate.py) as **`/DATUM12.FNT`** in the root. Missing or corrupt packs fall back safely without altering filenames or program output.
- **Delete confirmation in `Files`**: Select the item, press Backspace, check its object type and name in the dialog, then press **`ENTER`** to delete or **`F6`/`ON`** to cancel.

> **UI & Navigation Highlights**: The [Datum grayscale UI](docs/UI_DESIGN.md) uses an unboxed light header for persistent modes, a light gray background and short left bar for any browse focus, with single-cell/two-digit outlines reserved for editing, and clean gray-shaded `Wrap` selections. In `Modes` and CAS/Func templates, **SHIFT + ↑/↓** jumps to the first/last row. In `VARS`, **←/→** pages by five and **F4 / BS** displays the full name before confirming delete. In the `Files` text viewer, **→** advances a page and **←** exits.
>
> **[`MATH` catalog & unit notes](docs/MATH_RELEASE.md)**: `v4.0` holds **339 entries** (+27 vs `v3.7`; linked audit covers `v3.6 R3` probability bounds). `taylor(exp(x),x=0,5)` explicitly selects the center; `_ton` means 2,000 lb and `_tonUK` means 2,240 lb; use the Frequency tool for `rad/s ↔ Hz` since MKSA treats radians as dimensionless.

- [Quick start](#quick-start) · [v4.0 / v3.7 / v3.6 Highlights](#v36-highlights) · [Feature Walkthrough Checks](#candidate-checks)
- [1. Global 49-Key Conventions & Boot Shortcuts](#keys)
- [2. Launcher, 3D Plot & Desktop Pages (incl. Files Manager)](#launcher)
- [3. Study Lab (`Apps 4–9` / `SHIFT + F5`)](#study-lab)
- [4. Native `Calc`, Command Completion, Data Pipeline, t-Test & 2D Plotting](#calc)
- [5. MicroPython & Code Lens](#python)
- [6. Precision, Math Boundaries, Limits & Storage Recovery](#limits)

- **Task links**: [Manage files](#files-workflows) · [Copy and paste](#clipboard) · [Wrap a selection](#wrap) · [History and rollback](#history-storage) · [Import and fit data](#workflow-data) · [USB backup](#usb-archive) · [Troubleshooting](#troubleshooting)

---

<a id="quick-start"></a>

## Quick start

For your first calculation, press the physical `APPS` key to open Calc. For programs, files or settings, press `HOME` to reach the `Apps` launcher. If Calc opens as soon as you switch on, `Auto Start` is set to `Calc`. Hold `HOME` or `VIEWS` when starting up to skip it once, or set it to `Off` in [Set](#settings-recovery).

1. **Calculate something.** On the empty Calc line, type `1 ÷ 3` and press `ENTER`. In `EXACT`, the result is `1/3`; press `F3 F<>D` for a temporary decimal and again to switch back. Even with the decimal showing, `3 ×` → `SHIFT+ENTER` (inserts `ans`) → `ENTER` gives exactly 1. To change how future calculations evaluate, use `SHIFT+HOME` → `↓` → left/right for `EXACT`/ `DEC` → `F6`, not F3.
2. **Recall a result.** From the empty Calc line, press `↑`, then use up/down to choose a history card. Press `SHIFT+(` to copy its successful result, `F6` to go back, and `SHIFT+)` to paste at the cursor. Check the line before pressing `ENTER`. In history **F5/BS deletes the card**; it does not close the view. See [history and rollback](#history-storage).
3. **Graph it and read values.** Enter `x^2` on a blank Calc line with `x` unassigned (the physical `X,T,Φ,n` key then the square key). Press the physical `PLOT` key to send the draft to a curve, `0` to trace at `x=0`, and `NUM` for the table. To view an existing plot without sending the draft, use `SYMB → PLOT`; while a Wrap range is active, use `SHIFT+PLOT` and then `APPS` to resume the range. [Graph, table and fit walkthrough](#workflow-data)
4. **Try another app.** `HOME → 2` opens Python (`ENTER` previews, `F5` runs); `HOME → 3` opens 3D Plot; `HOME → F2` opens Files; `HOME → 4` opens Study Lab. Press `0` on Apps for in-device key help. Use the [F2 user drive at startup](#usb-archive), not the F3 maintenance volume, to copy scripts from a computer.
5. **Leave normally.** For a matrix or list draft, press `F5` and wait for the save before leaving. Calc history and eligible variables save on normal exit. To power off, press `SHIFT+ON`, release ON, and wait. Removing batteries is not a substitute. The Python Scratchpad is not written to disk on exit.

<a id="v36-highlights"></a>
<a id="v35-highlights"></a>

### `v4.0` / `v3.7` / `v3.6` Highlights & Boundaries

- **`v4.0 Datum` Bilingual UI, Natural Input, 339 `MATH` & Unified-Template Completion**: Compared with `v3.7` / `v3.7.1`, adds live English / Simplified Chinese switching (English default; optional `/DATUM12.FNT` extension pack for UTF-8 TXT preview); `Calc` Natural Input (stacked fractions, roots, slot navigation) & Auto Solve (`F5 → F4 → 4` adds row 2); **339-entry `MATH` (+27)** with contiguous mid-name pinyin-initial search; **`SHIFT + F6`** prefix completion across all 339 command names sharing exact templates/defaults/caret with `MATH` (`normal_cdf(0,1,)`, `zip([],[])` `VIEWS` jump, `fourier_an/bn/cn` `(,x,,)`); **`VIEWS`** next-field jump, **`SHIFT + VIEWS`** RAM-only A/B dual drafts, **`NUM → VARS`** insert X, and `Files` delete confirmation.

- **`v3.7` Clock UI Fix, Non-Resetting `LATE_COPY` RTC Recovery & System/Loader Speedups**: Unavailable RTC timestamps (`UINT32_MAX`) now display `--:--` consistently across Apps, Calc, and Study Lab instead of bogus `06:28`; `F5 Clock` repaints from a single sampled `cur_sec` to avoid partial split-read dashes; `OSLoader` replaces `SFTRST` digital reset with non-resetting `LATE_COPY` recovery (preserving hardware `MILLISECONDS`), enables bit-7 read-only `SECONDS` availability while unrelated `P0` writes settle, reports `SUPPRESS_COPY2ANALOG` as `RTC:BUSY` in `F6`, widens the manual power-off sync budget to 300 ms, and bundles `v3.6.1` CAS/2D/3D/Files/VROM optimizations alongside `pager-next` (32 KiB idle VRAM shadow reuse, user-mode L2 ABT hit, 132 B word-aligned MTD copy).

- **`Datum` Grayscale UI, Launcher Shortcuts & Keycap Copy/Paste**: Light unboxed header with clean focus bars; `Apps` adds **`SHIFT + 7 / 4 / 1 / 0`** for List / Matrix / Python / Files; context-sensitive **`SHIFT + (` / `SHIFT + )`** works across Calc editor, Wrap selection, selected Calc history results, Study Lab (Units, Constants, Solver, Probability, Algebra), `NUM` tables (`[x,y]`), List stats/cells, and the `Files` path clipboard.
- **64-Entry Expanded Calc History, In-App `Files` Manager & Dual-Slot Config Recovery**: Compact 8,960 B circular history pool stores up to **64 short entries** (automatically switching to dual-slot CRC `/history5.txt/.bak` past 20 entries); `Files` adds `VARS → 1–6` (Rename, Copy, Cut, Paste, New folder, New file) with safe collision protection, a 128 B bookmark text viewer, and Python subfolder return; dual-slot settings (`/existos_config.json`/`.bak`) protect newer unreadable slots on transient boot faults and merge edits safely on recovery.
- **339-Entry Searchable `MATH` Catalog, Native Units & Math Fixes**: `MATH` opens with `fsolve`, `linsolve`, `inv`, `gcd`, `mean` and integrates 91 verified Giac unit tags (`Study Lab → Units` & `SHIFT + VARS → F2 Unit`); fixes `uniform_cdf`/`exponential_cdf` domains, negative binomial exact quantiles, Weibull right-limits, high-offset linear-fit intercepts, faster one-sample t-test 95% intervals, plus `tan` multiple-angle solves, 2–8×8 matrix acceleration, and symmetric pole rejection.
- **Unified 49-Key Ergonomics & Data Pipeline**: Shared `UI_SoftBar` (follow the current action labels) across Desktop, Calc, 3D, Python, and Lab; end-to-end `NUM` → List/Matrix → Stats/t-Test → Study Lab transfers; fixed `UI_Resume` blank screens and one-shot desktop `SHIFT`.

<a id="candidate-checks"></a>

### Feature walkthrough checks: nesting, sums, field selection & radicals

Use these quick examples to try out Calc's editing and CAS behavior. Press `APPS` for Calc, starting with an empty editor, `EXACT`, and ALPHA off with the default Lock preference (skip examples that use an already-assigned `x` or `m`). Spaces separate keys; arrows are physical keys; `S+` means press SHIFT first, `A` is ALPHA, `X` is `X,T,Φ,n`, `BS` is Backspace, and `(-)` is negation (not subtraction).

1. **Nested brackets**: `( 1 + 2 3 ← ← ( 4 + 5 → × ENTER` submits `(1+(4+5)*23)` and gives **208** (the inner pair never consumes an outer closing bracket).
2. **Symbolic upper bound**: `S++ 2 ^ X S+↓ S+↓ 1 S+↓ A ) A A ENTER` submits `sum(2^x,x,1,m)` and gives `2^(m+1)-2` (`A )` enters `m`; press `A` twice more to exit letter lock; exact geometric sums also support bounds of the form `m ± small integer`).
3. **Negative bounds**: Press `X ENTER` to confirm `x`, then `S++ S+ENTER S+↓ S+↓ (-) 2 S+↓ (-) 1 ENTER` to evaluate `sum(ans,x,-2,-1)` → **−3**.
4. **Whole field selection**: `S+5 2 , 1 6 , 9 S+↑ ← ←` leaves `[2,|16,9]` (`|` marks the caret). Press `S+F1`, then `,` at `Comma:Arg`, then `F4 ENTER` to wrap only `16` in a square root, giving `[2,4,9]`. Use `,` at either field edge before extending a selection; arrows keep their usual movement; cancel with `ON/C` or `F6`.
5. **Leading minus sign & clipboard**: With natural display, `Auto`, and 12 digits, evaluate `rref([sqrt(3),sqrt(2),1],[1,2,3])`, then press `F3 ↑ F2 ← S+↑ ← S+F1 , S+( ON/C S+) ENTER` to copy and paste **−1.09403081017** (`F3` changes only the display; use `ans[0,2]` for the exact entry).
6. **Conjugate radical products**: In `EXACT`, `simplify(sqrt(2+sqrt(2))*sqrt(2-sqrt(2)))` → `sqrt(2)`. If `normal` reports a long result and keeps `Ans`, try `ratnormal(ans)` to recover a shorter exact form.

For the full recurrence, sum, and cancellation checks, see the [HP39gII hardware acceptance checklist](docs/DEVICE_VALIDATION.md#checklists) (Chinese).

<a id="atan-checks"></a>

### Substituting into an inverse tangent

In Calc, select `EXACT` and leave `x` unbound. Enter `atan((1+x)/(1-x))`, then `subst(ans,x,0)`. Expect `π/4` in `RAD` or `45` in `DEG`. Re-enter the first expression before each new substitution, since a successful calculation replaces `Ans`.

- `subst(ans,x,1)` gives `undef` and leaves the expression in `Ans`. The denominator is zero; this is not 90°.
- `evalf(subst(ans,x,2))` in `DEG` gives approximately `−71.5650511771`. The sign matters.
- `atan(2-sqrt(3))` gives `π/12` in `RAD` or 15 in `DEG`. `atan(267949192/1000000000)` is only close to that angle. Expect a reduced fraction inside atan; press `F3` for a decimal preview.

<a id="word-radical"></a>
### Small radicals and real cube roots

In `EXACT`, enter `sqrt(72)` to get `6*sqrt(2)`. Press `F3` for a decimal preview and again to return to the exact result. For the **real cube root** of a negative number, use `surd(-8,3)` to get `-2`. The fractional power `(-8)^(1/3)` uses the principal branch instead.

Calc specializes square roots of ordinary signed 32-bit integers and selected exact powers, while leaving the existing rules for larger, symbolic, and complex inputs in place. It neither changes global precision nor makes `ON` undo an assignment that already completed.

<a id="integer-roots"></a>
### Exact integer square roots

`sqrt(81)` gives `9`; `sqrt((2^70+3)^2)` gives `1180591620717411303427`. Large perfect squares now need only one root calculation. Fractions and complex roots keep their normal rules, e.g. `sqrt(-9)` gives `3*i`. An `Integer out of memory` message means the root was not computed, not that it is zero. Display length limits still apply.

### ON during assignment

If ON is handled while the right-hand side is still being computed, the pending assignment is skipped. For example, set `q:=19`, `a:=(2^70+3)^2` and cancel `q:=sqrt(a)` during evaluation; `q` should remain 19, even after leaving and reopening Calc. **ON is not Undo.** A write already entering its commit step, or an earlier completed assignment on the same line, may take effect. Use a separate destination variable when you need the original value.

<a id="integer-powers"></a>
### Large powers and remainders

To get the remainder of 2⁹⁹⁹⁹⁹⁹⁹ divided by 97, type `powmod(2,9999999,97)`. The answer is **79**. Writing `(2^9999999)%97` asks for the enormous integer first.

`Integer power >32768 bits` means an exact integer power exceeded 32,768 **binary** digits. A negative exponent can hit the same limit in its denominator. The rejected assignment leaves the previous variable and Ans unchanged. Switching to DEC does not turn an exact integer expression into a modular one. A long answer that still fits may instead say `Result too long - use ans`: that result has been kept. The arithmetic limit is not a promise that every result fits the display or Ans.

<a id="integer-safety"></a>
### Comparing large integers

`hamdist(a,b)` counts differing bits for positive integers. With `a:=2^60+1`, `b:=2^64+5`, and `q:=b`, the result is 3. Both `b` and `q` must still be 18446744073709551621. Equal-length lists count unequal elements. For negative values the historical representation matters: two small integers use the low 31 bits, large integers use magnitudes, and a small operand paired with a large one uses unsigned 32-bit conversion. Older simulated builds could overwrite a second large operand; compare saved values with the original source if affected. This fix cannot reconstruct overwritten data.

`gcd(2^1901+7,3^41+17)` returns 13. If the calculation reports `Integer out of memory`, the failed assignment does not store zero or replace the previous Ans. Earlier successful changes in the same expression still count.

<a id="saved-bindings"></a>
### Keeping a running total

Set `a:=3`, leave Calc normally and reopen it. Evaluate `a+=4`. After another normal exit and reopen, `a` is 7. For `b:=[1,2,3]`, `b[0]++` changes the first element; `b` reopens as `[2,2,3]`. Enter `:=` with Shift + 1.

If `a+=300!` is rejected, the previous `a` and `ans` remain. A separate edit already completed earlier in the same input is not undone. Saves still happen on normal exit, not at every keystroke. The existing limits for ordinary variables still apply: 24 entries, 4 KiB total, values over 96 encoded bytes or too large to serialize may be skipped. Sudden power loss is not a normal exit.

<a id="exact-input"></a>

### Faster exact entries

In Calc, choose EXACT and enter `1/3+1/7`. The result is `10/21`. `F3` toggles the decimal preview, and `ans*21` still returns `10`. For a matrix, enter `[[1,2],[3,4]]` then `det(ans)` to get `-2`. No new key or setting is needed.

The shortcut covers complete expressions built from decimal integers, +, −, ×, ÷ and parentheses, or a plain signed-integer list or rectangular matrix. Its internal stack, intermediate arithmetic and array length are bounded. Variables, decimals, powers, nonpositive divisors, other syntax and larger inputs use Giac as before. These bounds are not new input limits.

<a id="special-functions"></a>

### Gamma, Beta, Psi and the beta distribution

These are ARM simulation expectations, not a hardware sign-off. In EXACT mode, `evalf(ans)` evaluates the previous result separately without switching settings.

1. **Angles should not change these constants.** In DEG + EXACT, try `Beta(1/2,1/2)`, `Gamma(2/3)` and `Psi(1/3)`, each followed by `evalf(ans)`. Expect approximately **3.14159265359**, **1.35411793943** and **−3.13203378002**. Then `int(1/sqrt(2*x*(1-x)),x,0,1)` should give π/√2 (about **2.22144146908**), while `sin(30)` is still 1/2. Repeating the first three in RAD should give the same numbers. Equivalent symbolic factor order may differ.
2. **Size is not a pole or a zero.** EXACT `Beta(255,1)` gives 1/255 and `Beta(128,128)` is about **2.70860185672e-78**. Enter 43/47, then `Gamma(256)`: expect `Gamma/Beta exact size limit`, not infinity; `ans` should still be 43/47. Floating `Beta(700.,700.)` and `Gamma(-176.5)` exceed the compact number range and report `Gamma/Beta/Psi range`. Exact `Beta(700,700)` can still be kept as a fraction: `Result too long - use ans` means the stored result is available, not that a decimal preview is guaranteed.
3. **Repeat the same request.** `betad_icdf(600,800,0.75)` should consistently give about **0.437474466068**. `betad_icdf(700,700,0.25)` should give **0.490985874544**. Even if the complete beta normalizer is too small for direct floating storage, `betad(700,700,0.5)` is about **29.8487759932** and `betad_cdf(700,700,0.5)` is **0.5**. The former is a density, so it can exceed 1.
4. **Limits and cancellation.** The new real quantile iteration supports positive shapes from 1/128 to 1,000,000. Analytic unit-shape cases and symmetric medians are separate. Unresolved extremes, out-of-range inputs or failed convergence are rejected instead of returning a stale iterate. Actual probability endpoints 0 and 1 retain their direct answers. Use ON during a calculation and confirm that a failed result does not replace the previous answer, stored variables or history. Non-regularized incomplete beta and arbitrary complex branches are outside this guarantee.

**Two bounds in the right tail:** For supported numeric parameters and sufficiently separated tail probabilities, the four-argument CDF subtracts the two survival probabilities directly instead of subtracting cumulative values close to one. For example, `betad_cdf(2.,3.,1.-1./2^20,1.)` gives approximately `3.46944447041e-18`. Very close bounds or parameters outside the supported numerical branch can still lose significant digits.

<a id="arc-preview"></a>

### Circular areas and one-shot F<>D

- In the default real settings, `int(sqrt(1-x^2),x,0,1/2)` must give **one** area in both RAD and DEG, equivalent to `pi/12+sqrt(3)/8`, about `0.478305738745`. Swapping the limits changes only the sign. An older DEG result included a spurious answer near 859.65; these are not two valid solutions.
- Run `int(sqrt(1-x^2),x,-3/5,3/5)` directly and press **F<>D** to see `1.12350110879`. Press again to return to the exact answer. A narrow cap such as `int(sqrt(1-x^2),x,32765/32766,32766/32767)` previews as about `7.27673483037e-12`. This live preview evaluates the area from the input, not two rounded primitives. It leaves exact Ans, history and global settings untouched. Copying the displayed decimal inserts that number. Overlong answers, reloaded history, compound expressions and arbitrary inverse trigonometric formulas need not have the same preview.
- The bounded paths target an unassigned single-letter variable, a concave quadratic Q with integer coefficients, integer or literal rational limits, and `sqrt(Q)`, `1/sqrt(Q)` or simple multiples. Q must be positive inside; a simple zero at a reciprocal-root endpoint is handled by its finite one-sided integral. DEC admits more coefficient combinations; dedicated exact previews also require bounded square reductions of the leading coefficient, discriminant and normalized endpoints. Decimal input, custom modes and other integrands may use the original integrator.
- If the interval enters Q<0, recognized EXACT+DEG cases report `Non-real interval: use RAD` and leave previous Ans intact. Use RAD for complex integrals. The original RAD and numerical complex branches remain available.
- **After changing angle units, run the integral again.** Exact expressions with unevaluated `asin` or `atan` follow the current angle setting. Typing `evalf(ans)` after switching modes reinterprets those functions; it is not the original area preview. Press F<>D before changing modes, or rerun the original expression in the new mode.
- If you only need a number over a very narrow interval, select DEC before evaluating. EXACT constructs the whole expression and can take longer on large rational bounds.

<a id="integral-checks"></a>

### Integrating a square root versus its reciprocal

Open Calc with `APPS`. Select `EXACT`, `RAD` and default simplification. Use an unassigned `x` with no assumptions. Press `ENTER` for each row and enter the first two rows consecutively.

| Enter | Expected result |
|---|---|
| `int((1-x^2)^(-1/2),x)` | `asin(x)` |
| `normal(subst(diff(ans,x),x,3/5))` | `5/4`. The root at this point is `4/5`; the negative half power takes its reciprocal. |
| `int((1-x^2)^(-1/2),x,0,1)` | `π/2`. Older builds could return the conflicting pair `[π/4,1.5707939]`. The first value integrates the **positive** half power. |
| `int(1/sqrt(1-x^2),x,-1,1)` | `π` |
| `int(1/sqrt(1-x^2),x,1,0)` | `-π/2` |

Repeat the first two rows in `DEG`. The primitive becomes `π/180*asin(x)` but its derivative is still `5/4`; the three definite integrals are unchanged as well. The real derivative applies on `-1<x<1`. The integrals at `±1` use finite one-sided limits, not division by zero.

The interval `0,2` leaves the real domain. For a recognized input of this kind, `DEG` reports `Non-real interval: use RAD` and preserves the last successful `ans`. For a complex result, switch to `RAD` and re-enter the expression to use the general integrator's complex branch. Decimal bounds, assigned variables, complex settings and other radicals need not use this shortcut.

<a id="combination-checks"></a>

#### Combinations and limit messages

`comb(n,k)` and two-argument `binomial(n,k)` give the coefficient. The three-argument form is for the binomial distribution. `comb(500,498)` and `comb(500,2)` both give **124750**. `binomial(-3,2)` gives **6**.

- `Result too long - use ans`: the answer exists, but it does not fit on the card. Continue with `ans`. For example, `comb(1000,500)` is too long to display in exact mode.
- `Combination limit exceeded`: the request did not yield a usable result. The exact coefficient has a budget of at most 1,688 bits, independent of the display limit. Insufficient memory may also trigger this message. A rejected right-hand side does not overwrite its assignment target or the previous Ans. Factorial has its own limit; `300!` is not infinity.

---

<a id="keys"></a>

## Empty bounds and optional fields

In Calc, F1 → 2 inserts an integral with both bounds visible; you can also find int / integrate under Calculus in MATH. Leave both blank for an indefinite integral, or enter both for a definite integral. In Natural, at the end of the integrand, press Left for the lower limit, then Right for the upper limit after entering the first. Another Right leaves the integral. Right from the end of the integrand goes straight outside, for example to add a following term. The caret positions after the differential variable and outside are visibly separate. SHIFT+Down still goes to the next parameter. If just one bound is filled, the cursor goes to the missing one. Derivative order, limit direction and rounding digits can be left blank too. Sum and product still require both limits. Only generated menu placeholders are omitted; pasted or typed empty arguments remain errors.

## 1. Global 49-Key Conventions & Boot Shortcuts

| Key / Combo | Action |
| :--- | :--- |
| **`F1`–`F6`** (Desktop) | Jump directly to `Apps` / `Files` / `Term` / `Sys` / `Set` / `Info` |
| **`SHIFT + VIEWS`** (Desktop) | Open the three-page keymap in place; use Left/Right or F1/F2 to turn pages, then F6 / ON to return to the same tile |
| **`HOME`** | Return to launcher (prompts to save or discard dirty Matrix/List edits); hold at boot to skip auto-start |
| **`HOME` → `1`–`9` / `0`** | Direct launch from `Apps`: `1 Calc`, `2 Python`, `3 3D Plot`, `4 Lab`, `5 Units`, `6 Base-N`, `7 Solver`, `8 Probability`, `9 Complex`, `0 Keys` |
| **`SHIFT + 7 / 4 / 1 / 0`** (`Apps` launcher) | Direct launcher shortcuts: **List (`SHIFT+7`)**, **Matrix (`SHIFT+4`)**, **Python (`SHIFT+1`)**, **Files (`SHIFT+0`)** |
| **`SHIFT + (` / `SHIFT + )`** | Copy/paste where supported; see the [per-page clipboard table](#clipboard). Files paths and Calc text are separate. |
| **`APPS`** | Open `Calc`, or return to its editor without restarting the active session |
| **`ON` / `F6`** | `ON` interrupts active evaluation/plotting/scripts first, then backs out one level; `F6` matches `ON` when labeled `Back`/`Close` (on the Base-N `A-F` keypad `F6` types `F`, use `ON`; in `Term` `ON` clears the line) |
| **`ENTER` / `F5`** | Interchangeable only where the current label offers the same confirmation. Calc ENTER evaluates; in Files, ENTER submits a name; in Python source, ENTER opens a RAM edit copy and F5 runs. |
| **`SHIFT + ↑/↓`** | Unified paging/ends: Files 5 rows, File Finder 4 rows, Viewer 1 page, Set 5 rows, Calc Menu first/last, VARS 5 rows, NUM 6 rows, Python Library/Source/Result page, Lab Constants/Formulas 4 items (inside Calc/SYMB drafts, jumps between arguments) |
| **One-shot Desktop `SHIFT`** | Outside `Term`, `SHIFT` applies to the next key only (including ignored keys) with a top-bar `SH` pill, preventing a stale Shift from turning the next `ON` into shutdown |
| **`VIEWS`** | Next field in Calc or the SYMB editor (SHIFT+VIEWS swaps Calc drafts); switch to the last tab on desktop; switch between source/draft and result in Python and between surface and slice in 3D; hold at boot to skip auto-start |
| **`SHIFT + ON`** | Attempt to save settings, history and persistable variables, then sync flash and power off (preserves dirty-draft confirmation) |
| **`ON + [+]` / `ON + [-]`** | Adjust LCD contrast in real time from any screen |
| **`ON + F5`** | Open OSLoader Maintenance Menu (Erase All Flash / Reboot) |
| **`ON + F6`** | Restart after releasing both keys; not a substitute for saving normally |
| **Boot + `F2`** | Enter `USB MSC Mode` data drive |
| **Boot + `F3`** | Enter writable `USB EDB Maintenance` flashing mode (`RO=0`) |
| **No batteries + hold `ON/C` + plug USB** | Enter STMP3770 ROM HID Recovery Mode (`066f:3770`) |

---

<a id="launcher"></a>

## 2. Launcher, 3D Plot & Desktop Pages (`F1`–`F6`)

**`F1: Apps` 6-Tile Grid** (navigate with arrows and press `ENTER`):

| Left Primary Tiles | Middle Column | Right Column |
| :--- | :--- | :--- |
| **Calc** (`1` or `APPS` anywhere) | **Files** (`F2`) | **Term** (`F3`) |
| **3D Plot** (`3`) | **Python** (`2`) | **Set** (`F5`) |

- **Top bar & 6-pill Study Rail**: The top bar shows `0 Keys` when space permits (`0` opens the Keys reference directly, same as `4 Lab → F4`); the bottom 6 light-gray pills launch `4 Lab`, `5 Unit`, `6 Base`, `7 Solv`, `8 Prob`, and `9 Cpx` (see [Section 3: Study Lab](#study-lab)).
- **2D 3-Mode Ring (`Func ↔ Param ↔ Polar`, no longer occupying desktop `0`)**:
  - Press **`SYMB`** in `SYMB` to cycle **Function `Func` → Parametric `X(t),Y(t)` → Polar `R(t)` → `Func`** (inside Param/Polar forms, `F1` or `SYMB` cycles forward, `Shift+F1` backward; `PLOT`/`F5` plots; `F6`/`ON` returns).
  - Press **`PLOT`** in 2D `PLOT` to cycle **Function graph → Parametric graph → Polar graph → Function graph** (returning to `Func` reuses cached samples with zero recompilation). Parametric/Polar views match native `SYMB`/`PLOT` pixel-for-pixel with a full-bleed `256×98` canvas; press `SYMB`/`F1` to edit or `F6`/`ON` to return.
- **Unified Matrix/Vector tools**: Press **`MATH`** inside **`M1–M9`** (`Shift+4`) for Matrix tools (`det/inv/rref/tran/rank/trace/eigen/lu/qr/ops`), or inside **`L1–L9`** (`Shift+7`) for Vector tools (`dot/cross/l2norm/sum/abs/ops`).

- **`HOME` during background evaluation**: During a normal `Calc` evaluation, `HOME` shows the launcher without interrupting the job. Move focus freely, press `APPS` to resume the same session, or press `ON` to cancel. Other apps remain locked until the job completes; waiting on the launcher lets `Calc` record the result, exit, and unlock. Reopening restores saved history and variables, not temporary `Ans` or an unsubmitted draft.

### 2.1 3D Surface Plotter (`3D Plot`)

Open via `HOME` → `3` (or select `3D Plot` and press `ENTER`). Starts with `sin(x)*cos(y)` and includes 6 built-in examples (`sin(x)*cos(y)`, `x^2-y^2`, `cos(2*sqrt(x^2+y^2))`, `sqrt(9-x^2-y^2)`, `x*y`, `exp(-(x^2+y^2)/4)`). The footer displays azimuth `A`, elevation `E`, zoom percentage, and domain limits.

<a id="surface-camera"></a>

**Orbit the same surface:** After sampling, `4` or `6` turns 90°, `2` / `8` selects the low/high tilt, and 24 right-arrow steps make a full turn. `F3` toggles mesh and shading. `+` / `−` zoom the camera without sampling. To change the input range use `F4`; to reset only the camera use `BS` outside Trace.

| Mode | Key / Combo | Action |
| :--- | :--- | :--- |
| **Orbit** | Arrows (hold to repeat) | Fine azimuth / elevation rotation (holding uses a live `13×13` preview; release restores the full `25×25` mesh) |
| | `4` / `6`; `2` / `8` | Turn 90° left/right; jump to 15° / 75° elevation |
| | `+` / `-`; `BACKSPACE` | Zoom camera (view-only, does not alter XY domain); reset view |
| | `F1` / `SYMB`; `F2`; `SHIFT+F2` | Edit `z=f(x,y)`; cycle demos; from a demo, recall your last custom formula and XY range. After demo six, `F2` also recalls it if available. |
| | `F3`; `F4` | Toggle wireframe (`Mesh`) / shaded (`Shade`); cycle symmetric XY range (`±1, 2, 4, 8, 16`, auto Z) |
| | `F5` / `ENTER` / `NUM` | Toggle point tracing (`Trace`) |
| | `PLOT` / `SHIFT + F5` | Open cross-section view (`Slice`) |
| | `MATH` / `SHIFT + VIEWS`; `F6` / `ON` | Help overlay; return to launcher (`APPS` jumps to `Calc`) |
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
| | `SHIFT+F2`; `ENTER` / `F5` / `PLOT` | Jump to matching parentheses; draw (unchanged input keeps the Trace point and skips resampling). `ON` or `F6` cancels editing or the current sampling pass. |

- **Syntax & limits**: Type multiplication explicitly. Functions and `(` normally add a dim closing `)`. Typing `)` steps over a generated match only. Immediate backspace removes the new empty template. When wrapping existing text or correcting unmatched input, check the closing mark. The 95-byte limit includes inserted characters. Radians only; uses a `25×25` numerical grid (not full CAS or implicit surfaces). Invalid vertices leave gaps, and poles between grid points can be missed. Slices reuse the 25 committed samples and surface-wide Z scale; a caret at the top marks a missing sample, not zero. The formula is not saved on exit.

### 2.2 Other Desktop Pages (`F2`–`F6`)

<a id="desktop-scroll"></a>

- **`F2: Files`**: File explorer, in-app file manager, live name finder, and fast text preview. `LEFT` / `ON` moves up; `BACKSPACE` requests deletion (with confirmation); `SHIFT + ↑/↓` pages 5 rows. Ordinary files preview up to 4 KiB ASCII (using a 128 B bookmark index, with truncation notice); `.py` files open in a dedicated 8 KiB source preview and execute only on `F5`. Non-ASCII filename bytes render as `\xHH`, while FatFs receives original paths without renaming.
  - **File Actions (`VARS → 1–6` & `SHIFT + (` / `SHIFT + )`)**: Press **`VARS`** for `1 Rename` (files or folders), `2 Copy`, `3 Cut` (moves source only after paste succeeds), `4 Paste` (never overwrites same/case-equivalent names), `5 New folder`, `6 New file`. You can also press **`SHIFT + (`** in the list to copy a file path and **`SHIFT + )`** in the destination folder to paste. The Files path clipboard is separate from Calc's text clipboard, clears when leaving Files, and resets any previous selection whenever a new Copy or Cut is requested.
  - **Refresh in place:** In the Files list, F2 reloads the current directory without clearing Copy/Cut. Focus follows the original filename if it is still present. Leaving for Apps and reopening Files starts at the root.
  - **Clipboard source changes:** If Paste finds the source missing or now a directory, Files clears the old clipboard so a new file at that path is not moved or copied by mistake. A temporary read error, destination write problem, or collision can still be retried.
  - **File Finder (`MATH` / `PLOT`)**: Press **`MATH`** to start a case-insensitive substring search in the current cached list (up to 21 chars; **`PLOT`** starts filtered to `.py`); `F1`/`NUM`/`ALPHA` toggles `abc`/`123`, `F2` filters `.py`, `F3` filters folders, `F4` resets, `←/→` or `SHIFT + ↑/↓` pages 4 rows; `ENTER`/`F5` locates the matching item without opening it (press `ENTER` again to open); `ON`/`F6` cancels. Searches up to 256 cached names only.
  - **Jump to ends & focus restore**: Press `0` for the first item or `9` for the last loaded item; `−` / `+` or `SHIFT + ↑/↓` pages; `ENTER` or `→` opens. Going up restores the subfolder you left; opening a `.py` script from a Files subfolder opens Source directly; press `F6`/ `ON` in Source to return to that folder and file (from Result, go back to Source first).
  - **`256+ items` is not a total.** The list holds up to 256 entries and 4096 bytes of names, including terminators. A `+` means another entry was actually seen.
  - **Ordinary text preview:** `0` / `F1` jumps to start, `9` / **`F4 End`** jumps to the last preview screen; `↑`/`↓` lines, `→`/`F2`/`F3`/`−`/`+` or `SHIFT + ↑/↓` pages, `ON`/`F6`/`←` returns. Only the first 4 KiB are loaded.
- **`F3: Term`**: Interactive shell with 4-command history (`UP`/`DOWN`), `ON` or `SHIFT + BACKSPACE` line clear, `LEFT` backspace, and shifted `?`/`%`/`\`. 13 built-in commands:
  `help` · `clear` · `ver` · `free` (RAM/ZRAM/heap/Swap) · `sys` (CPU/temp/battery/time) · `ps` (FreeRTOS tasks) · `df` (disk) · `ls [dir]` · `cat <file>` · `rm <path>` · `sync` · `reboot` · `off`
- **`F4: Sys`**: Live gauges for dynamic `RAM`, physical `ZRAM` (+ compression ratio), `Disk`, CPU MHz, SoC temperature, and battery voltage.
- **`F5: Set`**: Scrollable settings (`SHIFT + ↑/↓` pages 5 rows; dirty-tracked and persisted atomically to dual slots):
  `Power` (`Normal` adapts to power conditions; `Save` divides the CPU clock by at least two, `Low` by at least three. Both leave voltage to the battery governor and retain brownout protection) · `LCD Contrast` (`20`–`110`, live) · `Auto Off` (`Off` / `5m` / `10m` / `15m`) · `Memory Swap` (Flash swap, 1 MiB virtual RAM cap, effective after reboot) · `Auto Start` (`Calc` / `Off`) · `Clock` (`ENTER` for inline `HH:MM:SS` edit via `F1`/`F2` or arrows; **`ENTER`/`F5` Done**, **`ON`/`F6` exit**; edits take effect immediately) · `USB Charge` (compile-locked off by default).

  Release ON after `SHIFT+ON`. A clock fault alone will not cancel shutdown. Release both `ON+F6` keys for a soft reset, keeping F3 held if you want EDB.
- **`F6: Info`** shows the version stamp, UTC build timestamp and shortcut reference. If the top bar shows `~`, Info explains that the clock is for this session only.

Desktop `F4 Sys` shows system readings. In Term, `help` shows commands, `df` shows space and `ls` lists files. Use Files for text previews; `rm` deletes files and is not a viewing command.

<a id="files-workflows"></a>

### 2.3 Using Files: create, rename, copy and move

From Apps, press `F2` or `SHIFT+0`. Use `ENTER`/ `→` to enter a directory and `←`/ `ON` to go up; the list tries to select the folder you just left. When transferring an item, **navigate inside Files** rather than returning to HOME or opening another desktop page.

| Task | Keys and confirmation |
| :--- | :--- |
| Create a folder or empty file | Open the destination, then `VARS → 5 New folder` or `VARS → 6 New file`. Enter a name and press **ENTER**. New files are empty; this does not open a file editor. Use a computer to write content. |
| Rename in place | Highlight a file or folder, then `VARS → 1 Rename`. Edit the name and press **ENTER**. A clash, including a different entry whose name only differs in case, does not overwrite it. Correct the name or cancel with `F6`. |
| Copy to another folder | Highlight a regular file, then `SHIFT+(` or `VARS → 2 Copy`. Open the destination and use `SHIFT+)` or `VARS → 4 Paste here`. The copy uses the original name and leaves the source in place. |
| Move to another folder | Highlight a regular file and choose `VARS → 3 Cut`. Open the destination, then paste. The source does not move just by cutting; a successful move clears that Cut. For whole-folder or batch transfers, use a computer: there is no recursive copy or folder cut. |
| Delete rather than move | Highlight the item and press `BS`, review the prompt, then confirm with `ENTER`. Deleting a folder also affects its contents. There is no trash or undo. |

**Entering a name:** `ALPHA` cycles `abc → ABC → 123`; left/right positions the cursor and `BS` deletes to its left. The decimal point key inserts `.`; the negative sign key `(-)` inserts `_`; plus inserts a space; minus in the `123` layer inserts `-`. Use a supported ASCII name, not a path, `.`/ `..`, or a trailing space or dot. **ENTER** submits; `F6`/ `ON` cancels. Files can still display existing non-ASCII names using escapes when listing them.

**If pasting does not do what you expect:**

- If the target name exists, neither file is overwritten. You can use another folder and retry the same Paste. A **new Copy/Cut request clears the old source** even if the new item is a directory and is refused; it will not later move the old source.
- A successful rename/delete that affects the source or its parent path, or an uncertain rename outcome, invalidates the pending source. After a definite rename clash, the previous clipboard still works. Merely canceling the action menu does not clear it.
- `Nothing to paste`: copy or cut first in the ordinary list and stay in Files. The path is not text for Calc, and the viewer, finder and name editor do not trigger file shortcuts. Leaving Files discards the path clipboard.
- If a copy fails, inspect both locations. `Operation failed; check target` may indicate an incomplete target. Large copies can take time; do not interrupt by removing power. Rolling back System does not undo file moves or renames.

**Find an item without opening it.** Press `MATH`, type a name fragment (e.g. `notes` matches `lab_notes.txt`), then press `ENTER` to go back to the selected row. Press `ENTER` again to open. `PLOT` starts the finder with the `.py` filter. A script opened from a Files subfolder goes directly to Source. From Result, press `F6` for Source, then `F6`/ `ON` for the original directory and selected file. **`F2 Files` is on the Python Library page only**; in Source or Result, F2 jumps to the top. Using `HOME` and opening Files again normally starts at the root.

---

<a id="study-lab"></a>

## 3. Study Lab (`Apps 4–9` / `SHIFT + F5`)

Open via **`4`** on the launcher (or `5`–`9` directly, `0` for Keys), or **`SHIFT + F5`** / `F5 Menu → 0` inside `Calc`. Study Lab shares the active Calc session with zero extra storage writes; every "Insert" pastes at the Calc cursor without auto-evaluating.

- **Copy vs Insert:** Insert puts text on the Calc editing line; press ENTER there to evaluate it. Not every result page can accept paste; see the [per-page clipboard table](#clipboard).
- **9 Tools**:
  1. **`1 Units` (Launcher `5`)**: 16 groups, 112 units (including temperature-delta, US/UK gallons, `lb` vs `lbf`, `kB` vs `KiB`). `F1`/`F2` group, `↑/↓` row, `←/→` unit, `(-)` sign, `x^y` exponent, `F3` swap, `F4` chain, `F5`/`ENTER` insert plain number (up to 14 sig digits). Press **`SHIFT + F1` (`Tag`)** to insert the focused row's Giac unit tag (e.g. `_km`, `_MPa`, `_(km/h)`, 91 verified tags) directly at the Calc cursor, or **`SHIFT + F2` (`Val+U`)** to insert the focused value with its Giac unit (e.g. `(5_km)` or `(36_(km/h))`).
  2. **`2 Constants`**: BIPM and CODATA 2022. `↑/↓` or `F1/F2` step; `←/→` or `SHIFT+↑/↓` page by four. `F3 Unit` defaults on. `F4` inserts a decimal and `F5/ENTER` inserts significant digits as an integer ratio, with a unit when supported. `SHIFT+F3` goes to the first constant, `SHIFT+F4` copies a plain decimal, `SHIFT+F5` copies according to Unit.
  3. **`3 Base-N` (Launcher `6`)**: 8/16/32/64-bit signed/unsigned `DEC`/`HEX`/`OCT`/`BIN` + bitwise ops. On the `A-F` keypad `F6` enters digit `F`; use `ON` to back out.
  4. **`4 Matrices` / `5 Lists`**: Direct shortcuts to `M1–M9` / `L1–L9`.
  5. **`6 Formulas`**: Common math/physics reference formulas (`←/→` or `SHIFT + ↑/↓` pages 4).
  6. **`7 Solver` (Launcher `7`, Lab `F3`)**: `F1` cycles **Poly** (deg 2–6 real roots + quadratic complex pair), **Linear** (2–4 unknowns), **Find x** (interval multi-root search, up to 6), and **Find xy** (local 2D root). `F2` changes degree/size or imports the Calc draft into an expression field (`SHIFT+F3` or `SHIFT+)` pastes a clipboard expression); `F4` on input copies a `solve(...)` call; `F5` solves; `F4`/`F5` on results copy/insert.
  7. **`8 Chance / Probability` (Launcher `8`)**: `F1` cycles **Normal / Student t / χ² / F / Binomial / Poisson**, `F2` or `←/→` cycles lower tail / upper tail / interval / quantile / density(mass). Results support `F2` tail flip, `F3` shaded 16-gray chart (with endpoint ticks, symmetric center `0` tick, and cut marks), `F4` copy, and `F5` insert.
  8. **`9 Complex` (Launcher `9`)**: `F3` toggles rectangular `a+bi` and polar `r∠θ` (follows Calc `DEG`/`RAD`), with 9 operations (convert, `+ − × ÷`, conjugate, reciprocal, square, principal sqrt); use `(-)` for sign and `−` for subtraction; `F4`/`F5` copy/insert whole value or individual components.

**Try two more tools.** On Apps press `6 Base-N`, highlight `DEC` and type `42`. The hexadecimal row reads `2A` (possibly with leading zeros). `F1 Width` changes the word width, `F2` changes signed/unsigned display, and `F3 Logic` opens bitwise operations. `F4 A-F` opens a one-shot hex keypad: F6 now enters F. Press `ON` to cancel the keypad. For a formula to use in Calc, open `HOME → 4 → 6 Formulas`, compare the `Example` and `Insert` lines, then use `F5 Insert` and fill the arguments before evaluating.

<a id="clipboard"></a>

### 3.1 Moving numbers, results and expressions with the printed keys

`SHIFT+(` and `SHIFT+)` are copy and paste **on pages that support them**, not a system-wide file or text clipboard. Press SHIFT before the bracket; unshifted brackets still enter text. Calc, SYMB, Study Lab, NUM and the catalogs share text within the same Calc session, **not across closing and reopening Calc**. Files has a separate path clipboard. The Python editor and `input()` do not share it.

| Where | `SHIFT+(` copies | `SHIFT+)` pastes |
| :--- | :--- | :--- |
| Calc draft / history | Nonempty draft; latest visible successful result from an empty line; the **selected** successful result when browsing history. An error card does not erase the previous copy. | In the editable line, inserts without evaluating. If you need the exact value rather than a rounded display, use `ans` instead of copying. |
| Wrap in Calc / SYMB | The marked text; `SHIFT+F3` is equivalent. Success exits Wrap. | In an editable line after leaving Wrap, not a replace command in the selection. |
| Units | The decimal **conversion result**, without units, like `SHIFT+F5`. `Tag` / `Val+U` insert directly into Calc instead of changing the clipboard. | A valid number into the top input, like `SHIFT+F3`. `SHIFT+F4` pulls the most recent visible Calc result, not an older card behind an error. |
| Constants | Decimal according to `F3 Unit`, including the unit if enabled and available, like `SHIFT+F5`. `SHIFT+F4` always copies a plain number. | Read-only. A hint directs you to Calc or a numeric field; it does not change selection or clipboard. |
| Solver / Probability / Complex (Algebra) | The active input field, or the corresponding `F4 Copy` result action. | Valid numeric data in editable fields; Solver expression fields can also accept expressions, like `SHIFT+F3`. Read-only results cannot be edited. |
| NUM / List statistics / Matrix & List | Leading table point `[x,y]` in NUM; mean for a stats/box report, slope for fit/residual view, selected point for scatter. One-sample mean test copies the null mean on input and `p` on results. Grid editing copies the current cell text. | Reports are read-only. Import into an **empty slot**, or paste a number/fraction into an **empty cell**. Press `F5` to persist the draft. |

**Try Celsius to Fahrenheit and back through Calc.** Starting with an empty Calc line and unchanged Lab selections, press `SHIFT+F5 → 1 Units → F2` for temperature. Make sure the top unit is °C and the bottom unit is °F. Enter `0`, then `SHIFT+(` → `APPS` → `SHIFT+)` → `ENTER`; Calc gets **32**. To go the other way, copy `2` from the Calc draft, then paste into the Units input with those same units selected; the conversion displays **35.6**. If a prior visit changed the group or units, go by the displayed labels instead of counting F2 presses. Use `SHIFT+F2 Val+U` on the desired row to send a quantity **with** units to CAS.

**Try a constant with and without units.** In Calc use `SHIFT+F5 → 2 Constants`; select standard gravity and turn `F3 Unit` on. Copy with `SHIFT+(`, then paste in Calc to see `(9.80665_(m/s^2))`. To put the speed of light into a plain numeric field, select it and use `SHIFT+F4` to copy **299792458** without unit text.

---

<a id="calc"></a>

## 4. Native `Calc`, Command Completion, Data Pipeline, t-Test & 2D Plotting

### 4.1 Calc Editor, Softkeys & Direct Keys

- **Editing & evaluation**: Stack-based bracket auto-completion (`([{}])`), `SHIFT` scientific functions (`sqrt`, `asin`/`acos`/`atan`, `exp`, `10^()`, `pi`, `e`, `i`, `!`, `ans`), `ALPHA` letter entry (prefix search in `MATH` types letters directly without `ALPHA`), and auto `ans` continuation. `SHIFT + ←/→` jumps to line start/end. Pressing `ENTER` auto-closes missing trailing brackets outside double-quoted strings; if the closed string would exceed 191 bytes, the draft and cursor stay intact without submitting. Press `ON/C` during evaluation to interrupt Giac immediately.
- **Calc settings:** Open with `SHIFT + HOME`. `F1 Calc` groups angle, result format, notation, digits and 2D results; `F2 Input` groups layout, auto solve and Alpha mode; `F3 System` groups language and contrast. Up/down selects a row, left/right, Enter or F5 changes its value, and F6 returns. Linear/Natural layout is independent of 2D result display. Auto Solve is inactive in Linear.
- **One letter at a time:** In Settings, choose `F2 Input → Alpha mode → Once`. Tap ALPHA once for a lowercase letter, twice for an uppercase letter, or three times to cancel. For continuous input, press SHIFT+ALPHA to lock lowercase and then ALPHA to switch to uppercase or exit. This also applies to SYMB. Quoted strings keep continuous input. Only the preference persists.
- **Equations in Natural:** With Auto Solve on, use `F5 Menu → F4 Eq opts` to solve, evaluate the original, or add a second equation. F5 Menu and F6 Plot keep their usual meaning while editing. Equations that may need a domain check are not solved automatically.
- **Math constants:** SHIFT+3 inserts π; F2 Func → 0 inserts ∞. Calc/SYMB, history, and both result views use the same glyphs, including the older, wider seven-column ∞. Left/Right crosses either constant in one step and Backspace after it deletes the whole token. Wrap, copy, and scrolling do not split it; a preceding minus sign remains separate. Quoted text and longer names can still be edited letter by letter. Clipboard, history files and CAS retain the original ASCII spelling (for example `pi`, `infinity`, or `oo`).
- **Empty and optional fields:** In a built-in template, leave both integral bounds empty for an indefinite integral, or leave the derivative order empty for the first derivative. In F1 → 1, press Right at the end of the function to leave the derivative, or Left from the end of a fresh body to enter its order; revisiting from the right returns to the visible body first. VIEWS and SHIFT + Up/Down still navigate explicit arguments. Handwritten or pasted text does not carry the template marker: `f(a,,b)` or `[1,,2]` keeps the draft and moves the caret to the empty field. It does not shift the later value left. To use a shorter form, omit the argument and its delimiter, as in `int(x,x)` or `sum([1,2,3])`. Empty lists `[]`, zero-argument calls `f()`, lists with a trailing comma like `[1,]`, and commas inside quoted text keep their old meanings. F1 Solve accepts an expression (e.g. `x^2-4`, understood as zero) or an explicit equation (e.g. `x^2=4`); the MATH `csolve` and `fsolve` templates do the same.
- **Live pairs (Calc and SYMB)**: Type `(`, `[` (`SHIFT + 5`) or `{` (`SHIFT + 8`) to insert a pair with the caret inside in most positions. A new opener never takes an existing outer closer. Generated closers appear lighter; typing the same key confirms and steps past them, and Backspace between an empty generated pair deletes both. Matched brackets next to the caret are shaded and underlined; mismatches are shown in reverse video.
- **Jump to the matching bracket**: In a Calc draft or an active SYMB formula, press `SHIFT → F2` next to a bracket to jump to the inside edge of its partner. Repeat to move back; inside a term it finds the innermost enclosing close. Inside an empty pair it exits to the right. A dark edge pointer indicates a mate outside the viewport. No jump occurs in quoted text or across a mismatch. In history, `F2` still means CopyR.
- **Jump to the previous/next argument end**: In a nonempty Calc draft or an active SYMB formula, use `SHIFT + ↑/↓` within the nearest comma-separated group. Commas in quotes are ignored, and a nested single-argument call does not trap navigation. In History, the shortcuts still select the oldest/newest entry.
- **Literal editing**: Before a top-level operand, when no existing closer could be taken, a single opener still lets you wrap existing text manually. Quotes do not auto-pair; recalled, pasted, and confirmed closers are ordinary text, and moving the caret does not confirm a closer. Near 191 bytes, insertion of a new pair is atomic and cannot take space from an outer generated closer. Ordinary text can reclaim a generated suffix, but `ENTER` refuses to submit a shorter draft if the missing closers do not fit.
- **System-wide dynamic `SHIFT` softkey bar**: Pressing `SHIFT` keeps the top status bar clean (`SH` or `SH Wrap`) and immediately flips the bottom `F1–F6` softkey labels with a dark top border cue (Calc editor: `Wrap / Pair / Find / 2D / Lab / Comp.`; History `F3→Find`; Wrap `Exit / Pair / Copy / / / Cancel`; SYMB inline edit `Wrap / Pair`; 2D Plot `F4→Math`; Catalog `F4→<Page`; Result Rows `F1/F2→First/Last`; Study Lab / Curves / MicroPython synchronized).
- **Revisiting and deleting in Natural:** Left from outside an existing integral returns to its differential variable; move farther left to return to the integrand. Up/Down chooses a displayed field in the current structure. At the outside edge of a complete structure, the first Backspace marks just that group; a new press deletes it. Holding the key or canceling the selection does not erase the group. Within a field, Backspace removes the preceding atom without consuming a neighboring field. Linear and Wrap keep their own meanings.
- **Partial selection (`SHIFT+F1`)**: see the [Wrap walkthrough](#wrap) for copying arbitrary text versus wrapping a complete expression.
- **Command Completion (`SHIFT + F6`), Unified Popups & Study Lab (`SHIFT + F5`)**:
  - **`SHIFT + F6` (`Comp.`)**: Type a command prefix (e.g. `so`, `normal_c`) and press `SHIFT + F6` to search all **339 `MATH` command names** case-insensitively and insert the **exact same template, commas, default arguments, bracket layers, initial caret, and undo mark as `MATH`**. An empty prefix shows the 43 original examples (live skeleton normally, example on `SH`). Press `1–5` or arrows plus `ENTER`/`F5`; existing call arguments stay intact, and immediate Backspace restores the previous prefix. `F1`/`F2` jumps argument slots, `SHIFT + F2` finds matching delimiters, `MATH` opens the catalog, `F3`/`VARS` switches to complete variable names, `F4` toggles inline hints (off by default), `F6`/`ON` closes.
  - **Unified popups**: CAS/Func keep their fixed `1–0` keys and right-aligned definitions; Completion keeps 1–5, and MATH browses five items without numeric selection. All use the same short left focus bar on gray paper. `Menu`, `CAS/Func Templates`, `MATH Catalog`, and `VARS` all use **`F5` (`Open`/`Insert`)** as the primary action matching `ENTER`, with `F6`/`ON` to back out; from Templates, **`SHIFT + F5`** switches to Menu; `SHIFT + ↑/↓` jumps Menu ends or pages VARS by 5 rows.
  - **`SHIFT + F5`**: Opens `Study Lab` directly (or `F5 Menu → 0`).
- **Pretty-print scroll rails**: Clipped long inputs and wide scalar results in the 2D viewer now show outer-gutter scroll thumbs just like matrices.
- **Destructive confirmations**: Clear History and Restart CAS (which clears session variables) require confirmation with `ENTER` or `F5`; press `F6` to cancel.

| Editor Softkeys (`F1`–`F6`: Normal / `SHIFT`) | Action |
| :--- | :--- |
| **`F1: CAS` / `Wrap`** | 10 calculus/algebra templates / **`SHIFT + F1`** enter range selection & unrestricted substring copy |
| **`F2: Func` / `Pair`** | 10 function/constant/matrix templates (press `F2` inside for full Catalog) / **`SHIFT + F2`** jump to matching bracket |
| **`F3: F<>D` / `Find`** | Temporarily toggle latest live result display (empty editor `a b/c` also works) / **`SHIFT + F3`** search history by text before cursor (falls back to `F<>D` at cursor 0) |
| **`F4: Rad/Deg` / `2D`** | Toggle Radians / Degrees (persisted) / **`SHIFT + F4`** open full-screen 2D viewer on latest result |
| **`F5: Menu` / `Lab`** | 10-item menu (incl. `0 Study Lab`) / **`SHIFT + F5`** open `Study Lab` directly |
| **`F6: Plot` / `Comp.`** | Same as physical **`PLOT`** key / **`SHIFT + F6`** complete a command or saved name |

<a id="wrap"></a>

#### Wrap: select text, wrap it, copy it or cancel

On a nonempty Calc draft or an open SYMB formula line, put the cursor at one end of the intended range. Press `SHIFT+F1` to set the anchor, then move the other end with left/right (use SHIFT with left/right for start/end). `F5 All` selects the entire line. At an argument boundary with no range marked yet, a comma selects the field; up/down moves between arguments. **R8 keeps the shaded selection without the four short corner strokes.** The bracket match, insertion bar and other focus marks still appear.

- **Copy only:** `SHIFT+(` or `SHIFT+F3` can copy part of a name, a signed number, or an unbalanced fragment. Success exits Wrap and leaves the cursor at the right edge without changing the draft. Paste later with `SHIFT+)` in an editable line. An empty selection does not erase the previous clipboard.
- **Wrap the expression:** Select a complete expression and press `ENTER` for parentheses, or use a displayed function softkey. Wrapping checks token boundaries, quotes and brackets; if refused, select the whole term or copy only. Wrapping edits the draft without evaluating it; review and submit afterwards.
- **Cancel:** Use `F6`, `ON` or `SHIFT+F1` again. Try typing `x+3` and leaving the cursor at the end: `SHIFT+F1 → ← → SHIFT+(` copies just `3`. Clear the draft and paste to check.

#### Live `F3: F<>D` Preview Rules & Limits

> **Stable 2D input layout**: With natural display on, evaluate `rref([sqrt(3),sqrt(2),1],[1,2,3])`. The input shows radicals immediately. Tapping `F3` switches just the answer, without turning the radicals back into `sqrt(...)`. The card reserves room for the taller answer, so the shorter one may have more white space. An input too wide or tall to fit stays linear in both views. Press `↑ → F4` for the 2D viewer and cycle Both, Result and Input with `F2`. Input alone has no `F<>D`. With natural display off, the card stays linear.

- **Display-only toggle (exact `ans` preserved)**: In `EXACT`, evaluate `1/3`, press `F3` for a decimal preview, and press again to restore the fraction; even with the decimal shown, `3*ans` yields exact `1`. No expression is rerun, and variables, `ans`, the draft, and saved history remain untouched. To change the default mode for future calculations, press `SHIFT + HOME` → `↓` → `←/→` → `F6` (`EXACT`/`DEC`). `CopyR` and `SHIFT + (` on an empty editor copy the displayed text (which may be rounded); use `ans` for the exact value. Submitting a new calculation or resetting CAS ends the preview; errors, cancellation, deleting the newest card, or reopening `Calc` never reactivate older cards. While busy, `ON` cancels.
- **Matrices, radicals & flat lists**:
  - *Matrix example*: Evaluate `inv([[1,2],[3,4]])` in `EXACT` to get `[[-2,1],[3/2,-1/2]]`; press `F3` to preview `[[-2,1],[1.5,-0.5]]` and press again to restore. Applies only to the **latest evaluated result** (including its full-screen `F4` result page); selecting `M1` or editing cells in the Matrix catalog is not an evaluation—return to Calc and evaluate `M1` or `inv(M1)` first.
  - *Radicals & lists*: Try `rref([sqrt(3),sqrt(2),1],[1,2,3])` in `EXACT` (nested matrix brackets also work); `F3` previews `[[1,0,-1.09403081017],[0,1,2.04701540508]]`, while the exact third column remains accessible via `ans[0,2]` and `ans[1,2]`. Flat real vectors/lists (e.g. `[1/3,sqrt(2)]`) support up to 24 items (`n=` in full-screen title). The checked radical path skips unsupported branches, extreme ranges, and severe cancellation; it is not arbitrary-precision arithmetic—keep `EXACT` for differences of nearly equal numbers.
- **Result size & adaptive precision**: Matrix slots remain `5×5`, while **evaluated results** may be up to `8×8` (each representation has its own 255-byte limit; `~` marks an approximation). Press `↑ → F4 → F2` to view the full page (the title shows shape and preview precision cap, e.g. `5x5 ~5 sig`; pan with arrows or jump edges with `SHIFT + arrow`). Significant digits scale with element count (also bounded by your selected precision, default 12, and total length; partial matrices are never substituted):

  | Matrix / list element count | ≤ 9 | ≤ 16 | ≤ 25 | ≤ 36 | ≤ 49 | ≤ 64 |
  | :--- | :---: | :---: | :---: | :---: | :---: | :---: |
  | **Max significant digits / cell** | 13 | 8 | 5 | 4 | 3 | 2 |

- **When no alternate is offered**: Simple fractions, radicals, `π`, and bounded integers/ratios qualify (all-integer results usually need no conversion). Sets, ragged nested lists, unbound symbols, complex values, range errors, excessive complexity, and oversized views may have no alternate. In `DEC`, only a genuine exact form saved during evaluation (e.g. `1/3`) can toggle back—rounded decimals (`0.75`) and mixed floating-point matrices are never reverse-engineered.
- A recalled history result is one value: type `1 ÷` and use history `F2` on the result `1/2` to get `1/(1/2)=2`. Beside an arithmetic operator, a compound result is grouped automatically. An empty draft, copying the original input and the text clipboard remain literal. If a compound result touches a number or name, add an operator first. Simple integer text can still be joined as before.
- **`Result too long - use ans` is not always a failure**: If `F3: preview; Ans kept` appears, evaluation completed but the original text is too wide. Press `F3` for the decimal preview and press again to restore the warning (history keeps the warning; previews are never saved to disk). If the draft remains, clear it with `ON/C` and use `ans[0,0]` to inspect elements. `CopyR` never pastes a truncated view over 191 bytes—use `ans` directly.

| Physical Key / Combo | Action |
| :--- | :--- |
| **`SYMB`** / **`PLOT`** / **`NUM`** | Switch `f1..f4` Symbolic Setup / Graph / Value Table (`SYMB → PLOT` shows saved curves; direct `PLOT` from Calc imports the draft) |
| **`SHIFT + SYMB`** / **`PLOT`** / **`NUM`** | Modes / Plot Window Setup / Table Setup |
| **`MATH`** / **`SHIFT + MATH`** | Searchable 339-command CAS catalog (`All` sorted by estimated frequency without duplicating `F1 CAS`/`F2 Func` on front pages; type a command name or at least two pinyin initials; internal initials rank after other matches; `F4`/`SHIFT+F4` page by 5, `SHIFT+↑/↓` first/last, `←/→` category, `F3` clear) / 10 quick CAS templates |
| **`VARS`** / **`SHIFT + VARS`** | Variable Manager / 2-page quick grid: `F1 Sym` (24 special chars & Greek letters) / `F2 Unit` (24 high-frequency Giac units `_m.._mol` + `F3 SI` `mksa()` + `F4 Conv` `convert(,_)` ) |
| **`SHIFT + 4`** / **`SHIFT + 7`** | 5×5 **Matrix Catalog/Editor** (`M1..M9`) / 24-item **List & Stats Catalog/Editor** (`L1..L9`) |
| **`SHIFT + (`** / **`SHIFT + )`** | Clipboard Copy / Paste (`SHIFT+(` on empty editor copies latest result) |
| **`SHIFT + 1`** / **`SHIFT + (-)`** / **`SHIFT + +`** / **`SHIFT + -`** | `:=` / `abs()` / `sum(,x,,)` / `∡` (polar operator) |
| **`2 SHIFT+- 90` (DEG)** | In DEC, `2∡90` evaluates to `2*i` (RAD: `2∡(pi/2)`); EXACT may keep the polar form. The `a+-b` tile inserts `+-`, not `±`. |
| **`SHIFT + a b/c`** / **`SHIFT + ,`** | `*pi/180` / Free RAM toast |
| **`SHIFT + HOME`** / **`SHIFT + 0`** | Modes & live LCD contrast / 3-page Keymap Help |

- **3-Tier Non-Duplicated Command Layout**: The top 10 everyday symbolic templates (`diff`, `int`, `solve`, `factor`, `expand`, `simplify`, `limit`, `series`, `subst`, `partfrac` + `F3 rsolve`) stay 2 taps away in **`F1 CAS`** (`1–0`), while **`F2 Func`** offers numeric and matrix operations without a dedicated physical key. In digit order 1–0: `approx`, `round`, `floor`, `ceil`, `lcm`, `median`, `det`, `rref`, `rank`, and ∞. Use SHIFT+x² for square root, SHIFT+(-) for absolute value, SHIFT+2 for the imaginary unit, SHIFT+3 for π and SHIFT++ for summation. **`MATH` → `[All]`** opens with `fsolve`, `linsolve`, `inv`, `gcd` and `mean`. These cover numeric roots, linear systems, inverses, divisibility and averages. The order is fixed, not learned from user history. Press `→` for categories or type letters directly. `diff` finds both `diff` and `implicit_diff`. From the third letter, a prefix can bridge digits and underscores: type `listmat` for `list2mat` or `normalcdf` for `normal_cdf`.

<a id="r2-math"></a>
#### v3.6 Examples & Probability Distribution Bounds

Press `MATH` in Calc, type a name, press `F5` to insert the template, then enter the arguments. Use descending coefficient order for polynomials. Matrix row and column indices start at zero and include both ends.

| Expression | Expected result |
| --- | --- |
| `polyEval([1,2,3],2)` | `11` |
| `submatrix([[1,2,3],[4,5,6],[7,8,9]],0,1,1,2)` | `[[2,3],[5,6]]` |
| `map([1,2,3],x->x^2)` | `[1,4,9]` |
| `int(3*x^2+2*x-4,x,1,3)` | `26` |
| `seq(t^2,t,7,-5,3)` | `[49,16,1,4,25]` |

- **Negative binomial & Weibull**: In `EXACT`, `negbinomial_icdf(1,1/10,19/100)` gives `1` (use fractions at jumps; decimals compare approximate values). Negative or non-integer failure counts have zero PMF mass; invalid probabilities are rejected; CDF floors thresholds and intervals mean `(low, high]`; exact quantiles past the 512-step or bit budget return `undef`. Weibull uses the right-hand limit (`weibull(1,1,0)` → `1`). See [probability bounds](docs/MATH_RELEASE.md#r3-math).
- **Uniform & exponential CDF (`uniform_cdf` / `exponential_cdf`)**: Explicit numeric arguments intersect the interval with the distribution support (empty or reversed intervals return `0`), e.g. `uniform_cdf(2,6,-3,3)` → `1/4`, `uniform_cdf(-1e308,1e308,0.0)` → `0.5`, `exponential_cdf(2,-3)` → `0`, and `exponential_cdf(1.0,1e-18)` ≈ `1e-18`.

<a id="scalar-solve"></a>
#### One-variable equations, inequalities and exclusions

Enter one line at a time in Calc. Constraints in the same square brackets must all hold. Equivalent radical forms may look different on screen.

| Input | What to check |
| --- | --- |
| `solve([x^2=4,x!=2],x)` | Only −2 remains. The exclusion applies to solutions, not an early Boolean comparison. |
| `solve(2*x^2<1,x)` | −√2/2 < x < √2/2; neither endpoint is included. |
| `solve([x^2<=2,x^2>=2],x)` | Both −√2 and √2 must appear. |
| `solve(x^2-8191*x+1=0,x)` | The smaller root is `2/(sqrt(67092477)+8191)`, about 0.000122085217300061. In EXACT, enter `normal(ans[0]*ans[1])` next; the product is 1. |

**Why can DEC show an exact answer?** Try `solve([x^2+1998*x-2000>0,2001*x^2-2003*x+1<0,x>1],x)`. The two endpoints are only about 6.25×10⁻¹⁴ apart. Printing both as 1.0005 would make a nonempty open interval look empty. At risk of a collision, the current card stays exact and an ambiguous F<>D preview is withheld. A direct `ans` replay also checks the result. The next `1/3` still uses your DEC setting. Compound DEC answers use Giac's nine significant digits, not nine decimal places.

**Two different size messages.** `Result too long - use ans` means the text is too long but the complete result is available. Use `size(ans)` or `ans[0]`; each successful evaluation replaces Ans. `Solve result too large` means the one-variable solution tree itself exceeded the budget: the previous Ans is retained. A refusal or ON interruption is not an empty solution; no solutions display as `[]`.

This special path covers direct `solve` calls in default real mode, one unbound lowercase variable (not e or i), up to six constraints and bounded integer/rational polynomials of degree at most two. Nondefault epsilon, complex mode, assigned or assumed variables, variable denominators, decimal input, nested calls and unsupported sizes continue through the original Giac path. They do not necessarily get these corrections or speedups.

<a id="removable-limit"></a>
### Removable limits: when Calc can return an exact value directly

Enter `limit((sin(x)-x)/x^3,x,0)` directly in Calc. In RAD the result is `-1/6`. F<>D toggles the decimal preview; Ans in exact mode stays a fraction. `limit((sqrt(1-2*x+x^2)-1+x)/x^2,x,0)` is `0`: near 0 the radicand is `(1-x)^2` and its positive square root is `1-x`. You do not need to factor this expression by hand.

The shortcut needs a quotient of functions proved analytic near a **finite integer point**. The first nonzero denominator derivative must be of order 1 through 6, with every lower numerator derivative zero. This is not a general order limit. Exponentials, logarithms and positive square roots do not depend on the angle unit: for example, `limit((exp(x)-1)/x,x,0)` also gives `1` in DEG. Use RAD for circular and inverse circular functions.

Other inputs stay with the general CAS. These include poles, limits at infinity, floating-point constants, and variables with assignments or assumptions. In particular, `sqrt(x^2)` is `abs(x)`, not `x`, near zero. `limit((sqrt(x^2)-x)/x^2,x,0,-1)` gives positive infinity from the left; changing direction to `1` gives `0` from the right. There is no single two-sided value.

### 4.2 History & Full-Screen 2D Math Viewer

| View | Key / Combo | Action |
| :--- | :--- | :--- |
| **History** (`↑` from editor) | `←` / `→` (`SHIFT` larger step) | Pan input and result together (each stops at its own end) |
| | `↑` / `↓`; `SHIFT + ↑/↓` | Select entry; jump to oldest / newest entry |
| | `F1` / `F2` / `F3` | `CopyE` replaces the draft with the expression / `CopyR` inserts the visible result at the draft cursor without using the clipboard / live-only `F<>D` on latest entry (older cards unchanged) |
| | `F4`; `F5` / `BACKSPACE`; `F6` / `ON` | Full-screen 2D viewer; delete entry; return to editor |
| **Full-Screen 2D Viewer** (`F4` or `SHIFT+F4`) | Arrows (`SHIFT` jumps to edge) | Pan wide formulas or tall matrices |
| | `F1` / `ENTER`; `F2` | Insert result (`CopyR`), or expression on Input/error pages (`CopyE`); cycle `Both / Res / In` (softkey labels next page) |
| | `F3`; `F4` / `F5`; `F6` / `ON` | `F<>D` on latest live result with alternate only (not on Input page); `<Prev` / `Next>`; return to viewed card (or draft if opened via `SHIFT+F4`) |

- **Infinity and long formulas**: For positive infinity use `oo` (two lowercase letters o), for negative infinity use `-oo`. For example, `int(1/(1+x^2),x,-oo,oo)` returns π in EXACT. To see both bounds, press `↑ → F4` and use `F2` to switch from Both to Result to Input. In natural display, `oo`, `inf`, and `infinity` use the same seven-column ∞ glyph; a leading sign is separate. This is a display convention, not a rewrite of Giac values. A wide formula can still be partially outside the viewport: use `SHIFT + ←/→` to inspect either end.
<a id="history-storage"></a>

#### History capacity, rollback and recovery

| Situation | What happens |
| :--- | :--- |
| Many short entries | Up to 64 records share an 8,960-byte text budget. When full, the oldest complete entries drop first. 64 is a maximum, not a guarantee; the pool fits 20 records at maximum length. The per-entry input and result limits still apply. |
| First successful save with more than 20 entries | Switches from `/calc_history.txt` / `/calc_history.bak` to `/history5.txt` / `/history5.bak`, leaving the original pair unchanged. The firmware uses the expanded pair from then on. |
| Roll back to R4 or earlier | Older firmware uses only the original files. Returning to R5 or later shows valid expanded history again. Entries made on the older firmware are **not merged automatically**. Back up both pairs first. |
| `HIST!` or `Expanded history unavailable - session only` | You may see the previous valid snapshot or older history read-only. New entries in this session may not persist. Record anything important and back up the disk before exiting and trying again. Do not format as a troubleshooting step. |

Use the clear-history command in Calc `F5 Menu` and review its confirmation. A valid empty expanded file does not re-import old history, but an older backup may still be recoverable; this is not secure erasure. Removing both `history5.*` files manually can trigger an import from the original files. For deliberate recovery, back up first, then see the [expanded history storage notes](docs/HISTORY_AND_STORAGE_RECOVERY.md#history5). A history card saves input and displayed output, **not a live `Ans` across sessions**. Recall and rerun the expression, or use a persistable named variable if you need it later.

<a id="history-find"></a>
#### Find an earlier calculation

Type part of an expression, then **Shift+F3**, or **F5 → F3 Find**. Search uses the characters **from the beginning of the draft to the cursor**. For example, typing `SIN` gives `sin()` with the cursor before `)`. The query is `sin(` and can find `2*sin(7)`. Matching is literal and case-sensitive in all retained input expressions, not in answers.

- Find focuses the newest hit. Repeat **Shift+F3** for the previous one, wrapping around. Up/Down still browse all cards, not just hits. **F6** or **ON** returns to the unchanged draft. A directly preceding one-key template correction still works after a read-only Find round trip.
- **F1** replaces the draft with the highlighted expression, **F2** inserts the displayed result. Find never evaluates it. In the history view, **F5/Backspace deletes the card**. Use F6 to leave.
- A plain **F3** still controls the result. With no characters before the cursor, Shift+F3 keeps its old result action. If the desired calculation is the very last one, Up is faster.

<a id="harmonic-division"></a>
#### Harmonic numbers and long fractions

- **Exact values.** In EXACT, `harmonic(5)` returns `137/60`. For squared reciprocals put the order first: `harmonic(2,5)` returns `5269/3600`. The specialized arithmetic also applies to common forms such as `sum(1/x,x,1,100)`, `sum(1/x^2,x,1,100)` and some positive integer or positive rational `Psi` inputs.
- **Decimals.** In DEC with AUTO and 12 digits, `harmonic(5000)` and `sum(1/x,x,1,5000)` each show `9.09450885298`; `harmonic(2,5000)` and `sum(1/x^2,x,1,5000)` each show `1.64473408685`. A dedicated DEC path handles direct order-one and order-two harmonic numbers for 128 to 9,999,999 terms. For example, `harmonic(9999999)` shows `16.6953112659`. This does not extend general sums to ten million terms or allow cancellation across a zero denominator.
- **Retained, but too long to print.** In EXACT, `harmonic(1000)` reports `Result too long - use ans`. Press F3 (F<>D) for `7.48547086055` and press again to switch back. For `harmonic(2,500)`, expect `1.64293606551`. `numer(ans)` and `denom(ans)` still operate on the exact result. F3 does not recompute the sum or switch global modes. Very wide fractions need two bounds to round to the same value. Near a rounding boundary or outside the exponent range there may be no preview.
- **Too large to retain.** `Series too large - try DEC` means the complete result exceeds the storage budget; `Harmonic resource limit` indicates the exact method's range or a failed allocation. Enter `q:=19`, `43/47`, `q:=harmonic(2000)`; after the error, check `ans` first for `43/47`, then `q` for `19`. In EXACT, `harmonic(10001)` triggers the second message. Oversized grouped stores, cells or slices are rejected. In-place slices may be declined early using a conservative upper bound. Earlier completed assignments are not rolled back. ON during computation, before commit, should leave no intermediate assignment.
- **Live is not saved.** A long exact value can fit Ans or a live variable but exceed the serialized length for ordinary variables. Save the expression if you need it next time rather than treating a temporary preview or an in-memory value as a backup.

### 4.3 Matrix / List Catalogs (`M1..M9` / `L1..L9`) & Statistics

<a id="grid-memory"></a>
**Long integers and retries.** In Calc press `SHIFT + 7 → 1` to open `L1` (use an empty slot), enter `123456789012` and press `F5`. Wait for `L1 saved` before leaving. Reopen it to see the same exact integer. For matrices use `SHIFT + 4`. Plain decimal integers do not pass through a floating-point value. Do not pad IDs with zeros: `012` still follows the CAS radix rules. The limit is 25 characters per cell including a sign, and 431 serialized bytes per slot including commas and brackets. A full matrix cannot hold 25 digits in every cell.

- `Low memory - not saved`: keep the editor open. Retry `F5` without retyping. If it keeps failing, note the new values before leaving. A draft is not a saved record.
- `Save failed - check storage` means an I/O failure rather than the specific low-memory condition above.
- `VARS read failed - session only` at startup or `VARS read failed - reopen Calc` during save protects the prior file. Note important new input before exiting and reopening Calc.

<a id="matrix-precision"></a>
**Matrices and precision.** Use the display settings under `SHIFT + HOME` to change just the readout. Entering `Digits(6)` is a CAS command instead. Neither should make `rref(M1)` unexpectedly slow. With the default tolerance, eligible small radical matrices still use the verified pivot path after `Digits`. Near-dependent rows, complex entries or a custom tolerance still use the general solver. Do not raise `epsilon` for speed: it can change which values count as zero.

Open via `SHIFT + 4` (Matrix), `SHIFT + 7` (List). `Empty` denotes an unused slot; `Other` denotes an incompatible type or shape. Stock `M0`/`L0` and transfers are outside this catalog.

| Context | Key / Combo | Action |
| :--- | :--- | :--- |
| **Catalog** | `1`–`9` or arrows + `ENTER`/`F1` | Open slot in editor |
| | **`SHIFT + F1` / `SHIFT + )`**; **`SHIFT + F2`** | **Direct import into empty slot**: paste clipboard (e.g. from `NUM` or Calc) or `Last` as a 1–24 List or up to 5×5 Matrix draft (finite numbers or signed integer fractions only; non-empty/mismatched/oversized inputs refused; press `F5` to save) |
| | `F2` / `BACKSPACE`; **`MATH`** | Clear selected slot (`F5`/`ENTER` confirm, `F6` cancel); open unified **Matrix / Vector tools** |
| | `F3` / `F4` / `F5` | Cycle operation / insert reference / evaluate |
| | `NUM` (List catalog) | Open **List Statistics, Regression & One-Sample t-Test** for highlighted list X |
| **Matrix Editor** (1–5) | `F1` / `F2` (`SHIFT` shrinks) | Add / remove row or column (blank cells count as `0`) |
| **List Editor** (up to 24) | `F1` / `SHIFT+F1` / `F2`; `←`/`→` | Append / insert before cursor / delete row; jump 5 rows |
| **Shared Editor Keys** | `ENTER`; `SHIFT + ↑/↓`; `SHIFT + BACKSPACE`; `SHIFT + )` | Advance cell; jump first/last row; clear cell; `SHIFT + )` fills a single empty cell while editing |
| | `F5`; `F4`; `SHIFT + F5`; `F6` | Save; insert reference (`S+Ins` saves first); evaluate (`S+Eval` saves first); back (`Drop` / `Cancel` prompt if dirty) |
| **Stats, Export & t-Test** | `1`–`9` / `F5` | Pick equal-length partner Y / cycle equal-length partners |
| | `F1` / `F2`; press again or `NUM` | View X / Y summary; toggle **5-Number Summary & Boxplot** |
| | **`SHIFT + F1..F4`** (X/Y stats or boxplot) | Copy **mean / pop SD / sample SD / 5-number summary** to clipboard |
| | **`SHIFT + F5`** (X/Y stats or boxplot) | **One-sample t-test**: default $\mu_0=0$; `F1` two-/left-/right-sided, `F2` paste, `F3` clear, `F4` Last, `F5`/`ENTER` run; results `F2` switch tail, `F3`/`F4`/`F5` copy `t` / `p` / two-sided 95% CI (e.g. `[1,2,3]` vs $\mu_0=1$: $t\approx 1.732051$, two-sided $p\approx 0.225403$, 95% CI $\approx [-0.484138, 4.484138]$; requires $n=2..24$, non-constant, `ON` cancels) |
| | `F3`; `F4`; **`SHIFT + F1..F5`** (fit/scatter/residuals) | Least-squares fit & Pearson `r`; scatter / [residuals](#residuals); `SHIFT + F1..F4` copy **slope / intercept / `r` / fitted line** (e.g. `(2.0*x+3.0)` pastes into `SYMB` or `Solver`); scatter adds **`SHIFT + F5`** for raw points |
| | `F6` / `ON` | Return (no history/Ans write) |

- **Limits & blank-row handling**: Limits are 25 bytes per cell and 431 printed bytes per evaluated slot (including brackets and separators); failed saves preserve the draft, and unsaved drafts do not survive shutdown. Trailing blank list rows are ignored; **if a blank precedes data**, Save/Insert/Evaluate stops at the first gap (`ENTER`/`F6` returns to fill it, while a separate `F5 Omit` removes all gaps and shifts later values up—check paired lists, as the other column does not shift).
- **Statistics & boxplot definitions**: Statistics are numerical approximations; undefined metrics display `n/a`. Example: `L1=[1,2,3]`, `L2=[5,7,9]` → highlight `L1`, press `NUM → 2` for slope `2` and intercept `3`. For boxplots, `Q1`/`Q3` use 1-based sorted ranks `ceil(n/4)` and `ceil(3n/4)`, even-`n` median averages the middle pair, and whiskers reach both extremes (including outliers); `[1,2,3,4]` yields `1, 1, 2.5, 3, 4` (unlike default Giac `median`, which returns `2`).

<a id="residuals"></a>

#### Which row is farthest from the fitted line?

For X = `[0,1,2,3,4]` and Y = `[0,1,7,3,4]` the least-squares line is `Y=X+1`. Row three has X=2, a predicted value of 3 and an observed value of 7. The signed residual is **+4**.

- **Lists:** Save X and Y to two free slots. If these are `L1` and `L2`, highlight `L1` in the catalog and press `NUM → 2 → F4 Plot → F4 Resid → ↑`. Expect `#3 X=2 e=4`. Substitute the actual Y slot number for `2`.
- **Python:** Run `show_data([0,1,2,3,4],[0,1,7,3,4])` and press `F4 Data → F4 Resid → ↑`. No list slots are needed.
- **Reading:** The center line is zero. Above it means the observation exceeds the fitted value. `←/→` wrap through original rows, `↓` goes to the last, `↑` jumps to the largest absolute residual (first in an exact tie). `F4 Plot` returns to the same row on the scatter plot. `F3 Fit` shows the fit. A large residual alone is not evidence of an outlier. No point is removed, and neither the fit nor `Ans` is changed.
- **Limits:** One row is insufficient, and equal X values do not define a unique slope. Two distinct X values in a two-point dataset or a constant Y give a perfect line. `~0` indicates roundoff-scale noise. If all residuals are this small, the plot stays flat and `↑` returns to the first row. `out of range` and `below range` flag overflow and underflow of a residual.

### 4.4 4-Curve 2D Plotter (`SYMB` / `PLOT` / `NUM`) & 9-Action Analysis

Draws up to 4 solid 2 px 16-level grayscale curves (`f1..f4`: shades `0 / 68 / 119 / 153`) for explicit `y=f(x)` and implicit equations `F(x,y)=G(x,y)` on a default `1:1` square window. Pressing `PLOT` from `Calc` reuses a matching curve or empty slot; if all 4 slots are full, `SYMB` opens without overwriting. Enable at least one curve when all are off. Invalid setup forms remain open for correction.

The initial `sin(x)` is a placeholder. Sending `x^2` directly from Calc uses f1; picking f2 explicitly keeps the curve in f2 without the placeholder. Confirm or toggle the starter in SYMB if you want to keep it as a real curve.

| View | Key / Combo | Action |
| :--- | :--- | :--- |
| **`SYMB`** | `↑/↓`; `ENTER` / `F1` or direct typing | Select `f1..f4`. A check indicates an enabled slot; the swatch matches the curve. Edit in-place with a scrolling 30-character window and the same input limit (`F3` inserts `y`, `F4` inserts `=`) |
| | `F2`; `F3` / `BACKSPACE`; `F4`; `F5` / `PLOT`; `SYMB` | Enable/disable slot; clear slot; Window Setup; draw plot; **`SYMB`** cycles **`Func → Param → Polar → Func`** |
| **`PLOT`** | `F1`; `←/→` (`SHIFT` 10 cols); `↑/↓` | Toggle `Trace` / `Pan`; trace or pan (hold-to-preview); in `Trace`, `↑/↓` cycles enabled curves & visible implicit branches top-to-bottom (reversible; still pans if only one point), `1`–`4` jumps to `f1..f4` |
| | `F2` / `+`; `F3` / `-`; `F4` / `SH+F4`; `BACKSPACE` | Zoom In; Zoom Out; merged explicit `Auto Y` ↔ `1:1` (`SHIFT+F4` flips to `Math` for Plot Analysis); reset default `1:1` window |
| | **`0`**; **`6`** (or `MATH → 6`) | **Pin `x`**: jump to `x=0` or enter any `x` (works in `Pan` too; returning to anchor, switching curves, Trace zoom, and `NUM` keep the exact abscissa; horizontal Pan, Pan zoom, or reopening releases it) |
| | **`5`**; **`7`**; **`8`** | [Live slope and tangent](#trace-tangent); **`7` Box Zoom**; **`8` Shade / Region / Integral Bounds** |
| | **`9`** (or `MATH → 9`) | **Signed integral** (explicit curves): defaults to visible x-interval; `↑/↓` picks From/To, `F1` clears, `F2` uses Trace `x`, `F3` sets `0..1`, `F4` swaps bounds, `F5`/`ENTER` estimates (`ON`/`F6` cancels, `F6` returns, no `Ans` change) |
| | `MATH` / `SHIFT + F4` | **9-Action Plot Analysis**: `1 Root`, `2 Minimum`, `3 Maximum`, `4 Intersect` (active + next enabled curve, ≥1 explicit), `5 Slope dy/dx`, `6 Jump x`, `7 Window Setup`, `8 Value Table (NUM)`, `9 Signed integral` |
| | `F5` / `SYMB`; `PLOT`; `NUM`; `SHIFT + PLOT` | Back to `SYMB`; **`PLOT`** cycles **`Func → Param → Polar → Func`**; open Value Table; Window Setup |
| **`NUM`** | `↑/↓`; `F1` / `F2` or `SHIFT + ↑/↓`; `F3`; `←/→` or `F4` | Scroll rows; page 6 rows; jump to `x=0`; change step (`SHIFT+NUM` manual start/step) |
| | `1`–`4`; `F5` | Select curve; cycle columns when >2 curves are active |
| | **`SHIFT + F1..F5`** (Table export) | Copy top-row `x` (`F1`), `f(x)` (`F2`), `[x,y]` (`F3`), or the 6 visible `X` (`F4`) / `f(x)` (`F5`) values to the clipboard (detail view supports `F1..F3`; paste directly into an empty List slot via `SHIFT + F1`; refuses implicit, undefined, or double-spacing-collapsed columns without touching the prior clipboard) |
| | **`NUM`** (press again in table) | **Single-row full readout**: shows current `x`, step, and all enabled curves (up to 17 significant digits, not extra precision); `↑/↓` steps rows, `NUM`/`ON`/`F6` returns to grid |
| | `ENTER` / `PLOT`; `ON` / `F6` | Trace first row in `PLOT` (pans only if outside window); back one level (detail → table → plot) without moving Trace |

In Plot Analysis (`MATH`), Up/Down wraps through nine items. The menu scrolls only when the focus leaves its six visible rows. Digits still open an item, `ENTER`/`F5` confirms, and `F6`/`ON` closes it.

- **2D Region Tools (`PLOT 7` / `PLOT 8`) & Unambiguous Axis Labels**:
  - **`PLOT 7` (Box Zoom)**: Arrows move solid corner, `F1` switches corner, `F2` moves whole box, `F3` toggles 4px/1px step, `F4` resets centered box, `F5`/`ENTER` zooms (works on implicit plots too).
  - **`PLOT 8` (Shade / Region / Integral Bounds)**: Left/right moves bounds, `F1` switches bound, `F2` drags span, `F3` cycles fill (to x-axis / $y>f$ / $y<f$ / between active & next explicit curve), `F4` full/center span, `↑/↓` or `1–4` selects curve; in x-axis style, `F5`/`ENTER` opens the signed-integral form.
  - **Axis clarity**: X labels cap at 20 chars to protect the 4-curve legend and switch to `x span:...` rather than truncating exponents or repeating rounded endpoints; narrow local Y windows show `y~center +/-half`.

<a id="trace-tangent"></a>
#### Copy a slope or tangent from Trace

Trace `x^2` at `x = −2` with `6 → −2 → ENTER`. Press `5` to see `f'=-4`. Open `MATH` (or `SHIFT + F4`); the bottom row now reads `Copy X`, `Copy m`, `Line`.

- `F2` copies the slope. `F3` copies a numerical line such as `(-4.0*(x+2.0)+4.0)`. Calc opens without changing its draft or submitting an expression. Press `SHIFT + )` to paste, then calculate or send it to PLOT. The two curves touch at `(-2,4)` but at `x=0` the line gives −4, not 0.
- `f'=` means the derivative was propagated alongside function values using the chain rule; `f'~` is a two-sided numerical estimate. Both are snapshots, not symbolic results or live links. The angle unit matters: for `sin(x)` at zero the slope is 1 in RAD, about 0.0174533 in DEG.
- `undef` or an unstable slope leaves the previous clipboard intact when copying the slope or line. Use compiled explicit curves for these actions. Corners, poles, endpoints or unresolved samples may be refused. A finite check cannot guarantee smoothness. For slow Giac curves, use the one-shot `MATH → 5`. For ordinary `Copy X`, `Copy Y` and `CopyXY`, toggle `5` back to the y readout before opening the menu.

- **Analysis, branch & integral notes**:
  - `MATH → 2/3` finds sampled min/max on the visible x-interval including endpoints. Example: `max((x-0.123)^2, x-0.25)` gives minimum at `x≈0.123` and `MATH → 6` (`0.25`) → `MATH → 5` gives slope `≈0.254`. Cancel slow curves with `ON/C`; finite grids can miss narrow peaks or unsampled gaps.
  - Branch order example: with sine in `f1` and a unit circle in `f2` near `x=0`, `↑` from `f1` enters the lower semicircle and `↓` returns to `f1`.
  - Signed integral (`9`) supports screened explicit RPN programs (constants, `x`, arithmetic, literal integer powers 1–8, `abs`, `sqrt`, `sin`/`cos`, `ln`/`log10`, `exp`). Example: `x² → PLOT → 9 → F3 → ENTER` gives `~ 0.33333333` (negative when reversed). Not unsigned area, a principal value, or a proof; poles, narrow peaks, oscillation, cancellation, or unsupported operators may be refused—use `int(expr,x,a,b)` in `Calc` for general cases.
  - `NUM` markers: `~` marks interpolation or implicit estimate, `eq` marks an implicit curve, `--` marks out-of-range. When absolute coordinates do not fit, the header displays `Base` and column 1 shows `x - Base` (e.g. `10¹⁵` with step `0.5` shows `0, 0.5, 1...`).

<a id="workflow-data"></a>

#### Walkthrough: 2D plot → NUM → List → statistics; or List → SYMB

1. **Graph and sample.** With `x` unassigned, type `x^2` from Calc and press the physical `PLOT → 0 → NUM`. In the table `SHIFT+(` copies the leading `[x,y]` pair; `SHIFT+F4` copies the visible X column and `SHIFT+F5` copies the current curve's Y column. Do not move the first row or change the step between copies if you want paired data. If a copy is refused, the previous clipboard may still be there; read the hint before importing.
2. **Import to an empty slot.** Stay in the same Calc session, press `SHIFT+7` and highlight an empty slot with the arrows (a number opens the slot). Press `SHIFT+)` or `SHIFT+F1` to import a draft. Check it and press `F5` to save. For the second column, return to the table and use another empty slot. Use `SHIFT+4` for proper rectangular matrix data; a single pair `[x,y]` is not a two-column matrix. Existing slots are not overwritten.
3. **Analyze or graph the fit.** Highlight the X list and press `NUM`; `F1` shows X statistics and `SHIFT+F5` opens the one-sample mean test from its report. For regression, select the Y list by number, then use `F3 Fit`; `SHIFT+F4` copies the fitted equation. In `SYMB`, open an empty formula row, paste with `SHIFT+)`, confirm with `ENTER`, then `PLOT`. Inspect the scatter plot to make sure the pairing is the one you meant.
4. **Use known data to check the path.** Enter `[1,2,3]` and `[5,7,9]` in separate empty lists (type the first item, use `F1` to append rows, and save each with `F5`). Highlight the first list, choose `NUM` and the Y slot number, and press `F3`. Expect slope 2 and intercept 3. Read the labels when choosing sample vs population statistics or confidence intervals.

---

<a id="python"></a>

## 5. MicroPython & Code Lens

### 5.1 Try Python without a computer (RAM-only Scratchpad)

Press `HOME` → `2` → `SYMB` to open the **RAM-only scratchpad**. Press `F4` → `ENTER` to insert `print()`, type `2`, press the square key, and press `F5` to see `4`. From results, `F1` returns to the editor and locates the line if the VM supplies one; an EOF error reported one line after the text points to the beginning of the last actual line. In any source preview, `F1 Edit` or `SYMB` copies the snapshot into RAM without modifying the file.

- Use the arrows to move within the draft. `SHIFT + ←/→` goes to the start/end of the line; `SHIFT + ↑/↓` goes to the start/end of the draft. The separate `input()` field during execution never changes the draft.
- Cap: **1,024 bytes** of printable ASCII and line breaks. When copying a file, UTF-8 BOM is excluded, but the cap applies to raw bytes before `CRLF`/`CR` → `LF` conversion. Scripts containing tabs or non-ASCII bytes can still be previewed and run, not edited.
- **Nothing is saved to disk; confirming exit, auto power-off, or power loss discards the draft.** Edit persistent programs on a computer and copy them over.

### 5.2 Copy a program from your computer and run it

1. Save a script on your PC (e.g. [hello.py](examples/python/hello.py)) as UTF-8 with a short ASCII name. File limit: **8 KiB** (including optional BOM; CRLF allowed; empty files and embedded NULs rejected).
2. **Hold `F2` at boot** for USB MSC data drive mode and copy `.py` files to the root (do not use `F3` EDB maintenance). **Eject on your PC first, then press `VIEWS` on the calculator.** No desktop Python or serial driver is needed.
3. On the launcher press `2` for `Python` (the built-in Math demo works without a disk): `ENTER` previews only; `F5` runs or repeats the loaded snapshot. The quick list scans up to 512 root entries and shows up to 24 ASCII `.py` names (≤63 bytes); use `F2 → Files` for subfolders, longer names, or more files.

<a id="python-rerun"></a>

**Rerun and reload are different.** On the result screen, `F5` restarts the loaded code with fresh Python variables. If you changed the file on your computer, safely eject the drive, return to the program list and open the file again.

```python
import math

print("Hello, HP 39gII!")
print("sqrt(2) =", math.sqrt(2))
for i in range(1, 6):
    print(i, i * i)
```

- **Interactive `input()`**: Copy [scale.py](examples/python/scale.py), press `F5`, and enter `34` then `-1.25e1` (`ENTER` after each) to get `Total: -425.0`. `input()` returns a string (empty line allowed, up to 64 ASCII chars) and echoes input (do not enter secrets). Wait time pauses the 30-second execution budget, not idle power-off.
- **Plot script data (`show_data()`)**: Run the built-in demo via `HOME → 2 → F5`, press `F4 Data` for the scatter plot, and press `F3` for `y=2x+3` (or copy [fit.py](examples/python/fit.py)). `show_data(x)` shows 1-column stats; `show_data(x, y)` shows a paired plot/fit/boxplot. Pass equal-length lists or tuples of 1–24 finite floats or integers with `abs(i) < 2**53`. Only the last valid snapshot of a successful run is shown; no `L` slots, `Ans`, or disk state are modified.

### 5.3 MicroPython Keybindings & Runtime Limits

| Screen | Key / Combo | Action |
| :--- | :--- | :--- |
| **Library** | `↑/↓`; `←/→` or `SHIFT + ↑/↓`; `ENTER` / `F1`; `F5` | Select / page; preview source; run directly |
| | `SYMB` / `SHIFT + F1`; `F2`; `F3`; `F4` | New RAM scratchpad; open `Files`; rescan preserving name; transfer help |
| **Source / Result** | `↑/↓`; `←/→` or `SHIFT + ↑/↓`; `F2` / `F3` | Scroll / page; jump to top / end |
| | `ENTER` (Source); `F1`; `F4`; `F5`; `F6` / `ON` | Source `ENTER` opens a RAM edit copy (**never runs**); `F1` edits (on Result with error, labeled `Locate` first); `Data` when available (else Help); run / rerun; back |
| **Transfer Help** | `F6` / `ON` | Return to the page you came from. Arrow, digit, and run keys do not dismiss Help or start a script. |
| **Scratchpad (`Editor`)** | `F1` / `ALPHA`; `F2` / `SHIFT+F2`; `F3` / `F4` / `SHIFT+F4` | Cycle `123`/`abc`/`ABC`; 1 space / 4 spaces (`Tab`); symbols / snippets / starter templates (`Start`, softkey bar flips on `SHIFT`) |
| | `NUM` / `SHIFT+NUM`; `PLOT` | Toggle line numbers / go to line; Code Lens matching-bracket jump & highlight |
| | `ENTER`; `SHIFT + arrows`; `SHIFT + BS`; `SHIFT + VIEWS` | New line keeping indent (+4 spaces after `:`); line / document ends; clear (`F5` confirm, `F6` keep); help |
| **Running / `input()`** | `ON` / `F6`; `HOME` / `APPS` | Request stop immediately; stop, reclaim worker, then switch |
| | `F1`/`ALPHA`, `F2`, `F3`, `F4`, `ENTER`/`F5`, `SHIFT+BS` | `input()` charset cycle, space, `e`, EOF on empty line, send, clear (`←/→` move, `↑/↓` ends) |
| **Data View** | `F1` / `F2` (press again for boxplot); `F3`; `F4`; `F5`; `F6` | Select X/Y; linear fit; scatter / [residuals](#residuals); rerun script; back to output |

- **Leaving a running draft**: With unsaved changes, HOME, APPS, or SHIFT+ON asks whether to discard. F6 Keep does not stop execution or discard typed input. F5 Drop requests a stop and leaves after cleanup. The script can finish on its own while the prompt is open.
- **Runtime limits**: Built-in [MicroPython 1.28.0](System/third_party/micropython/vendor/LICENSE) (MIT; double precision, `math`, big integers, GC) with no REPL, script filesystem I/O, or package installs. Each run starts a fresh VM and keeps the last 64 `print()` rows. Compilation shares the **24 KiB GC arena** (even short scripts can raise `MemoryError`). Limits of **30 seconds** or **1,000,000 checkpoints** are cooperative (a single C operation can delay cancellation; not a security sandbox—run trusted code only).

---

<a id="limits"></a>

## 6. Precision, Math Boundaries, Limits & Storage Recovery

### v3.5 CAS & Definite-Integral Pole Boundaries

- **Tangent expansion & multiple-angle equations**: Exact binomial `texpand(tan(n*x))` ($2\le n\le 63$) and pole-filtered `solve(tan(m*x)*tan(n*x)=±1, x)` (unbound real variable, RAD/DEG, $m,n\le 12$, $|m\pm n|\le 12$), strictly excluding denominator poles where $\cos(m x)=0$ or $\cos(n x)=0$.
- **Symmetric definite-integral pole rejection**: Non-integrable poles on symmetric finite or infinite intervals no longer return `0`: `int(1/x,x,-1,1)`, `int(1/x^3,x,-1,1)`, `int(cos(x)/x,x,-1,1)`, `int(sin(x)/(x^2-1/4),x,-1,1)`, and `int(x/(1+x^2),x,-oo,oo)` all return `undef`; `int(1/x^2,x,-1,1)` gives `oo` and `int(1/x^2,x,-1,2)` gives `undef`; removable/regular odd integrands `int(sin(x)^2/x,x,-1,1)`, `int(sin(x)/(1+x^2),x,-1,1)`, and `int(sin(x)/(1+x^4),x,-1,1)` return exact `0`.
- **Reversed numerical integrals & tiny-scale `fsolve`**: Reversed limits (e.g. `evalf(int(abs(x-1),x,5,-2))` → `-12.5`) no longer stop early on negative step norms; interval `fsolve` scales out tiny nonzero real factors (`fsolve(1e-180*(x^2-2),x,0..2)` → `[1.41421356]`).

| Resource | Limit / Rule |
| :--- | :--- |
| **Variable payload** | `12 KiB` total (`/calc_vars.txt` and `.bak` alternating) |
| **Ordinary variables** | Up to `24` bindings sharing `4 KiB`; values still exceeding `96` bytes after available encoding fallbacks, or too complex to serialize, are skipped; `VARS` truncates names `>23` bytes with ellipsis and blocks insert/delete on shortened rows |
| **Matrix / List slots** | `18` dedicated slots (`M1..M9`, `L1..L9`), up to `25` bytes/cell and `431` printed bytes/slot |
| **History / Editor** | Up to `64` short history entries (`255` bytes/result); Calc editor holds `191` bytes (oversized copy leaves input unchanged; use `ans`) |

<a id="ratio-round"></a>
### Why does `23/20` display as `1.2`?

**Fractions to decimals (F3 / DEC).** In Exact mode run `Digits(2)`, then `solve([20*x-23=0,3*y-1=0],[x,y])`. The answer is `list[[23/20,1/3]]`. F3 shows `list[[1.2,0.33]]`; press it again for the fractions. Two significant digits are not two decimal places. At an exact halfway point the even last digit wins, so 1.15 becomes 1.2. Use `Digits(12)` to restore the default precision after this check.

F3 leaves exact Ans, variables, history and mode intact. DEC uses machine approximations in subsequent steps. A residual around 10⁻¹³ is possible when you enter `23/20` in DEC, then `20*Ans-23`; retain fractions for strict equality. The correction applies to evaluated integer ratios and eligible lists and matrices. It does not replace mixed radical, symbolic or floating-point arithmetic. Very long results may still lack a preview; preserving the exact result comes first.

A primary DEC list or matrix may still use Giac’s own formatting. With `Digits(2)`, `solve(20*x=23,x)` in DEC can display `list[1.15]`. Extract `Ans[0]` to see the scalar `1.2`. Old history cards are not recalculated. Run the original expression again to refresh its preview.

<a id="vars-status"></a>
### Which values disappear when I leave Calc?

**`*q` means you can still use `q`, but its current value will not fit in an ordinary variable snapshot.** The star is not part of the name. Open `VARS` before leaving Calc. If you see `VARS: *RAM only`, keep the original input or save a shorter result if that meets your needs. An `F3` preview does not shrink the stored value.

- In `EXACT` with an unused `q`, enter `q:=harmonic(1000)`. `F3: view; variable RAM only` means you can still preview the decimal and use the exact value. `q:=2^3800` instead shows `Large variable: RAM only`. Only some direct assignments give an immediate hint; check `VARS` even if none appeared. An error from an unavailable `F3` preview may briefly cover the header, but the star remains visible.
- `VARS: first 24` is a display limit including matrix/list slots. `VARS: *RAM only (24+)` also indicates starred rows. The separate ordinary-name limit may exclude names that are not shown. An unstarred row does not guarantee enough total space or a successful write. Large integers may fit through the hexadecimal fallback even if their decimal display looks long.
- `Some variables not saved` means a snapshot **was committed but omitted some ordinary names**. Neither an omitted value nor the value it replaced can be relied on after restart. `Variables not saved` means a failed commit. `VARS: session only` after a failed read prevents overwriting the old snapshot. Dedicated `M1..M9` and `L1..L9` slots retain their all-or-nothing protection.

### Other limits and recovery

- **`VARS!` & `HIST!` protection**: If a direct CAS assignment makes a Matrix/List slot too large to serialize, commit fails rather than skipping the slot and overwriting the backup—simplify or clear it first. `VARS!` indicates a failed restore and blocks variable writes for the session rather than showing an empty catalog; inspect storage, exit via `HOME`, and reopen with `APPS`. Restore only trusted backups (Giac evaluates saved expressions). `HIST!` keeps new history session-only while protecting existing history files; variable and history files are independent. Ordinary decimal cells keep extra precision beyond Calc's rounded display (inspect in the cell editor); digits already rounded in older snapshots cannot be recovered.
- **Quick sum & summation limits**: Use `SHIFT + +` or `MATH → sum` to insert `sum(,x,,)`: expression, variable, lower limit, upper limit (inclusive). Both limits start blank. For a four-argument sum with an empty field, Calc keeps the draft instead of evaluating it and SYMB stays in the editor. Fill the field indicated by the prompt and caret. For 1 through 10, press SHIFT++, the X,T,Φ,n key, SHIFT+↓ twice, 1, SHIFT+↓, 10, ENTER. The result is 55. You can change the variable to `k`; `i` is the imaginary unit. There is no single ceiling: `sum(x^2,x,1,1000000)` returns exact `333333833333500000`. In `DEC`, the bounded real stream handles eligible real expressions up to 10,000 terms within a work budget: `sum(ln(x),x,1,5000)` gives `37591.1435089` at default precision. Positive log progressions also have a dedicated analytic shortcut: `sum(ln(x),x,1,1000000)` gives `12815518.3847`. This does not expand list limits. Unsupported expressions fall back to Giac; `EXACT` does not silently switch to `DEC`.
- **Closed form vs. prefix sum**: In `EXACT`, enter `rsolve(u(n+2)=u(n+1)+u(n),u(n),[u(0)=0,u(1)=1])` to obtain a list of closed forms, not a sum. Enter `sum(ans[0],n,0,10)` immediately afterward for `143` (terms 0 through 10, inclusive). To verify term 10 instead, enter `normal(subst(ans[0],n,10))` immediately after the original `rsolve` for `55`. A top-level `rsolve` in Calc keeps its exact closed form even in `DEC`, without changing the mode for later expressions. A new result replaces `ans`. For this Fibonacci recurrence, `normal(subst(ans[0],n,12)-1)` is another way to obtain `143`; that identity does not hold for arbitrary recurrences. If the display seems inconsistent with the initial values, use `CopyE` and `CopyR` on the history card to inspect the submitted expression and the result as text.
- **Display digits & scientific notation**: `SHIFT + HOME → ↑` chooses significant digits (CAS default `12`, or force `6`/`9`/`12`/`13`), and another `↑` toggles `Auto`/`SCI` (`←/→` changes, `F6` closes). Saved preferences affect new scalar decimals and `F<>D` decimal previews only (including matrices; the original `DEC` matrix follows Giac formatting)—not `ans`, stored values, plots, or prior history. `1e-309` is visible (subnormals lose precision); use `EXACT` `10^(-400)` instead of out-of-range `1e-400`. Extra display digits do not enable arbitrary-precision floating-point arithmetic.
- **Integer bases**: `integer_format(2)`, `integer_format(8)`, or `integer_format(16)` switches output base (`integer_format(10)` restores decimal); input accepts `0b`, `0o`, and `0x`. Prefixed 32-bit words use two's complement (`0xFFFFFFFF` = `-1`), so ambiguous magnitudes `2147483648…4294967295` stay decimal. M/L cells and snapshots prefer decimal (a shorter explicit `0x` literal may be used when needed). Legacy ambiguous leading-zero integers overflowing signed 64-bit octal trigger `VARS!` and protect the file in place; see [recovery notes](docs/HISTORY_AND_STORAGE_RECOVERY.md#integer-recovery).

<a id="settings-recovery"></a>

### 6.1 Settings, shutdown and recovery

- **Changing preferences:** On Apps press `F5 Set`. Choose a row with up/down and adjust with left/right; leaving Set attempts to save. Calc's angle, evaluation mode, natural display and digits are under Calc's `SHIFT+HOME`. Contrast and power mode can change live; leave normally and reopen or reboot to check persistence.
- **Settings look older than expected:** If a slot was unreadable at boot, R8 uses what it could read, or defaults if neither was readable. **It will not write while a slot is still unreadable.** When reads recover it merges only what you actually changed into the newest known settings and writes the other slot. Recovered settings you did not change take effect on the next successful boot. If the read failure persists, recent edits may not survive shutdown. Back up both slots before experimenting.
- **Shutdown and clock** — Release ON after `SHIFT+ON`. Safely eject exported storage before unplugging USB. If the screen stops responding while the system is still running, press and release `ON + F3` to request shutdown through the Loader. If the hardware clock never advances, the session clock starts at `~00:00`. If the clock stops during use, the session clock continues from the last valid reading. Adjust it in `F5 Set → Clock`. Session edits last until reboot. Normal hardware clocks still keep time across power cycles. Idle and low-battery checks run independently. [RTC and shutdown details](docs/RTC_RECOVERY.md)
- **Keep storage separate:** History is not variables; L/M slots are part of the variable snapshot. The Python Scratchpad, an unsubmitted Calc draft, clipboard and live `Ans` are not recoverable disk files. Save important values to a persistable variable/slot or record them on a computer before relying on a backup.

<a id="usb-archive"></a>

### 6.2 Back up or transfer over USB; roll back System

1. Leave Calc normally and turn off. Hold `F2` when starting up until **USB MSC Mode** appears, then connect to your computer. This is the normal writable user drive (writes stop on exit). **Holding F3 at startup opens USB EDB Maintenance for firmware, not the user drive.** Pressing desktop F2 after boot merely opens Files.
2. Copy a dated backup to your computer. If the files exist, keep both versions of each pair:

   | Data | Files in the user drive root |
   | :--- | :--- |
   | Named variables and M/L slots | `calc_vars.txt`, `calc_vars.bak` |
   | Calc history | `calc_history.txt`, `calc_history.bak`; also `history5.txt`, `history5.bak` |
   | System and Calc preferences | `existos_config.json`, `existos_config.bak`; old `existos_config.tmp` if present |
   | User files | Your directories, programs and notes at their original paths |

3. Copy scripts/text to the user drive if needed. **Eject or unmount it on the computer before pressing `VIEWS` on the calculator.** If the calculator displays `Sync err: [Views]`, release the key and press `VIEWS` again to retry. Do not unplug or remove power while the computer is still writing.
4. For firmware upgrade or rollback, back up first and check the toolchain and image hash in the [installation instructions](README_en.md#43-upgrading-an-existing-existos-install) and [Release & Rollback Ledger](docs/DEVICE_VALIDATION.md). **`v4.3` requires flashing both `OSLoader.sb` (`1408 b`) and `ExistOS.sys` (`1984`) as a matched pair** so Loader shutdown/RTC hardening matches System. If the toolchain is unknown, stop rather than trying the other toolchain. System rollback cannot undo file operations or merge old history. Do not format a drive just to recover settings or history.

<a id="troubleshooting"></a>

### 6.3 Troubleshoot by symptom

| Symptom | First check |
| :--- | :--- |
| The softkey or shortcut does something else | Check the page and bottom label: a modal, history, Wrap or a read-only view may own that key. Press SHIFT first and look for `SH` before the target key. On the Base-N `A-F` keypad, F6 enters digit F. |
| Paste is refused or gives the wrong content | Check whether you are using Files paths or Calc text, and that you stayed in the same session. A missing NUM value, refused number or overlong text can leave the previous copy intact. Empty-slot and empty-cell rules differ from a Calc draft. |
| `VARS!`, `HIST!`, or unsaved preferences | Write down important inputs and values, back up the files above, then exit normally and reopen. Distinguish a read problem, a size/entry limit, and a failed write before changing anything. |
| Script missing from Python Library, or rerun shows old code | Find it in Files; check the extension, size and Library scan limits. F5 reruns the current loaded snapshot; reopen the file to load the changed version. |
| Missing curve, clipped formula or `undef` | Check the enabled SYMB row, window/table range, angle mode and mathematical domain. Undefined does not mean zero. Pan the full-screen view for a long result, or use `Ans` indexing rather than copying clipped text when `Ans kept` appears. |

### Bilingual `MATH` Search & Cross-App Help

Open `MATH`, then use Left/Right for categories and Up/Down to select a command. The footer explains the highlighted command's parameters in the active language while the left column preserves the original insert template. `ENTER` or `F5` inserts stock Giac syntax. In either language, type a command name or at least two contiguous Chinese pinyin initials directly without `ALPHA` (e.g. `int`/`jf` for integration, `qh` for summation, `ls` → `det`, `lmc` → `lname`, `ljgl` → CDFs). Command prefixes rank first, then exact initials, command-name substrings, and pinyin-initial prefixes; mid-name contiguous initial fragments follow behind existing hits. Collisions stay listed. Left/Right scopes the category, `F3` clears, and `F6` cancels without changing the draft. All **339 entries** carry English and Chinese parameter notes (not exhaustive for every overload). `Study Lab` tools show help via `F4`. `VIEWS` toggles surface/slice in `3D Plot` and source/result in `Python`; `SHIFT + VIEWS` opens local help in both. Filenames and program output are not translated.
