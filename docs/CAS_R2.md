# v3.6 R2 polynomial integration and sequences

[The polynomial evaluator](../Libs/src/khicas/intg.cc) reuses the existing small integer-polynomial certificate. Exact
finite intervals with single-letter formal variable, degree at most six,
integer endpoints within ±64 and bounded coefficients evaluate a primitive by
integer Horner and reduce once. Polynomial sequences reuse the certificate,
keep the existing order and step direction, and evaluate each entry by integer
Horner. DEC, noninteger endpoints/steps, assumptions/step output, other
operators, and oversized coefficients use the original path. No dynamic
allocation is added to the integral evaluator; sequence vectors reserve their
existing result once. The coefficient limit is 32,767 in absolute value for endpoints within ±32 and 1,024 otherwise. An integer sequence step must have magnitude 1–64. The existing assumptions archive is still set before
evaluation, even if ON later cancels.

## Isolated evaluator measurements

The table uses the intermediate CAS-only build. The [final R2 measurements](RELEASE36_R2.md) include the other changes and the selected VROM layout.

| GCC | Panel | Cold instruction callbacks | Warm instruction callbacks | Cold VROM reads | Warm VROM reads |
|---|---|---:|---:|---:|---:|
| 10 | 2 definite integrals, 1 sequence | 2,190,159→232,057 | 2,188,806→233,084 | 2,322→470 | 2,292→431 |
| 14 | 2 definite integrals, 1 sequence | 2,167,506→231,634 | 2,165,947→232,557 | 2,146→462 | 2,110→418 |
| 10 | 9 mixed unoptimized controls | 7,588,837→7,588,713 | 7,687,996→7,687,872 | 2,130→2,123 | 1,916→1,930 |
| 14 | 9 mixed unoptimized controls | 7,582,639→7,582,627 | 7,681,941→7,681,929 | 2,056→2,100 | 1,886→1,859 |

ARM926 callbacks and VROM model only, same-expression and same-toolchain
against the previous ship binaries; no device timing. All result tuples
match. The two GCC isolated candidates add 1,176 bytes to text and signed
System vs ship. Both have identical data/BSS to ship. The independent GCC10
same-source before/after signed System comparison adds 1,024 bytes.

## Release checks

The linked Calc worker evaluated nine integral and six sequence cases.
The R1 comparison also covers EXACT/DEC, RAD/DEG, cancellation, Ans,
archive reload and fallback controls. For example,
`int(3*x^2+2*x-4,x,1,3)` gives 26 and `seq(t^2,t,7,-5,3)` gives
`[49,16,1,4,25]`.

```bash
export PYTHONPATH=build/arm-sim:tests/arm:tools
for g in 10 14; do
    python3 -B tests/arm/cas_poly_release.py "build/release36r2/ship$g.elf" "build/release36/ship$g.elf"
done
```

See the [Math audit](MATH_RELEASE.md#r2-boundaries) for the separate
negative binomial findings.
