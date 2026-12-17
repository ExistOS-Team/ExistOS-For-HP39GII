# v3.6 ARM application review

> This page covers R1. See the [R7 release record](RELEASE36_R7.md) for the current build and review.

Same GCC 10.3.1 and release profile, fresh build from initial v3.6 Datum + Units
worktree versus the isolated application changes. Base and candidate both run
the normal keypad route; no firmware injection. Counts are ARM instruction
callbacks and software VROM-model requests, not device latency.

## Statistics

The single-sample Student screen only offers a central 95% confidence interval,
and list capacity restricts valid n to 2–24. The old screen recomputed the same
critical value by continuous-law inversion on every edit or tail change.
Replace that calculation with immutable critical values, using the exact
change of variables t = sqrt(df)*tan(theta). After that substitution the
central probability is the incomplete integral of cos(theta)^(df−1)
divided by its integral to pi/2. Derive the entries by bisection and the
cosine-power reduction formula. Computing p, canceling, result commit, and
the variable-parameter Probability inverse still follow the original path.
No RAM cache, changed UI, or inferred improvement for other CAS workloads.

| Sample n | ENTER instructions | Model reads |
| --: | --: | --: |
| 2 | 1,654,957 → 141,683 | 69 → 20 |
| 3 | 2,163,949 → 144,498 | 69 → 48 |
| 8 | 3,677,091 → 144,166 | 69 → 49 |
| 12 | 4,345,438 → 140,461 | 70 → 47 |
| 24 | 5,492,193 → 141,053 | 70 → 47 |

Each checked 4bpp ENTER frame matches exactly. Exported interval numbers
remain within 1e-12 relative or absolute tolerance; their last few binary64
bits may differ from the previous approximation. The independent integral
check validates the exported endpoints against the central probability.
The ARM Phase2 gate passed 41 routes / 843 frames including CI, all three
tails, cancel/retry, and retained Ans.

## 3D

Check finiteness by the existing binary32 representation helper without
a soft-float comparison, and after confirming a replacement has a drawable
face, bake tones from the integer height/hole grid. The same gap masks prevent
off-grid singularities from becoming false faces. Sampling, camera, displayed
pixels, key mapping, and fallback/rollback rules do not change.

| View | Instructions | Model reads |
| --- | ---: | ---: |
| Direct 3, initial sine/cosine surface | 1,319,770 → 1,170,579 | 64 → 64 |
| Custom quadratic | 1,202,942 → 1,053,751 | 22 → 22 |
| Off-grid pole | 800,779 → 681,108 | 3 → 3 |
| Square root with holes | 641,855 → 613,244 | 7 → 7 |

All four final frames match byte-for-byte. Local stack high-water on these
routes 1000 → 992 B. Both application changes together: ELF text +192 B,
data=1832 B and BSS=63960 B unchanged on both builds. Real-machine volume,
latency, LCD persistence, and battery behavior are outside this simulated
check. No changes to Loader.

Run with dependencies already in build/arm-sim:
```sh
PYTHONPATH=build/arm-sim:tools python3 -B tests/arm/apps_release.py BASE_ELF CANDIDATE_ELF
```
Add --all to validate every supported sample size.
