# Datum UI standard · HP 39gII

[简体中文完整规范](UI_DESIGN.md) · [Validation status](DEVICE_VALIDATION.md) · [Home](../README_en.md)

System UI guidelines for **ExistOS v5.0 (Datum Sheet v8 · R9 RC4)**. Excludes Loader maintenance screens, USB, keyboard scanning, and PC Studio.

## Keys before lines

Show one keyboard focus at a time. Selected items, a checked graph layer, a saved favourite, and a text selection are different states. A digit badge signals a physical action available **now**, never a row number or element ID. If a row is hidden, a digit must not reach it. Keep digits on grey backgrounds even on the focused row. Use detail space only when it lets someone see or do something useful.

## Native canvas

- The canvas is **256×127**, 4 bpp, 128 bytes per row and **16,256 bytes per frame**. The even x coordinate occupies the high nibble. Geometry in this guide uses half-open bounds; subtract one at the end when calling an inclusive graphics API.
- Top bar: y in [0,14); content: [14,112); softkeys: [112,127). Typical x margins 4–6 px, minimum component gap 2 px. The six physical softkeys are not on-screen touch controls.
- Greys are 0…F (API value equals the grey times 17). F paper, E secondary background and softkeys, D focus fill, C ordinary badge and light track, B rules and selection, A input/softkey divisions, 6 thumb and secondary icons, 4 explanations, 1 text/focus rail, 0 darkest marks. Do not make a critical state depend solely on the difference between D and E.
- Use native-size lettering. Common ASCII: 5×8 ink with a 6 px advance, or 6×12; Chinese: native 12×12 pixels. Large readings may use native 8×16. Use one glyph boundary model for width, clipping, caret, and baseline. New Chinese glyphs should first look to the original-size Fusion Pixel Font with traceable licence; do not bulk-replace the existing set.
- Review at native 1× and nearest-neighbour 2× or 4×. Thresholding between 7 and 8 is a diagnostic for focus, sign, decimal point and insertion caret, not a prediction of physical contrast.

## Focus, status, and menus

| Element | Rule |
| --- | --- |
| Browse focus | D fill and a short 2 px rail in ink 1. A desktop rail is 2×19 px. Restore ordinary paper, rules, ink, and digits on leaving. Do not invert a whole row or frame every app. |
| Digits | 11×11 px badges, C fill, centred 5×8 ink 1. A visible active row and its real key must agree; disabled and hidden rows do not draw an active badge. |
| Editing | Caret in the active field. Distinguish replacement, selection, read-only, and empty. Do not reuse an editing border for ordinary browse focus. |
| Status | From x=5 on the left, keep the app identity and current work visible. Reserve right-side room for relevant modes such as angle units and Exact/Approx before optional clock or battery. Use `~` for session time, not a fabricated RTC reading. |
| Softkeys | Fixed boundaries 0,43,85,128,171,213,256; top rule y=112 and label top around y=113. Empty slots stay blank. Measure ink width: usually ≤6 ASCII characters or ≤3 Han glyphs. Change the label when modifiers change the action, not just to decorate a pressed state. |
| Scroll | When N>V>0, calculate the track from the actual scrollable body [y,y+H), not headings or explanations. Track x=252, starting y+1, ending y+H−2; C track, 6 thumb across x=251–253. Thumb height `max(6, floor((H−2)*V/N))` with the first item mapped to the remaining travel. Do not draw it for a single viewport. |

Use 5×16 px rows plus explanation when a visible explanation is needed, or 6×16 px rows when it is not. A two-column menu uses the same 5-row grid with row-first digits 1…9, 0. Sheet may show seven 14 px page/library rows or seven 12 px table data rows below a 14 px header; an actionable notice reserves room and reduces visible rows. These are viewports, not storage limits. Code, maths, matrices, and plots are their own canvases. Do not add a second persistent heading or border. Use an actual floating panel only when it overlays content; restore the underlying pixels on close. When a notice borrows a row, the hidden row's key must stop working **in the same frame**.

## App-specific rules

- **Launcher:** five columns by two rows, 1–5 and 6–9, 0. Calc, Python, 3D Plot, Data, Solver, Matrix, Systems, Chance, Reference, Sheet in that order. Use the existing drawings; respect the grey direct-select badges and white space between rows, with no centre divider. Cells use (3+50c, 16+48r, 49, 40). The digit, arrows with ENTER, and F1 select the same app. APPS is the return route; HOME opens Calc. Contextual Shift shortcuts must not advertise a conflicting ordinary action.
- **Natural math:** keep baselines and the mathematical axis distinct. Shrink subordinate expressions only. Moving, copying, and wrapping must not split symbols or lose a minus sign, decimal, or exponent. Mark approximate results and provide a way to reach the full value. History and plots do not overwrite the draft.
- **Tables and matrices:** align comparable readings; distinguish missing, excluded, derived and zero. The row ID is not a shortcut. Show brackets around the visible matrix window and keep the selected element's value and coordinate reachable. Movement preserves two-dimensional neighbours.
- **Graphs and engineering:** label amplitude, phase, frequency units, and axis scale correctly. The readout follows the cursor and distinguishes measured points from fits or extrapolation. Align label ink to the endpoint ticks within ±1 px, left and right flush respectively. Identify curves by slot, sample line and legend, not greys alone. Separate ordinary PLOT from Shift+PLOT comparison; restore the curve when Trace moves or closes.
- **Code and files:** let 8 px text stay dense and preserve indentation. Optional line numbers must not change the actual caret column. Distinguish read-only previews from edited drafts. Ellipsise only the displayed file name; keep the real filename and extension.

## Feedback, safety, and renders

- Long press repeats movement where useful, not save, confirm, delete, or format. Do not add a confirmation to ordinary reversible moves; identify the object and consequence before irreversible deletion or discarding a workspace. Do not relax storage safeguards to simplify the interface.
- Waiting notices update on state change, not on every repaint. Cancel appears only if it cancels. Preserve input and focus on faults. Fit text in Chinese and English, including empty, filtered, final-page and low-memory cases.
- Lay out before drawing: restore static background and rules, then focus, values and badges, then transitions. Submit only changed regions where it is correct. No second permanent frame buffer or untracked allocations in an ordinary draw primitive.
- Keep the 16,256-byte frame distinct from the current 32,766-byte full-screen panel payload. Report windows, payload, System/paging instructions, unweighted reads, and RAM separately. Check bilingual GCC 10 and 14 action traces and incremental/full-frame equality. Physical key-to-frame time, LCD optics, NAND latency, and battery draw require a separate hardware sign-off.

Current verification status and hardware limits: [Validation status](DEVICE_VALIDATION.md). Earlier specifications are preserved in Git history.
