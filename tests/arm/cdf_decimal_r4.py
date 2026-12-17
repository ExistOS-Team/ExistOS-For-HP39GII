#!/usr/bin/env python3
"""Linked ARM CDF decimal range/stable tails and exact neighbors."""
import argparse
from math import exp, expm1, isclose
from pathlib import Path

from cas_release import counts


def main():
    p=argparse.ArgumentParser()
    p.add_argument("elf",type=Path)
    args=p.parse_args()
    floats=[
        ("uniform_cdf(-1e308,1e308,0.0)",0.5),
        ("uniform_cdf(-1e308,1e308,-5e307)",0.25),
        ("uniform_cdf(-1e308,1e308,-9e307,9e307)",0.9),
        ("uniform_cdf(-1e308,1e308,0.0,0.001)",5e-312),
        ("exponential_cdf(1,1e-16)",-expm1(-1e-16)),
        ("exponential_cdf(1,1e-18)",-expm1(-1e-18)),
        ("exponential_cdf(1e-18,2)",-expm1(-2e-18)),
        ("exponential_cdf(1e-16,1,2)",exp(-1e-16)*-expm1(-1e-16)),
        ("exponential_cdf(1,1.0,1.00001)",exp(-1)*-expm1(-(1.00001-1))),
    ]
    exact=[
        ("uniform_cdf(0,1,-1/10^36)", "0"),
        ("uniform_cdf(0,1,1+1/10^36)", "1"),
        ("normal(uniform_cdf(0,1,1/10^36)-1/10^36)", "0"),
        ("normal(uniform_cdf(0,1,1-1/10^36)-(1-1/10^36))", "0"),
        ("normal(uniform_cdf(0,1,1/2,1/2+1/10^36)-1/10^36)", "0"),
        ("exponential_cdf(2,x)", "-exp(-2*x)+1"),
    ]
    bad=[]
    for rows,decimal in [(floats,True),(exact,False)]:
        for (expr,want),(r,*_) in zip(rows, counts(args.elf,[(x,decimal) for x,_ in rows])):
            try:
                good=r[0]==0 and (isclose(float(r[1]),want,rel_tol=1e-9) if decimal else r[1]==want)
            except ValueError:
                good=False
            print("PASS" if good else "FAIL",expr,r,want,flush=True)
            if not good: bad.append(expr)
    assert not bad,bad


if __name__=="__main__":
    main()
