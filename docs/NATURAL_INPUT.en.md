# Calc Natural Input and Auto Solve

## Turn on Natural input

In Calc, press **SHIFT → HOME → F2 Input**. On the first row, **Layout**, press **F5** (or Left/Right) to choose **Natural**, then press **F6** to return. **Auto solve** is the next row and only applies in Natural. Both settings are saved; older configurations default to Linear. **2D results** controls result formatting, not the editor.

**÷** is still ordinary division: `8÷4÷2` gives 1. **a b/c** creates a stacked fraction. From an empty slot, start in the numerator. After an operand, the key captures the nearest complete operand to its left and places the cursor in the denominator. After `1+2` it captures only 2; to use the whole sum, press **SHIFT → F1 Wrap → F5 All** before a b/c. The complete fraction is grouped so that raising it to a power after leaving the denominator does not raise just the denominator.

- **x²** squares immediately; **xʸ** opens an exponent slot. **SHIFT → x²** opens a square root, and **SHIFT → (−)** opens an absolute value. An immediate **BS** after inserting an unused empty template, or after explicitly wrapping a selection, can restore the previous draft exactly. This is not a multi-step undo.
- Use **Up/Down** to move between visible fields. At either edge of a completed integral, Up enters the upper limit and Down enters the lower limit. Other stacked forms follow their own visible fields. When there is no matching field, an edge keeps its usual history or equation-row behavior. **Left/Right** cross structural boundaries; **SHIFT → Down** can jump to an unfilled slot or use the usual parameter navigation. Press **ENTER** to submit a complete expression without exiting every structure.
- **`v4.1` auto-growing input & exact-fraction recall**: Ordinary expressions keep a compact **36 px** box (history stays visible above). Taller formulas automatically grow to **82 px** and up to **97 px** (reclaiming the hint bar without shrinking glyphs), scrolling vertically with the caret and collapsing back when shortened, undone, or submitted. Press **SHIFT → F4** to pin expanded or return to auto-fit (still-tall formulas are never squashed). Pasting simple exact fractions (`1/2`, negative fractions, `sqrt(2)/2`) via History **F2** inserts a **native editable stacked fraction** in Natural mode (the plain clipboard stays ASCII).
- Keep using **F1 CAS**, **F2 Func**, **MATH**, Wrap, π/∞, and the usual clipboard shortcuts. **F3 F<>D** still shows an available alternate form of the latest result; larger results may offer **Rows** instead. Some templates use text for parameters alongside two-dimensional fragments. For matrices you can also use the dedicated grid, save to M1, then calculate `M1` or `inv(M1)` in Calc. Linear key behavior is unchanged.

**Backspace inside or after a structure (`v4.3` unified fix):** inside a 2D template slot, BS deletes the digit or symbol to the left of the caret while protecting only the invisible 2D scaffolding (projected call names/delimiters, fraction wrappers, grouped power parens). **Visible commas and brackets in matrices (`[[1,2],[3,4]]`), lists (`[1,2,3]`), sets (`{1,2}`), ordinary/unmatched parentheses, ordinary calls (`gcd`, `round`, `solve`), and literal overloads (`abs([1,2])`, `root(-8,3)`) now delete normally**, and Left/Right arrows no longer skip the visible `(` in literal `abs`/`sqrt` overloads. Just after a fraction, radical, power or complete 2D call, press BS once to shade that term; release BS and press it again to delete only the shaded term (holding BS does not confirm). Arrow keys clear the shading and navigate; ON or F6 cancels the selection without changing the draft. Two equations cannot be imported as one plot or pasted into one-line SYMB; the draft stays intact.

## Key-by-key examples

Start with an empty draft. Count each key once, including SHIFT and ALPHA, but not entering Calc or changing Modes. **X** means the physical **X,T,Φ,n** key. The examples use **Alpha mode: Once**, so **ALPHA 2** enters a lowercase `y`. The unary **(−)** and subtraction keys are different.

