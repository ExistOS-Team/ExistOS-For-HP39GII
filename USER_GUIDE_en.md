# ExistOS v5.0 · User Guide

[简体中文](USER_GUIDE.md) · [Project home](README_en.md) · [Install and roll back](docs/INSTALL.en.md) · [Sheet tutorial](docs/SHEET_GUIDE.en.md)

For **HP 39gII · v5.1 (Architecture R3 · `+A3`, including Workflow R1–R2 & Power R2)**. Softkeys `F1–F6` change with the current screen—just follow the labels along the bottom bar. Each example below starts from the desktop or the stated view.

**Jump by task:** [Calculate](#calc) · [2D graphs](#plot) / [3D surfaces](#surface) · [Data and fitting](#data) · [Solve](#solver) / [Matrices](#matrix) · [Systems](#systems) / [Probability](#chance) / [Reference](#reference) · [Python](#python) · [Sheet](#sheet) · [Files and USB](#usb) / [Settings and recovery](#settings)

## 1. Getting started

Learn these keys first:

| Key | What it does |
| --- | --- |
| HOME | Return to Calc |
| APPS | Return to the desktop; press again on the desktop to focus app 1 |
| 0–9, arrows, ENTER | Open an app directly by its digit, or move the focus and press ENTER or F1 |
| F1–F6 | Perform the corresponding softkey action; F6 usually goes back or cancels, but opens Plot on the main Calc screen |
| ON/C | Clear the current input or stop a calculation/script; not a global Back key |
| VIEWS | Switch between visible segmented views in the header; usually does nothing without those tabs |
| SHIFT + VIEWS | Three-page key reference; Calc, Python and other apps offer contextual help |
| SHIFT, ALPHA | Secondary functions and letters; check the SH/letter state in the header |
| SHIFT + ON | Save the session and power off normally; wait for the save or error message |

In this guide, `→` means successive key presses and `+` means a combination or modifier. X is the physical **X,T,Φ,n** key, BS is Backspace, and `(−)` enters a negative sign rather than binary subtraction. Gray digits in menus are shortcuts; the exception is the MATH catalog, where typing a number searches the catalog.

### The desktop

Press APPS. The two rows are arranged as follows; digit shortcuts do not depend on focus.

| First row | Second row |
| --- | --- |
| 1 Calc | 6 Matrix |
| 2 Python | 7 Systems |
| 3 3D Plot | 8 Chance |
| 4 Data | 9 Reference |
| 5 Solver | 0 Sheet |

The desktop softkeys are F2 Files, F3 Term, F4 Sys, F5 Set and F6 Info. **APPS → SHIFT → 0** also opens Files; SHIFT+4 and SHIFT+7 from the desktop open the matrix and list slots respectively. Use HOME and APPS to switch workspaces without backing out of every nested view.

### Try it in three minutes

1. HOME, type `2+3`, then ENTER. The result is 5.
2. APPS → 0 to explore the built-in Sheet. VIEWS moves through the Page, Table, Cases and Library views. See the [Sheet tutorial](docs/SHEET_GUIDE.en.md) for the full workflow.
3. HOME, clear the current draft, then **X → x² → PLOT**. Trace the parabola; F6 returns.

**Take a result to Calc and back.** Use the normal Send/to Calc command on a Reference, Solver, or Data stats/fit result. After working in Calc, APPS → 9, 5 or 4 returns to the same source view and selection: no need to re-enter the unit value, choose the root again, or reselect the fit parameter. This is a within-session return, not a replacement for saving. A full draft or unavailable memory leaves you at the source.

<a id="calc"></a>
## 2. Calc: expressions and equations

Calc has two independent drafts, A and B. Press VIEWS on the main input screen to switch. Use Calc for arithmetic, trig, powers, logs, exact fractions and approximations; the built-in CAS handles symbolic algebra, calculus, equations and matrices.

### Settings and natural input

Press **HOME → SHIFT → HOME** to open Calc settings. **VIEWS**, not F2, cycles through Calc / Input / System.
- Calc: angle mode, result format, decimal notation, digits and 2D results. Select with Up/Down and change with Left/Right or F5.
- Input: choose Natural or Linear layout. A fresh configuration defaults to Linear. Natural input and 2D results are separate options. In Natural mode, Auto solve is also available.
- Alpha mode can be Once or Lock. In Once mode, ALPHA enters one letter: ALPHA → 2 gives y. SHIFT+ALPHA switches continuous letter entry; use the header to check the active case/mode.

Press F6 to return. An unfinished template or second equation may prevent switching to Linear; complete or remove that structure first.

The examples below use Natural layout and exact results. Enter each physical key in sequence. A complete expression can be submitted directly from any slot.

| Task | Keys | Expected result |
| --- | --- | --- |
| Add stacked fractions | 1 → a b/c → 2 → Right → + → 1 → a b/c → 3 → ENTER | 5/6 |
| Definite integral | F1 → 2 → X → Left → 0 → Right → 1 → ENTER | 1/2 |
| Sum | SHIFT → + → X → Left → 1 → Right → 3 → ENTER | 6 |
| Square, power, root, absolute value | x²; xʸ; SHIFT → x²; SHIFT → (−) | Inserts the corresponding structure |
| Factorial | 3 → SHIFT → × → ENTER | 6 |

Natural editing essentials:

- ÷ is ordinary division (`8÷4÷2=1`); a b/c creates a stacked fraction. If an operand precedes the cursor, a b/c takes the nearest complete operand as the numerator. For example, after `1+2`, it takes only 2. To use the entire sum, press **SHIFT → F1 (Wrap) → F5 (All)**, then a b/c.
- Up/Down moves between slots or limits in the active structure; Left/Right crosses slot boundaries or exits a structure. After filling an integral's body, Left goes to the lower limit and Right to the upper limit. Up outside the integral can return to its upper limit. SHIFT+Down/Up moves to the next/previous parameter.
- BS removes ordinary characters. Immediately after creating an empty template, BS can undo the insertion. At the right edge of a completed 2D structure, the first BS normally highlights the whole term; release and press BS again to delete it. An arrow key dismisses the highlight. Do not hold BS to confirm a structural deletion.
- Tall input automatically expands and scrolls. SHIFT+F4 toggles manual expansion/adaptive height. Ordinary multi-argument functions, lists and matrices can remain linear; not everything needs a 2D layout.
- Mind the scope of operations. Factorial inside the exponent gives `2^(3!)=64`; leave the exponent with Right before factorial to get `(2^3)!=40320`. Check the cursor's level when editing.
- MATH, F1 CAS and F2 Func insert templates. SHIFT+VARS opens Symbols, with VIEWS switching to Units. CAS commands use ASCII syntax, e.g. `sqrt(2)` and `int(x,x,0,1)`, so they can be exchanged with a computer.
- An expression holds at most 191 bytes, including parentheses and template characters. If a slot is empty or the expression is too long, correct it rather than expecting a truncated calculation.

### Direct equation solving and explicit CAS

With Auto solve enabled in Natural layout, enter **2 → X → + → 3 → SHIFT → . → 7 → ENTER** (SHIFT+. inserts the equals sign). The result is `x = 2`, without writing `solve`. The result is not assigned to x.

Two-equation exercise (set Alpha mode to Once):

1. Enter `x+y=5`: X → + → ALPHA → 2 → SHIFT → . → 5.
2. Press **F4 (Menu) → F4 (Eq opts) → 4 (Add second equation)**.
3. Enter `x-y=1`, then ENTER. The result is `(x,y): [[3,2]]`; the columns are paired solutions, not independently sortable lists.

An expression without an equals sign is not automatically a root-finding problem. Auto solve handles recognizable equations only. When variable denominators or other domain-sensitive expressions raise a domain check, use explicit `solve(equation,x)` or `fsolve(equation,x,guess)` and check denominators, branches and periodic solutions. Eq opts also offers Evaluate original; disable Auto solve in Input settings if preferred. Assignments with `:=` and comparisons are not silently rewritten into equations to solve.

### CAS templates, searching and reuse

- F1 CAS offers differentiation, integration, solving, factoring, expansion, simplification, series and substitution templates; F2 Func contains approximation, rounding, integer, list and matrix commands.
- MATH opens the searchable catalog. Type a name, use the category softkeys to change category, F3 for the full syntax/parameters, F5 or ENTER to insert. Fill required slots before evaluating. Check the catalog rather than guessing a command name.
- Define variables/functions with `a:=5` or `f(x):=x^2`. VARS lists and inserts by category; F4 deletes after confirmation. Ans (SHIFT+ENTER) recalls the last result.
- **F5 Hist** opens a separate searchable history of expressions and saved results. For example, enter 5 to find the 5/6 record; clear the query to see all records. Arrows select, F2 recalls the expression, F3 views it, F4 immediately deletes the selected record without a second confirmation and F5 inserts its value. Up on an empty draft enters inline history, with a different softkey bar: F4 opens the 2D view; SHIFT+F4 or BS immediately deletes the selected record. History deletion does not change Ans or variables. Clear History in F4 Menu also acts immediately, so use it carefully.
- F3 F<>D toggles an eligible exact/decimal result. Approximations are marked with `~`; matrices may display other actions. ON/C stops a long CAS job. An error or manual cancellation is not a mathematical statement that there is no solution.

<a id="plot"></a>
## 3. 2D plotting: one object, multiple views

Type `x^2` in Calc and press PLOT (or F6 Plot). The plot initially opens in Trace mode: Left/Right moves the cursor and +/− zooms. F1 switches to Pan, where arrows move the viewport; press F1 again to return to Trace. F2 opens Objects, F3 Math/analysis, F4 View and F6 Back. NUM opens the object table; SYMB opens definitions. Multiple objects use the same G identifiers in the editor, legend and table.

**Exercise: show the tangent and normal at exactly x=1.**

1. In the parabola plot, press **F3 → 7 (Jump x) → 1 → ENTER**. The readout is `G1 x=1 y=1`.
2. **F3 → F2** opens the tangent/normal preview. The tangent is `y=2*(x-1)+1`; press F2 to switch to the normal, `y=-0.5*(x-1)+1`.
3. F3 shows details, F5 copies the equation, F6 returns to the plot. NUM shows nearby sample values.

The graph workspace supports explicit and implicit curves, parametric and polar curves, vector fields, regions, and data/fit objects. Not every analysis applies to every object. Try the default implicit circle from an empty graph workspace using **SYMB → F1 → 2 → PLOT**: `x^2+y^2=1`. Replace an object's formula in its editable fields and use Save when complete. For parametric/polar objects, t/θ is a parameter, not a G identifier.

A narrow object-table cell shortens the mantissa rather than cutting off the exponent. **F5** copies the underlying coordinates, not the shortened screen label. If the distinction between two values would be lost in Calc, the copy is refused and the clipboard is preserved. In the local-parameter table, **SHIFT → F5** copies six y values, **F6** returns to the original cursor, and **ENTER** locates the selected x only if it is inside the current viewport.

Fast explicit objects can also use a local parameter a. Enable it in the object definition, then open Param a in the analysis menu and change its bounds/step to explore the curve and table in the same viewport. This does not change a CAS variable named a. Roots, intersections, extrema, slopes and areas depend on the object type, sampling and view. If a result is uncertain, narrow the range or cross-check the root; pixels touching on the screen are not a proof.

<a id="surface"></a>
## 4. 3D plotting

APPS → 3 opens the independent surface workspace. The initial example is `z=sin(x)*cos(y)`. Use arrows to rotate, +/− to zoom, F1 to edit z(x,y), F2 for examples, F3 for mesh/shading, F4 for the XY range (automatic Z) and F5 for Trace.

Exercise: press **F5 → Right → PLOT** on the default surface. This opens an X-Z slice through the traced point. F1/F2 switch X-Z / Y-Z (fixed y or x); Left/Right examines values and F5 locates that sample in 3D. VIEWS switches Surface/Slice; F6 returns. Changing the sampling domain is different from zooming the view. This is a finite-grid renderer of single-valued surfaces; breaks, occlusion and shading are not analytical proofs. Cancel a long sampling job instead of removing power.

R9 fixes normal/idle shutdown recovery of the committed surface and pending sampling operation. Deliberate ON/F6 cancellation still cancels; not every unconfirmed action is executed again.

<a id="data"></a>
## 5. Data: observations, fitting and residuals

APPS → 4 opens Data, a numeric worksheet with up to 256 rows and four columns A–D. Blank means missing; zero is a real observation. Data, Sheet cells, CAS lists L and matrix slots M are separate data spaces.

**Exercise: three observations `(0,1),(1,3),(2,5)`.**

1. Starting at A1 in an empty worksheet, enter **0 → ENTER → 1 → ENTER → 1 → ENTER → 3 → ENTER → 2 → ENTER → 5 → ENTER**. A is X, B is Y.
2. Press VIEWS for Stats: the mean of A is 1. Press VIEWS again for Fit: `y=2*x+1`, R²=1 and RMSE near zero.
3. In Fit, F2 compares other models. F4 opens the residual plot; F4 can open the observation rows (follow the current bar). From these views, inspect large residuals, locate the source observation or exclude a point. Excluding is not deleting.
4. Return to Table, use **F4 File → 1 Save data** to save the worksheet and model. F6 cancels a pending cell edit or returns to the previous view.

Table softkeys: F1 Cols, F2 Rows, F3 Graph, F4 File and F5 Edit.
- Column operations can select X/Y, sort complete rows, clear a column or transform columns. Confirm destructive edits first. For unevenly spaced measurements, choose the three-point derivative or cumulative trapezoidal integral where appropriate; never bridge missing segments or differentiate duplicate X coordinates. Preview before applying.
- Stats provides column selection, measurements/uncertainty (Type A and optional Type B), tests and histogram/box plots. F5 sends the current complete result to Calc. An unavailable statistic is not zero.
- Models include linear, polynomial, logarithmic, exponential, power and through-origin fits. Comparisons use the same complete X/Y rows. A high R² is not evidence of good extrapolation: check RMSE, residuals and the usable sample size. The through-origin R²(0) definition differs from the centered R² of intercept models. Exponential/power data must be in the model domain.
- The File menu exchanges data with list slots and imports/exports CSV. Keep the original observations and source files. Saving the worksheet is not the same as exporting for a computer. See [File exchange](#usb).

**Save a reviewed fit.** Exclude a row in residual review, return to the table, then use F4 → 1 to save. Opening the saved analysis again uses the same fit rows without removing raw observations. For (0,1), (1,3), (2,5), (3,100), excluding the last point gives `2*x+1`; including all four gives `29.9*x−17.6`. If the fit selection is unreadable, do not treat visible observations as proof that the fit is valid; check your backup. CSV and older firmware carry/read raw observations, not this selection. Back up the whole volume; keep `labdata1.dat`, `labdata2.dat` and any `labfit1.dat`, `labfit2.dat`, `labmodel.dat` together. Manually omitting a companion can lose the exclusions.

<a id="solver"></a>
## 6. Solver

APPS → 5 opens Solver. F1 selects polynomial, linear system, scalar root search, formula rearrangement, nonlinear two-/three-variable systems and ordinary differential equation modes. Fill fields and run using the softkey bar; inspect multiple results one at a time.

**Exercise: solve x²−9=0.** In Polynomial, choose degree 2; set coefficients to 1, 0 and −9 from top to bottom (the initial example). F5 produces the first root, −3; F3 Next shows 3. Check the residual readout.

- Polynomials support real and complex roots of degree 2–6; linear systems use an augmented matrix for 2–4 unknowns. Check singular or ill-conditioned inputs rather than trusting a single number.
- Formula rearrangement: F1 → 4, then write an equation or select one with F4 Lib. F5 Next opens its fields; choose the target (marked `[?]`), fill the other values (`·` means blank), then solve. Case and dimensional consistency matter. Save your own favorites to reuse the equation with new values.
- Scalar/nonlinear numerical methods depend on bounds or starting guesses. A small residual confirms substitution, not that every root has been found.
- ODE mode uses RK4 numerical samples. After a successful solve, follow the Table action to view y(x), the phase plot or import into an empty Data worksheet. It is not a general analytical solution and does not overwrite existing observations.

<a id="matrix"></a>
## 7. Matrices and lists

APPS → 6 opens M1–M9, with each matrix up to 5×5. Arrows select the slot. F1 Edit, F2 Clear (with confirmation), F3 Tools, F4 Insert, F5 Eval.

**Exercise: determinant of a 2×2 matrix.** In empty M1, press F1, then **1 ENTER, 2 ENTER, 3 ENTER, 4 ENTER, F5 Save** to create `[[1,2],[3,4]]`. Press **F3 → 1 (Determinant) → F5**; the result is −2. F6 returns and M1 remains stored. Inside the editor, F1/F2 add rows/columns and F3 enters i.

Tools include determinant, inverse, row reduction, multiplication, eigenvalues, linear systems, transpose, SVD, rank and trace. Browse the additional menu pages. Choose actual operands and check dimensions and exact/real/complex requirements. Result actions copy, insert or, where applicable, save to a matrix slot; a scalar is not a matrix result. Calc also accepts `det(M1)`, `inv(M1)` and literal lists/matrices. SHIFT+7 at the desktop opens the list slots.

The Matrix → Python numeric bridge supports only finite real matrices, 1..5 rows by 1..5 columns. It does not silently turn symbolic expressions, complex numbers or exact fractions into floats.

<a id="systems"></a>
## 8. Systems and circuits

APPS → 7; VIEWS switches Control / Circuit. Control includes transfer ratio, poles/zeros, cascade, step presets and PID + plant. Circuit includes RC, RLC impedance, gain/divider, dB/voltage, combining impedances and E24 matching. Verify the active view before pressing a digit.

### Control systems

General analysis covers continuous-time SISO, real-coefficient rational transfer functions of order up to three, with numerator degree no greater than denominator degree. It is not a z-domain, delay or nonlinear simulator.

**Exercise: phase margin of H(s)=2/(s+1).**

1. Choose 1 on the Control page to open the coefficient table. Columns are s³, s², s and constant; rows are N and D. The initial model is N=1, D=s+1, with focus on the N constant. Replace 1 with 2.
2. **F5 Modes → 7 GM/PM**. Assuming unity negative feedback, the result is `ω=1.732051 rad/s`, PM=120°. No finite positive-frequency gain-margin crossover is not a zero reading or a proof of stability.
3. The analysis view menu includes Bode gain/phase, Nyquist, root locus, step response, poles/zeros, GM/PM and loop tuning. Bode gain is in dB, phase in degrees and frequency in rad/s; circuit frequency is usually in Hz.
4. Use arrows to inspect samples, F4 to change the range, and the current softkeys to switch modes or send a valid reading to Calc.

For a linked RC/RLC model, choosing Default or Wide explicitly keeps the whole frequency, time and gain preset. Manually editing one field locks only that field. Untouched ranges can still follow changes to the circuit.

**Read gain, phase and margins at one frequency.** From the coefficients, press **F5 Modes → 9 Bode pair**. From either single chart, **PLOT** switches presentation without moving the cursor. The two stacked charts have separate dB and degree axes and share the logarithmic frequency axis. F1/F2 open the full gain/phase charts at the same sample. Principal phase is shown from −180° to +180°; lines break at a wrap or undefined sample. **SHIFT → F4** reads a typed frequency; F5 inserts `[dB, degrees]` into Calc. SHIFT+F1/F2 sends the sweep to Data/CSV.

The paired readout reports a single PM or GM only for a reliable, unique finite crossing. Multiple, continuous, uncertain `?` and absent crossings are different cases. **F3 GM/PM** opens the existing crossing list, including each frequency; **F6** returns to the same cursor. The margin search covers 1e−6 to 1e6 rad/s independently of the plot range, and does not certify closed-loop stability.

Root locus uses the unity-feedback characteristic equation (D+K N=0). Step response shows the entered H(s), not H/(1+H). The Nyquist plot samples a finite frequency range and does not count winding or establish stability automatically. Inspect each crossover separately; axis poles, narrow responses, common factors and out-of-range behavior need independent checks.

### Circuit tools

**Exercise: ideal series RLC half-power bandwidth.** From the desktop press **7 → VIEWS → 2**, select Series, and set R=100 Ω, L=10 mH and C=1 μF (the initial example). F3 BW shows f₀≈1591.549 Hz, fL≈983.632 Hz and fH≈2575.181 Hz; bandwidth is the difference. F2 plots impedance for frequency tracing; return to change parameters. Parallel mode has its own readings: do not apply series formulas to it.

RC design, impedance and E24 selection calculate an ideal model or nominal component value, not a physical measurement. Check units, angle mode and rectangular/polar impedance format. Zero total admittance denotes an open circuit, not zero impedance.

<a id="chance"></a>
## 9. Probability and inference

APPS → 8; VIEWS switches Dist / Test. F1 Law chooses Normal, t, chi-square, F, binomial, Poisson, Uniform, Exponential, Geometric and other distributions. F2 Query chooses left tail, right tail, interval, quantile or density/mass. Fill parameters, then F5 Run.

For the initial Normal law, set mean 0, standard deviation 1 and x=1. F5 on left-tail P(X≤1) gives 0.8413447461. A one-count change can alter a discrete tail probability, so check the inequality. Probability, density and quantile are different results.

Test includes one-sample t, independent-sample Welch t, paired t, chi-square variance and ANOVA. It can use Data observations. Independent observations and before/after measurement pairs need different tests; paired analysis uses rows with both values present. Review H₀, the alternative, significance/confidence level and usable sample sizes; scroll down longer forms. A p-value is not the probability that H₀ is true. The conclusion depends on sampling and model assumptions.

<a id="reference"></a>
## 10. Engineering reference

APPS → 9; VIEWS cycles Units, Const and Base.

- **Units:** F1 Group, F2 From, F3 To, F4 Swap, F5 Insert. The default converts 1 m to 3.2808398950131 ft. Editing the result can reverse the conversion; check the direction.
- **Constants:** press VIEWS from Units initially to see the speed of light, c=299792458 m/s. Use the labeled actions to browse, classify, convert units and insert with/without a unit.
- **Base/bit tools:** view one integer in DEC/HEX/OCT/BIN. F1 selects 8/16/32/64 bits and signed/unsigned, F2 opens bit tools (logic, bit fields, etc.), F3 UART divider, F4 IEEE-754 binary32 (the HEX input row can offer A–F entry), F5 sends an eligible value to Calc. Confirm the loss of high bits before shrinking word size. Byte-order changes are not unit conversions.
- UART/PWM use specified integer divider/counter models, not every chip's register conventions or actual clock error. Non-finite IEEE values are not ordinary real numbers for insertion into Calc.

<a id="python"></a>
## 11. Python

APPS → 2 opens the MicroPython environment. Select Math demo, ENTER previews the source, F5 runs it. Scroll the output with arrows; ON stops execution. Use `print()` to display results. VIEWS switches between an executed source and its output; viewing an old result is not running again.

**Write a script on a computer:**

1. Save the following as UTF-8 `study.py`. Copy it to the calculator's user-disk root using [File exchange](#usb); use Files for scripts in subdirectories.

   ```python
   print(37)
   ```

2. APPS → 2, select study.py → ENTER → F5. The output is 37. F2 Files reaches subdirectories; F3 Reload refreshes the library.
3. F1 or SYMB in the source preview edits a RAM copy. SYMB in the library starts/recalls a RAM draft; F2 Space, F3 Sym, F4 Code templates. F5 runs the draft. Editing a copy does not overwrite the disk script; a parked RAM draft is separate from an independently launched file.

**Keep two exercises as two scripts.** In the RAM draft editor, press **SHIFT → F5 (Save copy)**, check the name, then ENTER or F5. The default is `/draft.py`; add 2 to make `/draft2.py`. A copy of a short ASCII-named source gets a suggested new name. Save never replaces the original, an existing file, or an unconfirmed temporary file. It does not run the program. Use 1–24 ASCII letters, digits, hyphens or underscores; the .py suffix is automatic. Find the saved script at the root in Files or copy it from USB mass-storage mode. Plain F5 still runs, and F6 still keeps the draft.

Scripts are limited to 8 KiB, handheld editing to 1024 bytes, execution to a 30-second budget and `input()` to 64 bytes. Scripts have no direct filesystem I/O; this is not a full desktop Python environment. Run only trusted scripts. Low memory, timeout, errors and manual stop are different outcomes.

**Exchange numeric values.** Open Data and finish the pending cell edit before reading a parked column from Python. For example:

```python
xs = data_col('A')
write_col('C', [None if x is None else 2*x for x in xs])
```

None means missing. Staged values appear only after successful execution. On the result page, F3 reviews and F5 applies to an empty target column. Return to Data and use File → Save data to persist it; the original column is not automatically changed. For the matrix bridge, start with a saved APPS 6 matrix and choose a source with F4 in the Python source preview, e.g. `matrix_get('M1')` and `matrix_set('M2',[[1,2],[3,4]])`. Review/confirm can write only into an empty slot. Errors or stop do not commit staged writes. The Help view lists available methods and limits.

<a id="sheet"></a>
## 12. Sheet & 118-Element Periodic Table

APPS → 0 opens Sheet (Datum Sheet). Press `VIEWS` to cycle `Pg / Tbl / Cas / Pk` (Page, Table, Cases, Library); pages without raw tables skip Table automatically.

- **Reusable notebooks**: Keep lab records, parameters, live formulas, plots, and engineering examples in a single plain-text `.dnb.md` file that updates live and round-trips cleanly with offline [DatumSheet Studio](tools/DatumSheet-Studio.html). See the [Sheet Tutorial](docs/SHEET_GUIDE.en.md) for a full walkthrough.
- **118-Element Periodic Table**: From the Library, open template `2` (*Periodic & Chem*) and press `ENTER` for the full 18-column grid with Ln/An rows. Move with the arrows, press `F1` for details (family, shells, electronegativity, CIAAW 2024 atomic weight, and molar mass estimate), `F2` to jump by atomic number (or `ALPHA` for symbol), and `F5` to load supported standard atomic weights into stoichiometry formulas.

<a id="usb"></a>
<a id="usb-archive"></a>
## 13. Files, USB and backup

### Manage files on the calculator

F2 or SHIFT+0 from the desktop opens Files. Arrows and visible digits select a file without opening it; only F5/ENTER opens it. F1 searches, F2 reloads, F4 deletes after confirmation and F6 goes up a level. F3 opens Actions: 1 Rename, 2 Copy, 3 Cut, 4 Paste, 5 New folder, 6 New file, 7 Places. A digit performs the action or opens its name form. In a name form, ALPHA cycles lowercase/uppercase/numeric entry and ENTER/F5 saves. Copy/Cut supports files only, not recursive folder copies. Select the source, navigate to the destination folder, then use F3 → 4 Paste. An existing same-name file is not overwritten. Search offers all files/.py/folders and handles long filenames and large directories. Characters missing from the built-in font may display as Unicode escapes: the name itself has not changed. Do not delete unfamiliar system or dual-generation archive files.

**Use a folder as a project.** Put notes, a `.dnb.md` formula notebook, measured CSV and a Python script in an ordinary computer folder and copy it to the data disk. No separate project format is needed. Files opens the normal Sheet preview; opening a `.py` does not run it. For CSV/TSV, preview first, then choose F5 ToData. Previewing or canceling does not rewrite the source. The [LAB01 calibration example](examples/projects/LAB01) lets you compare Data, Sheet and Python results against the same observations and notes.

**Keep a place.** From the file list use **F3 → 7 Places**. F1 pins the current folder; F2 pins the previously selected file or subfolder. In an ordinary text viewer use **F5 → F2** to remember this page, then F6 to resume reading. Marking the same document updates its single readpoint. Five places are available, with no automatic eviction. Arrows/digits select, ENTER/F5 opens, and F4 removes only a place. Pin a CSV from its file list: the CSV/TSV viewer still assigns F5 to Data.

**Read longer text.** Arrows scroll a row, F2/F3 page, F1 jumps to the beginning, F4 to the real end, and F6 returns. On a 1 MiB note, Last no longer stops at the old 4 KiB preview boundary. The reader fetches small windows as needed. A very long line without a newline can wrap early at a window seam. This is a text viewer, not a PDF/Office reader or an inferred table of contents. Sheet notebooks already support authored `@section` headings.

A successful folder rename or file move on the calculator updates affected places; deleting the source removes its place. If a computer moves/replaces a document, Files does not substitute a different file with the same name. If the original path, cluster, size, timestamp or short readpoint sample fails verification, open the real source and pin it again. Scrolling does not write marks. Follow the message if the disk is unavailable, full or contains a protected file. Back up the entire disk, including root files `DBMARK0.DAT`, `DBMARK1.DAT` and `DBMARK2.DAT` if present.

### Computer and user disk

1. Finish work and power off normally with SHIFT+ON. Hold F2 while powering on to enter **USB MSC Mode**, then connect to the computer and use the data disk. Boot F3 is a maintenance entry, not the everyday data disk.
2. Before the first exchange, an update, rollback or archive recovery, copy the entire user disk somewhere else, retaining original filenames and directories. Do not overwrite unknown files. Cancel unexpected format or volume-repair prompts.
3. When copying finishes, safely eject the volume on the computer; press VIEWS on the USB screen to exit. If a sync error appears, keep the connection and follow the retry prompt. Do not force exit by unplugging or removing power.
4. Files shows new files; Python, Data and Sheet each import their own formats. Flashing System/Loader is a separate operation; see [Install and roll back](docs/INSTALL.en.md).

### Import/export measurement CSV

Create this `study.csv` (or a valid TSV) on the computer. Keep the source:

```csv
A,B
0,1
1,3
2,5
```

Data must be a saved, empty worksheet with no pending edit; otherwise import is refused. Back up the old worksheet first.

1. Find and open `study.csv` in Files, press **F5 ToData**.
2. Check 3 rows × 2 columns. F1 toggles the header row; F2/F3 inspect columns. F5 imports, F6 cancels. Labels and units can be seen in the preview but do not become metadata on Data columns A–D.
3. In Data Table, use **F4 → 1** to save or **F4 → 7 → empty digit slot** to export one of `DATA0.CSV` through `DATA9.CSV`. Existing exports or unknown temporary files are not overwritten.
4. Transfer the CSV back over USB and eject safely. It contains numbers/blanks, not the fitted model, exclusions, uncertainty settings or full Sheet formula definitions. Back up workspace archive files separately.

Input needs regular numeric rows, 1–4 columns, and at most 256 records. Use decimal points and leave missing cells blank. Arbitrary text or multi-sheet Excel files are not accepted. Data's own fixed CSV slots also support import; use the Files preview route for arbitrary names/TSV. Do not respond to a failed transfer by deleting the source file.

**Check a second log without replacing Data.** Open a CSV/TSV in Files and press F5 (Data) → **F4 (Range)**. The read-only view works even if the active worksheet is occupied or has an unfinished cell. It shows each source label, valid and missing counts, minimum and maximum, and their first physical source lines. The header counts as line 1; a column with no readings has no extreme, not a zero. Use F2/F3 or Left/Right to change columns. The limit is four columns and 4,096 data rows; malformed or oversized files yield no partial answer. F5/ENTER never imports on this screen. F6 returns to the original preview. Import still needs a clean empty worksheet and is limited to 256 rows. Try the included [LAB02 field log and independent Python check](examples/projects/LAB02/README.md).

<a id="settings"></a>
## 14. Settings, power and session recovery

Desktop F5 Set; F1/F2 page, Up/Down selects and Left/Right or F5 changes a setting. The power, LCD contrast, auto-off, memory swap and startup screen settings are separate from Calc's angle/layout options.

- Memory swap provides compressed paging for limited RAM, not unlimited memory. Save work before restarting if a change requests a reboot.
- Clock is the first row on page 2. In R9, use **F5 or ENTER** to begin editing, not F3/F4. Adjust with Up/Down, change fields with Left/Right, and finish with ENTER/F5. A clock marked `~` is session-only, not a reliable absolute timestamp.
- Language is on page 2; SHIFT+0 on the settings page restores English. USB Charge is locked OFF in this build. Data-disk access still works; do not rely on USB to charge AAA batteries.
- Desktop F4 Sys shows memory, disk and other status. F3 Term is an advanced tool, not the Calc entry. F6 Info shows the build indicator (including `+A3` for `v5.1`).

During normal/idle shutdown the firmware attempts to save the workspace and session for the next boot. For important work, use each app's explicit Save action and make external USB backups. Software tests cover recovery of pending Data cells, Calc/Python drafts and pending 3D work, but that is no promise of lossless recovery after battery removal, archive damage or a crash mid-operation. If a shutdown save fails, follow the on-screen retry/return prompt rather than forcibly removing power.

If session restoration repeatedly fails, hold ON+F6 during boot to bypass session restore. Holding HOME or VIEWS at startup can keep the desktop open. Safe bypass does not delete files: back up the original disk before repairing damaged archives. Reboot and recovery controls are not ordinary Clear commands. See [Install and roll back](docs/INSTALL.en.md) for flashing, the USB maintenance disk and rollback.

## 15. Note

Key routes and examples reflect **v5.1 (Architecture R3 · `+A3`)**. Always back up your user disk over USB and independently cross-check critical lab or engineering results.
