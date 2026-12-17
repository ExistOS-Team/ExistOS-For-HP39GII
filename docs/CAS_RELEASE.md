# v3.6 CAS: exact consecutive products

> This page covers R1. See the [R7 release record](RELEASE36_R7.md) for the current build and review.

The HP39 28-bit LibTomMath path previously scanned a growing bignum for each
factor in a factorial or permutation. For products of at least 64 terms
(the factorial function includes the trivial factor 1 in that threshold),
it now multiplies odd parts into one 28-bit limb before each bignum operation;
all powers of two are handled in one final shift. This also reaches positive
integer Gamma where it reduces to factorial. It does not alter noninteger
Gamma, combinations, count/size limits, numeric policy, or ordinary
small inputs. The kernel guards allocation/math status and polls cancellation
without changing worker or persistence interfaces.

No extra static RAM, auxiliary bignum, or heap cache is used. For positive
factors descending from `hi <= MP_MASK`, the accumulated shift is bounded by
the number of factors of 2 in `hi!`, strictly below `hi`; the 28×28-bit
limb multiplication fits in the existing wide word without overflow.

## Independently measured GCC 10.3.1 application path

Same starting worktree and release layout before the global retraining.
Instructions are ARM code callbacks, reads are model VROM requests, not NAND
or elapsed time. The result text and status agreed for every measured row.

| Panel | ARM instructions cold | Repeated | Page reads cold | Repeated |
|---|---:|---:|---:|---:|
| 6 factorial/permutation/Gamma expressions reduced modulo 1,000,000,007 | 815,018→663,540 | 812,296→660,818 | 933→950 | 842→857 |
| 8 unrelated mixed controls (rational, matrix, sum, solve, limit, integration, fsolve, and binomial) | 1,827,524→1,827,524 | 1,828,121→1,828,121 | 1,453→1,456 | 1,345→1,340 |

Largest measured reduction was exact `perm(254,254)` with remainder
(243,321→174,138 cold ARM instructions, −28.4%). Mixed control instruction
totals stayed unchanged. The per-family VROM costs above moved in the
opposite direction before retraining. The standalone links have identical
ARM size summaries: text 3,754,421, data 1,832, BSS 63,960 bytes each.
This is not a claim of broad or real-device speedup.

The linked Calc regression covers 14 exact outcomes against Python
including long integers reconstructed from Ans, modulus, cutoff boundaries,
Gamma, guarded large factors, limits, unchanged rejected stores and Ans.
It pauses inside real multiplication, applies ON/abort, resumes the worker
and checks persistent variables after reopening.

```sh
PYTHONPATH=build/arm-sim:tests/arm:tools python3 -B tests/arm/cas_release.py CANDIDATE.elf [BASELINE.elf]
```

The optional baseline enables cold/warm comparisons. This component report
does not replace final paired GCC10/GCC14 worktree gates or device tests.
