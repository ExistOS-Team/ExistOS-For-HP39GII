# MATH catalog and probability checks (`v3.6 R3` baseline; `v4.0` extended to 339 entries)

> **Version note**: This document preserves the `v3.6 R3` 312-entry probability and search audit. **`v4.0 Datum`** expands the catalog to **339 entries** (+27 vs `v3.7`: `nInt`, `piecewise`, `complex`, `sortd`, `choice`, `shuffle`, `left`, `right`, `find`, `select`, `zip`, `mRowAdd`, `rectangular_coordinates`, `realroot`, `linspace`, `range`, `prepend`, `rotate`, `shift`, `mRow`, `rowspace`, `pivot`, `classes`, `randNorm`, `randbinomial`, `evalb`, and `romberg`, plus `convert` set-dedup help, contiguous mid-name pinyin-initial matching, and unified `MATH`/`SHIFT + F6` parameter templates). See [USER_GUIDE_en.md](../USER_GUIDE_en.md#calc) and [RELEASE_NOTES.md](../RELEASE_NOTES.md).

## R4 offline: CDF support and numeric tails

Direct integer, rational and finite binary64 parameters in uniform and exponential CDFs use the distribution support (thresholds also accept signed infinity). Unevaluated exact symbolic constants, including pi and radicals, still use the formal Giac expressions. For example, exact uniform_cdf(0,1,pi) still returns pi; use a numerical evaluation for a probability. For example, `uniform_cdf(2,6,-3,3)=1/4`, `uniform_cdf(0,1,2)=1`, and `exponential_cdf(2,-3)=0`. Empty/reversed numeric intervals return zero; invalid real parameters are rejected. For a finite numeric rate and small positive probability interval, an explicitly approximate call may use expm1; exact and symbolic formulas are not forced to binary64. Extreme finite uniform intervals use a scaled ratio where the width would overflow. Upstream decimal input precision is unchanged. See [R4 baseline notes](DEVICE_VALIDATION.md#r8-device).

<a id="r3-math"></a>
## R3 candidate relative to R2

**All.** The first five entries are `fsolve`, `linsolve`, `inv`, `gcd` and
`mean`. These are fixed estimates of common tasks: a numerical root,
simultaneous linear equations, an inverse, divisibility and an average.
They do not depend on user history. All 10 F1 CAS calls and all 6 F2
function calls remain in the 312-command inventory, searchable by name
and present in their categories. Empty All keeps quick entries at the
back. The home override does not affect search priority or category order.

**Typing.** The physical keys type letters. Starting with the third
letter, matching a prefix can skip underscores or digits in the name:
`negbinomialicdf`, `normalcdf`, `listmat`. Similar names can share a
spelling, so check the selected template before inserting. A 26 × 39
byte flash index maps letters to candidates in search order. The filter
checks each candidate; rank masks still take 244 bytes. When the count,
first five rows and first selection are unchanged, only the query line
is repainted. A full redraw wins on mixed damage.

### Negative binomial

For positive integer r and 0 < p ≤ 1, K counts failures before the r-th
success. Enter `negbinomial(r,p,k)` in that order. Negative and nonintegral
failure counts have mass zero. The CDF floors numeric thresholds; a
four-argument interval is (low, high]. Reversed or empty intervals
return zero. A symbolic threshold retains Giac's formal Beta expression;
it is not a numeric step-function evaluation. The special two-argument
random form remains symbolic.

| R3 EXACT example | Result |
|---|---|
| `negbinomial(2,0,2)` | Bad Argument Value |
| `negbinomial(2,1/2,-3)` | 0 |
| `negbinomial_cdf(2,1/2,1/2)` | 1/4 |
| `negbinomial_icdf(1,1/10,19/100)` | 1 |
| `negbinomial_icdf(1,1/10,19/100+1/10^36)` | 2 |
| `negbinomial_icdf(1,1/2,1-1/2^80)` | 79 |

**Use fractions for exact jumps.** The decimal path is approximate.
For example, on this build `negbinomial_icdf(1,0.1,0.19)` can still give
2. No fixed tolerance is used to disguise this distinction.

For exact interior p=a/b, q=c/d let T₀=d·aʳ and R₀=c·bʳ−T₀.
For k≥0, Tₖ₊₁=Tₖ·(b−a)·(r+k)/(k+1) and Rₖ₊₁=b·Rₖ−Tₖ₊₁.
Thus Rₖ=d·bʳ⁺ᵏ·(q−F(k)). The first nonpositive remainder gives the
smallest integer k with F(k)≥q. The quotient must be exact. This branch
uses r≤512, k≤512 and the conservative bound
`bits(d)+(r+k)*bits(b) ≤ 8192` for the scaled denominator; out-of-budget
work returns `undef`, not an unchecked rounded answer. Endpoints are
handled separately. The bound does not guarantee that every larger
expression fits available memory.

The [R2 reproducer](#r2-boundaries) below uses the original release
ELFs. The new [ARM test](../tests/arm/negbinomial_r3.py) checks each
of the same 108 exact jumps and both neighbors at ±10⁻³⁶ against
Python Fraction. It also tests limits, invalid inputs, assignment state
and R2's same-toolchain symbolic Gamma/Beta expansions.

### Weibull

Use positive shape k and scale s. The three-argument form uses location
0; the four-argument form supplies the location before x. Below the
location both density and CDF are zero. The CDF is zero at the location.
The PDF uses the right-hand limit: 0 for k>1, 1/s for k=1, and positive
infinity for 0<k<1. In particular, `weibull(1,1,0)=1`. Explicit inverse
probabilities outside [0,1] are rejected. This does not turn general
symbolic expressions into piecewise functions.

[Builds, on-device checks and rollback](DEVICE_VALIDATION.md#r8-device)

## Historical R2 inventory

The Math menu contains **312** entries after the R2 audit (299 in the
previous v3.6 release and 210 at the Datum + Units starting point). These are searchable templates for Calc,
not a dump of every word recognized by the Giac parser.

## Added and checked on the linked ARM worker

| Category | New commands |
|---|---|
| Number | `harmonic`, `bitand`, `bitor`, `bitxor`, `hamdist`, `smod`, `iquorem`, `trunc` |
| Matrix | `list2mat`, `mat2list`, `rowdim`, `coldim`, `dim`, `l1norm`, `linfnorm` |
| Statistics / lists | `stddevp` (sample, denominator n−1), `reverse`, `cumSum`, `append`, `concat`, `mid`, `remove`, `flatten` |
| Distributions | `poisson_icdf`, `snedecor`, `uniform_cdf`, `uniform`, `uniform_icdf`, `geometric_icdf`, `exponential_icdf` |

In a second comparison against existing Calc tests and numerical examples,
these further omissions were checked and filled:

| Category | More verified entries |
|---|---|
| Algebra / solve | `op`, `has`, `factors`, `cyclotomic`, `evalc`, `float2rational`, `eliminate` |
| Matrix / geometry | `matrix`, `augment`, `col`, `row`, `colnorm`, `rownorm`, `rowSwap`, `colSwap`, `distance2` |
| Trig / hyperbolic | `acoth`, `acos2asin`, `asin2acos`, `atan2asin`, `atan2acos`, `expexpand` |
| Number / codes | `even`, `odd`, `divisors`, `ifactors`, `jacobi_symbol`, `legendre_symbol`, `asc`, `char` |
| Statistics / lists | `count_eq`, `count_inf`, `count_sup`, `deltalist`, `head`, `tail`, `frequencies`, `quantile`, `power_regression` |
| Distributions (PDF, CDF, inverse CDF) | `betad`, `gammad`, `cauchy`, `weibull`, each with `_cdf` and `_icdf` variants |

Type `betad` (note the final `d`) and press down once for `betad_cdf`.
For example, `betad_cdf(1,2,0.5)` gives `0.75` and
`betad_icdf(1,2,0.75)` gives `0.5`. `gammad_cdf` may stay as
an incomplete gamma in exact mode; use a decimal argument to get a
numeric answer. In R2, the `weibull` PDF template specifies `x>0`:
`weibull(1,1,0)` returned `undef` in R2. Do not rely on a
PDF limit at this endpoint.

The R2 pass adds 13 checked templates: `polyEval`, `poly2symb`,
`symb2poly`, `submatrix`, `blockmatrix`, `polygamma`, `fmod`, `map`,
`negbinomial` plus its CDF/inverse, `exponential_regression`, and
`logarithmic_regression`. Use descending coefficient order for
`polyEval([1,2,3],2)=11`; `submatrix` uses zero-based inclusive bounds.
Giac’s `fmod` is floor-based: `fmod(-5.5,2)=0.5`, unlike C’s fmod.
The negative binomial counts failures before the r-th success.
For example, `negbinomial(1,0.25,2)=0.140625`. The inverse returns
`oo` at `q=1` for `0<p<1`, and 0 for `p=1` or `q=0`. Read the
[discrete probability checks](#r2-boundaries) before using quantiles.
Template help also spells out that `rref` is *reduced* row echelon.

The four already-present native unit commands `convert`, `mksa`,
`ufactor`, and `usimplify` were retained and checked. `harmonic` keeps the
existing exact/decimal size rules; this gate includes an over-limit case
returning “Harmonic resource limit”. Evidence for one or a few inputs does
not imply all input sizes or combinations fit on this device. The help for
`hamdist` describes integer distance only; do not extrapolate its signed
or noninteger behavior from the positive-integer fixture.

<a id="r2-boundaries"></a>
## Negative binomial boundaries in R2

**Quantiles.** Both release ELFs returned 2 for
`negbinomial_icdf(1,1/10,19/100)`. The smallest integer k with
F(k) ≥ q is 1 because F(0) = 1/10 and F(1) = 19/100. The evaluator
converts rational probabilities to binary64 and compares a running sum
directly against q. A rounded sum just below a jump can advance the result
by one. The existing endpoint tests miss this case. When the comparison
is close, an exact rational check or a certified bound would distinguish
an exact jump from a probability slightly above it.

**Support and parameter order.** Use positive integer r, 0 < p ≤ 1,
and a nonnegative integer failure count k. The legacy PMF can swap
arguments before validating them. Both R1 and R2 returned 4 for
`negbinomial(2,0,2)` and −1/16 for `negbinomial(2,1/2,-3)`.
An invalid p should be rejected and negative k has zero mass.
For a noninteger CDF threshold, enter its floor. For example,
`approx(negbinomial_cdf(2,1/2,1/2))` gives `0.381281566462`
where the discrete result is F(0) = 1/4. Four-argument CDF intervals
use (low, high]. [Evaluator source](../Libs/src/khicas/moyal.cc)

**Reproduction.** The following exact-mode probe selects 108 CDF jumps
per compiler. Both R2 builds returned 59 correct values and 49 values
one too high. This deliberately selected set measures boundary behavior
only. Run from the repository root with the original local release ELFs.

```bash
PYTHONPATH=build/arm-sim:tests/arm:tools python3 -B - <<'PY'
from collections import Counter
from fractions import Fraction
from math import comb
from pathlib import Path
from numeric import Calc, answer

for gcc in (10, 14):
    calc = Calc(Path(f"build/release36r2/ship{gcc}.elf"))
    errors = Counter()
    for r in (1, 2, 3):
        for p in map(Fraction, ["1/10", "1/5", "1/3", "1/2", "2/3", "3/4"]):
            q = 0
            for k in range(6):
                q += comb(k+r-1, k) * p**r * (1-p)**k
                result = answer(calc, f"negbinomial_icdf({r},{p},{q})")
                errors[int(result) - k] += 1
    print(gcc, errors)
PY
```

## v3.7 follow-up: omitted fields are not a shorter call

The previous Giac lexer collapsed two adjacent commas into one. For example, `int(x,x,,4)` returned `1/2*x^2+4`, `limit(x,x,,0)` returned `0`, `gcd(6,,4)` returned `2`, and `[1,,2]` became `[1,2]`; a user-defined two-argument function had the same ambiguity. Both shipped toolchains reproduced this behavior.

The lexer now emits the two separators independently; regular Giac grammar rejects the incomplete form. The Calc and SYMB editors share a caret hint and keep the draft before invoking the worker or replacing a formula. This does not impose a function-arity table: `f()`, `[]`, explicit shorter overloads, backwards bounds, valid bracket ranges and the legacy trailing list comma remain available. The hint ignores delimiters inside quoted strings, backquoted identifiers and comments; MicroPython is separate.

F1/MATH Solve, csolve and fsolve now start with an empty expression slot rather than a bare `=0`: an unsupplied left side was accepted as a spreadsheet-style expression. The solver still accepts `x^2-4` or `x^2=4`. See the dual-toolchain keypad and worker checks in `tests/arm/empty_math_fields.py` and `tests/arm/math_shortcuts.py`.

## v3.7 follow-up: divergent real integrals in DEC

A numerical approximation is not a finite value when a pole makes the ordinary definite integral diverge. For example, the prior candidate could report a finite expression for `int(1/(2*x-1)^2,x,0,1)` in DEC even though both sides approach positive infinity. This candidate returns `undef` for that proven case, also with reversed bounds and an endpoint pole. It first checks the finite literal interval, verifies a nonconstant affine denominator raised to a positive integer power, and subtracts any shared zero of the bounded polynomial numerator. It does not infer divergence for unsupported expressions or substitute a Cauchy principal value. Fully canceled poles and integrable square-root endpoints remain on their existing paths. See `tests/arm/cas_affine_poles.py`.

## Comparing what Calc offers

A separate ARM check reads the linked Input Guide, F1 CAS, F2 Func and
MATH tables from each release ELF. The v3.7 input candidate has 19 distinct
call templates across F1/F2, all represented in MATH, plus the constant
`infinity`. Dedicated key functions such as `sqrt`, `abs`, `sum`, `pi`,
`i` and `e` do not consume F2 slots. The historical R3 inventory above
describes its original keymap.
Of 43 Guide names, 42 occur literally and `log` is covered as `ln`:
`log(2.0)` and `ln(2.0)` both give `0.69314718056`. Use `log10(100)`
to get `2`. This special parser spelling is checked by
`tests/arm/math_shortcuts.py`, separately from the built-in inventory.
The positional `series(exp(x),x,0,5)` already agrees with the corrected
Taylor template, so the F1 shortcut has not been rewritten.

## What the diff means

[MATH_RELEASE.tsv](MATH_RELEASE.tsv) was generated from the actual linked
GCC10 System ELF symbol data: 1,551 built-in spellings, 312 catalog entries,
and 310 exact overlaps. The union also contains the separately linked token
table and the tested exceptions.

- **catalog+value/catalog+legacy-smoke**: present in Math;
  `catalog+value` adds a concrete result fixture here.
- **shared-evaluator-candidate/checked-equivalent**: the same linked unary evaluator and quote bit
  or a matching observed result with an existing entry. The 153 shared
  evaluator candidates are **not** all verified semantic aliases; argument
  parsing and representation can differ. E.g. `derive`/ `diff`,
  `arclen`/`arcLen`, `normald_cdf`/`normal_cdf`, and
  `cumsum`/`cumSum`; not separate menu items.
- **parser-…/operator-…/reserved-spelling/Calc-special-expression**:
  grammar, constants, reserved tokens or special syntax rather than ordinary
  function templates. A lexer token for `union` does not make
  `union([1,2],[2,3])` a callable Calc expression.
- **graph-object/not-Calc-renderer** and **file/desktop-operation**: outside
  this mathematical template audit. `plot(x,x)` returned a generic
  “Graphic object” card, not a graph displayed by Calc. Use the dedicated
  Plot app for graphs.
- **symbolic-probe-no-evaluation**: `bitnot`, `beta_cdf`, `gamma_cdf`, and
  `rows` looked syntactically callable in the probe but merely echoed a
  symbolic call; not counted as usable. This does not assert they have no
  possible semantics in other Giac builds.
- **not-implemented**: Bessel I/J are registered but the tested calls
  return a built-in not-implemented error. A dash in the evaluator column
  means no verified mapping from that spelling to a linked evaluator.
- **registered-unclassified**: **1,052** names still require signature,
  platform and semantics checks before inclusion. A lexer registration
  alone does not show that a name has a useful on-device invocation.
  Conversely a missing exact row in the built-in name table does not prove
  failure, as special lexer rules can handle it.

**Additional checked entries now in the catalog**: `lname(x+y+2)` → `[x,y]`,
`distance([0,0],[3,4])` → `5`, `acot(1)` → `pi/4`,
`asec(2)` → `pi/3`, `acsc(2)` → `pi/6` in RAD, and the
reciprocal hyperbolics `sech(1)`, `csch(1)`, and `coth(1)`.

**Template corrections**: the previous `taylor(,x,0,5)` expanded around
5, because the positional form uses order before center. The menu now inserts `taylor(,x=0,5)` with an explicit center.
`list2mat([],2)` puts the cursor inside the new list; its column count
remains editable. `snedecor_cdf` may show a symbolic incomplete Beta in
EXACT; `approx(snedecor_cdf(2,2,1))` returns 0.5.

This provides a repeatable difference inventory, not evidence that every
usable Giac command is now covered. Program/control syntax and app-specific
graphics, file and host commands need different acceptance criteria from
mathematics. Do not fill the catalog from the inventory indiscriminately.

## R3 ARM performance and reproducibility

The menu uses two stable, compile-time rank indexes (1,248 flash bytes)
instead of insertion-sorting every time the picker opens. Empty All
reads its order directly. Empty category browsing retains source order;
text search marks prefix and substring hits in separate bitmaps ordered
by estimated frequency. This stores 960 possible row positions in a bounded
244-byte structure. Selection, scroll and repaint state use at least 16 bits.
The 312-entry release does not increase static RAM or allocate a search buffer.
Adding templates still requires checking the physical display and all
matched results, not just the bitmap limit.

See [Hardware Validation & Historical Checksums](DEVICE_VALIDATION.md#r8-device) for R2/R3 build hashes and regression notes. Only modal rows are reused; neither the scrollbar nor the
underlying image is copied. `picker_release.py` compares the transferred
LCD callbacks with an independent build using the same contents and
the original row paint. `picker_repaint.py` also checks a full repaint.

```sh
PYTHONPATH=build/arm-sim:tests/arm:tools python3 -B tests/arm/math_release.py build/release36r3/ship10.elf --inventory /tmp/existos-math-r3.tsv
cmp /tmp/existos-math-r3.tsv docs/MATH_RELEASE.tsv
```

A passing run checks 120 concrete values, five equivalent spellings, four
symbolic non-results, the syntax/graph and harmonic resource boundaries,
206 legacy status/non-echo smoke checks (not exact mathematical oracles), 4,632
rank/capacity results, 19 Weibull checks, and eight emulated physical-key FIFO paths from
Math search through insertion and Calc execution to persisted history.
It does not verify real LCD behavior or elapsed time.