| Task | Natural sequence and result | Practical original Linear comparison |
|---|---|---|
| Add two fractions | `1 ÷ 2 + 1 ÷ 3 ENTER` (8 keys), exact value 5/6 | Same 8 keys; use ordinary division here |
| Add two stacked fractions | `1 a b/c 2 Right + 1 a b/c 3 ENTER` (9 keys), 5/6 | Ordinary division takes 8 keys |
| Enter (x+1)/(x−1) | `( X + 1 ) a b/c X − 1 ENTER` (10 keys) | `( X + 1 ) ÷ ( X − 1 ENTER` (11 keys; ENTER adds the final closing parenthesis) |
| Turn an already typed x+1 into the numerator | `X + 1 SHIFT F1 F5 a b/c X − 1 ENTER` (11 keys from empty) | Use the previous Linear sequence from empty; use Wrap to add grouping to an existing draft |
| Solve 2x+3=7 | `2 × X + 3 SHIFT . 7 ENTER` (9 keys), x=2. Using `2 X` visibly inserts `2*x` and saves one more key. | Prefix the explicit-multiply sequence with `F1 3` for `solve(,x)` (11 keys) |
| Solve two equations | `X + ALPHA 2 SHIFT . 5 F5 F4 4 X − ALPHA 2 SHIFT . 1 ENTER`, `(x,y): [[3,2]]` (**F5 Menu → F4 Eq opts → Add second equation**; `F6` remains **Plot**) | Enter `solve([x+y=5,x-y=1],[x,y])` or use the existing MATH `linsolve` route |
| Definite integral | `F1 2 X Left 0 Right 1 ENTER` submits `int(x,x,0,1)`, giving 1/2 | Same `int(,x)` template. For an antiderivative only: `F1 2 X ENTER`. |
| Sum | `SHIFT + X Left 1 Right 3 ENTER` submits `sum(x,x,1,3)`, giving 6 | Same template and parameter navigation |
| Matrix (text syntax) | Enter `[[1/3,0],[2,1/2]]` and press **ENTER**, then **F3** for an available decimal preview. **SHIFT 5** enters [, and **SHIFT 6** enters ]. | Same syntax, or use the dedicated grid |

While first filling an integral or sum, press Left after the body to enter the lower limit, then Right from the end of the lower limit to fill the upper limit. Press Enter to calculate or Right to continue typing outside the structure. To edit the upper limit later, press Up from the right edge.

## Solve the equation or keep it as written

- For a supported top-level equation, **Solve x** means pressing ENTER will solve for x. For example, `x²=9` retains both −3 and 3. An expression such as `x²+3*x+2` is not changed to an equation; use **F1 3** for an explicit solve.
- Submitting `x+y=5` offers a choice of variable. To keep the original for this submission, use **F5 Menu → F4 Eq opts → Evaluate original → ENTER**. To turn Auto solve off for all single equations, change **Auto solve** to **Off** under **SHIFT → HOME → F2 Input**.
- **Adding a second equation**: After entering a recognized first equation, open **F5 Menu → F4 Eq opts → Add second equation** (row `4` when two unknowns `x`, `y` are present) to add row 2; **`F6`** remains mapped to **Plot**. From an empty second row, press **BS** to return to one row. If the row contains text, clear it first. The direct-entry system handles two rows, not three. For `x²+y²=5` and `x+y=3`, keep `(1,2)` and `(2,1)` as pairs rather than sorting the columns separately.
- Auto Solve is conservative. Numeric equalities, `:=` assignments, comparisons, chains of equalities, ordinary lists, quoted text, and explicit `solve/fsolve/linsolve` calls are not wrapped automatically. Use explicit commands for equations with indexing, units, user-defined calls, or more complex binding syntax, especially if there is no Solve hint. Multi-letter names are not split, and pasted text is not rewritten to insert multiplication. Auto Solve does not assign solutions to variables or silently substitute numerical roots for symbolic ones.
- Press **Up** from an empty draft to browse history. **F1 CopyE** recalls the reproducible CAS command, including the solve target. **SHIFT → F1 Eq** recalls the original editable equation or system from a recognized equation command. **F2 CopyR** recalls the currently displayed result. Ans has the value of the corresponding CAS solve command, not an assignment to x or y.

## Messages and limits

**Fill this slot first** moves to an unfilled required slot in a supported structure. **Complete both equations** means the second equation isn't ready. To switch back to Linear with a two-row draft or a required slot, complete and submit first, or remove the second row and fill any remaining slots. **Check space or select an operand** means you should shorten the draft or use Wrap to select a complete operand. A rejected insertion leaves the draft intact. The draft limit is still 191 bytes, including generated grouping. **No room for solve command** means the separate CAS request doesn't fit: nothing is truncated or submitted. Shorten the equation or use **Evaluate original**. If Natural cannot allocate its editor workspace, Calc stays in Linear. An empty solution list is different from a canceled computation or an error message.

