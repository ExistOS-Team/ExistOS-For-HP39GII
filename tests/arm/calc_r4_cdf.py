#!/usr/bin/env python3
"""CDF support and unchanged symbolic formulas on linked ARM Calc."""
import argparse
import math
from pathlib import Path

from cas_release import counts


def main():
    p = argparse.ArgumentParser()
    p.add_argument("elf", type=Path)
    p.add_argument("--baseline", type=Path)
    args = p.parse_args()
    corrected = [
        ("uniform_cdf(0,1,-1)", "0"),
        ("uniform_cdf(0,1,2)", "1"),
        ("uniform_cdf(2,6,-3,3)", "1/4"),
        ("uniform_cdf(2,6,4,8)", "1/2"),
        ("uniform_cdf(2,6,-3,8)", "1"),
        ("uniform_cdf(2,6,8,9)", "0"),
        ("uniform_cdf(2,6,5,3)", "0"),
        ("uniform_cdf(-1/2,3/2,-3/2,0)", "1/4"),
        ("uniform_cdf(2,6,-oo,oo)", "1"),
        ("uniformd_cdf(2,6,7)", "1"),
        ("exponential_cdf(2,-3)", "0"),
        ("exponential_cdf(2,-3,-2)", "0"),
        ("exponential_cdf(2,-3,1/2)", -math.expm1(-1)),
        ("exponential_cdf(2,2,1/2)", "0"),
        ("exponential_cdf(2,-oo,oo)", "1"),
        ("exponentiald_cdf(2,1/2,oo)", math.exp(-1)),
    ]
    controls = [
        ("uniform_cdf(2,6,3)", "1/4"),
        ("uniform_cdf(2,6,3,5)", "1/2"),
        ("uniform_cdf(2,6,x)", None),
        ("uniform_cdf(a,b,x,y)", None),
        ("exponential_cdf(2,1/2)", -math.expm1(-1)),
        ("exponential_cdf(2,1/2,1)", math.exp(-1)-math.exp(-2)),
        ("exponential_cdf(2,x)", None),
        ("exponential_cdf(a,x,y)", None),
    ]
    rows = corrected + controls
    query = [(expr, isinstance(want, float)) for expr, want in rows]
    new = counts(args.elf, query)
    old = counts(args.baseline, query) if args.baseline else None
    for j, ((expr, want), (result, cold, hot)) in enumerate(zip(rows, new)):
        assert result[0] == 0, (expr, result)
        if isinstance(want, float):
            assert math.isclose(float(result[1]), want, rel_tol=2e-10), (expr, result, want)
        elif want is not None:
            assert result[1] == want, (expr, result, want)
        if old:
            before = old[j]
            if j >= len(corrected):
                assert result == before[0], (expr, result, before)
            print(expr, before[0][1], "->", result[1], "cold", before[1][:3],
                  "->", cold[:3], "repeat", before[2][:3], "->", hot[:3], flush=True)
    invalid = ["uniform_cdf(2,2,2)", "uniform_cdf(3,2,2)", "exponential_cdf(0,1)",
               "exponential_cdf(-2,1/2)"]
    for expr, (result, *_) in zip(invalid, counts(args.elf, [(expr,False) for expr in invalid])):
        assert result[0] != 0 or "error" in result[1].lower() or "bad" in result[1].lower(), (expr, result)
    print("PASS", len(rows) + len(invalid), flush=True)


if __name__ == "__main__":
    main()