The definite integral, sum, matrix, Wrap fraction, and shortcut solve sequences above were verified for command and result on the linked ARM926 `v4.0` build. Key counts are not timing measurements; physical key feel and LCD behavior remain pending hardware validation.

## Quick switching, powers in fractions, and domains

- Press `SHIFT → HOME → F2 Input → F5 Change → F6 Back` to switch between Linear and Natural. The draft, insertion point and Wrap selection are kept. An incomplete slot or a second equation still blocks a switch to Linear without changing the draft. This is Calc input only; the 2D result option is separate.
- In Natural, `2 → x² → a b/c → 3 → ENTER` gives `4/3`. A completed power can be used as the fraction numerator or as the base of another power. A leading minus or a neighbouring term is not swallowed; use Wrap if you want the whole selection. An immediate BS can undo insertion of a still-unused template.
- On a domain- or branch-sensitive equation (such as a variable denominator, a non-positive-integer power, or trigonometric, radical or logarithmic functions), Calc shows **Check domain** instead of silently treating a CAS simplification as a solution. Use F5 **Eq opts** to **Evaluate original**, or use an explicit `solve(equation,x)` through F1 **CAS** and check the denominator, periodicity and branches. Explicit nonzero numerical divisors, positive integer powers and `abs` still take the normal quick solve route. Explicit CAS evaluation and Ans are unchanged. Confirm a variable with an unshifted Enter or F5; Shift+Enter does not confirm.

### Factorials and vertical movement inside fractions

**SHIFT, ×** applies factorial. Type **2, xʸ, 3, SHIFT, ×, ENTER** for 2 raised to 3! (64). Move **Right** out of the exponent before factorial for (2³)! (40320). **3, x², SHIFT, ×, ENTER** gives 362880; factorial before square gives 36. A Wrap selection can be made the factorial operand; in that case immediate BS restores the selection. At the end of a completed factorial, BS first highlights the whole term. Type **3, SHIFT, ×, a b/c, 2, ENTER** for 3!/2 (3). Pasted or recalled `2^(3)!` still means 64; the editor keeps that power in explicit text instead of placing the bang after a superscript.

Between two populated flat fields, Up/Down lands at the nearest horizontal insertion point on the other line, choosing the left on a tie. π and ∞ remain whole glyphs. Empty fields retain the first-slot rule; nested rich fields keep their previous structural navigation. Linear mode and ordinary division are unchanged.

When editing an existing 3!, move left before the bang and press square for `(3^2)!`. Inserting a power before an existing factorial, index or another power groups the new operand instead of silently moving the old suffix into its exponent.

### Editing old expressions and numeric literals

Move after the complete numeric literal or select it as a whole before pressing square, power, or fraction. A structure key does not split `1|.25` or `1e|-3` or guess what you mean at `2|(3+4)`; it leaves the text and caret in place. Insert an explicit multiplication sign to edit a product, or use Wrap to square the whole `2(3+4)`. Recalled `2**3` still copies and submits exactly as before; pressing square at the end now gives `(2**3)^2`.
Giac treats `2^2(3+4)` as 2 to the 14th power. The editor, history and formula view show the original spelling when raising the ambiguous section would imply a different grouping. Write `(2^2)*(3+4)` for 2 squared, times 7.

**Binomial distributions and combinations are different.** `comb(n,k)` uses stacked notation. `binomial(n,k)` does so only for a nonnegative integer literal in the second field. Calls such as `binomial(12,0.3)` and `binomial(n,p)` keep the function name visible. The evaluator receives the original call.

**Editing an old unparenthesized power.** Recalling `2^3` or `2**3` preserves its spelling. To change the final one-digit exponent 3 to 4, recall it with the caret at the end. Press **SHIFT → F1 selection → Left → ENTER** to group the exponent explicitly, then **Left → BS → 4 → ENTER**. Both `2^(4)` and `2**(4)` give 16.

You can also switch to Linear, press **BS → 4** at the end, then switch back using the same five keys. This preserves the unparenthesized spelling `2^4` or `2**4`.
